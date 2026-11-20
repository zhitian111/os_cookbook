// Rust 侧与 core/heap.h 相对应的声明。启动汇编在进入 oslab_main 之前调用初始化函数。

/// 块边界默认按 16 字节对齐。
pub const KERNEL_HEAP_DEFAULT_ALIGNMENT: usize = 16;
/// 支持的最大对齐为一页。
pub const KERNEL_HEAP_MAX_ALIGNMENT: usize = 4096;
/// 链接脚本为内核堆保留 16 MiB。
pub const HEAP_RESERVED_BYTES: usize = 16 * 1024 * 1024;

unsafe extern "C" {
    /// 重复调用返回 `false`，保留已有分配。
    pub fn oslab_heap_initialize() -> bool;
    /// 申请整块空间。返回空指针表示失败。
    pub fn oslab_heap_alloc(size: usize, alignment: usize) -> *mut u8;
    /// 只归还原指针。C 实现通过指针前的块头找到整个分配区间。
    pub fn oslab_heap_free(pointer: *mut u8);
    /// 堆区总字节数。分配以后读到这个值，数值不会变小。
    pub fn oslab_heap_usable_bytes() -> usize;
}
