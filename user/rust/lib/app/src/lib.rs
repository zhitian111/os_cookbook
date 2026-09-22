// SPDX-License-Identifier: MIT
#![no_std]

//! Application-only whole-file and spawn calls plus argc/argv startup. ABI numbers and layout
//! come from the local ABI crate; earlier syscall, brk and MQ bodies are reused.

pub use oslab_abi as abi;
pub use oslab_brk as brk;
pub use oslab_mq as mq;
pub use oslab_syscall as basic;

pub type SpawnArg = abi::oslab_spawn_arg;

#[cfg(target_arch = "riscv64")]
#[inline(always)]
unsafe fn invoke(number: usize, args: [u64; 5]) -> i64 {
    let mut result = args[0];
    unsafe {
        core::arch::asm!(
            "ecall",
            inlateout("a0") result,
            in("a1") args[1], in("a2") args[2], in("a3") args[3],
            in("a4") args[4], in("a5") 0_u64, in("a6") 0_u64,
            in("a7") number,
            options(nostack),
        );
    }
    result as i64
}

#[cfg(not(target_arch = "riscv64"))]
compile_error!("oslab-app requires RV64");

/// Create an empty whole file. Name is an exact byte span, not a C string.
/// Returns zero or a raw negative errno.
///
/// # Safety
/// `name` must be readable for `name_length` bytes during the call.
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_file_create(name: *const u8, name_length: u64) -> i64 {
    unsafe { invoke(abi::SYS_FILE_CREATE, [name as u64, name_length, 0, 0, 0]) }
}

/// Delete a whole file. Returns zero or a raw negative errno.
///
/// # Safety
/// `name` must be readable for `name_length` bytes during the call.
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_file_delete(name: *const u8, name_length: u64) -> i64 {
    unsafe { invoke(abi::SYS_FILE_DELETE, [name as u64, name_length, 0, 0, 0]) }
}

/// Read an entire whole file. Returns its length or a raw negative errno.
///
/// # Safety
/// `name` must be readable for `name_length` bytes and `buffer` writable for
/// the file bytes within `capacity`. The kernel validates both ranges.
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_file_read(
    name: *const u8,
    name_length: u64,
    buffer: *mut u8,
    capacity: u64,
) -> i64 {
    unsafe {
        invoke(
            abi::SYS_FILE_READ,
            [name as u64, name_length, buffer as u64, capacity, 0],
        )
    }
}

/// Replace an entire whole file. Returns zero or a raw negative errno.
///
/// # Safety
/// `name` and `buffer` must be readable for their declared lengths during the
/// call. A zero-length buffer may be null, as specified by the whole-file ABI.
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_file_write(
    name: *const u8,
    name_length: u64,
    buffer: *const u8,
    length: u64,
) -> i64 {
    unsafe {
        invoke(
            abi::SYS_FILE_WRITE,
            [name as u64, name_length, buffer as u64, length, 0],
        )
    }
}

/// Start one task. `argc` includes the kernel-created `argv0`; `arguments`
/// points to exactly `argc - 1` descriptors, or is null when `argc == 1`.
/// The queue must be caller-owned and empty. Returns a positive task ID or a
/// raw negative errno, with no hidden allocation or errno conversion.
///
/// # Safety
/// `program_name` and `arguments` (and each descriptor's bytes) must remain
/// readable during the call. The kernel validates all supplied ranges.
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_spawn(
    program_name: *const u8,
    name_length: u64,
    arguments: *const SpawnArg,
    argc: u64,
    completion_queue_id: u64,
) -> i64 {
    unsafe {
        invoke(
            abi::SYS_SPAWN,
            [
                program_name as u64,
                name_length,
                arguments as u64,
                argc,
                completion_queue_id,
            ],
        )
    }
}

/// Borrowed Rust facade for a file name. No hidden validation or conversion:
/// invalid names remain the kernel's error to report.
pub fn file_create(name: &[u8]) -> i64 {
    unsafe { oslab_rust_sys_file_create(name.as_ptr(), name.len() as u64) }
}

pub fn file_delete(name: &[u8]) -> i64 {
    unsafe { oslab_rust_sys_file_delete(name.as_ptr(), name.len() as u64) }
}

pub fn file_read(name: &[u8], buffer: &mut [u8]) -> i64 {
    unsafe {
        oslab_rust_sys_file_read(
            name.as_ptr(),
            name.len() as u64,
            buffer.as_mut_ptr(),
            buffer.len() as u64,
        )
    }
}

pub fn file_write(name: &[u8], data: &[u8]) -> i64 {
    unsafe {
        oslab_rust_sys_file_write(
            name.as_ptr(),
            name.len() as u64,
            data.as_ptr(),
            data.len() as u64,
        )
    }
}

/// Describe one non-NUL-terminated UTF-8 argument for `spawn`. The descriptor
/// borrows `bytes`; the caller must keep them alive until `spawn` returns.
pub fn spawn_argument(bytes: &[u8]) -> Option<SpawnArg> {
    let length = u32::try_from(bytes.len()).ok()?;
    Some(SpawnArg {
        bytes: bytes.as_ptr() as u64,
        length,
        reserved_zero: 0,
    })
}

/// Rust slice facade for the spawn ABI. `arguments` contains argv1 onward; the kernel
/// copies `program_name` to argv0. Returns the raw signed kernel result.
pub fn spawn(program_name: &[u8], arguments: &[SpawnArg], completion_queue_id: u64) -> i64 {
    let argument_pointer = if arguments.is_empty() {
        core::ptr::null()
    } else {
        arguments.as_ptr()
    };
    unsafe {
        oslab_rust_sys_spawn(
            program_name.as_ptr(),
            program_name.len() as u64,
            argument_pointer,
            arguments.len() as u64 + 1,
            completion_queue_id,
        )
    }
}

/// Length of one NUL-terminated startup argument. Only call on a valid string
/// supplied by the user startup ABI argv frame (or another trusted allocation).
///
/// # Safety
/// `string` must point to accessible bytes ending in a NUL.
pub unsafe fn cstr_len(string: *const u8) -> usize {
    let mut length = 0;
    while unsafe { *string.add(length) } != 0 {
        length += 1;
    }
    length
}

/// View a the user startup ABI argv string without its trailing NUL.
///
/// # Safety
/// `string` must satisfy `cstr_len`'s precondition for the returned lifetime.
pub unsafe fn cstr_bytes<'a>(string: *const u8) -> &'a [u8] {
    unsafe { core::slice::from_raw_parts(string, cstr_len(string)) }
}

/// Read one the user startup ABI argv entry; zero-based index, including argv0. The kernel
/// provides a valid NUL-terminated pointer array of `argc` entries.
///
/// # Safety
/// `argv` must address at least `argc` valid pointers, each to a valid C
/// string for the returned lifetime.
pub unsafe fn argv_bytes<'a>(
    argc: usize,
    argv: *const *const u8,
    index: usize,
) -> Option<&'a [u8]> {
    if index >= argc {
        return None;
    }
    let pointer = unsafe { *argv.add(index) };
    Some(unsafe { cstr_bytes(pointer) })
}

/// Define the opt-in the user startup ABI entry for a `no_std`, `no_main` Rust application.
/// The supplied function receives the original a0=argc and a1=argv, and its
/// status is sent through the accepted exit wrapper.
#[macro_export]
macro_rules! rust_app_entry {
    ($main:path) => {
        #[unsafe(no_mangle)]
        pub extern "C" fn _start(argc: usize, argv: *const *const u8) -> ! {
            let status: i32 = $main(argc, argv);
            unsafe { $crate::basic::oslab_rust_sys_exit(status) }
        }
    };
}
