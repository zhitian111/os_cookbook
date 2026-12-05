//! 一个程序运行到结束。退出时记下结果，join 时才把它用过的页归还。

use crate::{elf_loader::LoadedProgram, runtime::KernelCell, sv39::Space};

#[derive(Clone, Copy, Debug)]
pub enum Error {
    Full,
    IdExhausted,
    AlreadyRunning,
    NotJoinable,
    NoRunnable,
}

struct Task {
    id: u64,
    program: LoadedProgram,
    running: bool,
    terminal: Option<(i32, u32)>,
}

struct Slot {
    next_id: u64,
    task: Option<Task>,
}

static SLOT: KernelCell<Slot> = KernelCell::new(Slot {
    next_id: 1,
    task: None,
});

/// 先检查能不能再建任务。没装好 ELF 时，槽还是空的，编号也没有消耗。
pub fn available_id() -> Result<u64, Error> {
    SLOT.with(|slot| {
        if slot.task.is_some() {
            return Err(Error::Full);
        }
        if slot.next_id > i64::MAX as u64 {
            return Err(Error::IdExhausted);
        }
        Ok(slot.next_id)
    })
}

pub fn create_joinable(program: LoadedProgram) -> Result<u64, Error> {
    let id = match available_id() {
        Ok(id) => id,
        Err(e) => {
            program.release().expect("回收未能启动的程序");
            return Err(e);
        }
    };
    SLOT.with(|slot| {
        slot.task = Some(Task {
            id,
            program,
            running: false,
            terminal: None,
        });
        slot.next_id += 1;
    });
    Ok(id)
}

pub fn current_id() -> Option<u64> {
    SLOT.with(|slot| {
        let task = slot.task.as_ref()?;
        task.running.then_some(task.id)
    })
}

/// 可以在退出后、join 前查看程序写下的最后几个字节。拿到结果以后就不能再用这个地址。
pub fn address_space(id: u64) -> Option<*mut core::ffi::c_void> {
    SLOT.with(|slot| {
        let task = slot.task.as_mut().filter(|t| t.id == id)?;
        Some((&raw mut *task.program.space).cast())
    })
}

pub fn with_current_space<T>(action: impl FnOnce(&Space) -> T) -> T {
    SLOT.with(|slot| {
        let task = slot.task.as_ref().expect("用户程序已经装好");
        assert!(task.running);
        action(&task.program.space)
    })
}

/// write 还要进来借用这个槽。进入用户态之前，只带走根地址、入口和栈顶。
pub fn run() -> Result<(), Error> {
    let (root, entry, sp) = SLOT.with(|slot| {
        let task = slot.task.as_mut().ok_or(Error::NoRunnable)?;
        if task.running {
            return Err(Error::AlreadyRunning);
        }
        if task.terminal.is_some() {
            return Err(Error::NoRunnable);
        }
        task.running = true;
        let p = &task.program;
        Ok((p.space.root, p.entry, p.initial_sp))
    })?;

    let mut result = crate::lab_api::OslabUserResult {
        status: 0,
        reason: 0,
    };
    // 任务仍持有根表，result 在内核栈上。执行完毕时已经换回原来的页表。
    let rc = unsafe { crate::user_entry::execute_root(root, entry, sp, &mut result) };
    assert_eq!(rc, 0, "装载好的程序应能进入用户态");

    SLOT.with(|slot| {
        let task = slot.task.as_mut().unwrap();
        task.terminal = Some((result.status as i32, result.reason as u32));
        task.running = false;
    });
    Ok(())
}

/// 也可以在 create 之后立即 join。先核对编号，免得一个旧号码启动了新程序。
pub fn join(id: u64) -> Result<(i32, u32), Error> {
    let finished = SLOT.with(|slot| {
        let task = slot
            .task
            .as_ref()
            .filter(|t| t.id == id)
            .ok_or(Error::NotJoinable)?;
        Ok(task.terminal.is_some())
    })?;
    if !finished {
        run()?;
    }
    let task = SLOT.with(|slot| slot.task.take().unwrap());
    task.program.release().expect("换回内核页表后回收用户空间");

    Ok(task.terminal.unwrap())
}

/// 写串口前先检查整个区间。后半段地址有误时，前半段也不能已经出现在屏幕上。
pub fn write(fd: usize, address: usize, count: usize) -> Result<usize, i64> {
    if fd != 1 && fd != 2 {
        return Err(crate::abi::EBADF);
    }
    with_current_space(|space| {
        crate::user_copy::validate(
            space,
            address,
            count,
            crate::user_copy::Direction::ReadFromUser,
        )
        .map_err(crate::user_copy::Error::errno)?;
        let mut buffer = [0u8; 128];
        let mut done = 0;
        while done < count {
            let n = (count - done).min(buffer.len());
            crate::user_copy::copy_in(space, address + done, &mut buffer[..n])
                .map_err(crate::user_copy::Error::errno)?;
            crate::uart::write(&buffer[..n]);
            done += n;
        }
        Ok(count)
    })
}
