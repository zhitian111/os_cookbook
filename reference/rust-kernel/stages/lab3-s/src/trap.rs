//! 时钟打断 S 态的代码。我们只改计数和下一次中断的时刻，sepc 留给 sret 原样用。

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
    pub kernel_sp: usize, // 这次只在 S 态运行，暂时不用。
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

/// stvec 指向汇编入口。先在这里装好入口，再打开时钟中断。
pub fn install() {
    unsafe {
        core::arch::asm!("csrw stvec, {}", in(reg) oslab_trap_entry as *const () as usize);
    }
}

use core::sync::atomic::{AtomicUsize, Ordering::Relaxed};
static TICKS: AtomicUsize = AtomicUsize::new(0);

/// 主程序每次读这里，都可能看到中断刚刚更新过的值。
pub fn count() -> usize {
    TICKS.load(Relaxed)
}

/// 读硬件的 time 计数器。本机一毫秒走 10000 拍。
pub fn now() -> u64 {
    let value: u64;
    unsafe { core::arch::asm!("rdtime {}", out(reg) value) };
    value
}

/// 第 1、2 次各约在一毫秒后再来一次。第 3 次之后把期限推到最大值。
#[unsafe(no_mangle)]
extern "C" fn oslab_trap_dispatch(frame: &mut TrapFrame) {
    assert_ne!(frame.sstatus & 0x100, 0);
    assert_eq!(frame.scause, (1usize << 63) | 5);
    let ticks = TICKS.fetch_add(1, Relaxed) + 1;
    let next = if ticks < 3 { now() + 10_000 } else { u64::MAX };
    assert_eq!(crate::sbi::oslab_sbi_time_set_timer(next).error, 0);
}
