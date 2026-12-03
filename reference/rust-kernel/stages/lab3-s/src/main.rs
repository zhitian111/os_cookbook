#![no_std]
//! 在 S 态打断一个循环三次。开中断前先装好陷阱入口。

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
mod trap;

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

/// 主循环只读计数。真正改写计数、设置下一次期限的是陷阱处理函数。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_main() -> ! {
    let old_status: usize;
    let old_sie: usize;
    unsafe {
        core::arch::asm!("csrrci {}, sstatus, 2", "csrr {}, sie",
                         out(reg) old_status, out(reg) old_sie)
    };
    trap::install();
    let _ = console::oslab_println!("before: ticks={}", trap::count());
    // 10 MHz 下，一万拍是一毫秒。一秒后仍没数到三也要退出，留下读数。
    let start = trap::now();
    assert_eq!(sbi::oslab_sbi_time_set_timer(start + 10_000).error, 0);
    unsafe { core::arch::asm!("csrw sie, {}", "csrsi sstatus, 2", in(reg) 32usize) };
    while trap::count() < 3 && trap::now().wrapping_sub(start) < 10_000_000 {
        core::hint::spin_loop();
    }
    unsafe { core::arch::asm!("csrci sstatus, 2") };
    assert_eq!(sbi::oslab_sbi_time_set_timer(u64::MAX).error, 0);
    unsafe {
        core::arch::asm!("csrw sie, {}", in(reg) old_sie);
        if old_status & 2 != 0 {
            core::arch::asm!("csrsi sstatus, 2");
        }
    }
    let _ = console::oslab_println!("after: ticks={}", trap::count());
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
