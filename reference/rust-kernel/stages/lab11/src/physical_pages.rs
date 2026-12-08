//! 页池里每张页占一格。None 表示空闲，Some 记下谁可以使用或归还这张页。

use crate::runtime::KernelCell;

pub const FIRST: usize = 0x8602_3000;
pub const END: usize = 0x9000_0000;
pub const PAGE_SIZE: usize = 4096;
pub const PAGE_COUNT: usize = (END - FIRST) / PAGE_SIZE;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Owner {
    Kernel,
    PageTable,
    User(u32), // 所属空间的根页号。
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    Unaligned,
    OutsideInventory,
    NotOwned,
}

struct Pool {
    owners: [Option<Owner>; PAGE_COUNT],
    next: usize,
}

static POOL: KernelCell<Pool> = KernelCell::new(Pool {
    owners: [None; PAGE_COUNT],
    next: 0,
});

fn index(pa: usize) -> Result<usize, Error> {
    if pa % PAGE_SIZE != 0 {
        return Err(Error::Unaligned);
    }
    if !(FIRST..END).contains(&pa) {
        return Err(Error::OutsideInventory);
    }
    Ok((pa - FIRST) / PAGE_SIZE)
}

/// 沿用 `pages::map_pool` 建立的常驻映射。取到地址后还要查页归谁。
pub fn kernel_ptr(pa: u64) -> *mut u8 {
    let pa = pa as usize;
    if index(pa).is_err() {
        return core::ptr::null_mut();
    }
    (pa + 0xffff_ffbf_8000_0000) as *mut u8
}

/// 最多找一圈。全部用完时返回 `Ok(None)`，输出物理地址的责任留给外层的 C 接口。
pub fn allocate(owner: Owner) -> Result<Option<usize>, Error> {
    POOL.with(|pool| {
        for _ in 0..PAGE_COUNT {
            let i = pool.next;
            pool.next = (i + 1) % PAGE_COUNT;
            if pool.owners[i].is_some() {
                continue;
            }

            let pa = FIRST + i * PAGE_SIZE;
            pool.owners[i] = Some(owner);
            // 所有根共享高半区的 S 态映射。这张页刚分给我们，还没有别人在使用。
            unsafe { kernel_ptr(pa as u64).write_bytes(0, PAGE_SIZE) };
            return Ok(Some(pa));
        }
        Ok(None)
    })
}

/// 下一次分配先试刚还回来的这一页。
pub fn release(pa: usize, owner: Owner) -> Result<(), Error> {
    let i = index(pa)?;
    POOL.with(|pool| {
        if pool.owners[i] != Some(owner) {
            return Err(Error::NotOwned);
        }
        pool.owners[i] = None;
        pool.next = i;
        Ok(())
    })
}

/// 检查整段用户地址时只查归属，不需要先借走页面。
pub fn check_owner(pa: usize, owner: Owner) -> Result<(), Error> {
    let i = index(pa)?;
    POOL.with(|pool| {
        if pool.owners[i] != Some(owner) {
            return Err(Error::NotOwned);
        }
        Ok(())
    })
}

/// 只借出页表页或用户页。闭包返回前不再进页池、不切换任务。
pub fn with_owned<T>(
    pa: usize,
    owner: Owner,
    action: impl FnOnce(&mut [u8; PAGE_SIZE]) -> T,
) -> Result<T, Error> {
    let i = index(pa)?;
    POOL.with(|pool| {
        if !matches!(owner, Owner::PageTable | Owner::User(_)) || pool.owners[i] != Some(owner) {
            return Err(Error::NotOwned);
        }
        // KernelCell 保证这期间不能再从同一张表借出物理页。
        let page = kernel_ptr(pa as u64).cast::<[u8; PAGE_SIZE]>();
        Ok(action(unsafe { &mut *page }))
    })
}

/// 只改归属。若先归还再分配，清零时就会抹掉刚写入的指令。
pub(crate) fn transfer(pa: usize, from: Owner, to: Owner) -> Result<(), Error> {
    let i = index(pa)?;
    POOL.with(|pool| {
        if pool.owners[i] != Some(from) {
            return Err(Error::NotOwned);
        }
        pool.owners[i] = Some(to);
        Ok(())
    })
}

/// # Safety
/// 非空的 out 必须可写入一个对齐的 u64。失败时保留原值。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_page_alloc(out: *mut u64) -> i32 {
    if out.is_null() {
        return -22;
    }
    match allocate(Owner::Kernel) {
        Ok(Some(pa)) => {
            unsafe { out.write(pa as u64) };
            0
        }
        Ok(None) => -12,
        Err(_) => -5,
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn oslab_page_free(pa: u64) -> i32 {
    release(pa as usize, Owner::Kernel).map_or(-22, |_| 0)
}
