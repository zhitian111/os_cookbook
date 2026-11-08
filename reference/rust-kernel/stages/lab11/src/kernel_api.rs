//! 正常任务与队列的C ABI。类型只表达字节输入、任务ID与终态，
//! 不携带评分事件、私有上下文、调度状态或学生需要填的观察字段。
use crate::{abi, elf_loader, mq, task};
// 任务表容量/ID耗尽与事务提交错误保持各自正常错误语义，不能统称坏ELF。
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
        // 发布回调拒绝提交时保留它给出的具体 errno。
        task::Error::Commit(e) => -(e as i32),
        // 其他调度状态冲突使用 EBUSY。
        _ => -abi::EBUSY as i32,
    }
}
// 无参/带参创建共用唯一装载与提交路径，避免两条路线在OOM或ID错误时行为分叉。
/// 借用调用者的 ELF 并发布可 join 的任务，成功写回 ID。
///
/// # 参数
///
/// - `elf`：内核中供读取的 ELF 镜像起始地址。
/// - `bytes`：elf 指针所指镜像的可读字节总数。
/// - `args`：按用户 argv 次序排列的参数字节切片，调用期间借用。
/// - `out`：成功时写入已发布任务号的可写 u64。
///
/// # Safety
/// elf 必须覆盖 bytes 字节，out 必须能接收一个 u64。
unsafe fn create(elf: *const u8, bytes: u64, args: &[&[u8]], out: *mut u64) -> i32 {
    // 没有 ID 输出槽时还不能发布任务。
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe { out.write(0) };
    // 原始缓冲必须可构造 Rust 切片，长度不能超过 isize 上限。
    if elf.is_null() || bytes > isize::MAX as u64 {
        return -abi::EINVAL as i32;
    }
    // 准备阶段按次序取得编号、装载私有空间、发布可回收的任务。
    let result = (|| {
        // 候选任务 ID 同时标识其私有用户页所有者。
        let user = task::next_id_for_preparation().map_err(task_error)?;
        // 仅在内核调用期间借用这段 ELF 内容。
        let file = unsafe { core::slice::from_raw_parts(elf, bytes as usize) };
        // 完整装载后才把私有程序交给任务表。
        let program = elf_loader::load(file, args, user).map_err(load_error)?;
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
    unsafe { create(elf, bytes, &[], out) }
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
/// 将子任务的完成事件绑定到所有者持有的队列。
///
/// # 参数
///
/// - `owner`：持有目标队列的父任务 ID，调用时必须在任务表中有记录。
/// - `queue`：用于接收子任务终态事件的完整队列 ID。
/// - `child`：被绑定或正在退出的子任务 ID。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_task_bind_completion(owner: u64, queue: u64, child: u64) -> i32 {
    // 完成关联是正常生命周期功能；不能绑定不存在/已终止的child。
    // 所有者必须存在，且孩子尚处于可运行状态，才能预留完成事件。
    if task::state_of(owner).is_none() || task::state_of(child) != Some(task::TaskState::Runnable) {
        return -abi::EINVAL as i32;
    }
    mq::reserve_completion(owner, queue, child).map_or_else(|e| -(e as i32), |_| 0)
}

/// 直接字节参数视图；仅在创建调用期间借用，返回前已复制进真实用户栈。
use crate::lab_api::OslabArgument as Argument;

/// 按 C ABI 的字符串视图列表创建有参数的任务，成功返回 ID。
///
/// # 参数
///
/// - `elf`：内核中供读取的 ELF 镜像起始地址。
/// - `bytes`：elf 指针所指镜像的可读字节总数。
/// - `argc`：参数视图的个数，计入程序名。
/// - `argv`：指向 argc 个内核参数描述符，描述符分别给出字节指针和长度。
/// - `out`：成功时写入已发布任务号的可写 u64。
///
/// # Safety
/// elf 须覆盖 bytes 字节，argv 须覆盖 argc 个对齐的参数描述符；非空参数数据须可读，out 须可写。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_task_create_args(
    elf: *const u8,
    bytes: u64,
    argc: u64,
    argv: *const Argument,
    out: *mut u64,
) -> i32 {
    // 没有可写 ID 槽时拒绝请求。
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe { out.write(0) };
    // 有效参数数介于 1 和 32，输入 ELF 和参数描述符必须可读。
    if elf.is_null() || bytes > isize::MAX as u64 || !(1..=32).contains(&argc) || argv.is_null() {
        return -abi::EINVAL as i32;
    }
    // views 仅包含 argc 个 C 参数视图。
    let views = unsafe { core::slice::from_raw_parts(argv, argc as usize) };
    // 固定 32 槽与 ABI 上限一致，每项先初始化成合法空切片。
    let mut args = [&[][..]; 32];
    // 按原下标转换参数，保留用户声明的次序。
    for (index, view) in views.iter().enumerate() {
        // 单项过长或非空数据缺失地址时拒绝创建。
        if view.length > oslab_abi::SPAWN_MAXIMUM_ARGUMENT_BYTES_EXCLUDING_NUL as u64
            || (view.length != 0 && view.bytes.is_null())
        {
            return -abi::EINVAL as i32;
        }
        // Rust空slice仍要求非NULL，故零长度参数不解引用调用者指针。
        // 空串可直接借用空切片；非空项才需从指针构造视图。
        args[index] = if view.length == 0 {
            &[]
        } else {
            unsafe { core::slice::from_raw_parts(view.bytes, view.length as usize) }
        };
    }
    unsafe { create(elf, bytes, &args[..argc as usize], out) }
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

/// 改变前台输入归属，非零 ID 必须指向存活任务。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_task_set_stdin_owner(id: u64) -> i32 {
    crate::spawn::set_stdin_owner(id).map_or_else(|error| -(error as i32), |_| 0)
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
