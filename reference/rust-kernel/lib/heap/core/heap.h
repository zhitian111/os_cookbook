/** @file
 * 已提供C堆的私有接口；Rust公开适配在上层crate。 */
#ifndef OSLAB_KERNEL_HEAP_H
#define OSLAB_KERNEL_HEAP_H

#include <stddef.h>

/* 请求的默认/最大对齐；具体地址范围在实现旁的私有 layout.h。
 * 启动代码初始化固定堆后，Rust 适配器通过这些 C ABI 符号使用它。 */
/** 分配器切块和布局默认按 16 字节对齐，在 RV64 足以放入空闲块的长度和后继指针。 */
#define OSLAB_KERNEL_HEAP_DEFAULT_ALIGNMENT ((size_t)16)
/** 课程固定堆接受的最大显式对齐是一页，即 4096 字节。 */
#define OSLAB_KERNEL_HEAP_MAX_ALIGNMENT ((size_t)4096)

/* size>0；alignment 为受支持的 2 的幂，0 表示默认值；失败返回 NULL。 */
/**
 * @brief 从固定堆取出一块满足对齐要求的独占区域。
 * @param size 请求的可用载荷字节数，不包含分配头和对齐填充。
 * @param alignment 请求的字节对齐；0 取默认 16，显式值须为 16～4096 的二次幂。
 * @return 大小为零、对齐无效或空间不足返回 NULL，成功返回载荷首址。
 */
void *oslab_heap_alloc(size_t size, size_t alignment);
/* 只释放本堆返回且仍活跃的完整分配，NULL 无操作。 */
/**
 * @brief 归还一整块此前成功取得的载荷，与地址连续的空闲邻块合并。
 * @param pointer 本堆交付且仍然活跃的原始载荷指针；空指针可以直接传入。
 */
void oslab_heap_free(void *pointer);
/* 初始化后的总区域容量，不是当前空闲容量。 */
/**
 * @brief 查询已经初始化的整个堆区间容量。
 * @return 返回总字节数，尚未初始化时为零。
 */
size_t oslab_heap_usable_bytes(void);

#endif

#ifndef OSLAB_KERNEL_HEAP_RUNTIME_H
#define OSLAB_KERNEL_HEAP_RUNTIME_H

#include <stdbool.h>
#include <stddef.h>

/* 高位映射生效后、oslab_main 前由汇编调用一次。
 * 初始化检查链接符号与固定布局，成功后才能分配；重复调用不会重置堆。 */
/**
 * @brief 在高位映射生效后核对链接边界并建立初始空闲链表。
 * @return 首次建立成功为 true，重复调用或布局无效为 false。
 */
bool oslab_heap_initialize(void);


#endif
