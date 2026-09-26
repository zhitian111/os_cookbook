// SPDX-License-Identifier: MIT
#![no_std]

use oslab_app::{abi, argv_bytes, file_delete};

const USAGE: &[u8] = b"usage: rm NAME\n";
const INVALID_NAME: &[u8] = b"rm: invalid name\n";
const NOT_FOUND: &[u8] = b"rm: file not found\n";
const DELETE_FAILED: &[u8] = b"rm: delete failed\n";

fn write_all(mut bytes: &[u8]) {
    while !bytes.is_empty() {
        let result = unsafe {
            oslab_app::basic::oslab_rust_sys_write(1, bytes.as_ptr(), bytes.len() as u64)
        };
        if result <= 0 || result as usize > bytes.len() {
            return;
        }
        bytes = &bytes[result as usize..];
    }
}

fn valid_flat_name(name: &[u8]) -> bool {
    if name.is_empty() || name.len() > abi::MINIFS_NAME_BYTES as usize {
        return false;
    }
    for (index, &byte) in name.iter().enumerate() {
        let alnum = byte.is_ascii_alphanumeric();
        if !alnum && (index == 0 || !matches!(byte, b'.' | b'_' | b'-')) {
            return false;
        }
    }
    true
}

/// the user startup ABI/the spawn ABI: `argc` includes argv0 and `argv[1]` is the sole file name.
///
/// # Safety
/// `argv` must be the valid kernel-created the user startup ABI initial argument frame.
pub unsafe fn run(argc: usize, argv: *const *const u8) -> i32 {
    if argc != 2 || argv.is_null() {
        write_all(USAGE);
        return 2;
    }
    let Some(name) = (unsafe { argv_bytes(argc, argv, 1) }) else {
        write_all(USAGE);
        return 2;
    };
    if !valid_flat_name(name) {
        write_all(INVALID_NAME);
        return 1;
    }
    match file_delete(name) {
        0 => 0,
        error if error == -abi::ENOENT => {
            write_all(NOT_FOUND);
            1
        }
        _ => {
            write_all(DELETE_FAILED);
            1
        }
    }
}
