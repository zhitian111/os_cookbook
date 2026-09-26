// SPDX-License-Identifier: MIT
#![no_std]
#![no_main]

use core::cell::UnsafeCell;

mod capacity {
    pub const FILE_CAPACITY: usize = oslab_app::abi::MINIFS_SLOT_SIZE as usize;
}

#[repr(transparent)]
struct FileBuffer(UnsafeCell<[u8; capacity::FILE_CAPACITY]>);

// 课程用户进程为单线程；入口只借用一次BSS文件槽，不在用户栈复制整文件。
unsafe impl Sync for FileBuffer {}

#[unsafe(link_section = ".bss.oslab_editor_file")]
#[unsafe(no_mangle)]
static OSLAB_EDITOR_FILE_BUFFER: FileBuffer =
    FileBuffer(UnsafeCell::new([0; capacity::FILE_CAPACITY]));

fn app_main(argc: usize, argv: *const *const u8) -> i32 {
    let buffer = unsafe { &mut *OSLAB_EDITOR_FILE_BUFFER.0.get() };
    unsafe { oslab_editor::run(argc, argv, buffer) }
}

oslab_app::rust_app_entry!(app_main);

#[panic_handler]
fn panic(_information: &core::panic::PanicInfo<'_>) -> ! {
    unsafe { oslab_app::basic::oslab_rust_sys_exit(99) }
}
