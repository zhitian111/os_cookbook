#![no_std]
//! 把键盘和显示接好，再从 shell 启动 mGBA。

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
#[path = "../../../lib/virtio/kernel_hal.rs"]
mod graphics_hal;
oslab_virtio_gpu::kernel_session!(gpu_session, crate::graphics_hal::KernelHal);
mod input;
mod kernel_api;
mod minifs;
mod minifs_user;
mod mq;
mod physical_pages;
pub mod pages {
    include!(concat!(env!("OSLAB_TEACHING_DIR"), "/pages-rust.rs"));
}
mod resources;
mod sleep;
mod spawn;
mod stdio;
mod sv39;
mod memory_api;
mod syscall;
mod task;
mod teaching {
    include!(concat!(env!("OSLAB_TEACHING_DIR"), "/kernel-rust.rs"));
}
mod time;
mod trap;
mod uart;
mod user_brk;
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

/// 测试和手动运行共用同一台机器，最后保留交互所需的设备。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_main() -> ! {
    trap::install();
    assert_eq!(unsafe { crate::pages::map_pool() }, 0);
    devices::discover().expect("映射 Virtio 设备窗口");
    sleep::start_production_preemption();
    input::init();
    unsafe { lab_api::oslab_judge_lab_12_testcase() };
    resources::mount_course();
    // 测试已经结束。用普通的文件调用把 play 放进本次开机的镜像。
    if unsafe { teaching::run("install-play") }.is_err() {
        uart_write("没能装入 play，仍可以使用 shell 的其他命令。\n");
    }
    stdio::set_stdin_owner(0).expect("撤销原来的前台指定");
    display_submit::init();
    uart_write(
        "[实验十二] 出现 shell 提示符后可输入 mgba pokemon.gba --frames 50，回到 shell 后输入 exit 关机。\n"
    );
    uart_write("OSLAB_REFERENCE_KERNEL_READY\n");
    resources::run_shell()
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
