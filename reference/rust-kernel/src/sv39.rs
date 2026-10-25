//! 运行期只建立4 KiB用户页。启动根中已经存在的内核与设备子树按引用共享，
//! 私有页表由本模块回收；数据页则始终由地址空间对象持有。
use crate::physical_pages::{self as pages, Owner};
use alloc::boxed::Box;
use core::arch::asm;
unsafe extern "C" {
    /// 启动根页表的链接地址，任务根从这里借用固定的高位子树。
    static __boot_page_tables_start: u8;
}
/// PTE 第 0 位 V 表示表项有效。
const V: usize = 1;
/// PTE 第 1 位 R 允许读取。
const R: usize = 2;
/// PTE 第 2 位 W 允许写入，Sv39 要求可写叶同时可读。
const W: usize = 4;
/// PTE 第 3 位 X 允许取指。
const X: usize = 8;
/// PTE 第 4 位 U 允许用户态访问该叶。
const U: usize = 16;
/// R/W/X 任一位置位即指示叶映射，三位均零才可能是下级表指针。
const LEAF: usize = R | W | X;
/// RV64 satp 的 PPN 占低 44 位，此掩码提取物理页号。
const PPN: usize = (1usize << 44) - 1;
/// 用户地址区间从 64 KiB 处开始，低端保留以捕获空指针附近的访问。
pub(crate) const USER_START: usize = 0x10000;
/// 课程固定用户地址上界，等于用户栈顶，按开区间处理。
pub(crate) const USER_END: usize = 0x3fff_ff0000;
/// 普通地址空间操作可能返回的结构、所有权与资源错误。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    /// 地址不在允许区间、未按页对齐或区间算术溢出。
    InvalidAddress,
    /// 物理页当前没有属于这个空间的所有权。
    WrongOwner,
    /// 欲建立映射的虚拟地址已有有效叶。
    AlreadyMapped,
    /// 欲查询或撤销的用户页不存在。
    NotMapped,
    /// 遍历遇到不属于合法私有路径的页表或非法表项编码。
    ForeignTable,
    /// 没有可用物理页建立新页表或数据映射。
    NoPage,
    /// 底层页池拒绝了本次借用、转交或归还操作。
    Allocator(pages::Error),
    /// 试图拆除 CPU 正在使用的根页表。
    ActiveRoot,
}
/// 只携带硬件叶的读写执行位，构造时校验权限组合。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Permissions(u8);
impl Permissions {
    /// 把课程 R/W/X/U 标志翻译到硬件位位序，拒绝保留位和无读权限的写入。
    ///
    /// # 参数
    ///
    /// - `bits`：公开权限位组合，按 R、W、X、U 次序编码。
    pub(crate) fn from_semantic(bits: u64) -> Option<Self> {
        // 公开 flags 仅接受低四位，U（8）必须置位，R/W/X（7）至少一位；可写叶还须可读。
        (bits & !15 == 0 && bits & 8 != 0 && bits & 7 != 0 && (bits & 2 == 0 || bits & 1 != 0))
            // R/W/X 在公开 ABI 占位 0、1、2，在 PTE 占位 1、2、3，因此整体左移一位。
            .then_some(Self(((bits & 7) << 1) as u8))
    }
    /// 只读叶权限。
    pub const READ: Self = Self(R as u8);
    /// 同时可读和可写的数据叶权限。
    pub const READ_WRITE: Self = Self((R | W) as u8);
    /// 可读、可取指的代码叶权限。
    pub const READ_EXECUTE: Self = Self((R | X) as u8);
    /// 取出可直接合成 PTE 的 R/W/X 位。
    pub const fn bits(self) -> u8 {
        self.0
    }
}
/// 对单个虚拟字节查询得到的真实地址及访问属性。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Translation {
    /// 含原地址页内偏移的物理字节地址。
    pub physical: usize,
    /// 由叶 PTE 的三种访问位还原的权限。
    pub permissions: Permissions,
    /// 叶的 U 位是否允许用户态访问。
    pub user: bool,
}
/// 负责一棵用户页表及其数据页所有者身份的运行时空间。
pub struct RuntimeSpace {
    /// 根页表页的物理基址，可换算成 satp 所需的页号。
    pub(crate) root: usize,
    /// 私有数据页使用的所有者编号。
    pub(crate) user: u32,
    /// 由任务持有时禁止调用者通过借出的 C 句柄销毁。
    pub(crate) task_owned: bool,
    /// 存在时记录 brk 的数值边界和当前堆顶。
    pub(crate) heap: Option<crate::user_brk::UserHeap>,
}
/// 取虚址的指定 VPN 分量，跳过 12 位页内偏移，每级索引宽 9 位。
///
/// # 参数
///
/// - `va`：要翻译、建立或撤销映射的虚拟地址。
/// - `level`：Sv39 遍历层号，2 为根层，0 为 4 KiB 叶所在层。
pub(crate) fn vpn(va: usize, level: usize) -> usize {
    (va >> (12 + level * 9)) & 511
}
/// 从 PTE 第 10 位起取物理页号，再补回 12 个零得到页首地址。
///
/// # 参数
///
/// - `pte`：含物理页号和标志的 Sv39 页表项。
pub(crate) fn table_physical(pte: usize) -> usize {
    (pte >> 10) << 12
}
/// 把物理页号移到 PTE 的 PPN 字段并设置有效位。
///
/// # 参数
///
/// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
pub(crate) fn pointer(pa: usize) -> usize {
    (pa >> 12 << 10) | V
}
/// 检查虚地址属于用户区间且恰好位于 4 KiB 页首。
///
/// # 参数
///
/// - `va`：要翻译、建立或撤销映射的虚拟地址。
fn valid_user_page(va: usize) -> bool {
    (USER_START..USER_END).contains(&va) && va % pages::PAGE_SIZE == 0
}
/// 先核实页表页身份，再按八字节槽宽读取表项。
///
/// # 参数
///
/// - `table`：当前 Sv39 页表页的物理基址。
/// - `slot`：当前要访问的槽下标。
fn read(table: usize, slot: usize) -> Result<usize, Error> {
    pages::with_owned(table, Owner::PageTable, |p| {
        usize::from_ne_bytes(p[slot * 8..slot * 8 + 8].try_into().unwrap())
    })
    .map_err(|_| Error::ForeignTable)
}
/// 在所有权已确认的页表页中替换指定槽的一个机器字。
///
/// # 参数
///
/// - `table`：当前 Sv39 页表页的物理基址。
/// - `slot`：当前要访问的槽下标。
/// - `value`：将安装进所选槽的完整 PTE，传零使该项无效。
fn write(table: usize, slot: usize, value: usize) -> Result<(), Error> {
    pages::with_owned(table, Owner::PageTable, |p| {
        p[slot * 8..slot * 8 + 8].copy_from_slice(&value.to_ne_bytes());
    })
    .map_err(|_| Error::ForeignTable)
}
/// 检查整个页表是否全零，以决定撤映射后能否回收子表。
///
/// # 参数
///
/// - `table`：当前 Sv39 页表页的物理基址。
fn empty(table: usize) -> Result<bool, Error> {
    pages::with_owned(table, Owner::PageTable, |p| p.iter().all(|b| *b == 0))
        .map_err(|_| Error::ForeignTable)
}
/// 向物理页池申请清零的专用页表页，库存空时报告 NoPage。
fn alloc_table() -> Result<usize, Error> {
    pages::allocate(Owner::PageTable)
        .map_err(Error::Allocator)?
        .ok_or(Error::NoPage)
}
/// 以 PageTable 身份归还已经从父表解除链接的页表页。
///
/// # 参数
///
/// - `table`：当前 Sv39 页表页的物理基址。
fn free_table(table: usize) -> Result<(), Error> {
    pages::release(table, Owner::PageTable).map_err(Error::Allocator)
}
/// 同一ASID下换根才全刷；同根继续执行不能替map/unmap补做失效。
/// 参数保留完整SATP，正常同步U返回可原样恢复进入前的根和模式位。
/// 将完整 satp 切换为 next，根或模式实际改变时刷新地址翻译。
///
/// # 参数
///
/// - `next`：下一次应写入 satp 的完整模式和物理根页号。
///
/// # Safety
/// 新根必须保留当前代码、栈和后续执行所需的内核映射。
pub(crate) unsafe fn activate_satp(next: usize) {
    // 读取完整 satp 作为比较值，不能只比较用户虚拟地址。
    let current: usize;
    unsafe { asm!("csrr {}, satp", out(reg) current, options(nostack)) };
    // 新旧值相等时保留 TLB，不掩盖映射操作自身应做的失效。
    if current != next {
        unsafe { asm!("csrw satp, {}", "sfence.vma zero, zero", in(reg) next, options(nostack)) };
    }
}
impl RuntimeSpace {
    /// 创建空的私有用户根并安装后续在 S 态执行所需的固定映射。
    ///
    /// # 参数
    ///
    /// - `user`：当前私有地址空间的物理数据页所有者编号。
    /// - `heap`：可选的用户堆元数据，带有初始化后的 brk 边界。
    pub(crate) fn new(
        user: u32,
        heap: Option<crate::user_brk::UserHeap>,
    ) -> Result<Box<Self>, Error> {
        // 库存把 0、1、2 分配给空闲、内核、页表，用户编号加 3 后必须仍能用 u32 表示。
        user.checked_add(3).ok_or(Error::WrongOwner)?;
        // 以新申请的根和所有者形成私有对象，成功前不向外发放句柄。
        let mut space = Box::new(Self {
            root: alloc_table()?,
            user,
            task_owned: heap.is_some(),
            heap,
        });
        // 启动根只共享高位内核/设备子树；低位只保留固定 RTC 和串口设备，
        // 不把低地址 RAM identity alias 带入用户根。
        // 把设备映射与共享高位入口建立作为同一初始化步骤处理。
        let result = (|| {
            // 保留平台 RTC（0x101000）和 UART 的 S 态同址映射，均不置 U 位。
            for pa in [0x101000, 0x1000_0000] {
                space.map_leaf(pa, pa, R | W)?;
            }
            // 根符号指向已包含内核映射的启动页表。
            let boot = &raw const __boot_page_tables_start as *const usize;
            // 槽 256 到 259 覆盖本课程固定高位内核与设备窗口，共享其子树。
            for slot in 256..260 {
                write(space.root, slot, unsafe { boot.add(slot).read_volatile() })?;
            }
            Ok(())
        })();
        // 初始化中途失败时拆除已接入的叶和私有表，再归还根页。
        if let Err(error) = result {
            space.clear()?;
            free_table(space.root)?;
            return Err(error);
        }
        Ok(space)
    }
    /// 查询或修改本空间的用户堆顶，返回变更后的实际字节地址。
    ///
    /// # 参数
    ///
    /// - `requested`：请求的新用户堆顶，以虚拟字节地址计；传零只查询。
    pub(crate) fn brk(&mut self, requested: usize) -> usize {
        // 数值堆状态临时取出，避免同时可变借用整个空间与其heap字段。
        // 页操作不会阻塞或执行用户代码，元数据在返回前统一放回。
        // 没有堆元数据的独立空间无法执行 brk，返回零。
        let Some(mut heap) = self.heap.take() else {
            return 0;
        };
        // 先保存堆扩缩的结果，再把借出的元数据放回同一空间。
        let result = heap.change(self, requested);
        self.heap = Some(heap);
        result
    }
    /// 读取硬件正在使用的根，与本对象的物理根页号比较。
    fn active(&self) -> bool {
        // satp 低 44 位为活动根 PPN。
        let satp: usize;
        unsafe { asm!("csrr {}, satp", out(reg) satp, options(nostack)) };
        satp & PPN == self.root >> 12
    }
    /// 按给定虚址使活动根下的旧翻译失效。
    ///
    /// # 参数
    ///
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    fn fence(&self, va: usize) {
        // 此根当前生效才执行针对该地址的 sfence.vma。
        if self.active() {
            unsafe { asm!("sfence.vma {}, zero", in(reg) va, options(nostack)) };
        }
    }
    /// lookup 与 unmap 使用同一只读遍历；完成验证后才允许撤 leaf。
    /// 路径按叶到根保存，每项包含表、槽和原 PTE，避免两套层级判断分叉。
    /// 只读遍历指定地址的三层路径，缺映射返回 None，格式异常返回错误。
    ///
    /// # 参数
    ///
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    fn walk(&self, va: usize) -> Result<Option<[(usize, usize, usize); 3]>, Error> {
        // 用户空间查询不能走入保留的低地址或高位共享内核窗口。
        if !(USER_START..USER_END).contains(&va) {
            return Err(Error::InvalidAddress);
        }
        // 从本空间私有物理根向叶逐级下降。
        let mut table = self.root;
        // 三项对应 L0、L1、L2，保存经过的表、槽及原 PTE。
        let mut path = [(0, 0, 0); 3];
        // 硬件先用最高 VPN 分量选择 L2，最后访问 L0。
        for level in (0..=2).rev() {
            // 按当前层号从虚拟地址抽取 9 位槽索引。
            let slot = vpn(va, level);
            // 读取刚定位的 PTE，随后检查是否能合法继续。
            let pte = read(table, slot)?;
            // 遇到无效项表示路径尚未建立，属于正常的未映射结果。
            if pte & V == 0 {
                return Ok(None);
            }
            // L0 必须是合法叶，中间层只接受物理页号和 V 位。
            let invalid = if level == 0 {
                pte & LEAF == 0 || pte & W != 0 && pte & R == 0
            } else {
                pte & !((PPN << 10) | V) != 0
            };
            // 排除无法解释的表项，避免把数据页误作下一层页表。
            if invalid {
                return Err(Error::ForeignTable);
            }
            path[level] = (table, slot, pte);
            table = table_physical(pte);
        }
        Ok(Some(path))
    }
    /// 查询虚拟字节的物理地址、权限与 U 位，不改变现有映射。
    ///
    /// # 参数
    ///
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    pub fn lookup_user(&self, va: usize) -> Result<Option<Translation>, Error> {
        Ok(self.walk(va)?.map(|path| Translation {
            physical: table_physical(path[0].2) | (va & 4095),
            permissions: Permissions((path[0].2 & LEAF) as u8),
            user: path[0].2 & U != 0,
        }))
    }
    /// 在 va 映射属于本空间的 pa，并以给定权限设置用户叶。
    ///
    /// # 参数
    ///
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
    /// - `permissions`：将授予这个用户映射的读、写和执行权限。
    pub fn map_user_page(
        &mut self,
        va: usize,
        pa: usize,
        permissions: Permissions,
    ) -> Result<(), Error> {
        // 映射操作要求用户区间内的页首地址。
        if !valid_user_page(va) {
            return Err(Error::InvalidAddress);
        }
        // Permissions 只能由受检语义值或三个合法常量构造，不重复校验同一位组合。
        pages::with_owned(pa, Owner::User(self.user), |_| ()).map_err(|_| Error::WrongOwner)?;
        self.map_leaf(va, pa, permissions.bits() as usize | U)
    }
    /// 必要时建立私有中间表并安装一个 4 KiB 叶；失败回收这次新建的表。
    ///
    /// # 参数
    ///
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
    /// - `bits`：已经过转换的硬件权限位，PTE 的 V、A、D 另行补齐。
    fn map_leaf(&mut self, va: usize, pa: usize, bits: usize) -> Result<(), Error> {
        // 替换旧映射会丢失旧页所有权，因此遇到已有叶即返回冲突。
        if self.lookup_user(va)?.is_some() {
            return Err(Error::AlreadyMapped);
        }
        // 两层子表最多新增两页；按提交逆序回退，不释放既存子树。
        // 三级树除根外最多需要新建两个下级表，数组足以记录全部回滚路径。
        let mut made = [(0, 0, 0); 2];
        // count 是新建且已挂入树的子表数。
        let mut count = 0;
        // 从当前私有根开始寻找或建立中间路径。
        let mut table = self.root;
        // 集中保存建表及叶写入的结果，便于在失败时逆序拆回。
        let result = (|| {
            // 只遍历 L2 和 L1 建立子表；L0 用于最终叶写入。
            for level in (1..=2).rev() {
                // 当前虚拟页在这一层对应的 9 位索引。
                let slot = vpn(va, level);
                // 读出旧值，决定沿已有子表前进还是新建子表。
                let old = read(table, slot)?;
                // 有效项可以复用已有路径，前提是它确为下级表指针。
                if old & V != 0 {
                    // 遇到中间层大页或异常叶时拒绝向下解释。
                    if old & LEAF != 0 {
                        return Err(Error::ForeignTable);
                    }
                    table = table_physical(old);
                } else {
                    // 缺失的下级表从页池取得，初始内容全零。
                    let child = alloc_table()?;
                    // 父槽发布失败时，此子表尚未链接，可以立即归还。
                    if let Err(e) = write(table, slot, pointer(child)) {
                        free_table(child)?;
                        return Err(e);
                    }
                    made[count] = (table, slot, child);
                    count += 1;
                    table = child;
                }
            }
            write(
                table,
                vpn(va, 0),
                // 可写映射预置脏位 D（128），所有叶预置访问位 A（64）。
                pointer(pa) | bits | 64 | if bits & W != 0 { 128 } else { 0 },
            )
        })();
        // 只在建表或安装叶失败时撤销这次创建的路径。
        if result.is_err() {
            // 从最深的子表向上移除父槽并失效翻译，保留所有既存子树。
            for &(parent, slot, child) in made[..count].iter().rev() {
                write(parent, slot, 0)?;
                self.fence(va);
                free_table(child)?;
            }
        }
        self.fence(va);
        result
    }
    /// 先撤leaf并刷新，再从下往上释放空表；backing仍交给调用者归还。
    /// 撤销一个用户叶并返回数据页物理基址，便于调用者转交所有权。
    ///
    /// # 参数
    ///
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    pub fn unmap_user_page(&mut self, va: usize) -> Result<usize, Error> {
        // 只能对用户区间中的整页起点执行 unmap。
        if !valid_user_page(va) {
            return Err(Error::InvalidAddress);
        }
        // 查得完整路径后才可修改，缺少任一层时返回未映射。
        let path = self.walk(va)?.ok_or(Error::NotMapped)?;
        // 此路径只转交用户backing；固定S设备leaf不能由普通unmap撤销。
        // S 态固定设备页虽出现在低位树中，也不能通过用户接口撤销。
        if path[0].2 & U == 0 {
            return Err(Error::NotMapped);
        }
        write(path[0].0, path[0].1, 0)?;
        self.fence(va);
        // 从 L0 向上最多检查两层可回收子表，根仍属于空间。
        for level in 0..2 {
            // 仍有其他子映射的表必须保留，其祖先也仍被使用。
            if !empty(path[level].0)? {
                break;
            }
            write(path[level + 1].0, path[level + 1].1, 0)?;
            self.fence(va);
            free_table(path[level].0)?;
        }
        Ok(table_physical(path[0].2))
    }
    /// 一个页表树就是唯一映射台账。固定两个设备 leaf 只撤映射，
    /// 其余私有 backing 按真实 owner 归还；高位共享子树不遍历、更不释放。
    /// 非活动根才能回收，因而不会在 CPU 仍取指时释放当前页表。
    /// 递归回收一棵私有子树，分清数据页、设备映射和表页的所有权。
    ///
    /// # 参数
    ///
    /// - `table`：当前 Sv39 页表页的物理基址。
    /// - `level`：Sv39 遍历层号，2 为根层，0 为 4 KiB 叶所在层。
    fn reclaim(&self, table: usize, level: usize) -> Result<(), Error> {
        // 检查一页中的全部 512 项，不能仅按曾经映射的范围估算。
        for slot in 0..512 {
            // 逐项读取真实 PTE，作为回收时的唯一映射记录。
            let pte = read(table, slot)?;
            // 无效槽没有需要归还的资源。
            if pte & V == 0 {
                continue;
            }
            // 从表项中恢复数据页或下一层页表的物理基址。
            let pa = table_physical(pte);
            // 无 R/W/X 的有效项表示还有下一级表，应先递归回收。
            if pte & LEAF == 0 {
                // 到 L0 还出现非叶项属错误编码，不能继续下降。
                if level == 0 {
                    return Err(Error::ForeignTable);
                }
                self.reclaim(pa, level - 1)?;
                write(table, slot, 0)?;
                free_table(pa)?;
            } else {
                // 此运行期私有树只建立 4 KiB 叶，较高层叶属于异常布局。
                if level != 0 {
                    return Err(Error::ForeignTable);
                }
                // 两项固定设备物理页只撤映射，普通用户数据页才归还给页池。
                if !matches!(pa, 0x101000 | 0x1000_0000) {
                    pages::release(pa, Owner::User(self.user)).map_err(Error::Allocator)?;
                }
                write(table, slot, 0)?;
            }
        }
        Ok(())
    }
    /// 从非活动根解除共享子树并回收私有低位映射。
    fn clear(&mut self) -> Result<(), Error> {
        // 正在提供 CPU 取指和栈翻译的根不可当场回收。
        if self.active() {
            return Err(Error::ActiveRoot);
        }
        // 先断开共享的高位槽，使递归回收只遍历本空间所有的树。
        for slot in 256..260 {
            write(self.root, slot, 0)?;
        }
        // Sv39 根位于 L2；每次跟随非叶项下降一级，在 L0 处理 4 KiB 叶。
        self.reclaim(self.root, 2)
    }
    /// 私有页先零填/复制，最后才发布最终 U 权限；RX 页没有临时 RW 窗口。
    /// ELF 与 brk/普通零页范围共用这条提交路径，失败只归还本次申请的页。
    /// 为 va 新建一页，复制 source 前缀并保留其余部分为零。
    ///
    /// # 参数
    ///
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `flags`：最终用户映射的访问权限。
    /// - `source`：需要填入新页起点的内核字节切片，空切片表示全页保持为零。
    pub(crate) fn map_new_page(
        &mut self,
        va: usize,
        flags: Permissions,
        source: &[u8],
    ) -> Result<(), Error> {
        // 新物理页以本空间编号登记，日后复制和回收都核对它。
        let owner = Owner::User(self.user);
        // 取得清零数据页，库存耗尽时在发布任何叶之前失败。
        let pa = pages::allocate(owner)
            .map_err(Error::Allocator)?
            .ok_or(Error::NoPage)?;
        // 先以 S 态临时映射填充数据，再一次安装最终用户访问权限。
        let result = pages::with_owned(pa, owner, |page| {
            page[..source.len()].copy_from_slice(source);
        })
        .map_err(Error::Allocator)
        .and_then(|_| self.map_user_page(va, pa, flags));
        // 填充或建叶失败时归还这次尚未成功交付的数据页。
        if result.is_err() {
            pages::release(pa, owner).map_err(Error::Allocator)?;
        }
        result
    }
    /// 原子地映射 count 个连续虚拟零页；失败只撤回本次已提交的前缀。
    ///
    /// # 参数
    ///
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `count`：从 va 开始连续建立的 4 KiB 用户页数。
    /// - `flags`：最终用户映射的访问权限。
    pub(crate) fn map_user_range_atomic(
        &mut self,
        va: usize,
        count: usize,
        flags: Permissions,
    ) -> Result<(), Error> {
        // 将页数换算成字节再加起点，两个运算都必须可表示。
        let end = count
            .checked_mul(4096)
            .and_then(|n| va.checked_add(n))
            .ok_or(Error::InvalidAddress)?;
        // 请求零页是空操作，成功时无任何映射变化。
        if count == 0 {
            return Ok(());
        }
        // 起点和末端必须满足用户区间与页对齐要求。
        if !valid_user_page(va) || end > USER_END {
            return Err(Error::InvalidAddress);
        }
        // 先查完整范围，既存映射不能被部分覆盖；只回退本次新增前缀。
        // 按 4 KiB 页首遍历请求，逐页处理整段的预检或提交。
        for address in (va..end).step_by(4096) {
            // 发现任一旧叶即返回冲突，整段预检期间不改原树。
            if self.lookup_user(address)?.is_some() {
                return Err(Error::AlreadyMapped);
            }
        }
        // 按 4 KiB 页首遍历请求，逐页处理整段的预检或提交。
        for address in (va..end).step_by(4096) {
            // 当前页建立失败，结束前先回收已成功的前缀。
            if let Err(error) = self.map_new_page(address, flags, &[]) {
                // 从失败点之前的最后一页倒序撤销，本次请求之外的叶不动。
                for committed in (va..address).step_by(4096).rev() {
                    // unmap 交回准确的物理页，再用当前空间 owner 释放。
                    let pa = self.unmap_user_page(committed)?;
                    pages::release(pa, Owner::User(self.user)).map_err(Error::Allocator)?;
                }
                return Err(error);
            }
        }
        Ok(())
    }
    /// 按 Sv39 模式选择本空间的根页表，切换后内核映射仍须可用。
    ///
    /// # Safety
    /// 运行中的内核代码和栈必须可在这个根内继续访问。
    pub unsafe fn activate(&self) {
        // satp[63:60] 的模式值 8 选择 Sv39；根地址右移 12 转成页号，ASID 保持零。
        unsafe { activate_satp((8usize << 60) | (self.root >> 12)) };
    }
}

// 正常opaque句柄持有同一个真实空间；任务借用与独立S创建只区别销毁权限。
pub(crate) mod memory_api {
    use super::*;
    use crate::user_copy;
    use alloc::boxed::Box;
    use core::{
        ffi::c_void,
        sync::atomic::{AtomicU32, Ordering},
    };
    /// 独立空间分配的 owner 编号从 4096 起，按次递增。
    static NEXT: AtomicU32 = AtomicU32::new(4096);
    unsafe extern "C" {
        /// 启动根页表的链接地址，任务根从这里借用固定的高位子树。
        static __boot_page_tables_start: u8;
    }
    pub(crate) use super::RuntimeSpace as Space;
    use crate::lab_api::OslabMapping as Mapping;
    /// 把内部页表错误映射为 C ABI 的负 errno。
    ///
    /// # 参数
    ///
    /// - `e`：内部操作产生的具体错误，供边界层转译。
    pub(crate) fn error(e: Error) -> i32 {
        // 根据实际失败种类选择错误码，使调用者能区分旧映射和资源不足。
        match e {
            // 页耗尽对应 ENOMEM（12）。
            Error::NoPage => -12,
            // 未映射对应 ENOENT（2）。
            Error::NotMapped => -2,
            // 已有映射对应 EEXIST（17）。
            Error::AlreadyMapped => -17,
            // 活动根不可销毁，对应 EBUSY（16）。
            Error::ActiveRoot => -16,
            // 所有者不匹配对应 EPERM（1）。
            Error::WrongOwner => -1,
            // 表或页池内部故障对应 EIO（5）。
            Error::ForeignTable | Error::Allocator(_) => -5,
            // 其余参数问题对应 EINVAL（22）。
            _ => -22,
        }
    }
    /// 转换用户复制故障，保留区间溢出和权限失败的区别。
    ///
    /// # 参数
    ///
    /// - `e`：内部操作产生的具体错误，供边界层转译。
    fn copy_error(e: user_copy::Error) -> i32 {
        // 按用户输入故障或内核内部故障分别编码。
        match e {
            // 地址运算溢出返回 EOVERFLOW（75）。
            user_copy::Error::Overflow => -75,
            // 缺页或权限不足返回 EFAULT（14）。
            user_copy::Error::Fault => -14,
            // 预检通过后的内部失败返回 EIO（5）。
            user_copy::Error::Internal => -5,
        }
    }
    /// 把调用者持有的活动句柄借作空间对象，空句柄返回 EINVAL。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    ///
    /// # Safety
    /// 非空句柄必须来自本实现且仍有效，不得有重叠可变借用。
    unsafe fn object<'a>(handle: *mut c_void) -> Result<&'a mut Space, i32> {
        unsafe { handle.cast::<Space>().as_mut().ok_or(-22) }
    }
    /// 在有效句柄所指空间上短暂执行一个可变操作。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `action`：在临时借用有效期间同步调用的操作；执行结束后交还借用。
    ///
    /// # Safety
    /// 句柄和回调须满足空间独占访问约定。
    pub(crate) unsafe fn with_space_mut<T>(
        handle: *mut c_void,
        action: impl FnOnce(&mut Space) -> T,
    ) -> Result<T, i32> {
        unsafe { object(handle) }.map(action)
    }
    // 句柄检查和Result→C负errno转换集中于边界，内部操作用?保留首次真实失败。
    /// 统一处理句柄检查以及操作成功或失败后的 C 返回码。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `action`：在临时借用有效期间同步调用的操作；执行结束后交还借用。
    ///
    /// # Safety
    /// 非空句柄必须是本实现的有效空间，并在回调期间独占。
    pub(crate) unsafe fn apply(
        handle: *mut c_void,
        action: impl FnOnce(&mut Space) -> Result<(), i32>,
    ) -> i32 {
        unsafe { object(handle) }
            .and_then(action)
            .map_or_else(|e| e, |_| 0)
    }
    /// 创建独立地址空间，通过 out 交付拥有销毁权的句柄。
    ///
    /// # 参数
    ///
    /// - `out`：接收新空间所有权句柄的可写指针槽。
    ///
    /// # Safety
    /// out 必须为空或指向可写的指针槽。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_create(out: *mut *mut c_void) -> i32 {
        // 没有输出位置时不分配空间。
        if out.is_null() {
            return -22;
        }
        // 取得新的空间 owner 编号，用以区分私有用户页。
        let id = NEXT.fetch_add(1, Ordering::Relaxed);
        // 建立真实根与公共内核映射后才能发布句柄。
        match Space::new(id, None) {
            // 将 Box 所有权移入外部句柄，后续由 destroy 收回。
            Ok(object) => {
                unsafe { out.write(Box::into_raw(object).cast()) };
                0
            }
            // 创建失败不发布句柄，返回对应原因。
            Err(e) => error(e),
        }
    }
    /// 把调用方持有的内核物理页转交给空间并映射，失败恢复原 owner。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
    /// - `flags`：最终用户映射的访问权限。
    ///
    /// # Safety
    /// handle 须指向活动空间；pa 应为调用者有权转交的内核物理页，用 va 和 flags 指定其用户映射。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_map(
        handle: *mut c_void,
        va: u64,
        pa: u64,
        flags: u64,
    ) -> i32 {
        unsafe {
            apply(handle, |obj| {
                // 解析公开语义标志，拒绝非法访问权限组合。
                let flags = Permissions::from_semantic(flags).ok_or(-22)?;
                // 将页从内核所有权转移到具体空间编号。
                let owner = pages::Owner::User(obj.user);
                pages::transfer(pa as usize, pages::Owner::Kernel, owner).map_err(|_| -22)?;
                // 安装叶失败时先把物理页转交回原内核所有者。
                if let Err(e) = obj.map_user_page(va as usize, pa as usize, flags) {
                    pages::transfer(pa as usize, owner, pages::Owner::Kernel)
                        .expect("映射失败恢复原owner");
                    return Err(error(e));
                }
                Ok(())
            })
        }
    }
    /// 撤去用户映射并向 out 返回物理页，页的所有权交回内核。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `out`：接收这次从用户映射交回的物理页基址。
    ///
    /// # Safety
    /// handle 必须有效，out 必须能写入一个对齐的物理基址；成功时调用者接回该页。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_unmap(handle: *mut c_void, va: u64, out: *mut u64) -> i32 {
        // 没有输出槽就无法交还该页，先于解除映射拒绝。
        if out.is_null() {
            return -22;
        }
        unsafe {
            apply(handle, |obj| {
                // 从实际叶中取得物理页首，再进行所有权转交。
                let pa = obj.unmap_user_page(va as usize).map_err(error)?;
                pages::transfer(pa, pages::Owner::User(obj.user), pages::Owner::Kernel)
                    .map_err(|_| -5)?;
                out.write(pa as u64);
                Ok(())
            })
        }
    }
    /// 查询单个用户虚地址的物理字节位置、公开权限和页大小。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `out`：接收物理字节地址、公开权限和页长的可写结构。
    ///
    /// # Safety
    /// handle 必须有效，out 须指向可写且正确对齐的 Mapping 对象。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_lookup(
        handle: *mut c_void,
        va: u64,
        out: *mut Mapping,
    ) -> i32 {
        // 没有有效输出槽时拒绝，不执行结果写入。
        if out.is_null() {
            return -22;
        }
        unsafe {
            apply(handle, |obj| {
                // 地址无映射时返回 ENOENT，已有映射才构造公开结构。
                let t = obj.lookup_user(va as usize).map_err(error)?.ok_or(-2)?;
                out.write(Mapping {
                    physical: t.physical as u64,
                    // 硬件 U 位转换为课程语义的第 3 位，R/W/X 相应右移。
                    permissions: (t.permissions.bits() >> 1) as u64 | if t.user { 8 } else { 0 },
                    page_bytes: 4096,
                });
                Ok(())
            })
        }
    }
    /// 原子映射指定数量的连续零页，公开 flags 经校验后使用。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `count`：从 va 开始的 4 KiB 页数，零表示空范围。
    /// - `flags`：最终用户映射的访问权限。
    ///
    /// # Safety
    /// handle 须仍由当前调用路径独占；va 是用户页首，count 以页计。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_map_zeroed_range(
        handle: *mut c_void,
        va: u64,
        count: u64,
        flags: u64,
    ) -> i32 {
        unsafe {
            apply(handle, |obj| {
                // 核验公开权限并转成硬件位组合，再进入整段事务。
                let flags = Permissions::from_semantic(flags).ok_or(-22)?;
                obj.map_user_range_atomic(va as usize, count as usize, flags)
                    .map_err(error)
            })
        }
    }
    /// 按 to_user 选择复制方向，返回已复制字节数或负 errno。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `buffer`：调用者传入的字节缓冲，方向决定读写与所有权交接。
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `len`：本次传送的字节数，零表示空操作。
    /// - `to_user`：为真时从内核缓冲写向用户地址，为假时从用户地址读入内核缓冲。
    ///
    /// # Safety
    /// 非空空间句柄必须有效，内核缓冲须按方向覆盖 len 字节。
    unsafe fn copy(handle: *mut c_void, buffer: *mut u8, va: u64, len: u64, to_user: bool) -> i64 {
        // 将句柄、长度和方向验证集中在一次 Result 操作内，保留首次故障。
        let result = (|| {
            // 先取得有效地址空间，后续把 va 解释为此空间内的地址。
            let obj = unsafe { object(handle) }?;
            // 零长度无需解引用用户地址或内核缓冲。
            if len == 0 {
                return Ok(0);
            }
            // Rust 切片长度不能超过 isize 最大值，过大返回溢出错误。
            if len > isize::MAX as u64 {
                return Err(-75);
            }
            // 非空传输必须有内核端缓冲。
            if buffer.is_null() {
                return Err(-22);
            }
            // 写用户时内核缓冲只读；读用户时内核缓冲必须可写。
            if to_user {
                // 只读借用内核输入字节，并写入已校验的用户页。
                let bytes = unsafe { core::slice::from_raw_parts(buffer, len as usize) };
                user_copy::copy_out(obj, va as usize, bytes).map_err(copy_error)?;
            } else {
                // 独占借用内核输出字节，接收从用户页读取的数据。
                let bytes = unsafe { core::slice::from_raw_parts_mut(buffer, len as usize) };
                user_copy::copy_in(obj, va as usize, bytes).map_err(copy_error)?;
            }
            Ok(len as i64)
        })();
        result.unwrap_or_else(i64::from)
    }
    /// 从用户虚地址 va 复制 len 字节到内核 out，成功返回字节数。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `out`：要接收用户数据的内核可写缓冲，长度为 len 字节。
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `len`：本次传送的字节数，零表示空操作。
    ///
    /// # Safety
    /// handle 必须有效，非空传输要求内核 out 覆盖 len 字节可写内存。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_copy_in(
        handle: *mut c_void,
        out: *mut u8,
        va: u64,
        len: u64,
    ) -> i64 {
        unsafe { copy(handle, out, va, len, false) }
    }
    /// 把内核 source 的 len 字节复制到用户虚地址 va，成功返回字节数。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `va`：要翻译、建立或撤销映射的虚拟地址。
    /// - `source`：内核中可读的源缓冲，长度由 len 给出。
    /// - `len`：本次传送的字节数，零表示空操作。
    ///
    /// # Safety
    /// handle 必须有效，非空传输要求内核 source 覆盖 len 字节可读内存。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_copy_out(
        handle: *mut c_void,
        va: u64,
        source: *const u8,
        len: u64,
    ) -> i64 {
        unsafe { copy(handle, source.cast_mut(), va, len, true) }
    }
    /// 切换到句柄对应根，传入空句柄则恢复固定启动根。
    ///
    /// # 参数
    ///
    /// - `handle`：目标空间句柄；空指针在此接口特指恢复启动根。
    ///
    /// # Safety
    /// 非空 handle 必须指向活动空间；目标根须保留当前 S 态执行所需的映射。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_activate(handle: *mut c_void) -> i32 {
        // 空句柄沿链接符号找启动根，其他句柄取其保存的物理根地址。
        let root = if handle.is_null() {
            (&raw const __boot_page_tables_start as usize).wrapping_sub(0xffff_ffbf_8000_0000)
        } else {
            // 访问前验证句柄能提供活动空间对象。
            match unsafe { object(handle) } {
                // 取得私有物理根，供后续设置 satp。
                Ok(obj) => obj.root,
                // 句柄无效时保留当前根并返回错误。
                Err(e) => return e,
            }
        };
        // satp[63:60] 的模式值 8 选择 Sv39；根地址右移 12 转成页号，ASID 保持零。
        unsafe { activate_satp((8usize << 60) | (root >> 12)) };
        0
    }
    /// 同步从指定用户 entry 和 sp 执行，将终态写入 out 后返回 S 态。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `entry`：用户态第一条指令的虚拟地址。
    /// - `sp`：初次进入 U 态时使用的用户栈指针，要求按 16 字节对齐。
    /// - `out`：接收同步用户执行的状态值及终止原因的内核可写结构。
    ///
    /// # Safety
    /// handle 须指向拥有有效根的空间，out 须覆盖可写的完整运行结果，且运行期间不得并发销毁空间。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_execute(
        handle: *mut c_void,
        entry: u64,
        sp: u64,
        out: *mut crate::user_entry::UserResult,
    ) -> i32 {
        // 取得标量root后结束借用，再进入真实U态；不能跨sret保存Space的&mut。
        // 仅保留标量物理根，避免用户执行期间仍持有 Space 的可变借用。
        let root = match unsafe { object(handle) } {
            // 有效句柄提供根物理基址。
            Ok(obj) => obj.root,
            // 解码失败时不进入用户态。
            Err(e) => return e,
        };
        unsafe { crate::user_entry::execute_root(root, entry as usize, sp as usize, out) }
    }
    /// 同步运行用户程序，成功返回退出值，启动失败返回负错误码。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    /// - `entry`：用户态第一条指令的虚拟地址。
    /// - `sp`：初次进入 U 态时使用的用户栈指针，要求按 16 字节对齐。
    ///
    /// # Safety
    /// handle 须指向有效空间，运行期间其根、用户代码和内核恢复映射须保持有效。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_run(handle: *mut c_void, entry: u64, sp: u64) -> i64 {
        // 终态记录在内核栈暂存，供简化接口提取 status。
        let mut out = crate::user_entry::UserResult {
            status: 0,
            reason: 0,
        };
        // rc 表示是否执行成功，与用户自己的退出值分开。
        let rc = unsafe { oslab_space_execute(handle, entry, sp, &mut out) };
        // 负 rc 是接口错误，成功才读取刚写入的用户退出状态。
        if rc < 0 { rc as i64 } else { out.status }
    }
    /// 销毁独立、非活动且允许调用方回收的地址空间句柄。
    ///
    /// # 参数
    ///
    /// - `handle`：公开接口交付的活动地址空间句柄。
    ///
    /// # Safety
    /// 非空 handle 必须来自本实现。成功销毁后所有该对象的别名均失效。
    #[unsafe(no_mangle)]
    pub unsafe extern "C" fn oslab_space_destroy(handle: *mut c_void) -> i32 {
        // 先拆除私有树并收集返回码，成功后才消费 Box。
        let rc = unsafe {
            apply(handle, |obj| {
                // 由任务持有的借用句柄不能被外部调用方销毁。
                if obj.task_owned {
                    return Err(-1);
                }
                obj.clear().map_err(error)
            })
        };
        // 准备回收失败时保留对象，调用方可修正状态后重试。
        if rc != 0 {
            return rc;
        }
        // 取回已解除映射的空间对象，再归还根页。
        let owned = unsafe { *Box::from_raw(handle.cast::<Space>()) };
        free_table(owned.root).map_or_else(error, |_| 0)
    }
}
