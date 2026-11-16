// SPDX-License-Identifier: MIT
#![no_std]

use core::sync::atomic::{AtomicI32, Ordering};

mod contract;

const _: () = assert!(core::mem::size_of::<usize>() == 8);

// 每份用户映像各有一份错误号。
static ERRNO: AtomicI32 = AtomicI32::new(0);

/// 读取上次 `sbrk` 失败时记下的正错误号。后来的成功调用不会清除它。
pub fn oslab_rust_errno() -> i32 {
    ERRNO.load(Ordering::Relaxed)
}

#[cfg(target_arch = "riscv64")]
#[inline(always)]
unsafe fn invoke_brk(requested: usize) -> usize {
    let mut result = requested;
    unsafe {
        core::arch::asm!(
            "ecall",
            inlateout("a0") result,
            in("a1") 0_usize, in("a2") 0_usize, in("a3") 0_usize,
            in("a4") 0_usize, in("a5") 0_usize, in("a6") 0_usize,
            in("a7") contract::SYS_BRK,
            options(nostack),
        );
    }
    result
}

#[cfg(not(target_arch = "riscv64"))]
compile_error!("oslab-brk requires RV64");

/// 传 0 查询当前堆尾。请求未获准时，返回值仍是原来的堆尾。
///
/// # Safety
/// 缩堆会使部分地址失效。调整前要结束对那段内存的借用，并协调好其他使用堆的代码。
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_brk(requested: usize) -> usize {
    unsafe { invoke_brk(requested) }
}

fn fail() -> *mut u8 {
    ERRNO.store(contract::ENOMEM, Ordering::Relaxed);
    usize::MAX as *mut u8
}

/// 按有符号的字节增量移动堆尾。成功返回原堆尾，失败返回全为 1 的指针并记下 `ENOMEM`。
/// 这是用户库函数。先查一次 `brk(0)`，需要改动时再调用 `brk`。
///
/// # Safety
/// 调用期间应独占堆的调整权。缩堆前，不能再有指针或引用依赖即将收回的字节。
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sbrk(increment: i64) -> *mut u8 {
    let old = unsafe { oslab_rust_sys_brk(0) };
    let Some(old_signed) = i64::try_from(old).ok() else {
        return fail();
    };
    if increment == 0 {
        return old as *mut u8;
    }
    let Some(target_signed) = old_signed.checked_add(increment) else {
        return fail();
    };
    let Ok(target) = usize::try_from(target_signed) else {
        return fail();
    };
    if unsafe { oslab_rust_sys_brk(target) } != target {
        return fail();
    }
    old as *mut u8
}
