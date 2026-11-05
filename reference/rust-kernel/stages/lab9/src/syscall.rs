//! 用户ecall的唯一入口。当前只支持堆、退出、yield、输入输出和sleep。
use crate::{abi, task, trap::TrapFrame};
/// 从已确认为 U ecall 的陷阱现场读取编号和参数，更新 sepc 并把返回值写入 a0。
///
/// # 参数
///
/// - `frame`：U 态 ecall 保存的现场，a7 指定系统调用，参数从 a0 起按该调用的约定读取，可返回的调用将结果写回 a0。
pub fn dispatch(frame: &mut TrapFrame) {
    // RISC-V 调用约定以 x17（a7）传递系统调用编号。
    let number = frame.x[17];
    // 当前阶段只取前三个参数寄存器 a0、a1、a2。
    let [a0, a1, a2]: [usize; 3] = frame.x[10..13].try_into().unwrap();
    // ecall 固定为一条四字节指令，正常返回应继续执行它之后的指令。
    frame.sepc += 4;
    // 在本阶段支持的分支之间分派，并保留唯一一次 sepc 推进。
    let result = match number {
        // brk 的返回值是当前实际堆顶，可用零请求查询。
        abi::SYS_BRK => Ok(task::with_current_program(|p| p.space.brk(a0))),
        // exit 终止当前任务，不再返回到这条用户指令之后。
        abi::SYS_EXIT => task::exit_current_with_status(a0 as u8 as i32),
        // yield 返回零，实际让出在写回结果之后发生。
        abi::SYS_YIELD => Ok(0),
        // read 从指定描述符向用户缓冲写入数据。
        abi::SYS_READ => crate::stdio::read_stdin(a0, a1, a2),
        // write 从用户缓冲读取字节并经对应描述符输出。
        abi::SYS_WRITE => crate::stdio::write(a0, a1, a2),
        // 按用户 timespec 安排等待，到期恢复时返回零。
        abi::SYS_SLEEP => crate::sleep::sleep(frame).map(|_| 0),
        // 四个连续队列调用共用队列分派，取任务身份和用户指针由子系统处理。
        abi::SYS_MQ_CREATE..=abi::SYS_MQ_DESTROY => crate::mq::dispatch(number, a0 as u64, a1),
        // 四个按名文件操作共用 MiniFS 根和用户参数布局。
        abi::SYS_FILE_CREATE..=abi::SYS_FILE_WRITE => {
            crate::minifs_user::dispatch(number, [a0, a1, a2, frame.x[13]])
        }
        // 不支持的调用号报告 ENOSYS，允许程序从 ecall 后继续。
        _ => Err(abi::ENOSYS),
    };
    // x10 是 a0。子系统给出正 errno 时在此取负，并保留其 RV64 寄存器位型。
    frame.x[10] = result.unwrap_or_else(|e| (-e as isize) as usize);
    // yield 先写好返回值，再保存现场让给队友。
    if number == abi::SYS_YIELD {
        task::yield_current();
    }
}
