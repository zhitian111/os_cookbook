//! ELF/页池之前也能运行借用的U页；同步运行与完整地址空间执行共用一次真实sret。
//! 静态页表池克隆将修改的启动子树，不更改启动映射，也不向U暴露任何内核状态。
use crate::{
    sv39::{Permissions, USER_END, USER_START, pointer, table_physical, vpn},
    trap::TrapFrame,
};
use core::arch::global_asm;
/// 内核高位别名与物理地址的固定字节差，由链接布局指定。
const OFFSET: usize = 0xffff_ffbf_8000_0000;
/// 4096 字节对齐的 Sv39 表页，八字节一项，共 512 项。
#[repr(C, align(4096))]
struct Table([usize; 512]);
/// 同步进入 U 态时使用的独立 16 KiB 陷阱栈，满足 16 字节对齐。
#[repr(C, align(16))]
struct Stack([u8; 16384]);
/// 同步 U 调用的 S 态续执行现场，字段次序与 raw_user.S 的偏移一致。
#[repr(C)]
struct ReturnState {
    /// 32 个 RV64 通用寄存器的保存槽，按寄存器号索引。
    x: [usize; 32],
    /// 进入 U 态前的状态寄存器，结束时据此恢复 S 态中断状态。
    sstatus: usize,
    /// 进入前使用的完整页表控制寄存器，包括模式与根页号。
    satp: usize,
}
pub(crate) use crate::lab_api::OslabUserResult as UserResult;
/// 同步用户执行所需的私有表、保存区与生命周期标志。
struct Execution {
    /// 供早期用户接口使用的根，初次建立时复制启动根的固定映射。
    root: Table,
    /// 固定预留十六张子表，预检先证明本次所需数量不超余额。
    pool: [Table; 16],
    /// 已从 pool 分配的子表数，下一张未用表在此下标。
    used: usize,
    /// 根表首次复制完启动布局后置位，后续映射基于已有根。
    initialized: bool,
    /// 同步用户程序仍在执行时为真，拒绝嵌套进入或修改当前映射。
    active: bool,
    /// 供真实陷阱结束时回到 S 调用点的寄存器现场。
    saved: ReturnState,
    /// 同步 U 程序陷入 S 态时使用的内核栈。
    stack: Stack,
}
// 单hart，受控入口保持SIE关闭，不能嵌套U执行。
/// 单 hart 同步执行器；从进入到完成期间只允许一个活动上下文。
static mut EXECUTION: Execution = Execution {
    root: Table([0; 512]),
    pool: [const { Table([0; 512]) }; 16],
    used: 0,
    initialized: false,
    active: false,
    saved: ReturnState {
        x: [0; 32],
        sstatus: 0,
        satp: 0,
    },
    stack: Stack([0; 16384]),
};
/// 在当前不可抢占的同步路径中短借全局执行器。
fn state() -> &'static mut Execution {
    unsafe { &mut *(&raw mut EXECUTION) }
}
/// 将链接镜像内的高位虚址换算成固定物理别名。
///
/// # 参数
///
/// - `va`：镜像或静态表池中的内核高位别名。
fn pa(va: usize) -> usize {
    va.wrapping_sub(OFFSET)
}
/// 查询是否存在尚未返回的同步用户执行，用于区分正常任务陷阱。
pub fn running() -> bool {
    state().active
}
global_asm!(include_str!("raw_user.S"));
unsafe extern "C" {
    /// 由链接脚本提供启动根地址，可以读取已有内核映射。
    static __boot_page_tables_start: u8;
    /// 汇编保存 S 调用现场，用给定 satp、用户 entry/sp 和陷阱栈执行一次 sret。
    ///
    /// # 参数
    ///
    /// - `satp`：带模式与物理根页号的完整目标 satp 值。
    /// - `entry`：用户态第一条指令的虚拟地址。
    /// - `sp`：初次进入 U 态时使用的用户栈指针，要求按 16 字节对齐。
    /// - `kernel_sp`：从 U 态陷入 S 态时要使用的内核栈顶。
    /// - `context`：唯一 S 调用现场保存区，可跨同步 U 运行保持有效。
    fn oslab_raw_user_run(
        satp: usize,
        entry: usize,
        sp: usize,
        kernel_sp: usize,
        context: *mut ReturnState,
    ) -> i64;
    /// U 调用结束时恢复 S 现场后到达的汇编续执行点，由 ret 返回原调用者。
    fn oslab_raw_user_resume();
}
/// 检查子表地址是否位于本执行器可直接修改的私有池。
///
/// # 参数
///
/// - `table`：当前 Sv39 页表页的物理基址。
fn owned_table(table: *const usize) -> bool {
    // 池内十六张连续的 4 KiB 页界定合法可写子表的内核虚址范围。
    let start = state().pool.as_ptr() as usize;
    (start..start + 16 * 4096).contains(&(table as usize))
}
/// 只读检查整次请求；每条子树只计一次新建/克隆所需的表页。
/// 冲突或容量不足在写入前返回，调用者无需追踪半份映射。
/// 预检半开区间内的现存映射，同时累计需要克隆或新建的子页表数。
///
/// # 参数
///
/// - `table`：现有子表在内核中的只读地址；空指针代表尚未创建的子表。
/// - `level`：Sv39 遍历层号，2 为根层，0 为 4 KiB 叶所在层。
/// - `va`：要翻译、建立或撤销映射的虚拟地址。
/// - `end`：需要处理的虚拟区间末端，不包含该地址。
/// - `needed`：预检本次整段映射所需新增或克隆的页表数量，沿递归累加。
///
/// # Safety
/// 非空 table 须指向完整可读页表，level 须在 0 到 2 之间，递归期间不得修改被检查的树。
unsafe fn check_mapping(
    table: *const usize,
    level: usize,
    mut va: usize,
    end: usize,
    needed: &mut usize,
) -> Result<(), i32> {
    // 最低 12 位是页内偏移，每升一层再跳过一个九位 VPN。
    let shift = 12 + 9 * level;
    // 对当前层覆盖的每个连续子区间执行一次检查。
    while va < end {
        // 尚无对应子表时所有条目视为无效；已有表才允许读取槽值。
        let old = if table.is_null() {
            0
        } else {
            unsafe { table.add(vpn(va, level)).read() }
        };
        // 推进到当前槽覆盖区间的末端，并裁到调用者的 end。
        let next = (((va >> shift) + 1) << shift).min(end);
        // L0 是最终叶位置；更高层需递归检查子表。
        if level == 0 {
            // 有效叶已经占用目标地址，禁止覆盖，返回 EEXIST（17）。
            if old & 1 != 0 {
                return Err(-17);
            }
        } else {
            // 合法中间项的低四位为 V 单独置位；遇到现有叶或非法编码须拒绝。
            if old & 15 != 0 && old & 15 != 1 {
                return Err(-17);
            }
            // 有效非叶项换算成实际表指针，否则递归时用空表表示尚待新建。
            let child = if old & 1 != 0 {
                table_physical(old).wrapping_add(OFFSET) as *const usize
            } else {
                core::ptr::null()
            };
            // 只有不在私有表池的路径才增加预分配需求，私有表可以直接沿用。
            if !owned_table(child) {
                *needed += 1;
                // 静态池不足时在提交前报告 ENOMEM（12），原树没有任何修改。
                if *needed > 16 - state().used {
                    return Err(-12);
                }
            }
            unsafe { check_mapping(child, level - 1, va, next, needed) }?;
        }
        va = next;
    }
    Ok(())
}
/// 预检已排除冲突并确认表池足够；单hart提交期间不让出，不再有可失败步骤。
/// 返回可写的子表，按需克隆共享页表或创建全零表。
///
/// # 参数
///
/// - `slot`：将安装或复用非叶指针的父表项可写地址。
///
/// # Safety
/// slot 必须属于可写表，预检须证明有足够的池空间。
unsafe fn child(slot: *mut usize) -> *mut usize {
    // 先取原 PTE，判断其中有无可复用的下级路径。
    let old = unsafe { slot.read() };
    // 把表项中的物理页号换算成内核高位别名。
    let address = table_physical(old).wrapping_add(OFFSET);
    // 已经是私有池中的有效表指针，无须再分配或复制。
    if old & 1 != 0 && owned_table(address as *const usize) {
        return address as *mut usize;
    }
    // 取得执行器的预留页表池和它当前的游标。
    let s = state();
    // 预检保证池中有空间，取下一张尚未使用的表。
    let table = s.pool[s.used].0.as_mut_ptr();
    s.used += 1;
    // 有旧表须复制整页 512 项以保留其他地址映射；空项则整页初始化为零。
    if old & 1 != 0 {
        unsafe { core::ptr::copy_nonoverlapping(address as *const usize, table, 512) };
    } else {
        unsafe { core::ptr::write_bytes(table, 0, 512) };
    }
    unsafe { slot.write(pointer(pa(table as usize))) };
    table
}
/// 按页把一段物理内存借给早期用户空间，遇到冲突或非法权限时保留旧映射。
///
/// # 参数
///
/// - `va`：要翻译、建立或撤销映射的虚拟地址。
/// - `physical`：借给这段用户映射的连续物理内存首地址。
/// - `bytes`：本次操作涉及的字节数。
/// - `permissions`：将授予这个用户映射的读、写和执行权限。
///
/// # Safety
/// 调用者有责任持有并保留这段物理内存，确保向 U 态授予所请求权限不会暴露内核数据。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_user_map(
    va: u64,
    physical: u64,
    bytes: u64,
    permissions: u64,
) -> i32 {
    // RV64 的地址与字节长度使用本机字宽进行后续运算。
    let (va, physical, bytes) = (va as usize, physical as usize, bytes as usize);
    // 同步程序正在使用根时禁止修改映射，返回 EBUSY（16）。
    if state().active {
        return -16;
    }
    // 复用公开语义权限解析；早期借用接口还要求 W^X，不允许可写代码页。
    // 先解析语义权限，再排除同时开启 W/X 的组合。
    let Some(flags) = Permissions::from_semantic(permissions).filter(|p| p.bits() & 12 != 12)
    else {
        return -22;
    };
    // 请求须对齐且完全置于用户虚址和平台 RAM 的合法区间内。
    if bytes == 0
        || va % 4096 != 0
        || physical % 4096 != 0
        || bytes % 4096 != 0
        || va < USER_START
        || va.checked_add(bytes).is_none_or(|v| v > USER_END)
        || physical < 0x80200000
        || physical.checked_add(bytes).is_none_or(|v| v > 0x9000_0000)
    {
        return -22;
    }
    // 第一次建立私有根时从启动根继承现有固定内核映射。
    let boot = &raw const __boot_page_tables_start as *const usize;
    // root 是可写的私有顶级表的内核地址。
    let root = state().root.0.as_mut_ptr();
    // 根已经初始化就预检它的实际内容，首次请求则以启动根作预检基线。
    let current = if state().initialized {
        root as *const usize
    } else {
        boot
    };
    // 从 L2 开始扫描整个映射；任何冲突或容量错误都先于写入返回。
    if let Err(e) = unsafe { check_mapping(current, 2, va, va + bytes, &mut 0) } {
        return e;
    }
    // 只有首次成功预检才复制根，避免把已发布的后来映射覆盖。
    if !state().initialized {
        unsafe { core::ptr::copy_nonoverlapping(boot, root, 512) };
        state().initialized = true;
    }
    // U 和 A 在用户叶中预置，可写叶还预置 D 位，防止首次写入额外陷阱。
    let hardware = flags.bits() as usize | 16 | 64 | if flags.bits() & 4 != 0 { 128 } else { 0 };
    // 按相同页偏移推进虚拟和物理地址，保持请求的连续对应。
    for offset in (0..bytes).step_by(4096) {
        // 本轮页的用户虚拟基址，用它选择三级 VPN。
        let address = va + offset;
        // 取或复制根槽指向的 L1。
        let l1 = unsafe { child(root.add(vpn(address, 2))) };
        // 沿中间索引取或复制 L0，父槽指向私有子表。
        let l0 = unsafe { child(l1.add(vpn(address, 1))) };
        // 最低九位页号选择最终叶槽，写入物理页及最终权限。
        let slot = unsafe { l0.add(vpn(address, 0)) };
        unsafe { slot.write(pointer(physical + offset) | hardware) };
    }
    0
}
/// 同步run参数错误不触碰out；执行后恢复原SATP、S寄存器、栈和SIE再返回终态。
/// 以给定物理根运行同步用户程序，返回后才将状态写入 out。
///
/// # 参数
///
/// - `root`：用于本次 U 执行的根页表物理基址。
/// - `entry`：用户态第一条指令的虚拟地址。
/// - `sp`：初次进入 U 态时使用的用户栈指针，要求按 16 字节对齐。
/// - `out`：接收同步用户执行的状态值及终止原因的内核可写结构。
///
/// # Safety
/// root 必须是可运行的合法根，out 必须可写；入口路径须保证内核恢复映射有效。
pub(crate) unsafe fn execute_root(
    root: usize,
    entry: usize,
    sp: usize,
    out: *mut UserResult,
) -> i32 {
    // 检查公开执行参数、根物理边界以及入口和栈指针各自的对齐约定。
    if out.is_null()
        || root % 4096 != 0
        || !(0x80200000..0x9000_0000).contains(&root)
        || !(USER_START..USER_END).contains(&entry)
        || entry % 2 != 0
        || !(USER_START..=USER_END).contains(&sp)
        || sp % 16 != 0
    {
        return -22;
    }
    // 单槽保存区不能覆盖尚在使用的 S 态返回现场。
    if state().active {
        return -16;
    }
    state().active = true;
    // 执行器保管独立陷阱栈和调用方寄存器保存区。
    let s = state();
    // 栈向低地址增长，传入 16 KiB 数组的高端作为初始内核栈顶。
    let top = s.stack.0.as_ptr() as usize + 16384;
    // 取得供汇编按固定偏移写入的 S 态现场地址。
    let saved = &raw mut s.saved;
    // satp 最高模式字段取 8 表示 Sv39，根地址右移 12 得到物理页号。
    let status =
        unsafe { oslab_raw_user_run((8usize << 60) | (root >> 12), entry, sp, top, saved) };
    unsafe {
        out.write(UserResult {
            status,
            // 同步返回非负值标记普通退出，负值标记异常终止。
            reason: if status >= 0 { 1 } else { 2 },
        })
    };
    0
}
/// 用早期映射接口准备的根从 entry/sp 同步运行，并交回终态。
///
/// # 参数
///
/// - `entry`：用户态第一条指令的虚拟地址。
/// - `sp`：初次进入 U 态时使用的用户栈指针，要求按 16 字节对齐。
/// - `out`：接收同步用户执行的状态值及终止原因的内核可写结构。
///
/// # Safety
/// out 必须指向可写的结果结构，已映射的用户代码和栈须在同步调用期间保持有效。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_user_run(entry: u64, sp: u64, out: *mut UserResult) -> i32 {
    // 根尚未初始化时没有可交付给硬件的私有页表。
    if !state().initialized {
        return -22;
    }
    unsafe {
        execute_root(
            pa(state().root.0.as_ptr() as usize),
            entry as usize,
            sp as usize,
            out,
        )
    }
}
/// 运行给定用户入口，返回 S 态后结束本次内核运行。
///
/// # 参数
///
/// - `entry`：用户态第一条指令的虚拟地址。
/// - `sp`：初次进入 U 态时使用的用户栈指针，要求按 16 字节对齐。
///
/// # Safety
/// 调用者须预先建立用户代码、栈及内核陷阱路径，且不能与另一次同步执行重叠。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_user_enter(entry: u64, sp: u64) -> ! {
    // 本地保留状态和原因，供底层同步运行接口写回。
    let mut out = UserResult {
        status: 0,
        reason: 0,
    };
    // rc 表示进入请求有无成功，用户的实际退出值在 out 中。
    let rc = unsafe { oslab_user_run(entry, sp, &mut out) };
    assert_eq!(rc, 0, "正常U入口");
    crate::shutdown()
}
/// 把 trap 返回目标改为 S 调用者的续点，并以 a0 交付同步结果。
///
/// # 参数
///
/// - `frame`：本次 U 态陷阱的可写现场，将被改写为进入用户态前保存的 S 态续点和返回值。
/// - `result`：应写回 S 调用者 a0 的同步执行结果。
fn finish(frame: &mut TrapFrame, result: i64) {
    // 恢复同一个执行器进入时保存的根、寄存器文件和中断状态。
    let s = state();
    unsafe { crate::sv39::activate_satp(s.saved.satp) };
    frame.x = s.saved.x;
    frame.x[10] = result as usize;
    // 0x122 合并 SPP、SPIE、SIE。返回目标是 S 态，故置 SPP，并把旧 SIE 从第 1 位移到 SPIE 的第 5 位，交给 sret 恢复。
    frame.sstatus = (s.saved.sstatus & !0x122) | 0x100 | ((s.saved.sstatus & 2) << 4);
    frame.sepc = oslab_raw_user_resume as *const () as usize;
    frame.kernel_sp = 0;
    s.active = false;
}
/// 识别属于早期同步用户程序的陷阱，处理成功时截断后续普通任务分派。
///
/// # 参数
///
/// - `frame`：同步 U 执行期间的陷阱现场，处理器先检查来源与原因，仅在 U 态 ecall 时按系统调用解释参数。
pub fn handle(frame: &mut TrapFrame) -> bool {
    // 无活动同步程序或 SPP 表明来源为 S 态时，本路径不接管。
    if !state().active || frame.sstatus & 0x100 != 0 {
        return false;
    }
    // 按硬件 scause 判别 ecall、异步计时和用户同步故障。
    match frame.scause {
        // U 态 ecall 的原因码是 8，用户调用编号另由 a7 给出。
        8 => {
            // 此阶段已支持用户 write，发送缓冲区仍经正常受检复制与输出路径。
            if frame.x[17] == crate::abi::SYS_WRITE {
                frame.x[10] = crate::task::write(frame.x[10], frame.x[11], frame.x[12])
                    .unwrap_or_else(|e| (-e as isize) as usize);
                // ecall 固定为一条四字节指令，正常返回应继续执行它之后的指令。
                frame.sepc += 4;
            // 93 是 exit，按 ABI 从 a0 取值；其他调用沿本阶段实际支持的分支处理。
            } else if frame.x[17] == 93 {
                finish(
                    frame,
                    // 普通退出值需能作为非负 i32 保存，超出表示范围时交回错误。
                    if frame.x[10] <= i32::MAX as usize {
                        frame.x[10] as i64
                    } else {
                        -22
                    },
                );
            } else {
                // 此同步入口不支持该系统调用，以 a0 返回 -ENOSYS（-38），随后跳过 4 字节 ecall。
                frame.x[10] = (-38isize) as usize;
                frame.sepc += 4;
            }
        }
        // 最高位一表示中断，低位 5 为 supervisor timer；重新设置绝对期限后继续。
        c if c == ((1usize << 63) | 5) => {
            // 此处加的是十亿个硬件 tick；固定 10 MHz 平台上，相当于把下一次比较事件推迟约 100 秒。
            crate::time::set_absolute(crate::time::now() + 1_000_000_000)
                .expect("同步U timer重新定时");
        }
        // 入口已确认这是同步执行中的 U 现场；中断不能冒充同步错误。
        // 最高位零的其余原因为同步异常，记录现场并终止本次用户执行。
        c if c & (1usize << 63) == 0 => {
            crate::diagnostic::unsupported_trap(
                frame.scause,
                frame.sepc,
                frame.stval,
                frame.sstatus,
                "terminate_task",
            );
            // 用户同步故障以 -EFAULT（-14）交还 S 调用者，由上层将其标记为异常终态。
            finish(frame, -14);
        }
        // 剩余未支持的中断交给上层处理。
        _ => return false,
    }
    true
}
