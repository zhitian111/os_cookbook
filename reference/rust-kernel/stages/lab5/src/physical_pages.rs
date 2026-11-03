//! 固定RAM页库存。每页只有一个owner；只有真正申请成功才清零，归还不伪造容量。
//! 内核没有全RAM direct map，临时scratch每次只借用一页并在返回前撤销翻译。
use core::arch::asm;
unsafe extern "C" {
    /// 链接器标记的启动根页表地址，内核能通过高位映射访问其内容。
    static __boot_page_tables_start: u8;
}
/// 普通页池紧接课程固定保留区之后，首个可分配物理页为 0x86023000。
pub const FIRST: usize = 0x8602_3000;
/// 平台 RAM 的物理末端，作为页池开区间边界，不能作为分配结果。
pub const END: usize = 0x9000_0000;
/// Sv39 最小映射单位为 4 KiB，即 4096 字节。
pub const PAGE_SIZE: usize = 4096;
/// 可记录的物理页数等于池内字节跨度除以页长。
pub const PAGE_COUNT: usize = (END - FIRST) / PAGE_SIZE;
/// 由本内核链接布局决定的高位虚拟别名与物理地址之差。
const OFFSET: usize = 0xffff_ffbf_8000_0000;
// RAM上界的高位别名没有任何启动映射，适合作为独立临时窗口。
/// 取 RAM 末端的未映射高位别名，作为一次只映射一页的临时窗口。
const SCRATCH: usize = END.wrapping_add(OFFSET);
/// S 态数据页设置 V、R、W、A、D 五位，不允许 U 访问或执行。
const FLAGS: usize = 1 | 2 | 4 | 64 | 128;
/// 标识物理页由哪种资源持有，释放和访问都核对该身份。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Owner {
    /// 普通 S 态调用者持有、尚未交给用户空间的页。
    Kernel,
    /// 保存地址翻译结构的页，不能当作用户数据释放。
    PageTable,
    /// 特定用户空间的私有页，携带所有者编号。
    User(u32),
}
impl Owner {
    /// 将身份转换成库存中唯一的非零代码；用户编号无法编码时返回错误。
    fn code(self) -> Result<u32, Error> {
        // 库存值零留给空闲页，各类所有者使用不重叠的编码。
        match self {
            // 普通内核页编码取 1。
            Self::Kernel => Ok(1),
            // 页表页编码取 2。
            Self::PageTable => Ok(2),
            // 用户编号从 3 起偏移，防止与内核和页表的保留值冲突。
            Self::User(id) => id
                .checked_add(3)
                .filter(|v| *v != u32::MAX)
                .ok_or(Error::BadOwner),
        }
    }
}
/// 区分页池输入错误、所有权不匹配与临时映射错误。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    /// 给定身份不能编码成库存条目。
    BadOwner,
    /// 物理地址没有按 4096 字节对齐。
    Unaligned,
    /// 地址或连续区间越过普通 RAM 库存。
    OutsideInventory,
    /// 页的实际所有者与请求不一致。
    NotOwned,
    /// 临时 scratch 页表路径缺失或窗口正被占用。
    ScratchUnavailable,
}
/// 一页 Sv39 页表容纳 512 个八字节表项；表首须页对齐。
#[repr(align(4096))]
struct Table([usize; 512]);
// 显式取得页表数组地址；不把对齐包装类型当作未使用的占位结构。
/// 取得页对齐数组的内核虚址，供构造非叶 PTE。
///
/// # 参数
///
/// - `table`：带 4 KiB 对齐包装的静态页表的内核指针。
fn table_address(table: *mut Table) -> usize {
    (unsafe { &raw mut (*table).0 }) as usize
}
// 单hart，SIE关闭；引用不能跨yield或嵌套scratch。
/// 页库存的分配记录与下一次起始搜索位置。
struct State {
    /// 每个物理页对应一个 owner 编码，零表示空闲。
    owners: [u32; PAGE_COUNT],
    /// 下次分配优先搜索的页下标，搜索到末端后可回绕。
    cursor: usize,
}
/// 由当前 hart 串行维护的完整页库存。
static mut STATE: State = State {
    owners: [0; PAGE_COUNT],
    cursor: 0,
};
/// 为短期访问一张物理页而预留的最低级页表。
static mut SCRATCH_TABLE: Table = Table([0; 512]);
/// 取得当前 hart 的页池状态，调用方在该借用期间不得切换任务。
fn state() -> &'static mut State {
    unsafe { &mut *(&raw mut STATE) }
}
/// 检查页对齐及库存边界，再将物理基址换算成下标。
///
/// # 参数
///
/// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
fn index(pa: usize) -> Result<usize, Error> {
    // 非对齐地址可能落在已有页中部，无法标记为完整的一页。
    if pa % PAGE_SIZE != 0 {
        return Err(Error::Unaligned);
    }
    // 范围必须落在 FIRST（含）到 END（不含）之内。
    if !(FIRST..END).contains(&pa) {
        return Err(Error::OutsideInventory);
    }
    Ok((pa - FIRST) / PAGE_SIZE)
}

/// 将高位页表虚址转物理页号，编码为只置 V 的下级表指针。
///
/// # 参数
///
/// - `va`：已链接的页表对象的内核高位地址。
fn pointer(va: usize) -> usize {
    (va.wrapping_sub(OFFSET) >> 12 << 10) | 1
}
/// 给定表的基址和槽下标，返回一个机器字宽的 PTE 地址。
///
/// # 参数
///
/// - `table`：页表首项的内核虚拟地址。
/// - `slot`：当前要访问的槽下标。
fn entry(table: usize, slot: usize) -> *mut usize {
    (table as *mut usize).wrapping_add(slot)
}
/// 安装预期的页表指针，已有相同值可复用，冲突时保留原表项。
///
/// # 参数
///
/// - `slot`：待检查并写入的一个可写页表项地址。
/// - `expected`：此槽期望持有的完整页表项数值。
fn publish(slot: *mut usize, expected: usize) -> Result<(), Error> {
    // 先用 volatile 读出槽原值，再决定可否发布。
    let old = unsafe { slot.read_volatile() };
    // 非空且内容不匹配说明其他路径已经占用这个槽。
    if old != 0 && old != expected {
        return Err(Error::ScratchUnavailable);
    }
    unsafe { slot.write_volatile(expected) };
    Ok(())
}
/// 把指定物理页短暂映射到 scratch，执行 action 后撤销映射并返回回调结果。
///
/// # 参数
///
/// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
/// - `action`：在临时借用有效期间同步调用的操作；执行结束后交还借用。
fn with_slot<T>(pa: usize, action: impl FnOnce(&mut [u8; PAGE_SIZE]) -> T) -> Result<T, Error> {
    // 通过已建立的高位别名找到启动根表。
    let root = &raw const __boot_page_tables_start as usize;
    // Sv39 每个 VPN 分量占 9 位，右移 30 取出 scratch 的根表槽。
    let pte = unsafe { entry(root, (SCRATCH >> 30) & 511).read_volatile() };
    // 非叶 PTE 的 V 必须为一且 R/W/X 均为零，才能继续走下一级。
    if pte & 15 != 1 {
        return Err(Error::ScratchUnavailable);
    }
    // 取出 PPN、恢复页对齐物理地址，再加偏移得到内核别名。
    let l1 = ((pte >> 10) << 12).wrapping_add(OFFSET);
    publish(
        // 右移 21 位后取 9 位，得到 scratch 的中间层 VPN[1]。
        entry(l1, (SCRATCH >> 21) & 511),
        pointer(table_address((&raw mut SCRATCH_TABLE))),
    )
    .map_err(|_| Error::ScratchUnavailable)?;
    // 按 VPN[0] 取得暂借窗口的唯一末级槽。
    let leaf = entry(
        table_address((&raw mut SCRATCH_TABLE)),
        (SCRATCH >> 12) & 511,
    );
    // 已有映射说明存在嵌套借用，不能替换尚在使用的页。
    if unsafe { leaf.read_volatile() } != 0 {
        return Err(Error::ScratchUnavailable);
    }
    unsafe {
        leaf.write_volatile((pa >> 12 << 10) | FLAGS);
        asm!("sfence.vma {}, zero", in(reg) SCRATCH, options(nostack));
    }
    // 回调持有恰好一页的独占视图；撤映射时已不再借用它。
    let result = action(unsafe { &mut *(SCRATCH as *mut [u8; PAGE_SIZE]) });
    unsafe {
        leaf.write_volatile(0);
        asm!("sfence.vma {}, zero", in(reg) SCRATCH, options(nostack));
    }
    Ok(result)
}
/// 从页库存取出一页；归还后仍可复用相同的物理地址。
/// 为 owner 取得一个清零物理页，库存耗尽时以空结果返回。
///
/// # 参数
///
/// - `owner`：要核对或登记的页所有者；用户页还须匹配所属空间编号。
pub fn allocate(owner: Owner) -> Result<Option<usize>, Error> {
    // 先验证页所有者能编码为合法库存值。
    let code = owner.code()?;
    // 记录本轮搜索的起点，以便遍历整个库存而能回绕。
    let start = state().cursor;
    // 至多检查一次全部页槽，找不到空位时报告耗尽。
    for offset in 0..PAGE_COUNT {
        // 加上起点并取模，将环形搜索距离转为实际下标。
        let index = (start + offset) % PAGE_COUNT;
        // 已被占用的页不能由新的 owner 覆盖。
        if state().owners[index] != 0 {
            continue;
        }
        // 把空槽编号转为真实 RAM 页首地址。
        let pa = FIRST + index * PAGE_SIZE;
        // 先取得所有权，清零失败时立即归还；只有完整零页才交给调用者。
        state().owners[index] = code;
        // 清零失败时撤销本次分配标记，不交出未初始化的页。
        if let Err(error) = with_slot(pa, |page| page.fill(0)) {
            state().owners[index] = 0;
            return Err(error);
        }
        state().cursor = (index + 1) % PAGE_COUNT;
        return Ok(Some(pa));
    }
    Ok(None)
}
/// 按指定所有者归还一页，对齐、边界和 owner 均需匹配。
///
/// # 参数
///
/// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
/// - `owner`：要核对或登记的页所有者；用户页还须匹配所属空间编号。
pub fn release(pa: usize, owner: Owner) -> Result<(), Error> {
    // 通过对齐和边界检查后才取得库存下标。
    let index = index(pa)?;
    // 只有当前持有者才能把这一页标为空闲。
    if state().owners[index] != owner.code()? {
        return Err(Error::NotOwned);
    }
    state().owners[index] = 0;
    state().cursor = index;
    Ok(())
}
/// 验证所有者后短借一页内容，action 不得跨切换保留借用。
///
/// # 参数
///
/// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
/// - `owner`：要核对或登记的页所有者；用户页还须匹配所属空间编号。
/// - `action`：在临时借用有效期间同步调用的操作；执行结束后交还借用。
pub fn with_owned<T>(
    pa: usize,
    owner: Owner,
    action: impl FnOnce(&mut [u8; PAGE_SIZE]) -> T,
) -> Result<T, Error> {
    // 身份不符时不建立 scratch 映射，也不执行回调。
    if state().owners[index(pa)?] != owner.code()? {
        return Err(Error::NotOwned);
    }
    with_slot(pa, action)
}
/// 在两个有效 owner 之间转移一张已分配页，物理内容不变。
///
/// # 参数
///
/// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
/// - `from`：转交前该物理页预期的所有者。
/// - `to`：接收该物理页的新所有者。
pub(crate) fn transfer(pa: usize, from: Owner, to: Owner) -> Result<(), Error> {
    // slot 是物理页唯一对应的库存下标。
    let slot = index(pa)?;
    // 原 owner 代码用于验证这次转交的权限。
    let old = from.code()?;
    // 先确认新身份可编码，再准备覆盖库存。
    let new = to.code()?;
    // 转让者不持有该页，不能通过转交取得访问权。
    if state().owners[slot] != old {
        return Err(Error::NotOwned);
    }
    state().owners[slot] = new;
    Ok(())
}
/// 申请一页内核所有的清零 RAM，成功向 out 写入物理基址。
///
/// # 参数
///
/// - `out`：成功时写入清零物理页基址的可写槽。
///
/// # Safety
/// out 应为空或指向可写的 u64 存储。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_page_alloc(out: *mut u64) -> i32 {
    // 没有可写输出槽时不消耗页库存。
    if out.is_null() {
        return -22;
    }
    // 区分实际得到页、页耗尽和分配器内部故障。
    match allocate(Owner::Kernel) {
        // 成功时仅交付物理地址，调用者不能把它直接当内核指针。
        Ok(Some(pa)) => {
            unsafe { out.write(pa as u64) };
            0
        }
        // 没有空闲页时向 C 调用者报告 ENOMEM。
        Ok(None) => -12,
        // 临时映射等内部错误单独报告，不能当作库存不足。
        Err(_) => -5,
    }
}
/// 归还一张由内核持有的物理页，地址非法或所有者不匹配时返回错误。
///
/// # 参数
///
/// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_page_free(pa: u64) -> i32 {
    release(pa as usize, Owner::Kernel).map_or(-22, |_| 0)
}
