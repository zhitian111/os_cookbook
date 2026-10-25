#![no_std]
//! 启动交接声明与终止等待：供入口、panic 路径共用。
//! 不提供 UART、异常处理或调度；需要恢复运行的异常不能送到终止等待。
/// 汇编调用的高层入口类型：采用 C 调用约定，约定永不返回。
pub type OslabMain = unsafe extern "C" fn() -> !;
unsafe extern "C" {
    /// 启动代码建立栈、清理 BSS 并准备堆后调用的最终内核入口。
    pub fn oslab_main() -> !;
    /// OpenSBI 交给启动代码的设备树物理地址；须建立合法映射并验证内容后才能解引用。
    pub static oslab_firmware_dtb_phys: usize;
}
/// 未实现桩：通过 wfi 等待中断，循环不返回；它没有完成任何实验功能。
#[unsafe(no_mangle)]
#[inline(never)]
pub extern "C" fn oslab_unimplemented() -> ! {
    // wfi 只等待，不启用 SIE、不处理异常、不完成调度；醒来后继续等待。
    loop { unsafe { core::arch::asm!("wfi", options(nomem, nostack)); } }
}
/// 不可恢复的 panic 终止路径；UART 实现后，我们可以在进入等待前输出诊断。
#[unsafe(no_mangle)]
#[inline(never)]
pub extern "C" fn oslab_kernel_panic() -> ! {
    // 当前不输出日志；保持不返回，让调试器可以查看停机现场。
    loop { unsafe { core::arch::asm!("wfi", options(nomem, nostack)); } }
}
