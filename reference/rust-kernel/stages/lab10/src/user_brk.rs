//! 记录精确到字节的堆尾。跨过页边界时，才需要向页池申请或归还页。

use crate::{abi, elf_validate::Image, memory_api, physical_pages as pages};
use crate::sv39::{self, Permissions, Space};

const PAGE: usize = pages::PAGE_SIZE;
const MAX_BREAK: usize = abi::BRK_MAXIMUM as usize;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct UserHeap {
    initial: usize,
    current: usize,
}

impl UserHeap {
    pub(crate) fn from_start(initial: usize) -> Option<Self> {
        (initial >= sv39::USER_START && initial <= MAX_BREAK && initial % PAGE == 0).then_some(
            Self {
                initial,
                current: initial,
            },
        )
    }

    /// ELF 中的段按地址递增。最后一段占用的整页范围刚好给出堆的起点。
    pub fn from_image(image: &Image) -> Option<Self> {
        Self::from_start(image.loads.last()?.page_end)
    }

    fn release_range(space: &mut Space, start: usize, end: usize) {
        let owner = space.owner();
        for address in (start..end).step_by(PAGE) {
            let frame = space.unmap_user_page(address).expect("堆页没有用户映射");
            pages::release(frame, owner).expect("要归还的物理页不属于本空间");
        }
    }

    /// 失败时仍返回原来的地址，不能把错误码当作新地址。
    pub fn change(&mut self, space: &mut Space, requested: usize) -> usize {
        let old = self.current;
        if requested == 0 || requested == old {
            return old;
        }
        if requested < self.initial || requested > MAX_BREAK {
            return old;
        }

        // 堆尾仍在原来那张页里时，两个上界相等，后面只改 current。
        let old_end = old.div_ceil(PAGE) * PAGE;
        let new_end = requested.div_ceil(PAGE) * PAGE;
        if new_end > old_end {
            if space
                .map_user_range_atomic(
                    old_end,
                    (new_end - old_end) / PAGE,
                    Permissions::READ_WRITE,
                )
                .is_err()
            {
                return old;
            }
        } else if new_end < old_end {
            Self::release_range(space, new_end, old_end);
        }
        self.current = requested;
        requested
    }
}

/// 设置这个空间的最低堆尾。再次初始化保留原有记录。
///
/// # Safety
/// 非空句柄须指向有效的 Space。调用期间不能通过别处访问它。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_brk_init(
    handle: *mut core::ffi::c_void,
    initial: u64,
) -> i32 {
    unsafe {
        memory_api::apply(handle, |object| {
            if object.heap.is_some() {
                return Err(-17);
            }
            object.heap = Some(UserHeap::from_start(initial as usize).ok_or(-22)?);
            Ok(())
        })
    }
}

/// 传 0 查询堆尾。没有建立堆时返回 0。
///
/// # Safety
/// 非空句柄须指向有效的 Space。调用期间不能通过别处访问它。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_brk(handle: *mut core::ffi::c_void, requested: u64) -> u64 {
    unsafe { memory_api::with_space_mut(handle, |object| object.brk(requested as usize) as u64) }
        .unwrap_or(0)
}
