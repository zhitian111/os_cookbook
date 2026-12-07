#![no_std]
//! 挂载一次内存盘，让一个用户程序创建、读写和删除文件。

extern crate alloc;

use core::panic::PanicInfo;
pub use oslab_abi as abi;
pub use oslab_console as console;
pub use oslab_kernel_heap as heap;
pub use oslab_runtime as runtime;
pub use oslab_sbi as sbi;

mod diagnostic;
mod elf_loader;
mod elf_validate;
mod kernel_api;
mod minifs;
mod minifs_user;
mod physical_pages;
pub mod pages {
    include!(concat!(env!("OSLAB_TEACHING_DIR"), "/pages-rust.rs"));
}
mod sv39;
mod memory_api;
mod task;
mod time;
mod trap;
mod uart;
mod teaching {
    include!(concat!(env!("OSLAB_TEACHING_DIR"), "/kernel-rust.rs"));
}
mod user_copy;
mod user_entry;
#[path = "../../../lib/lab_api.rs"]
pub mod lab_api;
#[path = "../../../config/platform.rs"]
pub mod platform;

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

/// 启动汇编已准备好页表、内核栈和堆。现在由内核决定运行哪些代码。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_main() -> ! {
    trap::install();
    assert_eq!(unsafe { crate::pages::map_pool() }, 0);
    unsafe extern "C" {
        static mut __ramdisk_start: u8;
        static __ramdisk_used_end: u8;
    }
    let start = &raw mut __ramdisk_start;
    let bytes = (&raw const __ramdisk_used_end as usize) - start as usize;
    unsafe {
        assert_eq!(lab_api::oslab_minifs_mount(start.cast(), bytes as u64), 0);
        let result = teaching::run("files");
        // 用例会挂载各自的小镜像，先卸载这份。
        assert_eq!(lab_api::oslab_minifs_unmount(), 0);
        result.expect("检查文件内容和任务退出值");
    }
    unsafe { lab_api::oslab_judge_lab_9_testcase() };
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
