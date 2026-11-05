//! 调度阶段的输入输出：写入先验证完整区间，读不到字节时登记等待。
//! UART轮询先保留字节再唤醒等待者；本单元尚无spawn或消息完成事件。
use crate::{abi, task, trap::TrapFrame, user_copy};
use core::sync::atomic::{AtomicU64, Ordering};
/// 可从标准输入读取字节的前台任务 ID，零表示无人持有。
static STDIN_OWNER: AtomicU64 = AtomicU64::new(0);
// 0为空，byte+1可保存任意字节。先保留再唤醒，避免读者醒来时丢掉输入。
/// 保留唤醒读者所需的一个字节；编码为 byte+1 后零可作空槽哨兵。
static INPUT_BYTE: AtomicU64 = AtomicU64::new(0);
/// 判断 ID 指定的任务是否仍处于就绪、运行或等待状态。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
fn live(id: u64) -> bool {
    matches!(
        task::state_of(id),
        Some(task::TaskState::Runnable | task::TaskState::Running | task::TaskState::Sleeping)
    )
}
/// 设置前台任务，传零解除归属，不存在或已退出的任务不能取得输入。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn set_stdin_owner(id: u64) -> Result<(), i64> {
    // 保留 ID 零允许取消归属，其余 ID 须仍存活。
    if id != 0 && !live(id) {
        return Err(abi::ENOENT);
    }
    STDIN_OWNER.store(id, Ordering::Release);
    Ok(())
}
/// 把用户缓冲按字节送到标准输出或标准错误，成功返回写入字节数。
///
/// # 参数
///
/// - `fd`：用户提供的文件描述符，课程以 0 作为标准输入、1 和 2 作为控制台输出。
/// - `address`：调用任务中的用户缓冲虚拟地址，访问前根据传送方向验证权限。
/// - `count`：用户请求的传输字节数。
pub fn write(fd: usize, address: usize, count: usize) -> Result<usize, i64> {
    // 仅 fd 1 和 2 接到控制台，其他描述符返回 EBADF。
    if fd != 1 && fd != 2 {
        return Err(abi::EBADF);
    }
    task::with_current_space(|space| {
        user_copy::validate(space, address, count, user_copy::Direction::ReadFromUser)
            .map_err(user_copy::Error::errno)?;
        // 用 128 字节内核暂存区分块，限制一次写入的栈空间。
        let mut bytes = [0; 128];
        // done 记录已经完成输出的用户字节数。
        let mut done = 0;
        // 直到全部请求字节均送入 UART 才返回成功。
        while done < count {
            // 本轮长度不能超过剩余输入，也不能超过暂存数组。
            let n = (count - done).min(bytes.len());
            user_copy::copy_in(space, address + done, &mut bytes[..n])
                .map_err(user_copy::Error::errno)?;
            crate::uart::write(&bytes[..n]);
            done += n;
        }
        Ok(count)
    })
}

/// 从前台标准输入短读一个字节；无数据时阻塞且保留原调用。
///
/// # 参数
///
/// - `fd`：用户提供的文件描述符，课程以 0 作为标准输入、1 和 2 作为控制台输出。
/// - `address`：调用任务中的用户缓冲虚拟地址，访问前根据传送方向验证权限。
/// - `count`：用户请求的传输字节数。
pub fn read_stdin(fd: usize, address: usize, count: usize) -> Result<usize, i64> {
    // 读取仅允许 fd 0，其他描述符返回 EBADF。
    if fd != 0 {
        return Err(abi::EBADF);
    }
    // 内核上下文没有用户任务身份，无法提交用户读取。
    let Some(id) = task::current_id() else {
        return Err(abi::EPERM);
    };
    // 前台所有者之外的任务不能消费输入。
    if STDIN_OWNER.load(Ordering::Acquire) != id {
        return Err(abi::EBADF);
    }
    // 零字节请求无需访问缓冲也不消费队列中的字节。
    if count == 0 {
        return Ok(0);
    }
    task::with_current_space(|s| {
        // 即使后面只短读一个字节，也先验证调用者请求的完整范围，失败不消费输入。
        user_copy::validate(s, address, count, user_copy::Direction::WriteToUser)
    })
    .map_err(user_copy::Error::errno)?;
    // 每次从阻塞返回后重新检查保留字节和当前硬件状态。
    loop {
        // 原子取走轮询阶段为等待者保留的编码字节。
        let retained = INPUT_BYTE.swap(0, Ordering::AcqRel);
        // 没有保留值才读硬件；有保留值时减一恢复包括 NUL 的原始字节。
        let byte = if retained == 0 {
            crate::uart::try_get()
        } else {
            Some((retained - 1) as u8)
        };
        // 得到数据后写一个字节并返回 1，否则登记输入等待。
        if let Some(byte) = byte {
            task::with_current_space(|s| {
                user_copy::copy_out(s, address, &[byte]).expect("已验证的stdin目标")
            });
            return Ok(1);
        }
        task::block_input();
    }
}
/// 任务退出时检查是否仍持有前台输入归属，并按该阶段的生命周期规则清理。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn on_task_exit(id: u64) {
    // 只改变退出者自己还持有的前台权，避免覆盖后续设置。
    if STDIN_OWNER.load(Ordering::Acquire) == id {
        STDIN_OWNER.store(
            crate::mq::foreground_parent(id).unwrap_or(0),
            Ordering::Release,
        );
    }
}

/// 有等待者时尝试保留一个新字节并唤醒读者，返回是否发生唤醒。
pub fn poll_stdin() -> bool {
    // 无人等待读取或此前保存的字节尚未领取，都不继续读 UART。
    if !task::has_input_waiters() || INPUT_BYTE.load(Ordering::Acquire) != 0 {
        return false;
    }
    // 硬件没有数据时保留等待状态，下一次时钟事件再轮询。
    let Some(byte) = crate::uart::try_get() else {
        return false;
    };
    INPUT_BYTE.store(u64::from(byte) + 1, Ordering::Release);
    task::wake_input()
}
/// 从用户异常现场打印诊断，当前任务按陷阱退出并提供完成原因。
///
/// # 参数
///
/// - `frame`：U 态同步异常的寄存器快照，scause、sepc、stval 用于记录终止原因和故障位置。
pub fn handle_user_exception(frame: &TrapFrame) -> ! {
    assert_eq!(frame.sstatus & 0x100, 0, "S态异常不能伪装为用户退出");
    crate::diagnostic::unsupported_trap(
        frame.scause,
        frame.sepc,
        frame.stval,
        frame.sstatus,
        "terminate_task",
    );
    // 有当前任务才可以把异常报告给其父任务或 join 方。
    if let Some(id) = task::current_id() {
        // 若故障来自前台孩子，输出归属即将归还的诊断信息。
        if STDIN_OWNER.load(Ordering::Acquire) == id {
            crate::uart_write("OSLAB_FOREGROUND_CHILD_EXCEPTION cause=2 owner_return=pending\n");
        }
        // 课程诊断把同步故障状态编码为 128 加原因号的低八位，另用 reason 区分普通退出。
        task::exit_current_with_task_trap(128 + (frame.scause & 255) as i32);
    }
    crate::shutdown()
}

/// 完成关联被取消时，尝试把前台权归还有资格的父任务。
///
/// # 参数
///
/// - `owner`：已取消关联中记下的父任务 ID，用来检查它是否仍能接收前台输入。
/// - `child`：被绑定或正在退出的子任务 ID。
pub fn completion_cancelled(owner: u64, child: u64) {
    // 孩子仍持有前台且父任务活着时才执行归还。
    if STDIN_OWNER.load(Ordering::Acquire) == child && live(owner) {
        STDIN_OWNER.store(owner, Ordering::Release);
    }
}
