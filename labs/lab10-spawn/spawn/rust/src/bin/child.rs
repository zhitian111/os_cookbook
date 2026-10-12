#![no_std]
#![no_main]

use oslab_app::argv_bytes;

// Validate the exact argument vector copied by spawn, then return status 23 so
// the parent can distinguish this completion from a normal status 0.
#[used]
static mut DATA_ANCHOR: u64 = 1;

#[panic_handler]
fn panic(_info: &core::panic::PanicInfo<'_>) -> ! {
    unsafe { oslab_app::basic::oslab_rust_sys_exit(99) }
}

fn app_main(argc: usize, argv: *const *const u8) -> i32 {
    // Returns 1/2/3 identify malformed argv, unavailable strings, or wrong values.
    if unsafe { core::ptr::addr_of!(DATA_ANCHOR).read_volatile() } != 1 {
        return 4;
    }
    if argc != 4 || !unsafe { *argv.add(argc) }.is_null() {
        return 1;
    }
    let (Some(name), Some(first), Some(second), Some(third)) = (unsafe {
        (
            argv_bytes(argc, argv, 0),
            argv_bytes(argc, argv, 1),
            argv_bytes(argc, argv, 2),
            argv_bytes(argc, argv, 3),
        )
    }) else {
        return 2;
    };
    if name != b"spawn-rust-child"
        || first != b"alpha"
        || second != b"two words"
        || !third.is_empty()
    {
        return 3;
    }
    // The empty third argument is intentional; the parent observes status 23.
    unsafe {
        let _ = oslab_app::basic::oslab_rust_sys_write(
            1,
            "[实验十/Rust子任务] 程序名、alpha、two words及空参数均正确，退出值23。\n"
                .as_bytes()
                .as_ptr(),
            "[实验十/Rust子任务] 程序名、alpha、two words及空参数均正确，退出值23。\n"
                .as_bytes()
                .len() as u64,
        );
    }
    23
}

oslab_app::rust_app_entry!(app_main);
