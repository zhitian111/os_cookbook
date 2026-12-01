//! 串口一次给出一个字节。先看看是谁在等它，再看交给用户时要写到哪里。

use crate::{abi, runtime::KernelCell, task, user_copy};

struct Input {
    owner: u64,          // 0 表示暂时无人持有标准输入
    generation: u64,     // 每次易主加一，能识别 A → B → A
    pending: Option<u8>, // Some(0) 也是一个字节
}

static INPUT: KernelCell<Input> = KernelCell::new(Input {
    owner: 0,
    generation: 0,
    pending: None,
});

pub(crate) fn owns_stdin(id: u64) -> bool {
    INPUT.with(|input| input.owner == id)
}

/// 唤醒旧读者，让它有机会把那一次 read 结束掉。没换人就让它继续等。
pub(crate) fn change_stdin_owner(id: u64) {
    let previous = INPUT.with(|input| {
        let previous = input.owner;
        if previous == id {
            return None;
        }
        input.owner = id;
        input.generation = input.generation.wrapping_add(1);
        Some(previous)
    });
    if let Some(old) = previous.filter(|old| *old != 0) {
        task::wake_input(old);
    }
}

pub fn set_stdin_owner(id: u64) -> Result<(), i64> {
    if id != 0 && !task::is_live(id) {
        return Err(abi::ENOENT);
    }
    change_stdin_owner(id);
    Ok(())
}

/// 时钟中断替读者暂存一个字节。只唤醒任务，把写用户内存的工作留给 read_stdin。
pub fn poll_stdin() -> bool {
    if !task::has_input_waiters() {
        return false;
    }
    let reader = INPUT.with(|input| {
        if input.pending.is_none() {
            input.pending = crate::uart::try_get();
        }
        input.pending.map(|_| input.owner)
    });
    reader.is_some_and(task::wake_input)
}

/// 成功读到一个字节就可以返回。先查整个目的区，哪怕只有最后一页不可写也不要取走按键。
pub fn read_stdin(fd: usize, address: usize, count: usize) -> Result<usize, i64> {
    if fd != 0 {
        return Err(abi::EBADF);
    }
    let id = task::current_id().ok_or(abi::EPERM)?;
    let (owner, generation) = INPUT.with(|input| (input.owner, input.generation));
    if owner != id {
        return Err(abi::EBADF);
    }
    if count == 0 {
        return Ok(0);
    }
    loop {
        task::with_current_space(|space| {
            user_copy::validate(space, address, count, user_copy::Direction::WriteToUser)
        })
        .map_err(user_copy::Error::errno)?;
        let pending = INPUT.with(|input| input.pending.take());
        if let Some(byte) = pending.or_else(crate::uart::try_get) {
            task::with_current_space(|space| {
                user_copy::copy_out(space, address, &[byte]).expect("刚检查过的地址应当可写")
            });
            return Ok(1);
        }

        // 到这里始终关着中断。先登记等待再换栈，期间没有借用 INPUT 或任务表。
        task::block_input();
        if INPUT.with(|input| input.generation) != generation {
            return Err(abi::EBADF);
        }
    }
}

/// 输入和输出的区别在于，写串口要送完全部字节。用 128 字节的数组分批中转。
pub fn write(fd: usize, address: usize, count: usize) -> Result<usize, i64> {
    if fd != 1 && fd != 2 {
        return Err(abi::EBADF);
    }
    task::with_current_space(|space| {
        user_copy::validate(space, address, count, user_copy::Direction::ReadFromUser)
            .map_err(user_copy::Error::errno)?;
        let mut bytes = [0; 128];
        let mut done = 0;
        while done < count {
            let n = (count - done).min(bytes.len());
            user_copy::copy_in(space, address + done, &mut bytes[..n])
                .map_err(user_copy::Error::errno)?;
            crate::uart::write(&bytes[..n]);
            done += n;
        }
        Ok(count)
    })
}

/// 先查通知还在不在，再让当前任务交出前台。稍后投递完成记录时父任务就能读输入了。
pub fn on_task_exit(id: u64) {
    if owns_stdin(id) {
        change_stdin_owner(crate::mq::foreground_parent(id).unwrap_or(0));
    }
}

/// 父任务撤销通知，子任务仍可继续运行。只有前台还在孩子手里时才需要收回它。
pub fn completion_cancelled(owner: u64, child: u64) {
    if owns_stdin(child) && task::is_live(owner) {
        change_stdin_owner(owner);
    }
}
