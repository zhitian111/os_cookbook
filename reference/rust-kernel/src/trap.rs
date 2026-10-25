//! 保存并解释真实陷阱现场，按来源将硬件事件交给相应的内核处理入口。
use core::arch::global_asm;

global_asm!(include_str!("trap.S"));

/// The saved state shared with `trap.S` (`FRAME_SIZE == 304` bytes).
///
/// The assembly saves all integer registers in ABI register-number order,
/// followed by `sstatus`, `sepc`, `scause`, `stval`, and the stack value to
/// restore. `x[0]` is present as a zero slot because x0 is hardwired to zero;
/// it is never restored. Keep this layout and its 16-byte alignment in sync
/// with the offsets in `trap.S`.
/// 与 trap.S 共用的 16 字节对齐陷阱现场，汇编按固定偏移写入，Rust 通过字段解释。
#[repr(C, align(16))]
pub struct TrapFrame {
    /// 寄存器按 x0 到 x31 编号排列，x0 槽始终为零。
    pub x: [usize; 32],
    /// 异常入口的 sstatus，含前一特权级 SPP 及中断状态。
    pub sstatus: usize,
    /// 发生中断或异常时的 PC；sret 从最终写回此字段的位置继续。
    pub sepc: usize,
    /// 最高位区分中断和同步异常，其余位给出具体原因。
    pub scause: usize,
    /// 附加信息，如发生页故障的虚拟地址，具体含义随 scause 而变。
    pub stval: usize,
    /// 汇编返回前需要恢复到 sscratch 或相关返回路径的内核栈位置。
    pub kernel_sp: usize,
}

unsafe extern "C" {
    /// 汇编陷阱入口，先在正确的栈保存现场再调用 Rust。
    pub fn oslab_trap_entry();
}

/// 写入直接模式 stvec，同时把 S 态运行时的 sscratch 初始化为零。
pub fn install() {
    unsafe {
        // Route supervisor traps to the assembly entry. `trap.S` uses
        // `sscratch` to distinguish a trap from U mode (where it holds the
        // kernel stack top) from a trap taken while already in S mode (where
        // it is zero), then builds `TrapFrame` before calling Rust.
        core::arch::asm!("csrw stvec, {0}", in(reg) oslab_trap_entry as *const () as usize, options(nostack));
        core::arch::asm!("csrw sscratch, zero", options(nostack));
    }
}

/// 按来源与硬件原因处理一次陷阱，可修改现场以选择恢复位置和返回值。
///
/// # 参数
///
/// - `frame`：陷阱入口保存的通用寄存器和 CSR，scause 指示原因，sstatus.SPP 指示陷入前的特权级。
#[unsafe(no_mangle)]
extern "C" fn oslab_trap_dispatch(frame: &mut TrapFrame) {
    // 同步 U 运行的受控陷阱由对应入口接管，处理过就直接返回。
    if crate::user_entry::handle(frame) {
        return;
    }
    // 硬件已关闭 SIE；普通系统调用不在内核工作中被抢占。
    // timer 独立分派，只有 U ecall 前进 PC；未支持中断不能冒充用户异常。
    // 以 scause 配合 SPP 判别来源，避免把内核错误当作用户系统调用。
    match (frame.scause, frame.sstatus & 0x100) {
        // 最高位标记中断，原因 5 是 supervisor timer；异步中断保留原 PC。
        (cause, _) if cause == ((1usize << 63) | 5) => crate::sleep::timer(),
        // 8 表示 U 模式 ecall，SPP 为零与此来源一致。
        (8, 0) => crate::syscall::dispatch(frame),
        // 来自 U 态且中断位为零的其余异常走该阶段的用户错误处理。
        (cause, 0) if cause & (1usize << 63) == 0 => crate::spawn::handle_user_exception(frame),
        // 未支持的中断或内核异常打印现场并执行内核故障路径。
        _ => {
            crate::diagnostic::unsupported_trap(
                frame.scause,
                frame.sepc,
                frame.stval,
                frame.sstatus,
                "srst_shutdown",
            );
            crate::shutdown()
        }
    }
}

/// 在汇编恢复现场之前完成当前阶段要求的返回处理。
///
/// # 参数
///
/// - `frame`：汇编即将恢复的现场，sstatus.SPP 给出 sret 的目标特权级，sepc 是恢复执行的地址。
#[unsafe(no_mangle)]
extern "C" fn oslab_pre_user_return(frame: &mut TrapFrame) {
    // This controlled return edge defers preemption until Rust kernel work
    // finishes; asynchronous timer traps preserve the interrupted sepc.
    // 同步 U 调用保留自身续执行点，只对正常调度的用户返回推进抢占。
    if !crate::user_entry::running() {
        crate::sleep::before_user_return(frame);
    }
}
