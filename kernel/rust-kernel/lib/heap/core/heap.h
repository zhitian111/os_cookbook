/** @file
 * @brief Rust 的固定堆通过 bindings.rs 调用这四个函数。内核入口使用上层的 heap 模块。
 */
#ifndef OSLAB_KERNEL_HEAP_H
#define OSLAB_KERNEL_HEAP_H

#include <stdbool.h>
#include <stddef.h>

#define OSLAB_KERNEL_HEAP_DEFAULT_ALIGNMENT ((size_t)16) /**< 默认按 16 字节对齐。 */
#define OSLAB_KERNEL_HEAP_MAX_ALIGNMENT ((size_t)4096)   /**< 最大对齐为一页。 */

/** 启动汇编调用一次。布局无效或重复初始化时返回 false，已有分配保持原样。 */
bool oslab_heap_initialize(void);

/** 申请 size 字节。alignment 为 0 时取默认值，也可以传 16 到 4096 之间的 2 的幂。
 * 长度为 0、对齐无效、计算溢出或空间不足时返回 NULL。 */
void *oslab_heap_alloc(size_t size, size_t alignment);

/** 传入分配时得到的原指针，整块归还一次。传 NULL 没有影响。 */
void oslab_heap_free(void *pointer);

/** 返回初始化时的堆区总字节数。分配和释放都不会改变它。初始化前返回 0。 */
size_t oslab_heap_usable_bytes(void);

#endif
