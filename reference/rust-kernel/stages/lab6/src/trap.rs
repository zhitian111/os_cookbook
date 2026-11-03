//! 保存并解释真实陷阱现场，按来源将硬件事件交给相应的内核处理入口。
use core::arch::global_asm;

global_asm!(include_str!("trap.S"));

/// 与 `trap.S` 共用的304字节陷阱帧，按16字节对齐。
/// 汇编先按寄存器编号保存32个整数寄存器，再保存返回所需的CSR和内核栈顶。
/// x0固定为零，只保留对应位置以便编号与偏移直接对应。修改布局时，
/// 同时修改汇编的偏移；否则恢复后的寄存器或返回位置会发生错乱。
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
        // stvec指向汇编入口。U态运行时sscratch保存内核栈顶，
        // S态运行时为零；入口据此区分来源，再构造TrapFrame调用Rust。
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
    // 以 scause 配合 SPP 判别来源，避免把内核错误当作用户系统调用。
    match (frame.scause, frame.sstatus & 0x100) {
        // 8 表示 U 模式 ecall，SPP 为零与此来源一致。
        (8, 0) => crate::syscall::dispatch(frame),
        // 来自 U 态且中断位为零的其余异常走该阶段的用户错误处理。
        (cause, 0) if cause & (1usize << 63) == 0 => {
            crate::diagnostic::unsupported_trap(
                frame.scause,
                frame.sepc,
                frame.stval,
                frame.sstatus,
                "terminate_task",
            );
            crate::task::exit_current_with_task_trap(128 + (cause & 255) as i32)
        }
        // 最高位标记中断，原因 5 是 supervisor timer；异步中断保留原 PC。
        (cause, _) if cause == ((1usize << 63) | 5) => {
            crate::time::set_absolute(u64::MAX).expect("停止TIME事件");
        }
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
    // 本阶段保留共同返回调用约定，尚无调度动作需要修改现场。
    let _ = frame; // 当前没有抢占；保留汇编返回边界。
}
