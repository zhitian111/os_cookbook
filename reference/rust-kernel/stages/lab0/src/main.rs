#![no_std]
//! 启动记录打印完后，我们在内核入口请求关机。

pub use oslab_kernel_heap as heap;
pub use oslab_runtime as runtime;

/// 两个零分别指定关机和正常原因。固件只在关机失败时返回。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_main() -> ! {
    let _ = oslab_sbi::oslab_sbi_system_reset(0, 0);
    runtime::oslab_kernel_panic()
}

/// 还没有串口驱动。遇到 panic 就请框架停机。
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    runtime::oslab_kernel_panic()
}
