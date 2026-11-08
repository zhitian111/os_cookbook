//! spawn先复制调用者全部参数，私有装载完成后才预留完成队列并发布任务。
//! 失败保留原队列、stdin归属与任务ID；真正exit/trap走同一完成与安全回收路径。
use crate::{abi, elf_loader, task, trap::TrapFrame, user_copy};
use alloc::vec::Vec;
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
/// 从 spawn 的陷阱寄存器受检读取全部参数，得到内核拥有的字符串副本。
///
/// # 参数
///
/// - `frame`：spawn 的 U 态 ecall 现场，寄存器中的地址属于当前父任务的用户空间。
fn arguments(frame: &TrapFrame) -> Result<Vec<Vec<u8>>, i64> {
    // x13 即 a3，给出包括程序名在内的参数总数。
    let argc = frame.x[13];
    // x11 即 a1，给出程序名的字节数。
    let length = frame.x[11];
    // 超过课程公开上限 32 个参数时报告 E2BIG。
    if argc > 32 {
        return Err(abi::E2BIG);
    }
    // 必须提供程序名；仅有程序名时不应再传额外描述符地址。
    if argc == 0 || argc == 1 && frame.x[12] != 0 || length == 0 {
        return Err(abi::EINVAL);
    }
    // 第一个参数还用作 MiniFS 文件名，因此受目录名宽度约束。
    if length > abi::MINIFS_NAME_BYTES as usize {
        return Err(abi::ENAMETOOLONG);
    }
    task::with_current_space(|space| {
        // 内核先复制名字，后续查找与构造 argv 共用这份稳定数据。
        let mut name = alloc::vec![0; length];
        user_copy::copy_in(space, frame.x[10], &mut name).map_err(user_copy::Error::errno)?;
        // MiniFS 文件名只能使用约定的 ASCII 字符。
        if !name.is_ascii() {
            return Err(abi::EINVAL);
        }
        // 先计入程序名和它的 NUL 终止符。
        let mut total = name.len() + 1;
        // argv[0] 固定等于程序名，其余内容按描述符次序追加。
        let mut args = alloc::vec![name];
        // 第一个参数已经处理，因此从下标 1 读取 argc−1 个描述符。
        for index in 1..argc {
            // 公开描述符宽 16 字节，(index−1) 换算为描述符表中的偏移。
            let address = frame.x[12]
                .checked_add((index - 1) * 16)
                .ok_or(abi::EOVERFLOW)?;
            // 先完整读入一项，避免混用不同描述符的指针与长度。
            let mut descriptor = [0; 16];
            user_copy::copy_in(space, address, &mut descriptor).map_err(user_copy::Error::errno)?;
            // 头八字节存用户虚拟地址，按小端解码。
            let pointer = u64::from_le_bytes(descriptor[..8].try_into().unwrap()) as usize;
            // 随后四字节存参数数据长度，不含末尾 NUL。
            let length = u32::from_le_bytes(descriptor[8..12].try_into().unwrap()) as usize;
            // 最后四个保留字节必须为零，以便将来扩展。
            if descriptor[12..].iter().any(|b| *b != 0) {
                return Err(abi::EINVAL);
            }
            // 单个字符串最多 255 字节，允许随后增加一个终止符。
            if length > 255 {
                return Err(abi::ENAMETOOLONG);
            }
            // 用已检查的长度建立参数私有副本。
            let mut bytes = alloc::vec![0; length];
            user_copy::copy_in(space, pointer, &mut bytes).map_err(user_copy::Error::errno)?;
            // 拒绝内嵌 NUL 和非法 UTF-8，使子任务能按同一方式解释内容。
            if bytes.contains(&0) || core::str::from_utf8(&bytes).is_err() {
                return Err(abi::EINVAL);
            }
            total += length + 1;
            args.push(bytes);
        }
        // 所有参数连同各自的结束零最多占 4096 字节。
        if total > 4096 {
            return Err(abi::E2BIG);
        }
        Ok(args)
    })
}
/// 按 MiniFS 名称装载子程序，同时提交完成通知绑定与前台输入归属。
///
/// # 参数
///
/// - `frame`：spawn 的 U 态 ecall 现场，提供程序名、参数描述符和完成队列 ID。
pub(crate) fn spawn(frame: &TrapFrame) -> Result<u64, i64> {
    // 完成队列的所有者取自真实调用任务。
    let owner = task::current_id().ok_or(abi::EPERM)?;
    // 先取得全部参数的私有副本，再准备孩子的地址空间。
    let args = arguments(frame)?;
    // x14 即 a4，给出父任务准备接收完成通知的队列号。
    let queue = frame.x[14] as u64;
    crate::mq::validate_completion(owner, queue)?;
    // 后台调用者无权把前台输入交给新孩子。
    if STDIN_OWNER.load(Ordering::Acquire) != owner {
        return Err(abi::EBUSY);
    }
    crate::minifs_user::with_root(|fs| {
        // 用 argv[0] 查已挂载根，只读借用对应的 ELF 内容。
        let elf = fs
            .lookup(&args[0])
            .map_err(|_| abi::EINVAL)?
            .ok_or(abi::ENOENT)?;
        // 候选编号同时作为页所有者；预检失败时尚未发布任务。
        let user = task::next_id_for_preparation().map_err(|e| {
            // 编号耗尽属于 EOVERFLOW，其余槽或内存不足按资源失败处理。
            if e == task::Error::IdExhausted {
                abi::EOVERFLOW
            } else {
                abi::ENOMEM
            }
        })?;
        // 装载器只需短借字符串切片，实际字节仍由 args 持有。
        let slices: Vec<&[u8]> = args.iter().map(Vec::as_slice).collect();
        // 私有装载全部成功后才有可提交的子任务程序。
        let program = elf_loader::load(elf, &slices, user).map_err(|e| match e {
            // 文件格式不合要求时返回 ENOEXEC。
            elf_loader::Error::Elf(_) => abi::ENOEXEC,
            // 栈参数超过可表示的范围时返回 E2BIG。
            elf_loader::Error::Arguments => abi::E2BIG,
            // 准备程序或发布任务的其他资源失败按 ENOMEM 返回。
            _ => abi::ENOMEM,
        })?;
        // 最后一个可失败步骤。预留成功后只剩不可失败的归属store与任务发布。
        task::create_transaction(program, |child| {
            crate::mq::reserve_completion(owner, queue, child)?;
            STDIN_OWNER.store(child, Ordering::Release);
            Ok(())
        })
        // 发布失败时保留能区分的原始原因。
        .map_err(|e| match e {
            // 完成队列预留失败，使用预留回调给出的 errno。
            task::Error::Commit(errno) => errno,
            // 可用任务编号达到上限，报告 EOVERFLOW。
            task::Error::IdExhausted => abi::EOVERFLOW,
            // 准备程序或发布任务的其他资源失败按 ENOMEM 返回。
            _ => abi::ENOMEM,
        })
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
/// 任务退出时把前台权交回有绑定的父任务，必要时撤销归属。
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
/// 初始shell与后续mgba/cat/rm走相同MiniFS名称查找和ELF装载，不另设嵌入ELF旁路。
/// 按名字查找初始程序、建立任务并运行到调度结束，最后关机。
///
/// # 参数
///
/// - `name`：生产 MiniFS 根中要作为首个前台程序运行的文件名。
pub fn run(name: &str) -> ! {
    // 根回调返回真实创建的任务 ID，用作前台归属和最终状态查询。
    let id = crate::minifs_user::with_root(|fs| {
        // 初始程序与后来 spawn 的孩子使用同一种 MiniFS 文件查找。
        let elf = fs
            .lookup(name.as_bytes())
            .expect("生产名称合法")
            .expect("初始ELF存在");
        // 候选任务 ID 用作地址空间的页所有者。
        let owner = task::next_id_for_preparation().expect("初始任务ID");
        // 把程序名作为初始 argv[0]，私有装载完成才发布任务。
        let program = elf_loader::load(elf, &[name.as_bytes()], owner).expect("初始ELF装载");
        Ok(task::create(program).expect("初始任务发布"))
    })
    .expect("生产根已挂载");
    set_stdin_owner(id).expect("初始前台归属");
    crate::sleep::start_production_preemption();
    crate::uart_write("OSLAB_INITIAL_TASK_READY\n");
    task::run().expect("生产调度");
    crate::time::disable_interrupts();
    crate::time::set_absolute(u64::MAX).expect("停止定时器");
    crate::uart_write("OSLAB_REFERENCE_EXIT status=");
    crate::diagnostic::decimal(task::exit_status(id).unwrap_or(-1).unsigned_abs() as usize);
    crate::uart_write("\n");
    crate::shutdown()
}
