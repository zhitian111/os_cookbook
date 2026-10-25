#![no_std]
//! 参考内核在已提供的 Rust 框架上实现真实内核功能。
//! boot/lib/config/tools 完整持有已提供的框架，src实现内存、任务、文件和设备。
// 正常地址空间和任务功能使用内核堆；分配库不属于公开测试特性。
extern crate alloc;
use core::panic::PanicInfo;
pub use oslab_abi as abi;
pub use oslab_console as console;
pub use oslab_kernel_heap as heap;
pub use oslab_runtime as runtime;
pub use oslab_sbi as sbi;
mod argv_stack;
mod devices;
mod diagnostic;
mod display_submit;
mod dma;
mod elf_loader;
mod elf_validate;
mod graphics_api;
mod graphics_hal;
// 一行接入提供的会话管理；raw/display互斥和错误返回不在内核重复实现。
oslab_virtio_gpu::kernel_session!(gpu_session, crate::graphics_hal::KernelHal);
// 基础功能与选做设备使用同一固定平台，正常启动由course_run组织。
mod input;
mod kernel_api;
mod minifs;
mod minifs_user;
mod mq;
mod physical_pages;
#[path = "../config/platform.rs"]
pub mod platform;
// 与学生框架使用同一份类型和符号声明，测试对象仍由完整资源清单固定链接。
#[path = "../lib/lab_api.rs"]
pub mod lab_api;
// 生产程序从MiniFS读取，复用普通ELF装载和任务回收。
mod resources;
use sv39 as runtime_space;
mod sleep;
mod spawn;
mod sv39;
mod syscall;
mod task;
mod time;
mod trap;
mod uart;
mod user_brk;
mod user_copy;
// 正常的最小用户地址空间与进入接口，也用于尚未实现装载器时运行用户代码。
mod course_run;
mod user_entry;
/// 把 UTF-8 文本按原始字节顺序交给轮询发送器。
///
/// # 参数
///
/// - `text`：需以 UTF-8 字节原样发送的文本。
fn uart_write(text: &str) {
    uart::write(text.as_bytes());
}
/// 等待串口把最后一个字节移出，调用者随后可以关机。
fn uart_flush() {
    uart::flush();
}
/// 请求 SBI 关机。若固件意外返回，打印错误再进入框架终止路径。
fn shutdown() -> ! {
    uart_flush();
    // reset_type 与 reason 都取 0，分别表示关机与正常原因；只有调用返回时才读取 SBI 错误码。
    let result = sbi::oslab_sbi_system_reset(0, 0);
    uart_write("OSLAB_SHUTDOWN_RETURNED error=");
    diagnostic::decimal(result.error.unsigned_abs());
    uart_write("\n");
    uart_flush();
    runtime::oslab_kernel_panic()
}
/// 汇编已完成分页、正式栈、BSS 和固定堆初始化；这里组织真正的内核运行。
/// 正常前置完成后调用公开测试，返回后继续使用生产资源进入shell。
/// 启动汇编完成交接后在 S 态执行；返回类型 `!` 使启动栈没有普通调用者可返回。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_main() -> ! {
    course_run::run()
}

/// 供 C ABI 调用者写一个字节。NUL 和换行都按实值发出。
///
/// # 参数
///
/// - `byte`：本次提交给发送器的一个原始字节。
#[unsafe(no_mangle)]
extern "C" fn oslab_uart_put(byte: u8) {
    uart::put(byte);
}
/// 尝试读取一个字节。成功范围为 0 到 255，空输入立即返回 -1。
#[unsafe(no_mangle)]
extern "C" fn oslab_uart_try_get() -> i32 {
    uart::try_get().map(i32::from).unwrap_or(-1)
}
/// 供文本库等待整个发送器排空。
#[unsafe(no_mangle)]
extern "C" fn oslab_uart_flush() {
    uart::flush();
}
/// 处理不可恢复的 panic；回调只能终止本次内核运行。
///
/// # 参数
///
/// - `info`：Rust 运行时提供的 panic 信息，可能包含文件与行号。
#[panic_handler]
fn panic(info: &PanicInfo) -> ! {
    uart_write("OSLAB_REFERENCE_KERNEL_PANIC");
    // 只有 panic 携带源码位置时才打印文件名和行号。
    if let Some(location) = info.location() {
        uart_write(" at=");
        uart_write(location.file());
        uart_write(":");
        diagnostic::decimal(location.line() as usize);
    }
    uart_write("\n");
    shutdown()
}
