#![no_std]
#![cfg_attr(feature = "install-oom-handler", feature(alloc_error_handler))]
#![deny(unsafe_op_in_unsafe_fn)]

//! 已提供的 Rust 内核堆适配器：把 [`Layout`] 转换为本地 C FFI 调用。
//! 实际空闲链表、分配与回收在 core/heap.c；本 crate 不再维护第二份堆。
//! 汇编在 oslab_main 前初始化堆。install-global 将适配器安装为 Rust 全局分配器，
//! install-oom-handler 提供不可失败分配的 OOM 处理路径；错误属于内核分配域。

use core::alloc::{GlobalAlloc, Layout};
use core::fmt;
use core::ptr::NonNull;

#[allow(dead_code)]
/// 声明 C 堆接口，所有 Rust 分配入口最终使用同一个固定堆。
mod contract {
    include!("../bindings.rs");
}

pub use contract::{HEAP_RESERVED_BYTES, KERNEL_HEAP_DEFAULT_ALIGNMENT, KERNEL_HEAP_MAX_ALIGNMENT};

/// Rust GlobalAlloc 接口适配器；可支持 alloc 中的 Box、Vec 等容器。
#[derive(Clone, Copy, Debug, Default)]
pub struct OslabGlobalAllocator;

/// 内核分配失败，记录请求大小和对齐要求，便于诊断。
/// 这不是用户系统调用返回值，不会自动转换成用户 ABI 的 errno。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct KernelAllocError {
    /// 请求的有效载荷字节数。
    pub size: usize,
    /// Rust Layout 原始要求的对齐。
    pub requested_alignment: usize,
    /// 至少提升到堆默认对齐后的实际要求。
    pub effective_alignment: usize,
}

impl fmt::Display for KernelAllocError {
    /// 将请求大小、原始与有效对齐值写入诊断信息，可用于区分容量与对齐约束。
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
        // Layout 保证 align 是二次幂；最小取到 16 才能满足空闲节点的切块约束。
        let alignment = layout.align().max(KERNEL_HEAP_DEFAULT_ALIGNMENT);
        (alignment <= KERNEL_HEAP_MAX_ALIGNMENT).then_some(alignment)
    }

    #[inline]
    fn allocate(self, layout: Layout) -> *mut u8 {
        // 大于一页的对齐无法由此接口表示，调用 C 分配器之前即返回空指针。
        let Some(alignment) = Self::effective_alignment(layout) else {
            return core::ptr::null_mut();
        };
        // 安全条件：本地 FFI 与 C 签名一致，已检查对齐为受支持的 2 的幂。
        // C 堆返回独占区域或 null，不覆盖其他活跃分配。
        unsafe { contract::oslab_heap_alloc(layout.size(), alignment) }
    }
}

// 安全条件：固定单 hart 平台上，C 堆保存/关闭/恢复 SIE，使中断不能重入空闲链表。
// 本适配器只传递有效 Layout；这套中断互斥不等同于多 hart 锁。
unsafe impl GlobalAlloc for OslabGlobalAllocator {
    /// 供 Rust 的 GlobalAlloc 使用，按 Layout 的大小和有效对齐委托给固定堆。
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        self.allocate(layout)
    }

    /// 将之前成功分配的载荷交还同一个堆；C 后端从前置头恢复跨度。
    unsafe fn dealloc(&self, pointer: *mut u8, _layout: Layout) {
        // 安全条件：GlobalAlloc 调用方保证指针仍活跃，来自本分配器且 Layout 匹配。
        unsafe { contract::oslab_heap_free(pointer) };
    }
}

/// 工程共用的分配器实例；install-global 特性使它成为全局分配器。
#[cfg_attr(feature = "install-global", global_allocator)]
pub static OSLAB_GLOBAL_ALLOCATOR: OslabGlobalAllocator = OslabGlobalAllocator;

/// 可失败分配：返回 Result，让调用者自己处理 OOM，不进入终止性的分配错误路径。
pub fn fallible_allocate(layout: Layout) -> Result<NonNull<u8>, KernelAllocError> {
    // effective_alignment 保留失败请求实际需要的对齐值，便于调用者诊断。
    let effective_alignment = layout.align().max(KERNEL_HEAP_DEFAULT_ALIGNMENT);
    NonNull::new(OSLAB_GLOBAL_ALLOCATOR.allocate(layout)).ok_or(KernelAllocError {
        size: layout.size(),
        requested_alignment: layout.align(),
        effective_alignment,
    })
}

/// 释放 [`fallible_allocate`] 返回的活跃分配。
///
/// # Safety
/// 指针必须来自本适配器、尚未释放，layout 必须与分配时一致。
/// 内部指针和重复释放不满足调用条件。
pub unsafe fn deallocate(pointer: NonNull<u8>, layout: Layout) {
    // 安全条件：调用者保证来源和活跃性，满足 GlobalAlloc::dealloc 的要求。
    unsafe { GlobalAlloc::dealloc(&OSLAB_GLOBAL_ALLOCATOR, pointer.as_ptr(), layout) };
}

/// 返回链接脚本选择的可用堆总容量；不会报告当前剩余空闲容量。
pub fn usable_bytes() -> usize {
    // 安全条件：查询没有指针参数，C 堆会恢复调用者原来的 SIE。
    unsafe { contract::oslab_heap_usable_bytes() }
}

/// Box 等不可失败分配发生 OOM 时，携带大小和对齐信息触发 panic 并进入内核终止路径。
/// 当前工程的 panic handler 只等待；UART 实现后可添加诊断输出。
/// 此处不会伪造一个用户系统调用错误；可恢复业务应使用可失败分配接口。
pub fn handle_infallible_oom(layout: Layout) -> ! {
    panic!(
        "oslab-kernel-allocator-oom: size={} alignment={}",
        layout.size(),
        layout.align().max(KERNEL_HEAP_DEFAULT_ALIGNMENT)
    )
}

#[cfg(feature = "install-oom-handler")]
#[alloc_error_handler]
/// 不可失败的全局分配耗尽时，由 Rust 运行时把原 Layout 交给此终止路径。
fn oslab_alloc_error_handler(layout: Layout) -> ! {
    handle_infallible_oom(layout)
}
