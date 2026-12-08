/** @file
 * @brief 从根表跟到 4 KiB 叶项。先读 walk，再沿着同一条路倒过来看 unmap_user。
 */
#include "memory.h"

#define PTE_V UINT64_C(1)
#define PTE_R UINT64_C(2)
#define PTE_W UINT64_C(4)
#define PTE_X UINT64_C(8)
#define PTE_U UINT64_C(16)
#define PTE_A UINT64_C(64)
#define PTE_D UINT64_C(128)
#define PTE_LEAF (PTE_R | PTE_W | PTE_X)
#define PPN_MASK ((UINT64_C(1) << 44) - 1)

extern uint64_t __boot_page_tables_start[];

/* 同一个物理页号在地址里从第 12 位开始，在页表项里从第 10 位开始。 */
static uint64_t pointer_pte(uint64_t pa) {
    return ((pa >> 12) << 10) | PTE_V;
}

static uint64_t table_pa(uint64_t pte) {
    return (pte >> 10) << 12;
}

static size_t vpn(uint64_t va, unsigned level) {
    return (size_t)((va >> (12 + level * 9)) & 511);
}

/* 通过高半区访问页表。每次读取或写入一整个对齐的 64 位表项。 */
static volatile uint64_t *table_entries(uint64_t table) {
    return physical_owned(table, PAGE_TABLE) ? kernel_ptr(table) : NULL;
}

static int table_read(uint64_t table, size_t slot, uint64_t *value) {
    volatile uint64_t *entries = table_entries(table);
    if (!entries || slot >= 512)
        return -5;
    *value = entries[slot];
    return 0;
}

static int table_write(uint64_t table, size_t slot, uint64_t value) {
    volatile uint64_t *entries = table_entries(table);
    if (!entries || slot >= 512)
        return -5;
    entries[slot] = value;
    return 0;
}

static int table_empty(uint64_t table, bool *empty) {
    volatile uint64_t *entries = table_entries(table);
    if (!entries)
        return -5;
    size_t i = 0;
    while (i < 512 && entries[i] == 0)
        ++i;
    *empty = i == 512;
    return 0;
}

static bool user_page(uint64_t va) {
    return va >= USER_LOW && va < USER_HIGH && (va & 4095) == 0;
}

static bool active(Space *space) {
    return (satp_read() & PPN_MASK) == (space->root >> 12);
}

/* 非叶项也可能变动。当前根要马上同步，其他根在下次装入 satp 时同步。 */
static void sync_if_active(Space *space) {
    if (active(space))
        tlb_all();
}

void space_activate_satp(uint64_t next) {
    if (satp_read() != next) {
        __asm__ volatile("csrw satp, %0" ::"r"(next) : "memory");
        tlb_all();
    }
}

struct path_entry {
    uint64_t table, pte;
    size_t slot;
};

/** @brief path[2] 记录根表中的那一项，path[0] 记录叶项。只接受最末级的 4 KiB 映射。 */
static int walk(Space *space, uint64_t va, struct path_entry path[3]) {
    if (va < USER_LOW || va >= USER_HIGH)
        return -22;
    uint64_t table = space->root;
    for (int level = 2; level >= 0; level--) {
        size_t slot = vpn(va, (unsigned)level);
        uint64_t pte;
        int rc = table_read(table, slot, &pte);
        if (rc != 0)
            return rc;
        if ((pte & PTE_V) == 0)
            return -2;
        if (level == 0) {
            if ((pte & PTE_LEAF) == 0 || ((pte & PTE_W) != 0 && (pte & PTE_R) == 0))
                return -5;
        } else if ((pte & ~((PPN_MASK << 10) | PTE_V)) != 0)
            return -5;
        path[level] = (struct path_entry){table, pte, slot};
        table = table_pa(pte);
    }
    return 0;
}

int space_lookup(Space *space, uint64_t va, struct oslab_mapping *out) {
    if (space == NULL || out == NULL)
        return -22;
    struct path_entry path[3];
    int rc = walk(space, va, path);
    if (rc != 0)
        return rc;
    uint64_t pte = path[0].pte;
    *out = (struct oslab_mapping){table_pa(pte) | (va & 4095),
                                  ((pte & PTE_LEAF) >> 1) | ((pte & PTE_U) != 0 ? OSLAB_MEM_USER : 0), 4096};
    return 0;
}

/* 接口中的 R、W、X 是低三位。硬件把最低位留给了 V。 */
#define ACCESS (OSLAB_MEM_READ | OSLAB_MEM_WRITE | OSLAB_MEM_EXEC)

static bool valid_flags(uint64_t flags) {
    if ((flags & ~(ACCESS | OSLAB_MEM_USER)) || !(flags & OSLAB_MEM_USER) || !(flags & ACCESS))
        return false;
    return !(flags & OSLAB_MEM_WRITE) || (flags & OSLAB_MEM_READ);
}

static int map_leaf(Space *space, uint64_t va, uint64_t pa, uint64_t bits) {
    struct path_entry path[3];
    int rc = walk(space, va, path);
    if (rc == 0)
        return -17;
    if (rc != -2)
        return rc;

    /* 根已经有了。一条新路径最多分配两张下级表。 */
    struct {
        uint64_t parent, child;
        size_t slot;
    } made[2];

    size_t count = 0;
    uint64_t table = space->root;
    for (int level = 2; level > 0; level--) {
        size_t slot = vpn(va, (unsigned)level);
        uint64_t old;
        rc = table_read(table, slot, &old);
        if (rc != 0)
            goto rollback;
        if ((old & PTE_V) != 0) {
            if ((old & PTE_LEAF) != 0) {
                rc = -5;
                goto rollback;
            }
            table = table_pa(old);
        } else {
            uint64_t child;
            rc = physical_alloc(PAGE_TABLE, &child);
            if (rc != 0)
                goto rollback;
            rc = table_write(table, slot, pointer_pte(child));
            if (rc != 0) {
                (void)physical_free(child, PAGE_TABLE);
                goto rollback;
            }
            made[count].parent = table;
            made[count].slot = slot;
            made[count].child = child;
            count++;
            table = child;
        }
    }
    /* 预置访问位。可写页还预置脏位。 */
    rc = table_write(table, vpn(va, 0),
                     pointer_pte(pa) | bits | PTE_A | ((bits & PTE_W) != 0 ? PTE_D : 0));
    if (rc == 0) {
        sync_if_active(space);
        return 0;
    }
rollback:
    /* 只拆刚接上的分支。先断开指针，刷新翻译，最后归还下级页表。 */
    while (count != 0) {
        count--;
        if (table_write(made[count].parent, made[count].slot, 0) != 0)
            kernel_fail("撤回页表链接失败");
        sync_if_active(space);
        if (physical_free(made[count].child, PAGE_TABLE) != 0)
            kernel_fail("归还新页表失败");
    }
    return rc;
}

static int map_user(Space *space, uint64_t va, uint64_t pa, uint64_t flags) {
    if (!user_page(va) || !valid_flags(flags))
        return -22;
    if (!physical_owned(pa, user_owner(space)))
        return -1;
    return map_leaf(space, va, pa, ((flags & ACCESS) << 1) | PTE_U);
}

static int unmap_user(Space *space, uint64_t va, uint64_t *out) {
    if (!user_page(va))
        return -22;
    struct path_entry path[3];
    int rc = walk(space, va, path);
    if (rc != 0)
        return rc;
    if ((path[0].pte & PTE_U) == 0)
        return -2;
    rc = table_write(path[0].table, path[0].slot, 0);
    if (rc != 0)
        return rc;
    sync_if_active(space);
    /* 叶子已摘下。从最下层往上找，遇到还有别人在用的表就停。 */
    for (size_t level = 0; level < 2; level++) {
        bool empty;
        rc = table_empty(path[level].table, &empty);
        if (rc != 0)
            return rc;
        if (!empty)
            break;
        rc = table_write(path[level + 1].table, path[level + 1].slot, 0);
        if (rc != 0)
            return rc;
        sync_if_active(space);
        rc = physical_free(path[level].table, PAGE_TABLE);
        if (rc != 0)
            return rc;
    }
    /* 数据页还在。调用者可以把它映到另一个地址。 */
    *out = table_pa(path[0].pte);
    return 0;
}

/** @brief 销毁已停用的私有页表。设备页没有从页池分配，只清掉它们的映射。 */
static int reclaim(Space *space, uint64_t table, unsigned level) {
    for (size_t slot = 0; slot < 512; slot++) {
        uint64_t pte;
        int rc = table_read(table, slot, &pte);
        if (rc != 0)
            return rc;
        if ((pte & PTE_V) == 0)
            continue;
        uint64_t pa = table_pa(pte);
        if ((pte & PTE_LEAF) == 0) {
            if (level == 0)
                return -5;
            rc = reclaim(space, pa, level - 1);
            if (rc == 0)
                rc = table_write(table, slot, 0);
            if (rc == 0)
                rc = physical_free(pa, PAGE_TABLE);
        } else {
            if (level != 0)
                return -5;
            rc = (pa == OSLAB_RTC_BASE || pa == OSLAB_UART0_BASE)
                     ? 0
                     : physical_free(pa, user_owner(space));
            if (rc == 0)
                rc = table_write(table, slot, 0);
        }
        if (rc != 0)
            return rc;
    }
    return 0;
}

int space_destroy(Space *space) {
    if (space == NULL)
        return -22;
    if (active(space))
        return -16;

    /* 共享的内核与设备子树仍要给其他空间用，只清根表里的指针。 */
    for (size_t slot = 256; slot < 260; slot++) {
        int rc = table_write(space->root, slot, 0);
        if (rc != 0)
            return rc;
    }
    int rc = reclaim(space, space->root, 2);
    if (rc == 0)
        rc = physical_free(space->root, PAGE_TABLE);
    if (rc == 0)
        oslab_heap_free(space);
    return rc;
}

int space_new(bool task_owned, Space **out) {
    if (out == NULL)
        return -22;
    Space *space = oslab_heap_alloc(sizeof(*space), 0);
    if (space == NULL)
        return -12;
    memset(space, 0, sizeof(*space));
    space->task_owned = task_owned;
    int rc = physical_alloc(PAGE_TABLE, &space->root);
    if (rc != 0) {
        oslab_heap_free(space);
        return rc;
    }
    /* 先给 S 态留下时钟和串口，二者都不置 U 位。低地址 RAM 的同址映射不能照搬。 */
    rc = map_leaf(space, OSLAB_RTC_BASE, OSLAB_RTC_BASE, PTE_R | PTE_W);
    if (rc == 0)
        rc = map_leaf(space, OSLAB_UART0_BASE, OSLAB_UART0_BASE, PTE_R | PTE_W);
    if (rc == 0)
        for (size_t slot = 256; slot < 260; slot++) {
            rc = table_write(space->root, slot, __boot_page_tables_start[slot]);
            if (rc != 0)
                break;
        }
    if (rc != 0) {
        (void)space_destroy(space);
        return rc;
    }
    *out = space;
    return 0;
}

int space_new_page(Space *space, uint64_t va, uint64_t flags, const void *source,
                   size_t length) {
    if (space == NULL || length > 4096 || (length != 0 && source == NULL))
        return -22;
    uint64_t pa;
    int rc = physical_alloc(user_owner(space), &pa);
    if (rc != 0)
        return rc;
    if (length != 0)
        memcpy(kernel_ptr(pa), source, length);
    rc = map_user(space, va, pa, flags);
    if (rc != 0 && physical_free(pa, user_owner(space)) != 0)
        kernel_fail("归还用户页失败");
    return rc;
}

static int zero_range(Space *space, uint64_t va, uint64_t count, uint64_t flags) {
    if (!valid_flags(flags))
        return -22;
    if (count == 0)
        return 0;
    if (!user_page(va) || count > (USER_HIGH - va) / 4096)
        return -22;
    /* 先查完整个区间。最后一页已有映射时，前面连一张也不用分配。 */
    uint64_t end = va + count * 4096;
    struct oslab_mapping mapping;
    for (uint64_t address = va; address < end; address += 4096) {
        int rc = space_lookup(space, address, &mapping);
        if (rc != -2)
            return rc == 0 ? -17 : rc;
    }
    for (uint64_t address = va; address < end; address += 4096) {
        int rc = space_new_page(space, address, flags, NULL, 0);
        if (rc == 0)
            continue;
        /* 第 k 张申请失败，前 k-1 张按相反次序撤销。 */
        while (address > va) {
            address -= 4096;
            uint64_t pa;
            if (unmap_user(space, address, &pa) != 0 ||
                physical_free(pa, user_owner(space)) != 0)
                kernel_fail("回滚用户范围失败");
        }
        return rc;
    }
    return 0;
}

int32_t oslab_space_create(void **out) {
    if (out == NULL)
        return -22;
    Space *space;
    int rc = space_new(false, &space);
    if (rc == 0)
        *out = space;
    return rc;
}

int32_t oslab_space_destroy(void *handle) {
    Space *space = handle;
    return space == NULL ? -22 : space->task_owned ? -1 : space_destroy(space);
}

int32_t oslab_space_map(void *handle, uint64_t va, uint64_t pa, uint64_t flags) {
    Space *space = handle;
    if (space == NULL || !valid_flags(flags))
        return -22;
    /* 失败时把归属改回来。即使遇到重复映射，这张页仍可由调用者释放。 */
    if (physical_transfer(pa, PAGE_CALLER, user_owner(space)) != 0)
        return -22;
    int rc = map_user(space, va, pa, flags);
    if (rc != 0 && physical_transfer(pa, user_owner(space), PAGE_CALLER) != 0)
        kernel_fail("无法把物理页还给调用者");
    return rc;
}

int32_t oslab_space_unmap(void *handle, uint64_t va, uint64_t *out) {
    Space *space = handle;
    if (space == NULL || out == NULL)
        return -22;
    uint64_t pa;
    int rc = unmap_user(space, va, &pa);
    if (rc == 0)
        rc = physical_transfer(pa, user_owner(space), PAGE_CALLER);
    if (rc == 0)
        *out = pa;
    return rc;
}

int32_t oslab_space_lookup(void *handle, uint64_t va, struct oslab_mapping *out) {
    return space_lookup(handle, va, out);
}

int32_t oslab_space_map_zeroed_range(void *handle, uint64_t va, uint64_t count,
                                     uint64_t flags) {
    return handle == NULL ? -22 : zero_range(handle, va, count, flags);
}

/** @brief 传 NULL 切回启动根。satp 里放物理页号，所以要先减去高半区偏移。 */
int32_t oslab_space_activate(void *handle) {
    Space *space = handle;
    uint64_t root =
        space == NULL ? (uint64_t)__boot_page_tables_start - KERNEL_OFFSET : space->root;
    space_activate_satp((UINT64_C(8) << 60) | (root >> 12));
    return 0;
}

int32_t oslab_space_brk_init(void *handle, uint64_t initial) {
    Space *space = handle;
    if (space == NULL || initial < USER_LOW || initial > USER_GUARD || (initial & 4095) != 0)
        return -22;
    if (space->heap_ready)
        return -17;
    space->heap_ready = true;
    space->heap_min = initial;
    space->heap_break = initial;
    return 0;
}

uint64_t oslab_space_brk(void *handle, uint64_t requested) {
    Space *space = handle;
    if (space == NULL || !space->heap_ready)
        return 0;
    uint64_t old = space->heap_break;
    if (requested == 0 || requested == old || requested < space->heap_min ||
        requested > USER_GUARD)
        return old;
    /* 堆尾挪动一个字节，有时跨过了页边界，有时整张页都能沿用。 */
    uint64_t old_end = (old + 4095) & ~UINT64_C(4095),
             new_end = (requested + 4095) & ~UINT64_C(4095);
    if (new_end > old_end) {
        if (zero_range(space, old_end, (new_end - old_end) / PAGE_BYTES,
                       OSLAB_MEM_READ | OSLAB_MEM_WRITE | OSLAB_MEM_USER) != 0)
            return old;
    } else {
        for (uint64_t address = new_end; address < old_end; address += 4096) {
            uint64_t pa;
            if (unmap_user(space, address, &pa) != 0 ||
                physical_free(pa, user_owner(space)) != 0)
                kernel_fail("回收用户堆失败");
        }
    }
    space->heap_break = requested;
    return requested;
}
