#![no_std]
#![cfg_attr(feature = "install-oom-handler", feature(alloc_error_handler))]
#![deny(unsafe_op_in_unsafe_fn)]

//! Rust 内核的固定堆。启动时已经准备好 16 MiB，在 `oslab_main` 里就可以分配。
//!
//! 启用 `install-global` 时，`Box` 和 `Vec` 都从这块堆取内存。
//! 想在分配失败后继续运行，可以调用 [`fallible_allocate`]，
//! 用完后把原指针和同一个 [`Layout`] 交给 [`deallocate`]。
//!
//! C 实现在 `core/heap.c`。从 `oslab_heap_alloc` 中申请 13 字节的例子，
//! 可以看出块头和对齐填充还要占用多少空间。

use core::alloc::{GlobalAlloc, Layout};
use core::fmt;
use core::ptr::NonNull;

#[allow(dead_code)]
mod contract {
    include!("../bindings.rs");
}

pub use contract::{HEAP_RESERVED_BYTES, KERNEL_HEAP_DEFAULT_ALIGNMENT, KERNEL_HEAP_MAX_ALIGNMENT};

/// 将 [`GlobalAlloc`] 的请求交给同一个 C 分配器。
#[derive(Clone, Copy, Debug, Default)]
pub struct OslabGlobalAllocator;

/// 一次失败的内核分配。先看是否要求了超过一页的对齐，再核对大小。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct KernelAllocError {
    /// 请求的字节数。
    pub size: usize,
    /// `Layout` 原来要求的对齐。
    pub requested_alignment: usize,
    /// 用 16 作下限后得到的对齐值。
    pub effective_alignment: usize,
}

impl fmt::Display for KernelAllocError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            formatter,
            "kernel allocator exhausted: size={} requested_alignment={} effective_alignment={}",
            self.size, self.requested_alignment, self.effective_alignment
        )
    }
}

impl OslabGlobalAllocator {
    #[inline]
    fn effective_alignment(layout: Layout) -> Option<usize> {
        // Layout 已保证对齐是 2 的幂。C 堆切块时至少需要 16 字节对齐。
        let alignment = layout.align().max(KERNEL_HEAP_DEFAULT_ALIGNMENT);
        (alignment <= KERNEL_HEAP_MAX_ALIGNMENT).then_some(alignment)
    }

    #[inline]
    fn allocate(self, layout: Layout) -> *mut u8 {
        let Some(alignment) = Self::effective_alignment(layout) else {
            return core::ptr::null_mut();
        };
        // 已核对对齐。C 堆只会返回独占区域的首地址或空指针。
        unsafe { contract::oslab_heap_alloc(layout.size(), alignment) }
    }
}

// 在课程的单 hart 上，C 分配器修改链表时先保存并关闭 SIE，离开时再恢复。
// 因此时钟中断不会重入链表操作。返回的空间一直归调用者所有，直到 dealloc。
unsafe impl GlobalAlloc for OslabGlobalAllocator {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        self.allocate(layout)
    }

    unsafe fn dealloc(&self, pointer: *mut u8, _layout: Layout) {
        // GlobalAlloc 要求传回仍在使用的原指针。块头里记录了实际大小。
        unsafe { contract::oslab_heap_free(pointer) };
    }
}

/// 启用 `install-global` 时，Rust 的全局分配请求都交给它。
#[cfg_attr(feature = "install-global", global_allocator)]
pub static OSLAB_GLOBAL_ALLOCATOR: OslabGlobalAllocator = OslabGlobalAllocator;

/// 申请未初始化的内存。大小为 0、对齐超过 4096 或空间不足时返回错误。
/// 成功后由调用者负责初始化，并在用完后调用 [`deallocate`]。
pub fn fallible_allocate(layout: Layout) -> Result<NonNull<u8>, KernelAllocError> {
    let effective_alignment = layout.align().max(KERNEL_HEAP_DEFAULT_ALIGNMENT);
    NonNull::new(OSLAB_GLOBAL_ALLOCATOR.allocate(layout)).ok_or(KernelAllocError {
        size: layout.size(),
        requested_alignment: layout.align(),
        effective_alignment,
    })
}

/// 释放 [`fallible_allocate`] 返回的整块内存。
///
/// # Safety
/// 传回分配时得到的原指针和相同的 `layout`。每块只能归还一次，
/// 调用后也不能再通过其他指针访问这块内存。
pub unsafe fn deallocate(pointer: NonNull<u8>, layout: Layout) {
    unsafe { GlobalAlloc::dealloc(&OSLAB_GLOBAL_ALLOCATOR, pointer.as_ptr(), layout) };
}

/// 返回堆区总字节数。刚分配过一个对象，这个值仍然是 16 MiB。
pub fn usable_bytes() -> usize {
    // C 实现只读堆边界，临界区结束时恢复原来的 SIE。
    unsafe { contract::oslab_heap_usable_bytes() }
}

/// 遇到无法恢复的分配错误时，把请求大小和对齐要求交给 panic 处理函数。
pub fn handle_infallible_oom(layout: Layout) -> ! {
    panic!(
        "oslab-kernel-allocator-oom: size={} alignment={}",
        layout.size(),
        layout.align().max(KERNEL_HEAP_DEFAULT_ALIGNMENT)
    )
}

#[cfg(feature = "install-oom-handler")]
#[alloc_error_handler]
fn oslab_alloc_error_handler(layout: Layout) -> ! {
    handle_infallible_oom(layout)
}
