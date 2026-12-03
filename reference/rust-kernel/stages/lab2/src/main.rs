#![no_std]
//! 传入 7 和 9，分别看看外部函数调用了几次我们的回调。

extern crate alloc;

use core::panic::PanicInfo;
pub use oslab_abi as abi;
pub use oslab_console as console;
pub use oslab_kernel_heap as heap;
pub use oslab_runtime as runtime;
pub use oslab_sbi as sbi;

mod diagnostic;
#[path = "../../../lib/lab_api.rs"]
pub mod lab_api;
#[path = "../../../config/platform.rs"]
pub mod platform;
mod uart;

/// 按 UTF-8 的字节顺序发送。换行符也只占一个字节。
fn uart_write(text: &str) {
    uart::write(text.as_bytes());
}

/// 关机前等待串口排空。
fn uart_flush() {
    uart::flush();
}

/// 请固件关机。如果还能执行下一行，就把错误码打印出来。
fn shutdown() -> ! {
    uart_flush();
    let result = sbi::oslab_sbi_system_reset(0, 0);
    uart_write("OSLAB_SHUTDOWN_RETURNED error=");
    diagnostic::decimal(result.error.unsigned_abs());
    uart_write("\n");
    uart_flush();
    runtime::oslab_kernel_panic()
}

unsafe extern "C" {
    /// 定义在另一个编译单元里，和调用方一起链接。
    fn oslab_linking_external_add(value: u64) -> u64;

    /// 把函数地址传给外部函数。回调的参数和返回值都占一个机器字。
    fn oslab_linking_external_callback(value: u64, callback: extern "C" fn(u64) -> u64) -> u64;
}

use core::sync::atomic::{AtomicUsize, Ordering::Relaxed};
static CALLS: AtomicUsize = AtomicUsize::new(0);

/// 回调收到的数已经比原输入大一。记录次数能发现重复调用。
extern "C" fn triple(x: u64) -> u64 {
    CALLS.fetch_add(1, Relaxed);
    x * 3
}

/// 同一个输入走两条路，分别得到 x + 5 和 (x + 1) × 3 + 2。
fn try_input(x: u64) {
    CALLS.store(0, Relaxed);
    let direct = unsafe { oslab_linking_external_add(x) };
    let back = unsafe { oslab_linking_external_callback(x, triple) };
    let calls = CALLS.load(Relaxed);
    let _ = console::oslab_println!(
        "x={} direct={} callback={} calls={}",
        x,
        direct,
        back,
        calls
    );
    assert_eq!((direct, back, calls), (x + 5, (x + 1) * 3 + 2, 1));
}

/// 启动汇编已准备好页表、内核栈和堆。现在由内核决定运行哪些代码。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_main() -> ! {
    try_input(7);
    try_input(9);

    // 先确认 TIME 可用。约好一秒后的中断，随即把期限移到最大值。
    let time = sbi::oslab_sbi_base_probe_extension(0x54494d45);
    assert!(time.error == 0 && time.value != 0);
    let now: u64;
    unsafe { core::arch::asm!("rdtime {}", out(reg) now) };
    assert_eq!(sbi::oslab_sbi_time_set_timer(now + 10_000_000).error, 0);
    assert_eq!(sbi::oslab_sbi_time_set_timer(u64::MAX).error, 0);

    let layout = core::alloc::Layout::from_size_align(32, 16).unwrap();
    let p = heap::fallible_allocate(layout).expect("分配失败");
    // 布局保证偏移 31 在分配范围内。归还后只保留读出的值。
    let last = unsafe {
        let slot = p.as_ptr().add(31);
        slot.write_volatile(90);
        let value = slot.read_volatile();
        heap::deallocate(p, layout);
        value
    };
    let _ = console::oslab_println!("TIME available, bytes[31]={}", last);
    assert_eq!(last, 90);
    unsafe { lab_api::oslab_judge_lab_2_testcase() };
    shutdown()
}

/// 让 C 调用者也能使用 `uart::put`。
#[unsafe(no_mangle)]
extern "C" fn oslab_uart_put(byte: u8) {
    uart::put(byte);
}

/// 把 `None` 换成 -1。收到 NUL 时，`Some(0)` 仍然返回 0。
#[unsafe(no_mangle)]
extern "C" fn oslab_uart_try_get() -> i32 {
    uart::try_get().map(i32::from).unwrap_or(-1)
}

/// 等最后一个字节真正送出。
#[unsafe(no_mangle)]
extern "C" fn oslab_uart_flush() {
    uart::flush();
}

/// 遇到 panic 时尽量留下文件名和行号，再关机。
#[panic_handler]
fn panic(info: &PanicInfo) -> ! {
    uart_write("OSLAB_REFERENCE_KERNEL_PANIC");
    if let Some(location) = info.location() {
        uart_write(" at=");
        uart_write(location.file());
        uart_write(":");
        diagnostic::decimal(location.line() as usize);
    }
    uart_write("\n");
    shutdown()
}
