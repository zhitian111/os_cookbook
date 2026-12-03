/** @file
 * @brief 先只分给调用者。引入用户页表后，再区分页表页和各个空间的数据页。
 */
#include "kernel.h"
#include <oslab/memory.h>

#define FIRST UINT64_C(0x86023000)
#define END UINT64_C(0x90000000)
#define PAGE_BYTES 4096
#define PAGE_COUNT ((END - FIRST) / PAGE_BYTES)

/* 这一步只有两种归属。启动时 BSS 已清零，所有页都空闲。 */
static bool used[PAGE_COUNT];
static size_t next;

/** teaching_map_pool() 给每张普通页保留了 S 态专用的高地址映射。 */
void *kernel_ptr(uintptr_t pa) {
    if (pa < FIRST || pa >= END || pa % PAGE_BYTES != 0)
        return NULL;
    return (void *)(pa + UINT64_C(0xffffffbf80000000));
}

/** @brief 从上次停下的地方继续。绕一圈还没找到就保留输出原值，返回 -12。 */
int32_t oslab_page_alloc(uint64_t *physical) {
    if (physical == NULL)
        return -22;

    for (size_t checked = 0; checked < PAGE_COUNT; ++checked) {
        size_t i = next;
        next = (next + 1) % PAGE_COUNT;
        if (used[i])
            continue;

        uint64_t pa = FIRST + i * PAGE_BYTES;
        void *page = kernel_ptr(pa);
        if (page == NULL)
            return -22;

        /* 这里关着中断。清零期间没有别的分配者能进来。 */
        used[i] = true;
        memset(page, 0, PAGE_BYTES);
        *physical = pa;
        return 0;
    }
    return -12;
}

/** @brief 先验证页首地址，再做无符号减法。重复归还不改变记录。 */
int32_t oslab_page_free(uint64_t pa) {
    if (pa < FIRST || pa >= END || pa % PAGE_BYTES != 0)
        return -22;
    size_t i = (pa - FIRST) / PAGE_BYTES;
    if (!used[i])
        return -22;
    used[i] = false;
    return 0;
}
