/** @file
 * @brief 用高半区的管理地址读写物理页，用各空间的页表解释用户地址。
 */
#ifndef REFERENCE_MEMORY_H
#define REFERENCE_MEMORY_H
#include "kernel.h"

#define PAGE_CALLER 1u
#define PAGE_TABLE 2u
#define PAGE_DMA UINT32_MAX

typedef struct space {
    uint64_t root;  /**< 根页表的物理页首地址。每个空间独占一张。 */
    bool task_owned;  /**< 装入程序时创建的空间只能由任务回收。 */
    bool heap_ready;
    uint64_t heap_min, heap_break;  /**< 最低堆尾和当前堆尾，按字节计。 */
} Space;

/* 根页在最后才释放。两个仍然存在的空间不可能有相同的根页号。
 * 归属表给空闲、调用者和页表留出 0、1、2。 */
static inline uint32_t user_owner(const Space *space) {
    return 3u + (uint32_t)(space->root / PAGE_BYTES);
}

/* physical_pages.c 只管理物理页，不碰用户虚拟地址。 */
void *kernel_ptr(uintptr_t pa);
bool physical_owned(uint64_t pa, uint32_t owner);
int physical_alloc(uint32_t owner, uint64_t *out);
int physical_free(uint64_t pa, uint32_t owner);
int physical_transfer(uint64_t pa, uint32_t before, uint32_t after);
int physical_alloc_run(uint32_t owner, size_t count, size_t alignment, uint64_t *out);
int physical_free_run(uint64_t pa, size_t count, uint32_t owner);

/* memory.c 管理页表。space_new_page 先清整页，再复制开头的 length 个字节。 */
int space_new(bool task_owned, Space **out);
int space_destroy(Space *space);
int space_new_page(Space *space, uint64_t va, uint64_t flags, const void *source, size_t length);
int space_lookup(Space *space, uint64_t va, struct oslab_mapping *out);
void space_activate_satp(uint64_t next);

/* user_copy.c 按用户权限检查整段，再动第一个字节。这三个内部函数成功都返回 0。 */
int user_validate(Space *space, uint64_t va, uint64_t length, bool to_user);
int user_copy_in(Space *space, void *dst, uint64_t va, size_t length);
int user_copy_out(Space *space, uint64_t va, const void *src, size_t length);
#endif
