//! 先只分给调用者。引入用户页表后，再区分页表页和各个空间的数据页。

use crate::runtime::KernelCell;

const FIRST: usize = 0x8602_3000;
const END: usize = 0x9000_0000;
const PAGE_SIZE: usize = 4096;
const PAGE_COUNT: usize = (END - FIRST) / PAGE_SIZE;

// 这一步只有两种归属。启动时 BSS 已清零，所有页都空闲。
struct Pool {
    used: [bool; PAGE_COUNT],
    next: usize,
}

static POOL: KernelCell<Pool> = KernelCell::new(Pool {
    used: [false; PAGE_COUNT],
    next: 0,
});

/// `pages::map_pool` 给每张普通页保留了 S 态专用的高地址映射。
pub fn kernel_ptr(pa: u64) -> *mut u8 {
    let pa = pa as usize;
    if !(FIRST..END).contains(&pa) || pa % PAGE_SIZE != 0 {
        return core::ptr::null_mut();
    }
    (pa + 0xffff_ffbf_8000_0000) as *mut u8
}

/// 从上次停下的地方继续。绕一圈还没找到就保留输出原值，返回 -12。
///
/// # Safety
/// 单核关中断，页池已映射。非空的 `physical` 必须指向对齐、可写的内核变量。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_page_alloc(physical: *mut u64) -> i32 {
    if physical.is_null() {
        return -22;
    }

    POOL.with(|pool| {
        for _ in 0..PAGE_COUNT {
            let i = pool.next;
            pool.next = (i + 1) % PAGE_COUNT;
            if pool.used[i] {
                continue;
            }

            let pa = (FIRST + i * PAGE_SIZE) as u64;
            let page = kernel_ptr(pa);
            if page.is_null() {
                return -22;
            }
            pool.used[i] = true;

            // 这张页已经归调用者，清空它，再把页首物理地址交出去。
            unsafe {
                page.write_bytes(0, PAGE_SIZE);
                physical.write(pa);
            }
            return 0;
        }
        -12
    })
}

/// 先验证页首地址，再做无符号减法。重复归还不改变记录。
///
/// # Safety
/// 单核关中断。成功归还后，调用者不能再访问这张页。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_page_free(pa: u64) -> i32 {
    let pa = pa as usize;
    if !(FIRST..END).contains(&pa) || pa % PAGE_SIZE != 0 {
        return -22;
    }
    let i = (pa - FIRST) / PAGE_SIZE;
    POOL.with(|pool| {
        if !pool.used[i] {
            return -22;
        }
        pool.used[i] = false;
        0
    })
}
