//! 用户指针不直接解引用：先完整检查每页的U/R/W及owner，再逐页借用scratch复制。
//! 后一页缺失/只读时，前一页和目标哨兵都不发生部分修改。
use crate::{
    physical_pages::{self as pages, Owner},
    runtime_space::RuntimeSpace,
    sv39,
};
use core::arch::asm;
/// 区分坏用户地址、区间算术溢出和已验证后才发生的内部故障。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    /// 起点加长度无法用一个机器字表示。
    Overflow,
    /// 虚拟范围、用户权限或页所有者不满足请求。
    Fault,
    /// 临时映射等内部不变量未能维持，无法继续复制。
    Internal,
}
impl Error {
    /// 用户系统调用共用的公开 errno；空间 C API 仍可区分内部复制故障。
    /// 返回系统调用约定的正 errno，向寄存器编码负值由外层负责。
    pub fn errno(self) -> i64 {
        // 用户可区分无效地址和地址运算溢出。
        match self {
            // 范围溢出对应 EOVERFLOW。
            Self::Overflow => crate::abi::EOVERFLOW,
            // 对外把未能访问用户数据的其他故障归为 EFAULT。
            _ => crate::abi::EFAULT,
        }
    }
}
/// 从内核视角描述传送方向，数值直接采用 Sv39 权限位。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Direction {
    /// 内核要从用户读取，叶 PTE 需包含 R（第 1 位，即 2）。
    ReadFromUser = 2,
    /// 内核要写入用户，叶 PTE 需包含 W（第 2 位，即 4）。
    WriteToUser = 4,
}
/// 预检整个用户区间的地址、权限与所有者，不写目的区。
///
/// # 参数
///
/// - `space`：用于解释用户虚拟地址及核验所属物理页的空间。
/// - `ptr`：该地址空间中的用户字节地址，不能直接在 S 态解引用。
/// - `length`：参与本次检查或传送的有效字节数。
/// - `direction`：此次访问需要的读写方向，决定预检权限或中转缓冲的数据流。
pub fn validate(
    space: &RuntimeSpace,
    ptr: usize,
    length: usize,
    direction: Direction,
) -> Result<(), Error> {
    // 空范围不会触及任何页，可直接成功。
    if length == 0 {
        return Ok(());
    }
    // 先用受检加法计算开区间上界，避免回绕落入低地址。
    let end = ptr.checked_add(length).ok_or(Error::Overflow)?;
    // 整个非空区间都必须位于课程用户边界内。
    if ptr < sv39::USER_START || end > sv39::USER_END {
        return Err(Error::Fault);
    }
    // 两个方向直接表达Sv39的R/W检查位；U与owner仍分别完整验证。
    // 把方向换成相应 R/W 掩码，U 与所有者另行检查。
    let required = direction as u8;
    // 清除地址低 12 位得到首个页首，按 4 KiB 检查每个覆盖页。
    for va in ((ptr & !4095)..end).step_by(4096) {
        // 查得实际翻译才可检查属性；空叶或遍历失败都是用户地址故障。
        let t = space
            .lookup_user(va)
            .map_err(|_| Error::Fault)?
            .ok_or(Error::Fault)?;
        // S 专用映射或缺少本次访问方向的权限均不能复制。
        if !t.user || t.permissions.bits() & required == 0 {
            return Err(Error::Fault);
        }
        pages::with_owned(t.physical, Owner::User(space.user), |_| ()).map_err(|e| {
            // 临时窗口占用是内核内部故障，其他页所有权拒绝视为坏用户页。
            if e == pages::Error::ScratchUnavailable {
                Error::Internal
            } else {
                Error::Fault
            }
        })?;
    }
    Ok(())
}
/// 先验证整段再按页调用 action，传入当前片段和相对请求起点的字节偏移。
///
/// # 参数
///
/// - `space`：用于解释用户虚拟地址及核验所属物理页的空间。
/// - `ptr`：该地址空间中的用户字节地址，不能直接在 S 态解引用。
/// - `length`：参与本次检查或传送的有效字节数。
/// - `direction`：此次访问需要的读写方向，决定预检权限或中转缓冲的数据流。
/// - `action`：在临时借用有效期间同步调用的操作；执行结束后交还借用。
fn copy(
    space: &RuntimeSpace,
    ptr: usize,
    length: usize,
    direction: Direction,
    mut action: impl FnMut(&mut [u8], usize),
) -> Result<(), Error> {
    // preflight到copy期间不能切换任务；结束时仅恢复调用者原来的SIE位。
    // 保存关中断前的 sstatus，以便只恢复调用者原先开启的 SIE。
    let old: usize;
    unsafe { asm!("csrrci {}, sstatus, 2", out(reg) old, options(nostack)) };
    // 收集完整复制结果，然后无论成功与否都恢复原中断状态。
    let result = (|| {
        validate(space, ptr, length, direction)?;
        // 已经处理的字节总数，同时给出下一段输出偏移。
        let mut done = 0;
        // 每次最多借用一张物理页，跨页传输须重复翻译。
        while done < length {
            // 预检后同一受保护区间的映射应保持不变，此次查找失败属于内部错误。
            let t = space
                .lookup_user(ptr + done)
                .map_err(|_| Error::Internal)?
                .ok_or(Error::Internal)?;
            // 物理地址低 12 位是本次起点到页首的字节偏移。
            let offset = t.physical & 4095;
            // 单次长度不能越过当前页末，也不能超出请求剩余字节。
            let n = (length - done).min(4096 - offset);
            pages::with_owned(t.physical - offset, Owner::User(space.user), |page| {
                action(&mut page[offset..offset + n], done)
            })
            .map_err(|_| Error::Internal)?;
            done += n;
        }
        Ok(())
    })();
    // 原 SIE（第 1 位）为一才重新开启，避免改变本来关闭中断的调用者状态。
    if old & 2 != 0 {
        unsafe { asm!("csrsi sstatus, 2", options(nostack)) };
    }
    result
}
/// 从空间中的用户地址 ptr 复制到内核 out，长度取输出切片长度。
///
/// # 参数
///
/// - `space`：用于解释用户虚拟地址及核验所属物理页的空间。
/// - `ptr`：该地址空间中的用户字节地址，不能直接在 S 态解引用。
/// - `out`：接收数据的内核目标切片，其长度也决定待验证的用户区间。
pub fn copy_in(space: &RuntimeSpace, ptr: usize, out: &mut [u8]) -> Result<(), Error> {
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
/// 将内核 input 写到空间中的用户地址 ptr，先证明整个范围可写。
///
/// # 参数
///
/// - `space`：用于解释用户虚拟地址及核验所属物理页的空间。
/// - `ptr`：该地址空间中的用户字节地址，不能直接在 S 态解引用。
/// - `input`：要逐页复制到用户空间的内核源字节。
pub fn copy_out(space: &RuntimeSpace, ptr: usize, input: &[u8]) -> Result<(), Error> {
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
