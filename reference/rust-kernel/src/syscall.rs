//! 唯一的普通 U ecall 分派：来源由 trap 确认，PC 恰好前进一次。
//! 子系统内部只返回成功值或正 errno，在此统一编码成 a0，避免各自重复 trap 规则。
use crate::{abi, task, trap::TrapFrame};

/// 从已确认为 U ecall 的陷阱现场读取编号和参数，更新 sepc 并把返回值写入 a0。
///
/// # 参数
///
/// - `frame`：U 态 ecall 保存的现场，a7 指定系统调用，参数从 a0 起按该调用的约定读取，可返回的调用将结果写回 a0。
pub fn dispatch(frame: &mut TrapFrame) {
    // RISC-V 调用约定以 x17（a7）传递系统调用编号。
    let number = frame.x[17];
    // 从 x10 起依次取出 a0 到 a4，参数含义由调用号确定。
    let [a0, a1, a2, a3, a4] = frame.x[10..15].try_into().unwrap();
    // 阻塞保存的是这次真实系统调用的内核栈，恢复后继续操作，不能重做 ecall。
    frame.sepc += 4;
    // 保存内部成功值或正 errno，最后在唯一出口编码为用户寄存器值。
    let result = match number {
        // brk 的返回值是当前实际堆顶，可用零请求查询。
        abi::SYS_BRK => Ok(task::with_current_program(|p| p.space.brk(a0))),
        // exit 终止当前任务，不再返回到这条用户指令之后。
        abi::SYS_EXIT => task::exit_current_with_status(a0 as u8 as i32),
        // yield 返回零，实际让出在写回结果之后发生。
        abi::SYS_YIELD => Ok(0),
        // read 从指定描述符向用户缓冲写入数据。
        abi::SYS_READ => crate::spawn::read_stdin(a0, a1, a2),
        // write 从用户缓冲读取字节并经对应描述符输出。
        abi::SYS_WRITE => crate::spawn::write(a0, a1, a2),
        // 有当前用户任务才能把它阻塞到睡眠期限。
        abi::SYS_SLEEP if task::current_id().is_some() => crate::sleep::sleep(frame).map(|_| 0),
        // 四个连续队列调用共用队列分派，取任务身份和用户指针由子系统处理。
        abi::SYS_MQ_CREATE..=abi::SYS_MQ_DESTROY => crate::mq::dispatch(number, a0 as u64, a1),
        // 四个按名文件操作共用 MiniFS 根和用户参数布局。
        abi::SYS_FILE_CREATE..=abi::SYS_FILE_WRITE => {
            crate::minifs_user::dispatch(number, [a0, a1, a2, a3])
        }
        // spawn 需要从现场取多个参数及完成队列号，成功返回子任务 ID。
        abi::SYS_SPAWN => crate::spawn::spawn(frame).map(|id| id as usize),
        // 1033 为显示提交；五个参数描述地址、长度、宽、高和像素格式。
        1033 => crate::display_submit::dispatch([a0, a1, a2, a3, a4]),
        // 1034 为非阻塞输入事件读取，按记录数返回。
        1034 => crate::input::dispatch([a0, a1, a2]),
        // 不支持的调用号报告 ENOSYS，允许程序从 ecall 后继续。
        _ => Err(abi::ENOSYS),
    };
    // x10 是 a0。子系统给出正 errno 时在此取负，并保留其 RV64 寄存器位型。
    frame.x[10] = result.unwrap_or_else(|errno| (-errno as isize) as usize);
    // 主动 yield 和输入轮询完成后切换任务，防止轮询者独占 CPU。
    if matches!(number, abi::SYS_YIELD | 1034) {
        task::yield_current();
    }
}
