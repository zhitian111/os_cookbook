//! 用 cat notes 对照寄存器。a0 和 a1 描述文件名 cat，a2 指向 notes 的描述符，
//! a3 是参数总数 2。孩子运行前还要把它的退出结果预约到 a4 指定的队列里。

use crate::{abi, elf_loader, mq, minifs_user, stdio, task, trap::TrapFrame, user_copy};
use alloc::vec::Vec;

/// 先在父任务的页表里读参数。函数返回后，args 里的每个字节都由内核持有。
fn arguments(frame: &TrapFrame) -> Result<Vec<Vec<u8>>, i64> {
    let argc = frame.x[13];
    let length = frame.x[11];
    if argc > abi::USER_ARGC_MAX as usize {
        return Err(abi::E2BIG);
    }
    if argc == 0 || argc == 1 && frame.x[12] != 0 || length == 0 {
        return Err(abi::EINVAL);
    }
    if length > abi::MINIFS_NAME_BYTES as usize {
        return Err(abi::ENAMETOOLONG);
    }
    task::with_current_space(|space| {
        let mut name = alloc::vec![0; length];
        user_copy::copy_in(space, frame.x[10], &mut name).map_err(user_copy::Error::errno)?;
        if !name.is_ascii() {
            return Err(abi::EINVAL);
        }

        // 实际写栈时才补 NUL。检查总长时就得把每一个 NUL 计入 4096 字节。
        let mut total = name.len() + 1;
        let mut args = alloc::vec![name];
        for index in 1..argc {
            // argv[0] 就是文件名。余下的参数各用 16 字节，依次是地址、长度和保留字段。
            let address = frame.x[12]
                .checked_add((index - 1) * 16)
                .ok_or(abi::EOVERFLOW)?;
            let mut descriptor = [0; 16];
            user_copy::copy_in(space, address, &mut descriptor)
                .map_err(user_copy::Error::errno)?;
            let pointer = u64::from_le_bytes(descriptor[..8].try_into().unwrap()) as usize;
            let length = u32::from_le_bytes(descriptor[8..12].try_into().unwrap()) as usize;
            if descriptor[12..].iter().any(|b| *b != 0) {
                return Err(abi::EINVAL);
            }
            if length > abi::USER_ARG_BYTES_MAX as usize {
                return Err(abi::ENAMETOOLONG);
            }
            if total + length + 1 > abi::USER_ARG_TOTAL_BYTES_MAX as usize {
                return Err(abi::E2BIG);
            }
            let mut bytes = alloc::vec![0; length];
            user_copy::copy_in(space, pointer, &mut bytes).map_err(user_copy::Error::errno)?;
            if !crate::argv_stack::valid_argument(&bytes) {
                return Err(abi::EINVAL);
            }
            total += length + 1;
            args.push(bytes);
        }
        Ok(args)
    })
}

/// 前三步只检查能否启动。等 ELF 装好、参数写好，再决定是否交出前台。
pub(crate) fn spawn(frame: &TrapFrame) -> Result<u64, i64> {
    let owner = task::current_id().ok_or(abi::EPERM)?;
    let args = arguments(frame)?;
    let queue = frame.x[14] as u64;
    mq::validate_completion(owner, queue)?;
    if !stdio::owns_stdin(owner) {
        return Err(abi::EBUSY);
    }
    minifs_user::with_root(|fs| {
        let elf = fs
            .lookup(&args[0])
            .map_err(|_| abi::EINVAL)?
            .ok_or(abi::ENOENT)?;
        task::available_id().map_err(|e| {
            if e == task::Error::IdExhausted {
                abi::EOVERFLOW
            } else {
                abi::ENOMEM
            }
        })?;
        let slices: Vec<&[u8]> = args.iter().map(Vec::as_slice).collect();
        let program = elf_loader::load(elf, &slices).map_err(|e| match e {
            elf_loader::Error::Elf(_) => abi::ENOEXEC,
            elf_loader::Error::Arguments => abi::E2BIG,
            _ => abi::ENOMEM,
        })?;

        // 队列预约失败时，create_transaction 会回收还没入队的程序。
        // 只要预约成功，交出输入和把任务放进就绪队列都不会再失败。
        task::create_transaction(program, |child| {
            mq::reserve_completion(owner, queue, child)?;
            stdio::change_stdin_owner(child);
            Ok(())
        })
        .map_err(|e| match e {
            task::Error::Commit(errno) => errno,
            task::Error::IdExhausted => abi::EOVERFLOW,
            _ => abi::ENOMEM,
        })
    })
}
