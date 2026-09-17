// 固定 RV64 内核堆的本地 FFI；与 core/heap.h 的 C 符号和参数布局相同。
// 启动代码已经调用 initialize；这些函数管理内核小块内存，不是物理页分配器。
/// 分配器切块和布局默认按 16 字节对齐，在 RV64 足以放入空闲块的长度和后继指针。
pub const KERNEL_HEAP_DEFAULT_ALIGNMENT: usize = 16;
/// 课程固定堆接受的最大显式对齐是一页，即 4096 字节。
pub const KERNEL_HEAP_MAX_ALIGNMENT: usize = 4096;
/// 链接布局给固定内核堆保留 16 MiB；实际已映射容量取初始化边界。
pub const HEAP_RESERVED_BYTES: usize = 16 * 1024 * 1024;
unsafe extern "C" {
    // 高位映射和 BSS 就绪后初始化一次；重复调用返回 false，不能用来重置活跃堆。
    /// 在高位映射生效后核对链接边界并建立初始空闲链表。 首次建立成功为 true，重复调用或布局无效为 false。
    pub fn oslab_heap_initialize() -> bool;
    // 返回满足 size/alignment 的独占区域或 null；alignment=0 使用默认值。
    /// 从固定堆取出一块满足对齐要求的独占区域。 大小为零、对齐无效或空间不足返回 NULL，成功返回载荷首址。
    pub fn oslab_heap_alloc(size: usize, alignment: usize) -> *mut u8;
    // 只释放本堆返回且仍活跃的指针；调用方不得传入内部指针或重复释放。
    /// 归还一整块此前成功取得的载荷，与地址连续的空闲邻块合并。
    pub fn oslab_heap_free(pointer: *mut u8);
    // 已初始化区域的总容量，不是此刻剩余的空闲字节数。
    /// 查询已经初始化的整个堆区间容量。 返回总字节数，尚未初始化时为零。
    pub fn oslab_heap_usable_bytes() -> usize;
}
