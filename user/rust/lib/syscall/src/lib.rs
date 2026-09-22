// SPDX-License-Identifier: MIT
#![no_std]

#[allow(dead_code)]
mod contract;

#[repr(C)]
pub struct SysTimespec {
    pub tv_sec: i64,
    pub tv_nsec: i64,
}

const _: () = assert!(core::mem::size_of::<SysTimespec>() == 16);
const _: () = assert!(core::mem::align_of::<SysTimespec>() == 8);

#[cfg(target_arch = "riscv64")]
#[inline(always)]
unsafe fn invoke(number: u64, args: [u64; 6]) -> i64 {
    let mut result = args[0];
    unsafe {
        core::arch::asm!(
            "ecall",
            inlateout("a0") result,
            in("a1") args[1],
            in("a2") args[2],
            in("a3") args[3],
            in("a4") args[4],
            in("a5") args[5],
            in("a6") 0_u64,
            in("a7") number,
            options(nostack),
        );
    }
    result as i64
}

#[cfg(not(target_arch = "riscv64"))]
compile_error!("oslab-syscall requires RV64");

#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_read(fd: i32, buffer: *mut u8, count: u64) -> i64 {
    unsafe {
        invoke(
            contract::SYS_READ,
            [(fd as i64) as u64, buffer as u64, count, 0, 0, 0],
        )
    }
}

#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_write(fd: i32, buffer: *const u8, count: u64) -> i64 {
    unsafe {
        invoke(
            contract::SYS_WRITE,
            [(fd as i64) as u64, buffer as u64, count, 0, 0, 0],
        )
    }
}

#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_exit(status: i32) -> ! {
    let _ = unsafe { invoke(contract::SYS_EXIT, [(status as i64) as u64, 0, 0, 0, 0, 0]) };
    loop {
        core::hint::spin_loop();
    }
}

#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_sleep(
    request: *const SysTimespec,
    remainder: *mut SysTimespec,
) -> i64 {
    unsafe {
        invoke(
            contract::SYS_SLEEP,
            [request as u64, remainder as u64, 0, 0, 0, 0],
        )
    }
}

#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_yield() -> i64 {
    unsafe { invoke(contract::SYS_YIELD, [0; 6]) }
}
