#![no_std]
// 与C采用同一课程自有结果布局；字段来自真实U工作，不是学生观察接口。
use core::ptr::{read_volatile, write_volatile};
use oslab_abi::oslab_timespec as Timespec;
unsafe extern "C" {
    fn oslab_workload_anchor();
    fn oslab_rust_sys_sleep(request: *const Timespec, remainder: *mut Timespec) -> i64;
    fn oslab_rust_sys_read(fd: i32, buffer: *mut u8, bytes: u64) -> i64;
    fn oslab_rust_sys_exit(status: i32) -> !;
}
#[cfg(scheduler_cookie = "39")]
const COOKIE: u64 = 39;
#[cfg(not(scheduler_cookie = "39"))]
const COOKIE: u64 = 17;
#[repr(C)]
struct Result {
    entered: u64,
    progress: u64,
    phase: u64,
    done: u64,
    cookie: u64,
    before_ticks: u64,
    after_ticks: u64,
    read_return: u64,
    byte: u64,
    stop_requested: u64,
}
#[unsafe(no_mangle)]
#[unsafe(link_section = ".data.course_result")]
static mut oslab_scheduler_course_result: Result = Result {
    entered: 0,
    progress: 0,
    phase: 0,
    done: 0,
    cookie: COOKIE,
    before_ticks: 0,
    after_ticks: 0,
    read_return: 0,
    byte: 0,
    stop_requested: 0,
};
macro_rules! get {
    ($field:ident) => {
        unsafe { read_volatile(&raw const oslab_scheduler_course_result.$field) }
    };
}
macro_rules! put {
    ($field:ident,$value:expr) => {
        unsafe { write_volatile(&raw mut oslab_scheduler_course_result.$field, $value) }
    };
}
fn burn(count: u32) {
    for _ in 0..count {
        put!(progress, get!(progress) + 1);
    }
}
fn ticks() -> u64 {
    let value;
    unsafe {
        core::arch::asm!("csrr {value},time",value=out(reg)value,options(nostack));
    }
    value
}
#[unsafe(no_mangle)]
pub extern "C" fn oslab_user_main() -> ! {
    unsafe {
        oslab_workload_anchor();
    }
    put!(entered, 1);
    #[cfg(scheduler_controlled)]
    let good = {
        // S只通过正常空间复制请求结束，循环本身没有系统调用。
        while get!(stop_requested) == 0 {
            put!(progress, get!(progress) + 1);
        }
        get!(progress) > 0
    };
    #[cfg(all(not(scheduler_controlled), scheduler_kind = "compute"))]
    let good = {
        burn(4_000_000);
        get!(progress) == 4_000_000
    };
    #[cfg(all(not(scheduler_controlled), scheduler_kind = "periodic"))]
    let good = {
        for phase in 1..=3 {
            burn(1_000_000);
            put!(phase, phase);
        }
        get!(progress) == 3_000_000
    };
    #[cfg(all(not(scheduler_controlled), scheduler_kind = "fast"))]
    let good = {
        for phase in 1..=3 {
            burn(100_000);
            put!(phase, phase);
        }
        get!(progress) == 300_000
    };
    #[cfg(all(not(scheduler_controlled), scheduler_kind = "sleep"))]
    let good = {
        let delay = Timespec {
            seconds: 0,
            nanoseconds: 200_000_000,
        };
        put!(before_ticks, ticks());
        // 先准备时间样本，再发布阶段；两次写入之间也可能发生抢占。
        put!(phase, 1);
        let returned = unsafe { oslab_rust_sys_sleep(&delay, core::ptr::null_mut()) };
        put!(after_ticks, ticks());
        put!(read_return, returned as u64);
        put!(phase, 2);
        returned == 0
    };
    #[cfg(all(not(scheduler_controlled), scheduler_kind = "input"))]
    let good = {
        let mut byte = 0;
        put!(phase, 1);
        let returned = unsafe { oslab_rust_sys_read(0, &mut byte, 1) };
        put!(read_return, returned as u64);
        put!(byte, byte as u64);
        put!(phase, 2);
        returned == 1 && byte == b'q'
    };
    #[cfg(all(not(scheduler_controlled), scheduler_kind = "exit"))]
    let good = true;
    put!(done, 1);
    // 两个角色分别提交负数和超过255的状态；正式Task只保留低8位，均为23。
    #[cfg(scheduler_kind = "exit")]
    let normal = if COOKIE == 17 { -233 } else { 0x117 };
    #[cfg(not(scheduler_kind = "exit"))]
    let normal = 0;
    unsafe {
        oslab_rust_sys_exit(if good && get!(cookie) == COOKIE {
            normal
        } else {
            7
        })
    }
}
