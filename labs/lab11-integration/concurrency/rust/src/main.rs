// SPDX-License-Identifier: MIT
#![no_std]
#![no_main]

const INITIAL: u64 = 0x504152454e545f31;
const ACTOR_VALUE: u64 = 0x4143544f525f3031;
const SLEEP_NS: i64 = 50_000_000;

#[unsafe(no_mangle)]
#[unsafe(link_section = ".concurrent_probe")]
// 第一字与C程序同VA，第二字为本程序自己的实际执行阶段。
pub static mut CONCURRENT_ISOLATION_PROBE: [u64; 6] = [INITIAL, 0, 0, 0, 0, 0];

fn write(bytes: &[u8]) -> bool {
    unsafe {
        oslab_app::basic::oslab_rust_sys_write(1, bytes.as_ptr(), bytes.len() as u64)
            == bytes.len() as i64
    }
}


fn run_actor(_argc: usize, _argv: *const *const u8) -> i32 {
    unsafe { core::ptr::write_volatile(&raw mut CONCURRENT_ISOLATION_PROBE[1], 1); }
    if !write(b"CONCURRENT ACTOR_0\n") { return 71; }
    let delay = oslab_app::basic::SysTimespec { tv_sec: 0, tv_nsec: SLEEP_NS };
    if unsafe { oslab_app::basic::oslab_rust_sys_sleep(&delay, core::ptr::null_mut()) } != 0 {
        return 72;
    }
    unsafe { core::ptr::write_volatile(&raw mut CONCURRENT_ISOLATION_PROBE[0], ACTOR_VALUE);
        core::ptr::write_volatile(&raw mut CONCURRENT_ISOLATION_PROBE[1], 2); }
    if unsafe { core::ptr::read_volatile(&raw const CONCURRENT_ISOLATION_PROBE[0]) } != ACTOR_VALUE { return 73; }
    if !write(b"CONCURRENT ACTOR_1\n") { return 74; }
    if unsafe { oslab_app::basic::oslab_rust_sys_sleep(&delay, core::ptr::null_mut()) } != 0 {
        return 75;
    }
    unsafe { core::ptr::write_volatile(&raw mut CONCURRENT_ISOLATION_PROBE[1], 3); }
    if !write(b"CONCURRENT ACTOR_2\n") { return 76; }
    0
}

fn actor(argc: usize, argv: *const *const u8) -> i32 {
    let _ = write("[并发用例/Rust] 每次真实休眠50ms后推进阶段，改写私有同地址数据，再正常退出\n".as_bytes());
    let status = run_actor(argc, argv);
    status
}

oslab_app::rust_app_entry!(actor);

#[panic_handler]
fn panic(_information: &core::panic::PanicInfo<'_>) -> ! {
    unsafe { oslab_app::basic::oslab_rust_sys_exit(79) }
}
