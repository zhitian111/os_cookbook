#![no_std]
//! 仍在 S 态。换一次根表，在两个空间里读同一地址，再试一次跨页写。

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
mod physical_pages;
pub mod pages {
    include!(concat!(env!("OSLAB_TEACHING_DIR"), "/pages-rust.rs"));
}
mod sv39;
mod memory_api;
mod user_copy;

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
use core::{ffi::c_void, ptr};
use lab_api::{oslab_space_copy_in as read_bytes, oslab_space_copy_out as write_bytes};

/// 写完两个字母才读回第一个。这样两个空间共用一张物理页的错误就藏不住了。
///
/// # Safety
/// `a` 和 `b` 都是本次练习创建的有效句柄。
unsafe fn compare_spaces(a: *mut c_void, b: *mut c_void) {
    let mut first = lab_api::OslabMapping {
        physical: 0,
        permissions: 0,
        page_bytes: 0
    };
    let mut second = first;
    unsafe {
        assert_eq!(lab_api::oslab_space_lookup(a, 0x20000, &mut first), 0);
        assert_eq!(lab_api::oslab_space_lookup(b, 0x20000, &mut second), 0);
    }
    assert_ne!(first.physical, second.physical);

    let (x, y) = (b'A', b'B');
    let (mut p, mut q) = (0u8, 0u8);
    let counts = unsafe {
        [
            write_bytes(a, 0x20000, (&raw const x).cast(), 1),
            write_bytes(b, 0x20000, (&raw const y).cast(), 1),
            read_bytes(a, (&raw mut p).cast(), 0x20000, 1),
            read_bytes(b, (&raw mut q).cast(), 0x20000, 1),
        ]
    };
    assert_eq!(counts, [1; 4]);
    let _ = console::oslab_println!("A 读到 {}，B 读到 {}", p as char, q as char);
    assert_eq!((p, q), (x, y));
}

/// 从 0x20ffe 开始只能在第一页再写两个字节。后半段不可写时，前半段也要保持原样。
///
/// # Safety
/// `a` 是一个仍然有效的句柄，第一页的末尾已经写入 AB。
unsafe fn try_blocked_write(a: *mut c_void) {
    let rc = unsafe { write_bytes(a, 0x20ffe, b"WXYZ".as_ptr().cast(), 4) };
    assert_eq!(rc, -14);
    let mut first = [0u8; 2];
    assert_eq!(
        unsafe { read_bytes(a, first.as_mut_ptr().cast(), 0x20ffe, 2) },
        2
    );
    assert_eq!(&first, b"AB");
    let _ = console::oslab_println!(
        "跨页失败 {}，前两个字节仍是 {}{}",
        rc,
        first[0] as char,
        first[1] as char
    );
}

/// 只改第二页的权限，保持写入地址和数据不变。
///
/// # Safety
/// `a` 拥有 0x20000 这一页，0x21000 还没有映射。
unsafe fn cross_page(a: *mut c_void) {
    unsafe {
        assert_eq!(write_bytes(a, 0x20ffe, b"AB".as_ptr().cast(), 2), 2);
        let _ = console::oslab_println!("第二页缺失");
        try_blocked_write(a);

        assert_eq!(lab_api::oslab_space_map_zeroed_range(a, 0x21000, 1, 9), 0);
        let _ = console::oslab_println!("第二页只读");
        try_blocked_write(a);

        // 撤销后页归调用者。现在用可写权限把原页再交给 A。
        let mut pa = 0;
        assert_eq!(lab_api::oslab_space_unmap(a, 0x21000, &mut pa), 0);
        assert_eq!(lab_api::oslab_space_map(a, 0x21000, pa, 11), 0);
        assert_eq!(write_bytes(a, 0x20ffe, b"WXYZ".as_ptr().cast(), 4), 4);
    }
    let mut bytes = [0u8; 4];
    assert_eq!(
        unsafe { read_bytes(a, bytes.as_mut_ptr().cast(), 0x20ffe, 4) },
        4
    );
    assert_eq!(&bytes, b"WXYZ");
    let _ = console::oslab_println!("补上可写页后读到 {}", core::str::from_utf8(&bytes).unwrap());
}

/// 创建两个空间之前先检查整个空闲页池。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_main() -> ! {
    trap::install();
    assert_eq!(unsafe { crate::pages::map_pool() }, 0);
    // 下面只在单核关中断时使用两个句柄，最后都在启动页表上销毁。
    let (mut a, mut b) = (ptr::null_mut(), ptr::null_mut());
    unsafe {
        lab_api::oslab_judge_lab_4_group_physical_pages_testcase();
        // 只检查内核里的复制。还不需要 sret 或用户态 read。
        lab_api::oslab_judge_lab_4_case_vm_bad_pointer_testcase();

        assert_eq!(lab_api::oslab_space_create(&mut a), 0);
        assert_eq!(lab_api::oslab_space_create(&mut b), 0);

        // 换到 A 之后，内核栈、代码和串口仍应可用。
        assert_eq!(lab_api::oslab_space_activate(a), 0);
        uart_write("已切到 A");
        assert_eq!(lab_api::oslab_space_destroy(a), -16);
        assert_eq!(lab_api::oslab_space_activate(ptr::null_mut()), 0);
        uart_write("，回到内核根\n");

        assert_eq!(lab_api::oslab_space_map_zeroed_range(a, 0x20000, 1, 11), 0);
        assert_eq!(lab_api::oslab_space_map_zeroed_range(b, 0x20000, 1, 11), 0);
        compare_spaces(a, b);
        cross_page(a);
        assert_eq!(lab_api::oslab_space_destroy(b), 0);
        assert_eq!(lab_api::oslab_space_destroy(a), 0);
    }
    assert_eq!(trap::count(), 0);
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
