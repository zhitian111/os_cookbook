// SPDX-License-Identifier: MIT
#![no_std]

use core::sync::atomic::{AtomicI32, Ordering};

mod contract;

const _: () = assert!(core::mem::size_of::<usize>() == 8);

/// Per-user-image error cell. A successful call leaves the previous value intact.
static ERRNO: AtomicI32 = AtomicI32::new(0);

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

/// Raw the brk/sbrk ABI brk. Zero queries; rejected requests return the unchanged break.
///
/// # Safety
/// Changes the process heap mappings. Callers must coordinate access to those mappings.
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_brk(requested: usize) -> usize {
    unsafe { invoke_brk(requested) }
}

fn fail() -> *mut u8 {
    ERRNO.store(contract::ENOMEM, Ordering::Relaxed);
    usize::MAX as *mut u8
}

/// User-library sbrk; it does not issue an sbrk syscall.
/// Returns the old break, or the all-ones pointer with ENOMEM on failure.
///
/// # Safety
/// Changes the process heap mappings. Callers must coordinate access to those mappings.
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
