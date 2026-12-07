//! S 态调用者传来内核指针。这里把输入借成切片，再把创建或等待的结果写回去。

use crate::{abi, elf_loader, task};
use crate::lab_api::OslabArgument as Argument;
use crate::mq;

fn task_error(error: task::Error) -> i32 {
    match error {
        task::Error::Full => -abi::EAGAIN as i32,
        task::Error::NotJoinable => -abi::ENOENT as i32,
        task::Error::IdExhausted => -abi::EOVERFLOW as i32,
        task::Error::Commit(e) => -(e as i32),
        task::Error::AlreadyRunning | task::Error::NoRunnable => -abi::EBUSY as i32,
    }
}

fn load_error(error: elf_loader::Error) -> i32 {
    match error {
        elf_loader::Error::Elf(_) => -abi::ENOEXEC as i32,
        elf_loader::Error::Memory(crate::sv39::Error::NoPage) => -abi::ENOMEM as i32,
        elf_loader::Error::Copy(_) => -abi::EFAULT as i32,
        _ => -abi::EINVAL as i32,
    }
}

fn create(file: &[u8], args: &[&[u8]]) -> Result<u64, i32> {
    // 任务槽满时不用先分配页。真正记下任务号要等装载全部成功。
    task::available_id().map_err(task_error)?;
    let program = elf_loader::load(file, args).map_err(load_error)?;
    task::create_joinable(program).map_err(task_error)
}

/// 直接把 ELF 字节交给内核。成功写回任务号，失败把任务号清零。
///
/// # Safety
/// 非空的 elf 指向 bytes 个连续可读字节。非空的 out 指向独立、对齐且可写的 u64。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_task_create(elf: *const u8, bytes: u64, out: *mut u64) -> i32 {
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe { out.write(0) };
    if elf.is_null() || bytes > isize::MAX as u64 {
        return -abi::EINVAL as i32;
    }
    let file = unsafe { core::slice::from_raw_parts(elf, bytes as usize) };
    match create(file, &[]) {
        Ok(id) => {
            unsafe { out.write(id) };
            0
        }
        Err(error) => error,
    }
}

/// `argv[0]` 也由调用者提供。这里读内核中的参数表，装载器把字符串写到新任务的用户栈上。
///
/// # Safety
/// 与 oslab_task_create 相同。非空的 argv 指向 argc 个连续且对齐的条目。
/// 非空字符串的缓冲区在调用结束前可读，所有输入均与 out 分开。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_task_create_args(
    elf: *const u8,
    bytes: u64,
    argc: u64,
    argv: *const Argument,
    out: *mut u64,
) -> i32 {
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe { out.write(0) };
    if elf.is_null()
        || bytes > isize::MAX as u64
        || !(1..=abi::USER_ARGC_MAX as u64).contains(&argc)
        || argv.is_null()
    {
        return -abi::EINVAL as i32;
    }
    let file = unsafe { core::slice::from_raw_parts(elf, bytes as usize) };
    let views = unsafe { core::slice::from_raw_parts(argv, argc as usize) };
    let mut args = [&[][..]; abi::USER_ARGC_MAX as usize];
    for (index, view) in views.iter().enumerate() {
        // 空参数可以用空指针表示。Rust 的空切片仍要有非空地址，直接沿用上面的 &[]。
        if view.length == 0 {
            continue;
        }
        if view.length > abi::USER_ARG_BYTES_MAX as u64 || view.bytes.is_null() {
            return -abi::EINVAL as i32;
        }
        args[index] = unsafe { core::slice::from_raw_parts(view.bytes, view.length as usize) };
    }
    match create(file, &args[..argc as usize]) {
        Ok(id) => {
            unsafe { out.write(id) };
            0
        }
        Err(error) => error,
    }
}

/// 借用任务的地址空间。任务回收后句柄随即失效，借用者不能销毁这个空间。
///
/// # Safety
/// 非空的 out 须指向对齐、可写的指针存储。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_task_address_space(
    id: u64,
    out: *mut *mut core::ffi::c_void,
) -> i32 {
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    let Some(space) = task::address_space(id) else {
        return -abi::ENOENT as i32;
    };
    unsafe { out.write(space) };
    0
}

/// 任务交还处理器时就返回，调用者还可以检查它的内存。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_task_run_once() -> i32 {
    task::run_once().map_or_else(task_error, |_| 0)
}

/// 一直运行到所有任务结束。S 态创建的程序还要等 join 来回收。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_task_run() -> i32 {
    task::run().map_or_else(task_error, |_| 0)
}

/// 等待并回收指定任务。如果失败，两个输出都保留调用前的值。
///
/// # Safety
/// 非空的 status 和 reason 分别指向对齐、可写且互不重叠的四个字节。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_task_join(id: u64, status: *mut i32, reason: *mut u32) -> i32 {
    if status.is_null() || reason.is_null() {
        return -abi::EINVAL as i32;
    }
    let (actual, cause) = match task::join(id) {
        Ok(result) => result,
        Err(e) => return task_error(e),
    };
    unsafe {
        status.write(actual);
        reason.write(cause);
    }
    0
}

/// 交出标准输入之前先确认任务还活着。传 0 撤销指定。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_task_set_stdin_owner(id: u64) -> i32 {
    crate::stdio::set_stdin_owner(id).map_or_else(|error| -(error as i32), |_| 0)
}

/// 让就绪的子任务退出时往队列里送一条完成记录。这里不改变标准输入归属。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_task_bind_completion(owner: u64, queue: u64, child: u64) -> i32 {
    if !task::is_live(owner) || task::state_of(child) != Some(task::TaskState::Runnable) {
        return -abi::EINVAL as i32;
    }
    mq::reserve_completion(owner, queue, child).map_or_else(|e| -(e as i32), |_| 0)
}
