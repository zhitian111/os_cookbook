// SPDX-License-Identifier: MIT
#![no_std]

#[cfg(feature = "graphics-v1")]
mod contract;
#[cfg(feature = "graphics-v1")]
mod abi;

#[cfg(all(feature = "graphics-v1", target_endian = "big"))]
compile_error!("graphics v1 wire records require a little-endian target");

#[cfg(feature = "graphics-v1")]
mod wrappers {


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
    compile_error!("oslab-graphics-v1 requires RV64");

    fn positive_errno(raw: i64) -> i32 {
        match raw.checked_neg() {
            Some(errno) if errno <= super::contract::ERRNO_MAX as i64 => errno as i32,
            _ => super::contract::ERRNO_EINVAL as i32,
        }
    }

    /// Submit a complete BGRA8888 frame through graphics display_submit.
    ///
    /// Success means the kernel copied the frame into private storage before
    /// return; presentation may complete asynchronously.
    ///
    /// # Safety
    /// `pixels` must reference `byte_len` readable bytes for the duration of the
    /// call. Kernel-side validation remains authoritative.
    #[inline(never)]
    pub unsafe fn display_submit(
        pixels: *const u8,
        byte_len: u64,
        width: u32,
        height: u32,
        format: u32,
    ) -> Result<(), i32> {
        let raw = unsafe {
            invoke(
                super::contract::SYS_DISPLAY_SUBMIT,
                [pixels as u64, byte_len, width as u64, height as u64, format as u64, 0],
            )
        };
        if raw < 0 {
            Err(positive_errno(raw))
        } else if raw == 0 {
            Ok(())
        } else {
            Err(super::contract::ERRNO_EINVAL as i32)
        }
    }

    /// Read zero or more complete graphics 16-byte event records without blocking.
    ///
    /// # Safety
    /// `events` must be writable for `capacity` records; the kernel validates
    /// the full range before consuming queued events.
    #[inline(never)]
    pub unsafe fn input_read(
        events: *mut super::GraphicsEvent,
        capacity: u64,
        flags: u64,
    ) -> Result<usize, i32> {
        let raw = unsafe {
            invoke(
                super::contract::SYS_INPUT_READ,
                [events as u64, capacity, flags, 0, 0, 0],
            )
        };
        if raw < 0 {
            Err(positive_errno(raw))
        } else if raw as u64 <= capacity && raw as u64 <= super::contract::INPUT_MAX_RECORDS {
            Ok(raw as usize)
        } else {
            Err(super::contract::ERRNO_EINVAL as i32)
        }
    }
}

#[cfg(feature = "graphics-v1")]
pub use wrappers::{display_submit, input_read};

#[cfg(feature = "graphics-v1")]
pub use abi::GraphicsEvent;

#[cfg(feature = "graphics-v1")]
pub mod constants {
    pub use super::contract::{
        DISPLAY_HEIGHT_MAX, DISPLAY_HEIGHT_MIN, DISPLAY_WIDTH_MAX, DISPLAY_WIDTH_MIN,
        ERRNO_EFAULT, ERRNO_EINVAL, ERRNO_EOVERFLOW, ERRNO_ENOSYS, ERRNO_MAX,
        EVENT_ALIGN, EVENT_CODE_OFFSET, EVENT_FLAGS_OFFSET, EVENT_SEQUENCE_OFFSET,
        EVENT_SIZE, EVENT_SOURCE_OFFSET, EVENT_TYPE_OFFSET, EVENT_VALUE_OFFSET,
        FORMAT_BGRA8888, INPUT_FLAG_OVERFLOW, INPUT_MAX_RECORDS, INPUT_OVERFLOW_CODE,
        INPUT_OVERFLOW_TYPE, INPUT_SOURCE_KEYBOARD, INPUT_SOURCE_SYNTHETIC,
        INPUT_SOURCE_TABLET, SYS_DISPLAY_SUBMIT, SYS_INPUT_READ,
    };
}
