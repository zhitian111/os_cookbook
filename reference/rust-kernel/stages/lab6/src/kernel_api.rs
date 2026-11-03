//! 正常任务与队列的C ABI。类型只表达字节输入、任务ID与终态，
//! 不携带评分事件、私有上下文、调度状态或学生需要填的观察字段。
use crate::{abi, elf_loader, task};
// 任务表容量与ID耗尽分别返回对应错误，格式错误仍由装载器报告。
/// 把任务子系统错误转换成 C 接口的负 errno。
///
/// # 参数
///
/// - `error`：来自对应子系统的错误枚举值。
fn task_error(error: task::Error) -> i32 {
    // 根据调度器失败原因区分资源、编号与操作状态。
    match error {
        // 没有可用任务槽，报告 EAGAIN，待释放槽位后可以重试。
        task::Error::Full => -abi::EAGAIN as i32,
        // 单调任务编号无法再用当前 ABI 位宽表示。
        task::Error::IdExhausted => -abi::EOVERFLOW as i32,
        // 其他调度状态冲突使用 EBUSY。
        _ => -abi::EBUSY as i32,
    }
}
// 无参创建先完成私有装载，最后发布完整任务。
/// 借用调用者的 ELF 并发布可 join 的任务，成功写回 ID。
///
/// # 参数
///
/// - `elf`：内核中供读取的 ELF 镜像起始地址。
/// - `bytes`：elf 指针所指镜像的可读字节总数。
/// - `out`：成功时写入已发布任务号的可写 u64。
///
/// # Safety
/// elf 必须覆盖 bytes 字节，out 必须能接收一个 u64。
unsafe fn create(elf: *const u8, bytes: u64, out: *mut u64) -> i32 {
    // 没有 ID 输出槽时还不能发布任务。
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe { out.write(0) };
    // 原始缓冲必须可构造 Rust 切片，长度不能超过 isize 上限。
    if elf.is_null() || bytes > isize::MAX as u64 {
        return -abi::EINVAL as i32;
    }
    // 装载与发布须全部成功，才有可以写入输出位置的任务 ID。
    let result = (|| {
        // 候选任务 ID 同时标识其私有用户页所有者。
        let user = task::next_id_for_preparation().map_err(task_error)?;
        // 仅在内核调用期间借用这段 ELF 内容。
        let file = unsafe { core::slice::from_raw_parts(elf, bytes as usize) };
        // 按本阶段支持的无参约定构造初始用户程序。
        let program = elf_loader::load(file, user).map_err(load_error)?;
        task::create_joinable(program).map_err(task_error)
    })();
    // 输出和错误分开处理，失败时不写入有效 ID。
    match result {
        // 发布已成功，将获得的真实任务 ID 写入调用者存储。
        Ok(id) => {
            unsafe { out.write(id) };
            0
        }
        // 失败沿原错误码返回，调用者不能使用任务 ID。
        Err(e) => e,
    }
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
    unsafe { create(elf, bytes, out) }
}
/// 在 S 态调用者的上下文中运行调度器，直到该轮运行条件结束。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_task_run() -> i32 {
    task::run().map_or_else(task_error, |_| 0)
}
/// S态join等待正常运行及真实回收；结果到达前不返回伪造的成功状态。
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
    // 调度器不认识这个 ID 时，无法登记 join 请求。
    if !task::request_join(id) {
        return -abi::ENOENT as i32;
    }
    // join只等待目标的真实终态/回收；其他存活任务可以继续存在。
    // 每个正常回合后重新检查，不能用run全部结束作为单任务join的条件。
    // 每轮先读终态，未就绪时让调度器继续推进任务。
    loop {
        // 结果已经可取，两个标量从同一次终态记录中交付。
        if let Some((actual, cause)) = task::joined_result(id) {
            unsafe {
                status.write(actual);
                reason.write(cause);
            }
            return 0;
        }
        // 调度步骤失败时将原因交回，避免无限等待一个不会出现的结果。
        if let Err(e) = task::run_once() {
            return task_error(e);
        }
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

/// 让调度器运行一次任务切换，便于观察仍存活的任务。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_task_run_once() -> i32 {
    task::run_once().map_or_else(task_error, |_| 0)
}

// 格式拒绝与真实资源不足分开；不暴露装载器内部首次失败步骤。
/// 把 ELF 装载阶段的错误翻译成 C 接口负 errno。
///
/// # 参数
///
/// - `error`：来自对应子系统的错误枚举值。
fn load_error(error: elf_loader::Error) -> i32 {
    // 不同装载失败对应可区分的公开原因。
    -(match error {
        // 格式不支持时报告 ENOEXEC。
        elf_loader::Error::Elf(_) => abi::ENOEXEC,
        // 分配页耗尽时报告 ENOMEM。
        elf_loader::Error::Memory(crate::sv39::Error::NoPage) => abi::ENOMEM,
        // 向用户地址空间传送数据失败时报告复制故障。
        elf_loader::Error::Copy(_) => abi::EFAULT,
        // 其余装载约束未满足时返回通用错误。
        _ => abi::EINVAL,
    } as i32)
}
