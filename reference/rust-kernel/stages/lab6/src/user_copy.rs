//! 先检查整个用户缓冲区，再分段复制。内核始终用高半区映射读写物理页。

use crate::{physical_pages as pages, sv39::{self, Space}};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    Overflow,
    Fault,
    Internal,
}
impl Error {
    pub fn errno(self) -> i64 {
        match self {
            Self::Overflow => crate::abi::EOVERFLOW,
            _ => crate::abi::EFAULT,
        }
    }
}

/// 数值直接对应 PTE 的 R 和 W 位。读写方向从用户页一侧看。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Direction {
    ReadFromUser = 2,
    WriteToUser = 4,
}

/// 不接触数据。确认范围不回绕，每一页都属于这个空间，而且都允许这次访问。
pub fn validate(
    space: &Space,
    ptr: usize,
    length: usize,
    direction: Direction,
) -> Result<(), Error> {
    if length == 0 {
        return Ok(());
    }
    let end = ptr.checked_add(length).ok_or(Error::Overflow)?;
    if ptr < sv39::USER_START || end > sv39::USER_END {
        return Err(Error::Fault);
    }

    // U 只说明用户能访问这张页。要往里写，还得看 W 位。
    let required = direction as u8;
    for va in ((ptr & !4095)..end).step_by(pages::PAGE_SIZE) {
        let t = space
            .lookup_user(va)
            .map_err(|_| Error::Fault)?
            .ok_or(Error::Fault)?;
        if !t.user || t.permissions.bits() & required == 0 {
            return Err(Error::Fault);
        }
        pages::check_owner(t.physical, space.owner()).map_err(|_| Error::Fault)?;
    }
    Ok(())
}

fn copy(
    space: &Space,
    ptr: usize,
    length: usize,
    direction: Direction,
    mut action: impl FnMut(&mut [u8], usize),
) -> Result<(), Error> {
    // 单核上一直留在这次内核调用里。时钟处理函数不会修改当前空间的映射。
    validate(space, ptr, length, direction)?;
    let mut done = 0;
    while done < length {
        let t = space
            .lookup_user(ptr + done)
            .map_err(|_| Error::Internal)?
            .ok_or(Error::Internal)?;

        // 从 0x20ffe 复制四个字节，第一轮只能复制两个，余下的要重新查表。
        let offset = t.physical % pages::PAGE_SIZE;
        let n = (length - done).min(pages::PAGE_SIZE - offset);
        pages::with_owned(t.physical - offset, space.owner(), |page| {
            action(&mut page[offset..offset + n], done)
        })
        .map_err(|_| Error::Internal)?;
        done += n;
    }
    Ok(())
}

/// 读用户页，写入内核的 out。
pub fn copy_in(space: &Space, ptr: usize, out: &mut [u8]) -> Result<(), Error> {
    copy(
        space,
        ptr,
        out.len(),
        Direction::ReadFromUser,
        |page, offset| {
            out[offset..offset + page.len()].copy_from_slice(page);
        },
    )
}

/// 读内核的 input，写进用户页。
pub fn copy_out(space: &Space, ptr: usize, input: &[u8]) -> Result<(), Error> {
    copy(
        space,
        ptr,
        input.len(),
        Direction::WriteToUser,
        |page, offset| {
            page.copy_from_slice(&input[offset..offset + page.len()]);
        },
    )
}
