// SPDX-License-Identifier: MIT
#![no_std]

#[allow(dead_code)]
mod contract;

/// 总长 16 字节。纳秒部分的取值从 0 到 999999999。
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

/// 从 fd 0 读取至多 `count` 个字节。返回读到的字节数或负错误码。
///
/// # Safety
/// 调用期间保留 `buffer` 指向的可写范围，直到返回后才能读取新内容。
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

/// 向 fd 1 或 2 写出一段字节。实际写出的长度可能小于 `count`。
///
/// # Safety
/// 调用期间，`buffer` 指向的前 `count` 个字节须可读，内容保持不变。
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

/// 结束当前任务。正常退出通知只带 `status` 的低 8 位。
///
/// # Safety
/// 在课程用户态调用。进程直接终止，不会展开栈或运行尚未执行的析构函数。
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_exit(status: i32) -> ! {
    let _ = unsafe { invoke(contract::SYS_EXIT, [(status as i64) as u64, 0, 0, 0, 0, 0]) };
    loop {
        core::hint::spin_loop();
    }
}

/// 按相对时长睡眠。到期返回 0，传入零时长则立即返回。
///
/// # Safety
/// `request` 必须可读。`remainder` 可以为空，非空时要保留一个可写的 `SysTimespec`。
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

/// 主动让出处理器。本任务再次运行时返回 0。
///
/// # Safety
/// 在课程用户态执行。调用期间其他就绪任务可能获得处理器。
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_yield() -> i64 {
    unsafe { invoke(contract::SYS_YIELD, [0; 6]) }
}
