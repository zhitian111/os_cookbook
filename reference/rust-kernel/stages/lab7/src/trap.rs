//! 一次陷阱可能来自正在运行的任务，也可能来自内核单独执行的用户程序。先看谁正在用这张栈。

use core::arch::global_asm;

global_asm!(include_str!("trap.S"));

/// 汇编在内核栈上留出 304 字节。37 个双字占 296 字节，尾部再补 8 字节以保持 16 字节对齐。
#[repr(C, align(16))]
pub struct TrapFrame {
    pub x: [usize; 32], // x[n] 位于偏移 8n。sp 是 x2，t0 是 x5。
    pub sstatus: usize, // 第 8 位记录被打断时的特权级。
    pub sepc: usize, // sret 取回的指令地址。
    pub scause: usize, // 最高位区分中断和同步异常。
    pub stval: usize, // 缺页时可用来查出错的虚拟地址。
    pub kernel_sp: usize, // 返回 U 态前，要写进 sscratch 的内核栈顶。
}

// 与 trap.S 中的存取位置逐一核对。调换两个字段，帧的总大小也可能保持不变。
const _: () = {
    assert!(size_of::<TrapFrame>() == 304);
    assert!(core::mem::offset_of!(TrapFrame, sstatus) == 256);
    assert!(core::mem::offset_of!(TrapFrame, sepc) == 264);
    assert!(core::mem::offset_of!(TrapFrame, scause) == 272);
    assert!(core::mem::offset_of!(TrapFrame, stval) == 280);
    assert!(core::mem::offset_of!(TrapFrame, kernel_sp) == 288);
};

unsafe extern "C" {
    pub fn oslab_trap_entry();
}

/// 内核正在用自己的栈，令 sscratch 为零。进入 U 态以前才把内核栈顶填进去。
pub fn install() {
    unsafe {
        core::arch::asm!("csrw stvec, {0}", in(reg) oslab_trap_entry as *const () as usize, options(nostack));
        core::arch::asm!("csrw sscratch, zero", options(nostack));
    }
}

/// 时钟可能打断任意指令。只有确认是来自 U 态的 ecall，才能把 sepc 向前移四字节。
#[unsafe(no_mangle)]
extern "C" fn oslab_trap_dispatch(frame: &mut TrapFrame) {
    // 先检查是否由内核直接进入了用户态。
    if crate::user_entry::handle(frame) {
        return;
    }
    // 第二个数是 SPP。为 0 表示陷入前在 U 态。
    match (frame.scause, frame.sstatus & 0x100) {
        (cause, _) if cause == ((1usize << 63) | 5) => crate::sleep::timer(),
        (8, 0) => crate::syscall::dispatch(frame),
        (cause, 0) if cause & (1usize << 63) == 0 => {
            crate::diagnostic::report(frame);
            crate::task::exit_current_with_task_trap(128 + (cause & 255) as i32)
        }
        _ => {
            crate::diagnostic::report(frame);
            crate::shutdown()
        }
    }
}

/// 只有调度器管理的任务需要按时间片轮转。单独执行的用户代码仍回到原来的调用点。
#[unsafe(no_mangle)]
extern "C" fn oslab_pre_user_return(frame: &mut TrapFrame) {
    if !crate::user_entry::running() {
        crate::sleep::before_user_return(frame);
    }
}
