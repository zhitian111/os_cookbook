#![no_std]
//! 实验零只观察框架启动、进入主函数与通过SBI结束。
//! 串口驱动从实验一开始实现，这里不预先给出它的代码。
pub use oslab_kernel_heap as heap;
pub use oslab_runtime as runtime;
/// 启动汇编完成交接后在 S 态执行；返回类型 `!` 使启动栈没有普通调用者可返回。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_main() -> ! {
    // 框架最后一条启动日志说明马上调用这里；在此设置断点也能观察到入口。
    // SBI在S态已经可用；本章不需要建立用户空间或任务。
    // SBI 的两个 0 指定正常关机；若固件返回，入口继续执行终止路径。
    let _ = oslab_sbi::oslab_sbi_system_reset(0, 0);
    runtime::oslab_kernel_panic()
}
/// 处理不可恢复的 panic；回调只能终止本次内核运行。
///
/// # 参数
///
/// - `_`：C 回调表预留的上下文指针；本内核的 DMA 回调使用静态表，不读取它。
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    runtime::oslab_kernel_panic()
}
