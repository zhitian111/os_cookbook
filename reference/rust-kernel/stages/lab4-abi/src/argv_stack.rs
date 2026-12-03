//! 先在内核堆里拼好参数帧。写入指针表的地址都属于用户，不能指向这个 Vec。

use crate::abi;
use alloc::{vec, vec::Vec};

pub const STACK_TOP: usize = abi::USER_STACK_TOP as usize;
pub const STACK_LOW: usize = STACK_TOP - abi::USER_STACK_SIZE as usize;

pub struct Frame {
    pub sp: usize,
    pub(crate) bytes: Vec<u8>,
}

pub fn valid_argument(bytes: &[u8]) -> bool {
    !bytes.contains(&0) && core::str::from_utf8(bytes).is_ok()
}

impl Frame {
    /// 计算用户地址时从栈顶往下走，访问临时副本时要减去 sp。
    pub fn prepare(args: &[&[u8]]) -> Result<Self, ()> {
        if args.len() > abi::USER_ARGC_MAX as usize {
            return Err(());
        }
        let mut total = 0;
        for arg in args {
            if arg.len() > abi::USER_ARG_BYTES_MAX as usize || !valid_argument(arg) {
                return Err(());
            }
            total += arg.len() + 1;
        }
        if total > abi::USER_ARG_TOTAL_BYTES_MAX as usize {
            return Err(());
        }

        // 三个额外的字分别放 argc、argv 的结束指针和空 envp 的结束指针。
        let sp = (STACK_TOP - total - (args.len() + 3) * 8) & !15;
        if STACK_TOP - sp > abi::SPAWN_MAXIMUM_INITIAL_FRAME_BYTES as usize {
            return Err(());
        }
        let mut bytes = vec![0; STACK_TOP - sp];
        bytes[..8].copy_from_slice(&(args.len() as u64).to_le_bytes());

        // 第 i 个字符串从高地址向下放。对应的指针始终写在第 i+1 个字。
        let mut cursor = STACK_TOP;
        for (i, arg) in args.iter().enumerate().rev() {
            cursor -= arg.len() + 1;
            let start = cursor - sp;
            bytes[start..start + arg.len()].copy_from_slice(arg);
            let pointer = (i + 1) * 8;
            bytes[pointer..pointer + 8].copy_from_slice(&(cursor as u64).to_le_bytes());
        }
        Ok(Self { sp, bytes })
    }
}
