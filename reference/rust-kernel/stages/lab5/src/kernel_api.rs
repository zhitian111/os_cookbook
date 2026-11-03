//! 无参ELF的创建、同步执行和join；没有调度器或后续章节接口。
use crate::{abi, elf_loader, task};
/// 把任务子系统错误转换成 C 接口的负 errno。
///
/// # 参数
///
/// - `e`：内部操作产生的具体错误，供边界层转译。
fn task_error(e: task::Error) -> i32 {
    // 区分任务槽耗尽、ID 用尽与其他调度失败。
    -(match e {
        // 没有可用任务槽，报告 EAGAIN，待释放槽位后可以重试。
        task::Error::Full => abi::EAGAIN,
        // 单调任务编号无法再用当前 ABI 位宽表示。
        task::Error::IdExhausted => abi::EOVERFLOW,
        // 其他调度状态冲突使用 EBUSY。
        _ => abi::EBUSY,
    } as i32)
}
/// 从内核 ELF 缓冲创建无参数任务，成功写回可 join 的任务号。
///
/// # 参数
///
/// - `elf`：内核中供读取的 ELF 镜像起始地址。
/// - `bytes`：elf 指针所指镜像的可读字节总数。
/// - `out`：成功时写入已发布任务号的可写 u64。
///
/// # Safety
/// elf 必须指向 bytes 字节的可读内核缓冲，out 必须指向可写的任务 ID 存储。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_task_create(elf: *const u8, bytes: u64, out: *mut u64) -> i32 {
    // 没有 ID 的输出存储时直接拒绝。
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe { out.write(0) };
    // 检查输入缓冲和切片可表达的长度边界。
    if elf.is_null() || bytes > isize::MAX as u64 {
        return -abi::EINVAL as i32;
    }
    // 将获取所有者编号、装载镜像和任务发布连成一个操作。
    let result = (|| {
        // 预检得到该任务私有物理页的所有者编号。
        let owner = task::next_id_for_preparation().map_err(task_error)?;
        // 从调用者的内核地址借用已给定长度的 ELF。
        let file = unsafe { core::slice::from_raw_parts(elf, bytes as usize) };
        // 装载成功后才取得可发布程序，失败先转换 errno。
        let program = elf_loader::load(file, owner).map_err(|e| {
            // 区分镜像格式、页耗尽、复制及其他装载失败。
            -(match e {
                // 无法识别或无法执行的 ELF 返回 ENOEXEC。
                elf_loader::Error::Elf(_) => abi::ENOEXEC,
                // 私有页库存耗尽，返回 ENOMEM。
                elf_loader::Error::Memory(crate::sv39::Error::NoPage) => abi::ENOMEM,
                // 装载时用户内存复制失败，返回地址错误。
                elf_loader::Error::Copy(_) => abi::EFAULT,
                // 其余输入或资源约束不匹配时使用通用参数错误。
                _ => abi::EINVAL,
            } as i32)
        })?;
        task::create_joinable(program).map_err(task_error)
    })();
    // 只有成功分支才可交付有效任务 ID。
    match result {
        // 发布完成后写回 ID。
        Ok(id) => {
            unsafe { out.write(id) };
            0
        }
        // 原样返回转换过的错误码。
        Err(e) => e,
    }
}
/// 在 S 态调用者的上下文中运行调度器，直到该轮运行条件结束。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_task_run() -> i32 {
    task::run().map_or_else(task_error, |_| 0)
}
/// 等待给定 ID 到达可回收终态，写回退出值与退出原因。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
/// - `status`：可写输出槽，用于接收目标任务的退出值。
/// - `reason`：可写输出槽，用于接收目标任务的终止原因。
///
/// # Safety
/// status 与 reason 须各自指向可写、对齐且不重叠的结果存储。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_task_join(id: u64, status: *mut i32, reason: *mut u32) -> i32 {
    // 状态值和原因需要两个有效输出槽，不能只提交一半。
    if status.is_null() || reason.is_null() {
        return -abi::EINVAL as i32;
    }
    // 从任务表取出已完成任务的退出状态和原因。
    match task::join(id) {
        // 同时写回终态值 s 和原因 r。
        Some((s, r)) => {
            unsafe {
                status.write(s);
                reason.write(r)
            };
            0
        }
        // 未取得该任务的结果时返回错误。
        None => -abi::ENOENT as i32,
    }
}
/// 借出任务的空间句柄，所有权仍留在任务，调用者不能直接销毁。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
/// - `out`：成功时写入借用句柄的指针槽；任务保有空间所有权。
///
/// # Safety
/// out 须能接收一个句柄；所借空间在任务被回收后失效。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_task_address_space(
    id: u64,
    out: *mut *mut core::ffi::c_void,
) -> i32 {
    // 无法向调用方交付地址时先行返回。
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    // 只有仍持有程序空间的任务能提供有效借用。
    match task::address_space(id) {
        // 成功时写回空间句柄并返回零。
        Some(space) => {
            unsafe { out.write(space) };
            0
        }
        // 不存在相应空间时向上层报告查找失败。
        None => -abi::ENOENT as i32,
    }
}
