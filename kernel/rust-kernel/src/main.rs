#![no_std]
//! 学生内核的 Rust 入口，启动汇编先完成分页、固定堆和内核栈的交接。

// 工程已提供公开 ABI 类型、固定平台常量、SBI 调用和内核堆。
// 这些 re-export 让我们的内核通过 crate::abi / sbi / heap 使用现成库。
pub use oslab_abi as abi;
pub use oslab_sbi as sbi;
pub use oslab_runtime as runtime;
pub use oslab_kernel_heap as heap;
// console 提供格式化与按行读入；底层 oslab_uart_put/try_get/flush 由我们实现。
pub use oslab_console as console;
// 平台配置是地址、大小等固定事实，读取它不会替我们实现硬件驱动。
#[path = "../config/platform.rs"]
pub mod platform;
// 已提供的测试接口集中于lib；src只用于编写我们的内核。
#[path = "../lib/lab_api.rs"]
pub mod lab_api;

// no_std 没有标准库的 panic 处理器；当前进入终止等待，UART 完成后可添加诊断。
/// 处理不可恢复的 panic；回调只能终止本次内核运行。
///
/// # 参数
///
/// - `_info`：panic 的来源信息；学生工程的初始终止路径忽略它。
#[panic_handler]
fn panic(_info: &core::panic::PanicInfo<'_>) -> ! {
    runtime::oslab_kernel_panic()
}

/// 汇编启动已启用 Sv39、清零 BSS、建立栈并初始化固定内核堆，再调用这个入口。
/// 我们从这里组织自己的驱动、异常处理、内存管理、调度等实现。
/// 当前只有未实现等待桩；进入本函数只证明启动交接成功。
/// 启动汇编完成交接后在 S 态执行；返回类型 `!` 使启动栈没有普通调用者可返回。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_main() -> ! {
    runtime::oslab_unimplemented()
}
