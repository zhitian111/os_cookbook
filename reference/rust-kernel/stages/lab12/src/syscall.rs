//! 用户把调用号留在 a7。回到用户程序时，它要在 a0 里看到结果。

use crate::{abi, task, trap::TrapFrame};

/// 陷阱入口已经确认这是 U 态 ecall。参数和返回值都在这次保存的帧里。
pub fn dispatch(frame: &mut TrapFrame) {
    let number = frame.x[17];
    let [a0, a1, a2, a3, a4] = frame.x[10..15].try_into().unwrap();
    // ecall 占 4 字节。即使调用号未知，返回时也要越过它。
    frame.sepc += 4;
    let result = match number {
        abi::SYS_BRK => Ok(task::with_current_program(|p| p.space.brk(a0))),
        // 任务只保留低八位。实验三直接进入用户态的退出值在 user_entry.rs 里处理。
        abi::SYS_EXIT => task::exit_current_with_status(a0 as u8 as i32),
        abi::SYS_YIELD => Ok(0),
        abi::SYS_READ => crate::stdio::read_stdin(a0, a1, a2),
        abi::SYS_WRITE => crate::stdio::write(a0, a1, a2),
        abi::SYS_SLEEP if task::current_id().is_some() => crate::sleep::sleep(frame).map(|_| 0),
        abi::SYS_MQ_CREATE..=abi::SYS_MQ_DESTROY => crate::mq::dispatch(number, a0 as u64, a1),
        abi::SYS_FILE_CREATE..=abi::SYS_FILE_WRITE => {
            crate::minifs_user::dispatch(number, [a0, a1, a2, a3])
        }
        abi::SYS_SPAWN => crate::spawn::spawn(frame).map(|id| id as usize),
        abi::SYS_DISPLAY_SUBMIT => crate::display_submit::dispatch([a0, a1, a2, a3, a4]),
        abi::SYS_INPUT_READ => crate::input::dispatch([a0, a1, a2]),
        _ => Err(abi::ENOSYS),
    };

    // 内部函数用正的错误号。写入 a0 时取负，成功值保持原样。
    frame.x[10] = result.unwrap_or_else(|errno| (-errno as isize) as usize);
    // 先写好返回值再换栈。等任务恢复，汇编会从这个帧还原 a0。
    if matches!(number, abi::SYS_YIELD | abi::SYS_INPUT_READ) {
        task::yield_current();
    }
}
