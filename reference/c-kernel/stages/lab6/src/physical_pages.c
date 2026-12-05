/** @file
 * @brief 刚分配的一张页归调用者。映射到用户空间时换一次归属，撤销映射时再换回来。
 */
#include "memory.h"

#define FIRST UINT64_C(0x86023000)
#define END UINT64_C(0x90000000)
#define PAGE_COUNT ((END - FIRST) / PAGE_BYTES)

/* 启动时 BSS 已清零。只要有一格不为零，对应的页就不能分给别人。 */
static uint32_t owners[PAGE_COUNT];
static size_t next;

/** @brief 沿用实验四开始时建好的常驻映射。取到地址后还要查页归谁。 */
void *kernel_ptr(uintptr_t pa) {
    if (pa < FIRST || pa >= END || pa % PAGE_BYTES != 0)
        return NULL;
    return (void *)(pa + KERNEL_OFFSET);
}

static size_t index_of(uint64_t pa) {
    return (pa - FIRST) / PAGE_BYTES;
}

bool physical_owned(uint64_t pa, uint32_t owner) {
    return owner != 0 && kernel_ptr(pa) != NULL && owners[index_of(pa)] == owner;
}

/** @brief 仍然最多查一圈。与上一步相比，这里还要记住领走它的是谁。 */
int physical_alloc(uint32_t owner, uint64_t *out) {
    if (owner == 0 || out == NULL)
        return -22;

    for (size_t checked = 0; checked < PAGE_COUNT; ++checked) {
        size_t i = next;
        next = (next + 1) % PAGE_COUNT;
        if (owners[i] != 0)
            continue;

        uint64_t pa = FIRST + i * PAGE_BYTES;
        owners[i] = owner;
        memset(kernel_ptr(pa), 0, PAGE_BYTES);
        *out = pa;
        return 0;
    }
    return -12;
}

/** @brief 让下一次分配先试刚归还的这一页。 */
int physical_free(uint64_t pa, uint32_t owner) {
    if (!physical_owned(pa, owner))
        return -22;
    next = index_of(pa);
    owners[next] = 0;
    return 0;
}

/** @brief 保留原来的字节。若先释放再分配，清零时就会抹掉已装进来的指令。 */
int physical_transfer(uint64_t pa, uint32_t before, uint32_t after) {
    if (after == 0 || !physical_owned(pa, before))
        return -22;
    owners[index_of(pa)] = after;
    return 0;
}

int32_t oslab_page_alloc(uint64_t *out) {
    return physical_alloc(PAGE_CALLER, out);
}

int32_t oslab_page_free(uint64_t pa) {
    return physical_free(pa, PAGE_CALLER);
}
