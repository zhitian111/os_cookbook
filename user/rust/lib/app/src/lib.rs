// SPDX-License-Identifier: MIT
#![no_std]

//! 从用户栈取出参数，操作 MiniFS，启动前台任务。
//! 底层调用传地址和长度。上层函数用切片表达同一段内存。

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

/// 按名字创建一个空文件。名字的长度不含末尾的 NUL。成功返回 0。
///
/// # Safety
/// 调用期间，`name` 指向的前 `name_length` 个字节须可读。
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_file_create(name: *const u8, name_length: u64) -> i64 {
    unsafe { invoke(abi::SYS_FILE_CREATE, [name as u64, name_length, 0, 0, 0]) }
}

/// 删除名字对应的文件。成功返回 0，失败返回负错误码。
///
/// # Safety
/// 调用期间，`name` 指向的前 `name_length` 个字节须可读。
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_file_delete(name: *const u8, name_length: u64) -> i64 {
    unsafe { invoke(abi::SYS_FILE_DELETE, [name as u64, name_length, 0, 0, 0]) }
}

/// 一次读出整个文件。成功返回字节数，缓冲区放不下时不写入文件前缀。
///
/// # Safety
/// 调用期间，`name` 指向的前 `name_length` 个字节须可读。
/// `buffer` 须能容纳即将读出的内容，`capacity` 是缓冲区容量。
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

/// 用给定的字节覆盖已有文件。成功返回 0。
///
/// # Safety
/// 调用期间，`name` 指向的前 `name_length` 个字节须可读。
/// `buffer` 的前 `length` 个字节也须可读。长度为 0 可以传空指针。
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

/// 从 MiniFS 启动一个前台任务。成功返回正任务号，失败返回负错误码。
/// `argc` 包括程序名。内核把 `program_name` 写入 `argv[0]`，
/// `arguments` 只含其余的 `argc - 1` 项。仅有程序名时，指针传空。
/// 调用者用自己的一条空队列接收完成通知。
///
/// # Safety
/// 这个接口只传递地址。程序名、描述符数组和各个字符串要一直保留到返回，内容也不能变。
/// 测试无效区间时，只传地址值，让内核检查。不要用这样的地址构造 Rust 引用。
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

/// 检查 MiniFS 的文件名。命令行程序用它给出更具体的提示。
/// 直接调用 file_create 等函数时，参数仍由内核检查。
pub fn valid_file_name(name: &[u8]) -> bool {
    !name.is_empty()
        && name.len() <= abi::MINIFS_NAME_BYTES as usize
        && name.iter().enumerate().all(|(index, byte)| {
            byte.is_ascii_alphanumeric() || (index > 0 && matches!(byte, b'.' | b'_' | b'-'))
        })
}

/// 写到标准输出。短写后继续发送剩余部分。无进展或返回长度有误时返回 false。
pub fn write_all(mut bytes: &[u8]) -> bool {
    while !bytes.is_empty() {
        let written = unsafe { basic::oslab_rust_sys_write(1, bytes.as_ptr(), bytes.len() as u64) };
        if written <= 0 || written as usize > bytes.len() {
            return false;
        }
        bytes = &bytes[written as usize..];
    }
    true
}

/// 按名字新建空文件。成功返回 0，失败返回内核给出的负错误码。
pub fn file_create(name: &[u8]) -> i64 {
    unsafe { oslab_rust_sys_file_create(name.as_ptr(), name.len() as u64) }
}

/// 按名字删除文件。找不到文件时返回 `-2`。
pub fn file_delete(name: &[u8]) -> i64 {
    unsafe { oslab_rust_sys_file_delete(name.as_ptr(), name.len() as u64) }
}

/// 把文件内容放进 `buffer`。成功返回读到的字节数，空文件返回 0。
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

/// 覆盖已有文件。`data` 为空时把文件长度改成 0。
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

/// 为一个参数填写地址、长度和保留字段。长度放不进 `u32` 时返回 `None`。
/// 描述符只保存数值，不会延长 `bytes` 的生命周期。请保留原数组，直到 `spawn` 返回。
/// 参数的 UTF-8 编码、NUL 和长度限制由内核检查。
pub fn spawn_argument(bytes: &[u8]) -> Option<SpawnArg> {
    let length = u32::try_from(bytes.len()).ok()?;
    Some(SpawnArg {
        bytes: bytes.as_ptr() as u64,
        length,
        reserved_zero: 0,
    })
}

/// 用切片传入程序名和参数表。`arguments` 从 `argv[1]` 开始，允许没有额外参数。
/// 请保留每个描述符指向的字节直到返回。返回值沿用系统调用的正任务号或负错误码。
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

/// 计算一个 C 字符串的字节数，不计最后的 NUL。
///
/// # Safety
/// 从 `string` 到第一个 NUL 必须位于同一段已分配且可读的内存中。
pub unsafe fn cstr_len(string: *const u8) -> usize {
    let mut length = 0;
    while unsafe { *string.add(length) } != 0 {
        length += 1;
    }
    length
}

/// 借用一个以 NUL 结尾的字符串。切片不包括末尾的 NUL。
///
/// # Safety
/// 满足 `cstr_len` 的要求。返回的切片仍在使用时，原字符串不能失效或被改写。
pub unsafe fn cstr_bytes<'a>(string: *const u8) -> &'a [u8] {
    unsafe { core::slice::from_raw_parts(string, cstr_len(string)) }
}

/// 读取启动参数。序号 0 是程序名，序号不小于 `argc` 时返回 `None`。
///
/// # Safety
/// `argv` 要指向至少 `argc` 个有效指针。每一项指向以 NUL 结尾的字符串，
/// 被借用的内容要在返回切片的整个生命周期内有效且保持不变。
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

/// 为 `no_std`、`no_main` 程序定义入口 `_start`。
/// 它把 `a0`、`a1` 中的 `argc`、`argv` 交给应用函数，再经 `exit` 送出函数的返回值。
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
