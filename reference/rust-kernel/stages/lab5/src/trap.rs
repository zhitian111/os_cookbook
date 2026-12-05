//! 从 trap.S 进来时，寄存器已经存在栈上。改写帧里的 a0 和 sepc，用户程序就能拿到结果、接着走。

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
    if frame.scause == ((1usize << 63) | 5) {
        crate::time::set_absolute(u64::MAX).expect("停止这一次时钟中断");
        return;
    }
    crate::diagnostic::report(frame);
    crate::shutdown()
}
