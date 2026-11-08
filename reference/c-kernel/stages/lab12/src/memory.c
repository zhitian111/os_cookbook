/** @file
 * @brief 管理物理页所有权、Sv39 映射与跨用户地址空间的内存访问。
 */
/* 普通页库存、Sv39地址空间、用户复制与brk共用真实页表。
 * 固定窗口仅临时借用一页，避免为了访问物理页而把整块RAM暴露给所有空间。 */
#include "memory.h"
/** @brief 课程固定内存布局中最后一个资源保留槽（测试输入）之后的第一个普通物理页。 */
#define FIRST UINT64_C(0x86023000)
/** @brief 固定 virt 平台 RAM 区间的物理上界（不含），最后一页在此地址之前。 */
#define END UINT64_C(0x90000000)
/** @brief 库存总字节数除以基本页大小，每页恰好对应 owners 的一项。 */
#define PAGE_COUNT ((END - FIRST) / PAGE_BYTES)
/** @brief 在 RAM 末端的高位别名位置留一个临时窗口，使内核可按需读写单个物理页。 */
#define SCRATCH (END + KERNEL_OFFSET)
/** @brief 课程为 DMA 选择的独立高位窗口基址，Sv39 根索引为 257。 */
#define DMA_WINDOW UINT64_C(0xffffffc040000000)
/** @brief 课程用户地址上界 0x3fffff0000；用户栈从这一上界向低地址增长。 */
#define USER_END UINT64_C(0x3fffff0000)
/** @brief Sv39 PTE 的位 0，置位表示硬件可以解释该项。 */
#define PTE_V UINT64_C(1)
/** @brief Sv39 位 1，叶子允许读取。 */
#define PTE_R UINT64_C(2)
/** @brief Sv39 位 2，叶子允许写；合法可写页还需同时置 R。 */
#define PTE_W UINT64_C(4)
/** @brief Sv39 位 3，叶子允许执行。 */
#define PTE_X UINT64_C(8)
/** @brief Sv39 位 4，允许 U 态按叶子的访问权限使用该页。 */
#define PTE_U UINT64_C(16)
/** @brief 有效条目的 R/W/X 有一位置位表示叶子；三位全零表示子表指针。 */
#define PTE_LEAF (PTE_R | PTE_W | PTE_X)
/** @brief RV64 satp 的根物理页号占低 44 位，构造对应的全一掩码。 */
#define PPN_MASK ((UINT64_C(1) << 44) - 1)
/** @brief 0xc7 设置 Sv39 的 V、R、W、A、D 位，使临时窗口和 DMA 窗口可由内核读写；X 和 U 位为零。 */
#define MEMORY_FLAGS UINT64_C(0xc7)
/** @brief 链接脚本保留的启动根表，内核通过高位别名访问。 */
extern uint64_t __boot_page_tables_start[];
/* 静态台账不从普通库存扣页；0表示空闲，1/2分别为内核与页表，用户为id+3。 */
/** @brief 物理页所有权台账，0 空闲、1 普通内核、2 页表，用户按 ID+3 编码。 */
static uint32_t owners[PAGE_COUNT];
/** @brief 下次连续页分配开始扫描的库存下标。 */
static size_t cursor;
/** @brief 专用 L0 表；scratch 操作短暂安装一个物理页并在结束时撤销。 */
static uint64_t scratch_table[512] __attribute__((aligned(4096)));
/** @brief DMA 共享窗口的中间表，512 项对应 Sv39 的九位索引。 */
static uint64_t dma_l1[512] __attribute__((aligned(4096)));
/** @brief 按页库存划分的连续叶表，每 512 个物理页索引共用一张表。 */
static uint64_t dma_l0[(PAGE_COUNT + 511) / 512][512] __attribute__((aligned(4096)));
/** @brief 独立空间下一个用户标识，从 4096 开始分配。 */
static uint32_t next_user = 4096;

/**
 * @brief 移去物理地址的 12 位页内偏移，把物理页号编码到 PTE 位 10 起并置 V。
 * @param pa 页对齐的物理字节地址。
 * @return 编码后的有效 PTE；调用者可再加入叶子权限位。
 */
static uint64_t pointer_pte(uint64_t pa) {
    return ((pa >> 12) << 10) | PTE_V;
}
/**
 * @brief 解码 PTE 中从位 10 开始的物理页号，恢复页对齐物理地址。
 * @param pte 待解码的 64 位 Sv39 页表项。
 * @return 物理页起址，单位为字节。
 */
static uint64_t table_pa(uint64_t pte) {
    return (pte >> 10) << 12;
}
/**
 * @brief 去掉 12 位页内偏移，再抽取指定层的 9 位虚拟页号。
 * @param va 待提取索引的 Sv39 虚拟字节地址，用户页和内核临时窗口都使用此计算。
 * @param level Sv39 页表层级，根为 2、叶表为 0。
 * @return 范围 0～511 的表项索引。
 */
static size_t vpn(uint64_t va, unsigned level) {
    return (size_t)((va >> (12 + level * 9)) & 511);
}
/**
 * @brief 验证连续物理页区间在页池内，并按页计算首个所有权台账索引。
 * @param pa 页对齐的物理字节地址。
 * @param count 处理的连续基本页数，每页 4096 字节。
 * @param first 输出首页在所有权台账中的下标。
 * @return 成功返回 0；失败返回负错误码。
 */
static int page_run(uint64_t pa, size_t count, size_t *first) {
    /* 物理页首地址必须位于库存内并按 4096 字节对齐，非空连续区间才能换算为台账下标。 */
    if ((pa & 4095) != 0 || pa < FIRST || pa >= END || count == 0)
        return -22;
    *first = (size_t)((pa - FIRST) / PAGE_BYTES);
    /* 用剩余页数检查末端，避免 first + count 的无符号溢出。 */
    return count > PAGE_COUNT - *first ? -22 : 0;
}
/**
 * @brief 安装非冲突的共享页表项，允许以同值重复安装。
 * @param slot 供读取或发布子表链接的父表项地址。
 * @param value 待发布到 PTE 或写回给调用者的 64 位值。
 * @return 成功为 0，已存在不同映射时为 -EIO。
 */
static int publish(volatile uint64_t *slot, uint64_t value) {
    /* 允许重复安装同一个值；已有不同内容时保留原项，报告映射冲突。 */
    if (*slot != 0 && *slot != value)
        return -5;
    *slot = value;
    return 0;
}
/* 调用期间SIE关闭，不能嵌套窗口或保留窗口内的指针。 */
/**
 * @brief 临时把一张物理页映入内核窗口，并刷新该地址的旧翻译。
 * @param pa 页对齐的物理字节地址。
 * @param out 输出仅在 scratch_end 前有效的临时内核映射指针。
 * @return 成功返回 0；失败返回负错误码。
 */
static int scratch_begin(uint64_t pa, void **out) {
    /* pte：临时窗口所在根项的当前值。 */
    uint64_t pte = __boot_page_tables_start[vpn(SCRATCH, 2)];
    /* 低四位只能置 V：临时窗口所在根项必须指向下级页表。 */
    if ((pte & 15) != PTE_V)
        return -5;
    /* l1：从该根项取得的中间表高位指针。 */
    volatile uint64_t *l1 = (volatile uint64_t *)(table_pa(pte) + KERNEL_OFFSET);
    /* scratch_pa：scratch_table 去除高位偏移后得到的物理页地址。 */
    uint64_t scratch_pa = (uint64_t)scratch_table - KERNEL_OFFSET;
    /* 固定窗口只能指向指定的 scratch_table，不可覆盖其他子表。 */
    if (publish(&l1[vpn(SCRATCH, 1)], pointer_pte(scratch_pa)) != 0)
        return -5;
    /* leaf：临时窗口的 L0 目标槽地址。 */
    volatile uint64_t *leaf = &scratch_table[vpn(SCRATCH, 0)];
    /* 窗口槽非零表示已有借用者，此时继续安装会破坏其访问。 */
    if (*leaf != 0)
        return -5;
    *leaf = pointer_pte(pa) | MEMORY_FLAGS;
    __asm__ volatile("sfence.vma %0, zero" ::"r"(SCRATCH) : "memory");
    *out = (void *)SCRATCH;
    return 0;
}
/** @brief 清除临时窗口叶子并刷新本地 TLB，先前的窗口指针随即失效。 */
static void scratch_end(void) {
    scratch_table[vpn(SCRATCH, 0)] = 0;
    __asm__ volatile("sfence.vma %0, zero" ::"r"(SCRATCH) : "memory");
}
/**
 * @brief 原子读取 sstatus 并清除 SIE，供临界区退出时恢复。
 * @return 清除 SIE 前的完整 sstatus。
 */
static uint64_t irq_save(void) {
    /* old：开始关中断操作之前的 sstatus，用于恢复原 SIE。 */
    uint64_t old;
    __asm__ volatile("csrrci %0, sstatus, 2" : "=r"(old)::"memory");
    return old;
}
/**
 * @brief 仅当进入临界区之前 SIE 已置位时重新允许 S 态中断。
 * @param old 进入临界区时保存的 sstatus。
 */
static void irq_restore(uint64_t old) {
    /* 位 1 是 sstatus.SIE；进入前已关中断的调用者退出时也要保持关闭。 */
    if ((old & 2) != 0)
        __asm__ volatile("csrsi sstatus, 2" ::: "memory");
}
/**
 * @brief 在关中断期间借用临时映射，读取或改写物理页内的连续字节。
 * @param pa 页对齐的物理字节地址。
 * @param offset 从物理页或租约起址算起的字节偏移。
 * @param buffer 参与本次复制的内核缓冲区，方向由布尔参数决定。
 * @param length 可使用或请求处理的字节数。
 * @param write 为真时把内核缓冲区写入物理页，为假时将物理页读到缓冲区。
 * @return 成功返回 0；失败返回负错误码。
 */
static int physical_access(uint64_t pa, size_t offset, void *buffer, size_t length, bool write) {
    /* first：连续页区间的首个库存下标，零号对应 FIRST。 */
    size_t first;
    /* 偏移与长度以字节计；先限定偏移再用剩余空间比较，保证单页复制不越界。 */
    if (page_run(pa, 1, &first) != 0 || offset > 4096 || length > 4096 - offset)
        return -22;
    (void)first;
    /* old：开始关中断操作之前的 sstatus，用于恢复原 SIE。 */
    uint64_t old = irq_save();
    /* page：临时映射的内核虚拟页指针，仅在本次窗口借用内有效。 */
    void *page;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = scratch_begin(pa, &page);
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0) {
        /* bytes：物理页别名加上页内偏移，指向实际传输的首字节。 */
        /* other：与临时页进行读写的内核缓冲区。 */
        uint8_t *bytes = (uint8_t *)page + offset, *other = buffer;
        /* i 是当前区间从零开始的元素下标，达到上界时该元素已不属于区间。 */
        /* i：本页传输范围中的当前字节下标。 */
        for (size_t i = 0; i < length; i++) {
            /* 写方向从内核 buffer 复制进物理页，读方向反向复制。 */
            if (write)
                bytes[i] = other[i];
            /* 读方向把物理页上该字节交给内核缓冲区。 */
            else
                other[i] = bytes[i];
        }
        scratch_end();
    }
    irq_restore(old);
    return rc;
}
/* 通过临时窗口传输指定物理页内的字节，访问区间不能跨页。 */
int physical_read(uint64_t pa, size_t offset, void *out, size_t length) {
    return physical_access(pa, offset, out, length, false);
}
/* 通过临时窗口传输指定物理页内的字节，访问区间不能跨页。 */
int physical_write(uint64_t pa, size_t offset, const void *source, size_t length) {
    return physical_access(pa, offset, (void *)source, length, true);
}
/* 按对齐和所有者查找连续空闲页，逐页清零成功后才交付物理起址。 */
int physical_alloc(uint32_t owner, size_t count, size_t alignment, uint64_t *out) {
    /* 所有者 0 专指空闲；至少申请一页且按页或更大边界对齐，必须有物理起址输出位置。 */
    if (owner == 0 || out == NULL || count == 0 || count > PAGE_COUNT || alignment < 4096)
        return -22;
    /* old：开始关中断操作之前的 sstatus，用于恢复原 SIE。 */
    uint64_t old = irq_save();
    /* 从上次游标向后环绕搜索，每个候选首页最多检查一次。 */
    /* distance：从上次游标到本候选页的扫描步数。 */
    for (size_t distance = 0; distance < PAGE_COUNT; distance++) {
        /* first：连续页区间的首个库存下标，零号对应 FIRST。 */
        size_t first = (cursor + distance) % PAGE_COUNT;
        /* pa：由候选首页下标换算出的物理基址，后续还需检查对齐、长度和所有权。 */
        uint64_t pa = FIRST + first * PAGE_BYTES;
        /* 不满足起址对齐或剩余库存容不下整段时，换下一个首页。 */
        if (pa % alignment != 0 || count > PAGE_COUNT - first)
            continue;
        /* n：连续段中从首下标开始的页数量或当前页序号。 */
        size_t n = 0;
        /* 只累计从候选起点开始且连续空闲的页。 */
        while (n < count && owners[first + n] == 0)
            n++;
        /* 有已占用页截断连续段时跳过这一起点，不修改所有者台账。 */
        if (n != count)
            continue;
        /* n 枚举当前请求的 count 张物理页，台账项与页按相同顺序对应。 */
        for (n = 0; n < count; n++)
            owners[first + n] = owner;
        /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
        int rc = 0;
        /* n 枚举当前请求的 count 张物理页，台账项与页按相同顺序对应。 */
        for (n = 0; n < count; n++) {
            /* page：临时映射的内核虚拟页指针，仅在本次窗口借用内有效。 */
            void *page;
            rc = scratch_begin(pa + n * PAGE_BYTES, &page);
            /* 遇到首个失败就终止本轮遍历，交由外层保留或回收已取得的资源。 */
            if (rc != 0)
                break;
            memset(page, 0, 4096);
            scratch_end();
        }
        /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
        if (rc != 0) {
            /* n 枚举当前请求的 count 张物理页，台账项与页按相同顺序对应。 */
            for (n = 0; n < count; n++)
                owners[first + n] = 0;
        /* 全部页清零成功后才发布首地址并推进搜索游标。 */
        } else {
            cursor = (first + count) % PAGE_COUNT;
            *out = pa;
        }
        irq_restore(old);
        return rc;
    }
    irq_restore(old);
    return -12;
}
/* 验证整段的所有权后统一归还，避免遇到错误时只释放前缀。 */
int physical_free(uint64_t pa, size_t count, uint32_t owner) {
    /* first：连续页区间的首个库存下标，零号对应 FIRST。 */
    size_t first;
    /* 空闲标志本身不能用作释放凭证，且整段必须位于库存中。 */
    if (owner == 0 || page_run(pa, count, &first) != 0)
        return -22;
    /* i 是当前区间从零开始的元素下标，达到上界时该元素已不属于区间。 */
    /* i：连续归还区间中的相对页号。 */
    for (size_t i = 0; i < count; i++)
        /* 任一页不属调用者即拒绝整次归还，检查完成前不写台账。 */
        if (owners[first + i] != owner)
            return -22;
    /* i 是当前区间从零开始的元素下标，达到上界时该元素已不属于区间。 */
    /* i：连续归还区间中的相对页号。 */
    for (size_t i = 0; i < count; i++)
        owners[first + i] = 0;
    cursor = first;
    return 0;
}
/* 核对旧所有者并转移一页的所有权，物理地址与页内容保留。 */
int physical_transfer(uint64_t pa, uint32_t old_owner, uint32_t new_owner) {
    /* slot：物理页在所有权台账中的槽号。 */
    size_t slot;
    /* 只有整页确实属于旧持有者且两个所有者有效时，才能交接。 */
    if (old_owner == 0 || new_owner == 0 || page_run(pa, 1, &slot) != 0 ||
        owners[slot] != old_owner)
        return -22;
    owners[slot] = new_owner;
    return 0;
}
/* 在启动根表安装 DMA 子树，供需要共享该窗口的地址空间引用。 */
uint64_t physical_dma_root_pte(void) {
    /* pte：安装在启动根表中的 DMA 非叶项。 */
    uint64_t pte = pointer_pte((uint64_t)dma_l1 - KERNEL_OFFSET);
    /* DMA_WINDOW 对应 Sv39 根索引 257；冲突用零 PTE 报告。 */
    return publish(&__boot_page_tables_start[257], pte) == 0 ? pte : 0;
}
/* 将连续物理页映入内核 DMA 窗口，使 CPU 可与设备共享数据。 */
uint64_t physical_dma_map(uint64_t pa, size_t count) {
    /* first：连续页区间的首个库存下标，零号对应 FIRST。 */
    size_t first;
    /* 必须可定位整个物理区间且共享 DMA 根项已安装，才可填写 DMA 叶子。 */
    if (page_run(pa, count, &first) != 0 || physical_dma_root_pte() == 0)
        return 0;
    /* i 是物理库存下标；每组 512 项是一张 L0 表，商选表、余数选叶。 */
    /* i：物理页在整块库存中的绝对序号。 */
    for (size_t i = first; i < first + count; i++)
        /* 活动 DMA 别名必须先解除，不能覆盖尚在使用的叶子。 */
        if (dma_l0[i / 512][i % 512] != 0)
            return 0;
    /* i 是物理库存下标；每组 512 项是一张 L0 表，商选表、余数选叶。 */
    /* i：物理页在整块库存中的绝对序号。 */
    for (size_t i = first; i < first + count; i++) {
        /* child：本次 L1 槽要指向的 L0 表物理地址。 */
        uint64_t child = (uint64_t)dma_l0[i / 512] - KERNEL_OFFSET;
        /* 目标 L1 槽必须为空或已经指向这张静态 L0。 */
        if (publish(&dma_l1[i / 512], pointer_pte(child)) != 0)
            return 0;
        /* 一页表的 4096 字节除以 8 得 512 项，商选表、余数选槽。 */
        dma_l0[i / 512][i % 512] = pointer_pte(FIRST + i * PAGE_BYTES) | MEMORY_FLAGS;
    }
    tlb_all();
    return DMA_WINDOW + first * PAGE_BYTES;
}
/* 先核对全部 DMA 叶子，再撤销相应映射并同步本地 TLB。 */
int physical_dma_unmap(uint64_t pa, size_t count) {
    /* first：连续页区间的首个库存下标，零号对应 FIRST。 */
    size_t first;
    /* 非法物理页段没有对应的 DMA 叶子范围。 */
    if (page_run(pa, count, &first) != 0)
        return -22;
    /* i 是物理库存下标；每组 512 项是一张 L0 表，商选表、余数选叶。 */
    /* i：物理页在整块库存中的绝对序号。 */
    for (size_t i = first; i < first + count; i++)
        /* 核对物理页号和权限位后才清除，可避免撤走其他对象的映射。 */
        if (dma_l0[i / 512][i % 512] != (pointer_pte(FIRST + i * PAGE_BYTES) | MEMORY_FLAGS))
            return -5;
    /* i 是物理库存下标；每组 512 项是一张 L0 表，商选表、余数选叶。 */
    /* i：物理页在整块库存中的绝对序号。 */
    for (size_t i = first; i < first + count; i++)
        dma_l0[i / 512][i % 512] = 0;
    tlb_all();
    return 0;
}
/* 以普通内核所有者身份申请一张清零的 4 KiB 物理页。 */
int32_t oslab_page_alloc(uint64_t *out) {
    return physical_alloc(1, 1, 4096, out);
}
/* 核对普通内核所有权，归还一张 4 KiB 物理页。 */
int32_t oslab_page_free(uint64_t pa) {
    return physical_free(pa, 1, 1);
}

/* 页表只允许通过已知owner的物理页访问；完整遍历不修改任何状态。 */
/**
 * @brief 核对物理页属于页表所有者后，访问一个 8 字节 Sv39 表项。
 * @param table 待访问页表的物理页起址。
 * @param slot 表或队列中要处理的槽位。
 * @param value 输出指定槽中原有的 PTE。
 * @return 成功返回 0；失败返回负错误码。
 */
static int table_read(uint64_t table, size_t slot, uint64_t *value) {
    /* index：待访问表页在页池台账中的下标，须属于页表所有者。 */
    size_t index;
    /* 台账值 2 保留给页表，普通数据页不能按 PTE 数组读写。 */
    if (page_run(table, 1, &index) != 0 || owners[index] != 2)
        return -5;
    return physical_read(table, slot * 8, value, 8);
}
/**
 * @brief 核对物理页属于页表所有者后，访问一个 8 字节 Sv39 表项。
 * @param table 待访问页表的物理页起址。
 * @param slot 表或队列中要处理的槽位。
 * @param value 待发布到 PTE 或写回给调用者的 64 位值。
 * @return 成功返回 0；失败返回负错误码。
 */
static int table_write(uint64_t table, size_t slot, uint64_t value) {
    /* index：待访问表页在页池台账中的下标，须属于页表所有者。 */
    size_t index;
    /* 台账值 2 保留给页表，普通数据页不能按 PTE 数组读写。 */
    if (page_run(table, 1, &index) != 0 || owners[index] != 2)
        return -5;
    return physical_write(table, slot * 8, &value, 8);
}
/**
 * @brief 检查表页的 512 项，将是否全部为零写入输出参数。
 * @param table 待访问页表的物理页起址。
 * @param empty 输出表内是否所有条目均为零。
 * @return 成功返回 0；失败返回负错误码。
 */
static int table_empty(uint64_t table, bool *empty) {
    *empty = true;
    /* values：整张表快照，一页含 512 个八字节 PTE。 */
    uint64_t values[512];
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = physical_read(table, 0, values, 4096);
    /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
    if (rc != 0)
        return rc;
    /* i 是当前区间从零开始的元素下标，达到上界时该元素已不属于区间。 */
    /* i：当前检查的表项序号。 */
    for (size_t i = 0; i < 512; i++)
        /* 扫到任一非零项即可确定表页仍在使用。 */
        if (values[i] != 0) {
            *empty = false;
            break;
        }
    return 0;
}
/**
 * @brief 判定地址位于允许的用户范围并按 4 KiB 对齐。
 * @param va 操作对应的用户虚拟字节地址。
 * @return 可作为用户页起址时为 true。
 */
static bool user_page(uint64_t va) {
    return va >= USER_LOW && va < USER_END && (va & 4095) == 0;
}
/**
 * @brief 比较当前 satp 的物理页号与指定空间的根表。
 * @param space 操作所属的内核地址空间描述符。
 * @return 当前 hart 正在使用该根时为 true。
 */
static bool active(Space *space) {
    return (satp_read() & PPN_MASK) == (space->root >> 12);
}
/**
 * @brief 若目标根正在使用，按虚拟地址失效本地 TLB 条目。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 */
static void fence_page(Space *space, uint64_t va) {
    /* 活动地址空间可能缓存旧翻译，需要在修改处使该页失效。 */
    if (active(space))
        __asm__ volatile("sfence.vma %0, zero" ::"r"(va) : "memory");
}
/* 仅在根配置改变时安装 satp 并执行全地址转换同步。 */
void space_activate_satp(uint64_t next) {
    /* 同根进入不替map/unmap补刷TLB；修改映射的操作自己承担失效义务。 */
    /* 根配置相同就保留翻译；真正换根时写 satp 并同步。 */
    if (satp_read() != next) {
        __asm__ volatile("csrw satp, %0" ::"r"(next) : "memory");
        tlb_all();
    }
}
/** @brief 一层遍历结果，记录原表页、槽号和 PTE 快照。 */
struct path_entry {
    uint64_t table, /**< 包含目标槽的页表物理地址。 */
        pte; /**< 读取时保存的原表项位模式。 */
    size_t slot; /**< 表内的九位 VPN 索引。 */
};
/**
 * @brief 从 Sv39 根表逐层验证非叶和叶子格式，记录每层访问位置供查询和撤销。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param path 按层号索引的三项输出，记录各级表页、槽号和原 PTE。
 * @return 成功返回 0；失败返回负错误码。
 */
static int walk(Space *space, uint64_t va, struct path_entry path[3]) {
    /* 仅对课程用户区遍历，内核共享根项不经此入口查询。 */
    if (va < USER_LOW || va >= USER_END)
        return -22;
    /* table：包含目标槽的页表物理地址。 */
    uint64_t table = space->root;
    /* 从第 2 层向第 0 层下降，逐段使用地址中各 9 位 VPN。 */
    /* level：遍历的 Sv39 层级，2 表示根，0 表示最终叶表。 */
    for (int level = 2; level >= 0; level--) {
        /* slot：表内的九位 VPN 索引。 */
        size_t slot = vpn(va, (unsigned)level);
        /* pte：读取时保存的原表项位模式。 */
        uint64_t pte;
        /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
        int rc = table_read(table, slot, &pte);
        /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
        if (rc != 0)
            return rc;
        /* V 位未置表示该路径尚无映射，向调用者报告 ENOENT。 */
        if ((pte & PTE_V) == 0)
            return -2;
        /* 到达最底层时必须看到合法叶子；上层应是子表指针。 */
        if (level == 0) {
            /* L0 不能继续指向下层，Sv39 还保留了 W=1、R=0 的非法编码。 */
            if ((pte & PTE_LEAF) == 0 || ((pte & PTE_W) != 0 && (pte & PTE_R) == 0))
                return -5;
        /* 非叶子只允许有效位与物理页号；出现权限位或保留位即拒绝继续遍历。 */
        } else if ((pte & ~((PPN_MASK << 10) | PTE_V)) != 0)
            return -5;
        path[level] = (struct path_entry){table, pte, slot};
        table = table_pa(pte);
    }
    return 0;
}
/* 查询一字节所在的用户地址映射，给出含页内偏移的物理地址、权限和页大小。 */
int space_lookup(Space *space, uint64_t va, struct oslab_mapping *out) {
    /* 空空间或空输出对象都不能承载查询。 */
    if (space == NULL || out == NULL)
        return -22;
    /* path：从根到叶的三级路径记录，索引与层级一致。 */
    struct path_entry path[3];
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = walk(space, va, path);
    /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
    if (rc != 0)
        return rc;
    /* pte：读取时保存的原表项位模式。 */
    uint64_t pte = path[0].pte;
    /* 4095 是页内低 12 位的掩码，需将原 VA 的这部分拼回物理页首地址。 */
    *out = (struct oslab_mapping){table_pa(pte) | (va & 4095),
                                  /* PTE_U 对应公开权限的位 3，其余 RWX 位右移一位换算。 */
                                  ((pte & PTE_LEAF) >> 1) | ((pte & PTE_U) != 0 ? 8 : 0), 4096};
    return 0;
}
/**
 * @brief 检查用户权限位集合，要求含 U 和有效访问权限，且 W 必须同时具有 R。
 * @param flags 课程 ABI 的 R、W、X、U 语义权限。
 * @return 权限可编码为课程支持的叶子时为 true。
 */
static bool valid_flags(uint64_t flags) {
    return (flags & ~UINT64_C(15)) == 0 && (flags & 8) != 0 && (flags & 7) != 0 &&
           ((flags & 2) == 0 || (flags & 1) != 0);
}
/**
 * @brief 在三级页表中安装新叶子，按需分配子表，失败时逆序撤销本次新增的链接。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param pa 页对齐的物理字节地址。
 * @param bits 移入叶子 PTE 的硬件权限位。
 * @return 成功返回 0；失败返回负错误码。
 */
static int map_leaf(Space *space, uint64_t va, uint64_t pa, uint64_t bits) {
    /* path：从根到叶的三级路径记录，索引与层级一致。 */
    struct path_entry path[3];
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = walk(space, va, path);
    /* 遍历成功表明目标已有映射，返回 EEXIST 并保留原页。 */
    if (rc == 0)
        return -17;
    /* ENOENT 表示可以新建；表结构错误等其他原因必须原样返回。 */
    if (rc != -2)
        return rc;
    /* 最多新增两张子表；失败时仅逆序撤销本次新增的链接与表页。 */
    /** @brief 一次新增子表的恢复记录，保存父表物理页、槽号与新子表页。 */
    struct {
        uint64_t parent, /**< 新建链接所在的父表物理页。 */
            child; /**< 本次新分配的子表物理页。 */
        size_t slot; /**< 表内的九位 VPN 索引。 */
    /* made：本次建图新增的至多两项父子链接，失败时倒序撤销。 */
    } made[2];
    /* count：已登记的新链接数量。 */
    size_t count = 0;
    /* table：包含目标槽的页表物理地址。 */
    uint64_t table = space->root;
    /* 从第 2 层向第 0 层下降，逐段使用地址中各 9 位 VPN。 */
    /* level：遍历的 Sv39 层级，2 表示根，0 表示最终叶表。 */
    for (int level = 2; level > 0; level--) {
        /* slot：表内的九位 VPN 索引。 */
        size_t slot = vpn(va, (unsigned)level);
        /* old：建立新链接前槽中已有的表项。 */
        uint64_t old;
        rc = table_read(table, slot, &old);
        /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
        if (rc != 0)
            goto rollback;
        /* 已存在的上级项沿用其子表，空项才需要申请新表。 */
        if ((old & PTE_V) != 0) {
            /* 上级槽若已有叶子，继续下钻会把数据页当作页表。 */
            if ((old & PTE_LEAF) != 0) {
                rc = -5;
                goto rollback;
            }
            table = table_pa(old);
        /* 空父项需要分配并登记新子表，以便后续步骤失败时撤销。 */
        } else {
            /* child：本次新分配的子表物理页。 */
            uint64_t child;
            rc = physical_alloc(2, 1, 4096, &child);
            /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
            if (rc != 0)
                goto rollback;
            rc = table_write(table, slot, pointer_pte(child));
            /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
            if (rc != 0) {
                (void)physical_free(child, 1, 2);
                goto rollback;
            }
            made[count].parent = table;
            made[count].slot = slot;
            made[count].child = child;
            count++;
            table = child;
        }
    }
    rc = table_write(table, vpn(va, 0),
                     /* A 位为 64；仅可写映射预置 D 位 128，避免首次写依赖缺页修复。 */
                     pointer_pte(pa) | bits | 64 | ((bits & PTE_W) != 0 ? 128 : 0));
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0) {
        fence_page(space, va);
        return 0;
    }
rollback:
    /* 从最近创建的子表向根逆序撤销，保留调用前已有的表。 */
    while (count != 0) {
        count--;
        /* 必须先断开父项，才能安全归还其指向的表页。 */
        if (table_write(made[count].parent, made[count].slot, 0) != 0)
            kernel_fail("撤回页表链接失败");
        fence_page(space, va);
        /* 归还本次创建的表页失败表明台账与页表已不一致。 */
        if (physical_free(made[count].child, 1, 2) != 0)
            kernel_fail("归还新页表失败");
    }
    fence_page(space, va);
    return rc;
}
/**
 * @brief 核对页对齐、权限和物理页归属后安装用户叶子。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param pa 页对齐的物理字节地址。
 * @param flags 课程 ABI 的 R、W、X、U 语义权限。
 * @return 成功返回 0；失败返回负错误码。
 */
static int map_user(Space *space, uint64_t va, uint64_t pa, uint64_t flags) {
    /* slot：物理页在所有权台账中的槽号。 */
    size_t slot;
    /* 用户叶子需要有效权限并位于页对齐的用户区。 */
    if (!user_page(va) || !valid_flags(flags))
        return -22;
    /* 台账以 user + 3 表示空间所有权；阻止将其他空间的页映给本空间。 */
    if (page_run(pa, 1, &slot) != 0 || owners[slot] != space->user + 3)
        return -1;
    return map_leaf(space, va, pa, ((flags & 7) << 1) | PTE_U);
}
/**
 * @brief 撤销用户映射，回收已空的子表，并输出原来映射的物理页地址。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param out 输出被解除映射的物理页起址。
 * @return 成功返回 0；失败返回负错误码。
 */
static int unmap_user(Space *space, uint64_t va, uint64_t *out) {
    /* unmap 接受页起址，任意页内地址都不能冒充另一个请求。 */
    if (!user_page(va))
        return -22;
    /* path：从根到叶的三级路径记录，索引与层级一致。 */
    struct path_entry path[3];
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = walk(space, va, path);
    /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
    if (rc != 0)
        return rc;
    /* 此入口只撤销 U 页，内核可见的共享叶子不交还给用户。 */
    if ((path[0].pte & PTE_U) == 0)
        return -2;
    rc = table_write(path[0].table, path[0].slot, 0);
    /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
    if (rc != 0)
        return rc;
    fence_page(space, va);
    /* 从叶表逐层尝试回收，只处理可能变空的两层子表。 */
    /* level：自叶向根回收时正在检查的层。 */
    for (size_t level = 0; level < 2; level++) {
        /* empty：本层子表是否所有项均为零。 */
        bool empty;
        rc = table_empty(path[level].table, &empty);
        /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
        if (rc != 0)
            return rc;
        /* 表仍含其他条目，必须保留该表和它以上的祖先。 */
        if (!empty)
            break;
        rc = table_write(path[level + 1].table, path[level + 1].slot, 0);
        /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
        if (rc != 0)
            return rc;
        fence_page(space, va);
        rc = physical_free(path[level].table, 1, 2);
        /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
        if (rc != 0)
            return rc;
    }
    *out = table_pa(path[0].pte);
    return 0;
}
/**
 * @brief 遍历非活动空间的私有子树。子表在递归处理后从父表摘除并释放，普通数据页归还页池，设备页仅清除映射。
 * @param space 操作所属的内核地址空间描述符。
 * @param table 待访问页表的物理页起址。
 * @param level Sv39 页表层级，根为 2、叶表为 0。
 * @return 成功返回 0；失败返回负错误码。
 */
static int reclaim(Space *space, uint64_t table, unsigned level) {
    /* 按物理表的 512 个槽遍历，空项跳过、子表递归、叶子按归属处理。 */
    /* slot：表内的九位 VPN 索引。 */
    for (size_t slot = 0; slot < 512; slot++) {
        /* pte：读取时保存的原表项位模式。 */
        uint64_t pte;
        /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
        int rc = table_read(table, slot, &pte);
        /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
        if (rc != 0)
            return rc;
        /* 无效槽没有子树和物理页，继续检查下一槽。 */
        if ((pte & PTE_V) == 0)
            continue;
        /* pa：从当前 PTE 的页号解码出的物理基址，可指向下级表、普通数据页或设备。 */
        uint64_t pa = table_pa(pte);
        /* 无 RWX 位的有效项编码下级表，先回收其子树再断开父项。 */
        if ((pte & PTE_LEAF) == 0) {
            /* 最底层仍指向子表属于损坏页表，无法按有效叶子回收。 */
            if (level == 0)
                return -5;
            rc = reclaim(space, pa, level - 1);
            /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
            if (rc == 0)
                rc = table_write(table, slot, 0);
            /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
            if (rc == 0)
                rc = physical_free(pa, 1, 2);
        /* 这里是叶子映射，按页归属归还物理页或仅移除设备映射。 */
        } else {
            /* 用户私有普通页必须位于 L0；其他层出现叶子不按单页归还。 */
            if (level != 0)
                return -5;
            /* 0x101000 和 0x10000000 对应平台设备窗口，物理页池不拥有这些设备地址。 */
            rc = (pa == 0x101000 || pa == 0x10000000) ? 0 : physical_free(pa, 1, space->user + 3);
            /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
            if (rc == 0)
                rc = table_write(table, slot, 0);
        }
        /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
        if (rc != 0)
            return rc;
    }
    return 0;
}
/* 释放非活动空间的私有用户页及页表，释放前先断开共享高位根项。 */
int space_destroy(Space *space) {
    /* 没有空间对象时无法读取根表。 */
    if (space == NULL)
        return -22;
    /* 活动根仍可能用于当前访存；销毁请求返回 EBUSY。 */
    if (active(space))
        return -16;
    /* 高位根项只引用框架映射；撤去引用后，递归只处理私有低位子树。 */
    /* 从 256 开始的四个根项属于共享内核区，不能递归回收其子树。 */
    /* slot：高位根项序号，指向内核共享映射。 */
    for (size_t slot = 256; slot < 260; slot++) {
        /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
        int rc = table_write(space->root, slot, 0);
        /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
        if (rc != 0)
            return rc;
    }
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = reclaim(space, space->root, 2);
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0)
        rc = physical_free(space->root, 1, 2);
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0)
        oslab_heap_free(space);
    return rc;
}
/* 创建私有根页表并接入内核共享映射，全部建立成功后才交付空间对象。 */
int space_new(uint32_t user, bool task_owned, Space **out) {
    /* user + 3 必须留在可表示的用户所有者范围，并保留 UINT32_MAX 的特殊用途。 */
    if (out == NULL || user >= UINT32_MAX - 3)
        return -22;
    /* space：内核地址空间描述符。 */
    Space *space = oslab_heap_alloc(sizeof(*space), 0);
    /* 描述符分配失败时报告 ENOMEM，尚未分配根表页。 */
    if (space == NULL)
        return -12;
    memset(space, 0, sizeof(*space));
    space->user = user;
    space->task_owned = task_owned;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    /* 页表使用所有者 2，根表占一张按 4096 对齐的页。 */
    int rc = physical_alloc(2, 1, 4096, &space->root);
    /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
    if (rc != 0) {
        oslab_heap_free(space);
        return rc;
    }
    /* 固定 virt 机器的 RTC 与 UART 分别在 0x101000 和 0x10000000；仅 S 态可读写。 */
    rc = map_leaf(space, 0x101000, 0x101000, PTE_R | PTE_W);
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0)
        rc = map_leaf(space, 0x10000000, 0x10000000, PTE_R | PTE_W);
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0)
        /* 从 256 开始的四个根项属于共享内核区，不能递归回收其子树。 */
        /* slot：高位根项序号，指向内核共享映射。 */
        for (size_t slot = 256; slot < 260; slot++) {
            rc = table_write(space->root, slot, __boot_page_tables_start[slot]);
            /* 遇到首个失败就终止本轮遍历，交由外层保留或回收已取得的资源。 */
            if (rc != 0)
                break;
        }
    /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
    if (rc != 0) {
        (void)space_destroy(space);
        return rc;
    }
    *out = space;
    return 0;
}
/* 分配清零页、可选复制初始字节并负责失败回收，成功后将页映射给用户。 */
int space_new_page(Space *space, uint64_t va, uint64_t flags, const void *source, size_t length) {
    /* 初始内容最多一页；非零长度必须伴随有效源指针。 */
    if (space == NULL || length > 4096 || (length != 0 && source == NULL))
        return -22;
    /* pa：从物理页台账取得或将要归还的页起始物理地址。 */
    uint64_t pa;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = physical_alloc(space->user + 3, 1, 4096, &pa);
    /* 前一步返回负错误码，当前路径结束或进入资源回收。 */
    if (rc != 0)
        return rc;
    /* 空页已经在分配时清零，仅有初始内容时需要额外的物理写。 */
    if (length != 0)
        rc = physical_write(pa, 0, source, length);
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0)
        rc = map_user(space, va, pa, flags);
    /* 建图或填充失败后撤销新页；回收本次页失败属于内部错误。 */
    if (rc != 0 && physical_free(pa, 1, space->user + 3) != 0)
        kernel_fail("归还用户页失败");
    return rc;
}
/**
 * @brief 逐页预检整个用户范围，再建立零页映射，失败时回收本次已建立的前缀。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param count 处理的连续基本页数，每页 4096 字节。
 * @param flags 课程 ABI 的 R、W、X、U 语义权限。
 * @return 成功返回 0；失败返回负错误码。
 */
static int zero_range(Space *space, uint64_t va, uint64_t count, uint64_t flags) {
    /* 权限即使在零页请求中也要先验证。 */
    if (!valid_flags(flags))
        return -22;
    /* 请求零页表示空区间，成功返回且不修改页表。 */
    if (count == 0)
        return 0;
    /* 按剩余用户页数检查末界，避免页数乘 4096 后回绕。 */
    if (!user_page(va) || count > (USER_END - va) / 4096)
        return -22;
    /* end：请求区间的末端虚拟地址，不含该位置。 */
    uint64_t end = va + count * 4096;
    /* mapping：译址所得的物理地址、语义权限与页大小。 */
    struct oslab_mapping mapping;
    /* address 每次前进一页，依次处理整个半开区间。 */
    /* address：当前处理的用户虚拟页的起点。 */
    for (uint64_t address = va; address < end; address += 4096) {
        /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
        int rc = space_lookup(space, address, &mapping);
        /* 预检期望查无映射；已有映射返回 EEXIST，其他错误原样传出。 */
        if (rc != -2)
            /* 查到已有映射时返回 EEXIST，其他查表错误原样传出。 */
            return rc == 0 ? -17 : rc;
    }
    /* address 每次前进一页，依次处理整个半开区间。 */
    /* address：当前处理的用户虚拟页的起点。 */
    for (uint64_t address = va; address < end; address += 4096) {
        /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
        int rc = space_new_page(space, address, flags, NULL, 0);
        /* 本页建成后继续下一页；出现错误才撤销本次前缀。 */
        if (rc == 0)
            continue;
        /* 只回收本次提交的前缀，之前已存在的映射始终保持原样。 */
        /* address 指向第一个失败页，向前逐页回退即可恰好回收已提交的前缀。 */
        while (address > va) {
            address -= 4096;
            /* pa：从物理页台账取得或将要归还的页起始物理地址。 */
            uint64_t pa;
            /* 回滚需撤销叶子并归还物理页，两步都成功才能恢复库存一致性。 */
            if (unmap_user(space, address, &pa) != 0 || physical_free(pa, 1, space->user + 3) != 0)
                kernel_fail("回滚用户范围失败");
        }
        return rc;
    }
    return 0;
}
/* 检查请求覆盖的各用户页均具有正确权限和归属，包括首尾不完整页。 */
int user_validate(Space *space, uint64_t va, uint64_t length, bool to_user) {
    /* 空区间无需访问任何用户页或缓冲区。 */
    if (length == 0)
        return 0;
    /* end：请求区间的末端虚拟地址，不含该位置。 */
    uint64_t end;
    /* 先查起址加长度是否回绕，防止高地址绕成很小的合法末地址。 */
    if (__builtin_add_overflow(va, length, &end))
        return -75;
    /* 整个半开区间必须落在该空间的用户地址范围内。 */
    if (space == NULL || va < USER_LOW || end > USER_END)
        return -14;
    /* required：本次复制方向要求在用户页上具备的读或写权限位。 */
    /* 写入用户区要求 W 权限，从用户区取数据要求 R 权限。 */
    uint64_t required = to_user ? 2 : 1;
    /* 从首地址向下对齐的页开始，连同尾部不足一页的部分一起预检。 */
    /* address：当前处理的用户虚拟页的起点。 */
    for (uint64_t address = va & ~UINT64_C(4095); address < end; address += 4096) {
        /* mapping：译址所得的物理地址、语义权限与页大小。 */
        struct oslab_mapping mapping;
        /* slot：物理页在所有权台账中的槽号。 */
        size_t slot;
        /* 同时核对 U 位、读写权限、页池边界和物理所有者，才可借窗口访问该页。 */
        if (space_lookup(space, address, &mapping) != 0 || (mapping.permissions & 8) == 0 ||
            (mapping.permissions & required) == 0 || page_run(mapping.physical, 1, &slot) != 0 ||
            owners[slot] != space->user + 3)
            return -14;
    }
    return 0;
}
/**
 * @brief 关中断后预检用户全范围，再按物理页边界分段复制。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param buffer 参与本次复制的内核缓冲区，方向由布尔参数决定。
 * @param length 可使用或请求处理的字节数。
 * @param to_user 为真时验证用户写权限或写向用户，否则验证读权限或从用户读取。
 * @return 成功返回 0；失败返回负错误码。
 */
static int user_copy(Space *space, uint64_t va, void *buffer, size_t length, bool to_user) {
    /* 从全范围预检到复制结束都不切换，错误不能留下部分写入。 */
    /* old：开始关中断操作之前的 sstatus，用于恢复原 SIE。 */
    uint64_t old = irq_save();
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_validate(space, va, length, to_user);
    /* done 只累计已处理字节；每次重新定位当前虚拟地址所在页。 */
    /* done：已验证并复制完成的字节数。 */
    for (size_t done = 0; rc == 0 && done < length;) {
        /* mapping：译址所得的物理地址、语义权限与页大小。 */
        struct oslab_mapping mapping;
        rc = space_lookup(space, va + done, &mapping);
        /* 遇到首个失败就终止本轮遍历，交由外层保留或回收已取得的资源。 */
        if (rc != 0) {
            rc = -5;
            break;
        }
        /* offset：当前物理页中的字节偏移，用于将复制分段至页尾。 */
        /* n：当前页实际可复制的字节数。 */
        size_t offset = (size_t)(mapping.physical & 4095), n = 4096 - offset;
        /* 当前页剩余容量大于请求余量时，只复制剩余的请求字节。 */
        if (n > length - done)
            n = length - done;
        rc = physical_access(mapping.physical - offset, offset, (uint8_t *)buffer + done, n,
                             to_user);
        done += n;
    }
    irq_restore(old);
    return rc;
}
/* 预检用户源区间后，将完整内容复制到内核缓冲区。 */
int user_copy_in(Space *space, void *dst, uint64_t va, size_t length) {
    return user_copy(space, va, dst, length, false);
}
/* 预检用户目标区间后，将内核字节复制到对应用户页。 */
int user_copy_out(Space *space, uint64_t va, const void *src, size_t length) {
    return user_copy(space, va, (void *)src, length, true);
}
/* 创建供调用者管理的地址空间，成功后写出不透明句柄。 */
int32_t oslab_space_create(void **out) {
    /* 输出指针不能为空，成功路径需要向其中发布结果。 */
    if (out == NULL)
        return -22;
    /* space：内核地址空间描述符。 */
    Space *space;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = space_new(next_user++, false, &space);
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0)
        *out = space;
    return rc;
}
/* 销毁由调用者持有的地址空间，任务所拥有的空间由任务回收路径释放。 */
int32_t oslab_space_destroy(void *handle) {
    /* space：内核地址空间描述符。 */
    Space *space = handle;
    /* 空句柄不能销毁；有效句柄继续检查其所有权。 */
    /* 归任务所有的空间须通过任务回收路径释放。 */
    return space == NULL ? -22 : space->task_owned ? -1 : space_destroy(space);
}
/* 将调用者的一张物理页转交给地址空间并建立用户映射，失败恢复原所有者。 */
int32_t oslab_space_map(void *handle, uint64_t va, uint64_t pa, uint64_t flags) {
    /* space：内核地址空间描述符。 */
    Space *space = handle;
    /* 缺少空间或权限非法时，提前返回以保持物理页归属。 */
    if (space == NULL || !valid_flags(flags))
        return -22;
    /* 必须先从普通内核所有者 1 接管物理页，才允许发布用户叶子。 */
    if (physical_transfer(pa, 1, space->user + 3) != 0)
        return -22;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = map_user(space, va, pa, flags);
    /* 建图失败后归还原持有者；恢复失败表示进入不可继续的所有权状态。 */
    if (rc != 0 && physical_transfer(pa, space->user + 3, 1) != 0)
        kernel_fail("恢复用户页owner失败");
    return rc;
}
/* 解除一页映射并将物理页所有权还给调用者。 */
int32_t oslab_space_unmap(void *handle, uint64_t va, uint64_t *out) {
    /* space：内核地址空间描述符。 */
    Space *space = handle;
    /* 有效空间及可写输出地址是交还物理页的前提。 */
    if (space == NULL || out == NULL)
        return -22;
    /* pa：从物理页台账取得或将要归还的页起始物理地址。 */
    uint64_t pa;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = unmap_user(space, va, &pa);
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0)
        rc = physical_transfer(pa, space->user + 3, 1);
    /* 上一步已经成功，才可继续提交下一个操作或发布结果。 */
    if (rc == 0)
        *out = pa;
    return rc;
}
/* 查询一字节所在的用户地址映射，给出含页内偏移的物理地址、权限和页大小。 */
int32_t oslab_space_lookup(void *handle, uint64_t va, struct oslab_mapping *out) {
    return space_lookup(handle, va, out);
}
/* 逐页预检整个用户范围，再建立零页映射，失败时回收本次已建立的前缀。 */
int32_t oslab_space_map_zeroed_range(void *handle, uint64_t va, uint64_t count, uint64_t flags) {
    /* 公开操作需要有效地址空间句柄。 */
    return handle == NULL ? -22 : zero_range(handle, va, count, flags);
}
/**
 * @brief 为公开 ABI 检查句柄、缓冲区和长度，再调用按页复制实现。
 * @param handle 由地址空间接口交付的内核句柄。
 * @param buffer 参与本次复制的内核缓冲区，方向由布尔参数决定。
 * @param va 操作对应的用户虚拟字节地址。
 * @param length 可使用或请求处理的字节数。
 * @param to_user 为真时验证用户写权限或写向用户，否则验证读权限或从用户读取。
 * @return 成功时返回请求字节数，失败为负错误码。
 */
static int64_t public_copy(void *handle, void *buffer, uint64_t va, uint64_t length, bool to_user) {
    /* 没有句柄，无法校验本次用户地址访问。 */
    if (handle == NULL)
        return -22;
    /* 空区间无需访问任何用户页或缓冲区。 */
    if (length == 0)
        return 0;
    /* 字节数须能以有符号 64 位成功结果返回。 */
    if (length > INT64_MAX)
        return -75;
    /* 非零复制需要实际内核缓冲区。 */
    if (buffer == NULL)
        return -22;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_copy(handle, va, buffer, (size_t)length, to_user);
    /* 成功返回传输字节数，负错误码原样传出。 */
    return rc == 0 ? (int64_t)length : rc;
}
/* 把用户虚拟地址处的字节完整读入内核缓冲区。 */
int64_t oslab_space_copy_in(void *handle, void *out, uint64_t va, uint64_t length) {
    return public_copy(handle, out, va, length, false);
}
/* 把内核缓冲区的字节完整写入用户空间。 */
int64_t oslab_space_copy_out(void *handle, uint64_t va, const void *source, uint64_t length) {
    return public_copy(handle, (void *)source, va, length, true);
}
/* 切换到指定空间；空句柄选择启动内核根，MODE 使用 Sv39。 */
int32_t oslab_space_activate(void *handle) {
    /* space：内核地址空间描述符。 */
    Space *space = handle;
    /* root：待激活空间（或启动空间）的根表物理起址。 */
    uint64_t root =
        /* 空句柄选择启动根；有效句柄则读取该空间的根页物理地址。 */
        space == NULL ? (uint64_t)__boot_page_tables_start - KERNEL_OFFSET : space->root;
    /* satp 位 63..60 放 Sv39 模式编码 8，低位根号来自物理页起址右移 12。 */
    space_activate_satp((UINT64_C(8) << 60) | (root >> 12));
    return 0;
}
/* 从页对齐的初始上界建立用户堆，初始 break 同时也是可缩小到的下界。 */
int32_t oslab_space_brk_init(void *handle, uint64_t initial) {
    /* space：内核地址空间描述符。 */
    Space *space = handle;
    /* 初始 break 必须按页对齐且处于允许堆区，不能进入栈保护范围。 */
    if (space == NULL || initial < USER_LOW || initial > USER_GUARD || (initial & 4095) != 0)
        return -22;
    /* 堆已初始化时拒绝重复设置，以免遗失现有映射和下界。 */
    if (space->heap_ready)
        return -17;
    space->heap_ready = true;
    space->heap_min = initial;
    space->heap_break = initial;
    return 0;
}
/* 查询或调整用户堆的字节上界，按页增减底层映射，成功后才提交新 break。 */
uint64_t oslab_space_brk(void *handle, uint64_t requested) {
    /* space：内核地址空间描述符。 */
    Space *space = handle;
    /* 未初始化时没有有效 break，按接口约定返回 0。 */
    if (space == NULL || !space->heap_ready)
        return 0;
    /* old：调整前的精确字节 break，查询或失败时保留。 */
    uint64_t old = space->heap_break;
    /* 查询、无变化或越界请求都保留旧 break；零是查询约定。 */
    if (requested == 0 || requested == old || requested < space->heap_min || requested > USER_GUARD)
        return old;
    /* old_end：旧、新 break 向上取整至 4 KiB 后的映射末界。 */
    uint64_t old_end = (old + 4095) & ~UINT64_C(4095),
             /* new_end：旧、新 break 向上取整至 4 KiB 后的映射末界。 */
             new_end = (requested + 4095) & ~UINT64_C(4095);
    /* 新页末界较高时增加零填充页，较低时归还多出的整页。 */
    if (new_end > old_end) {
        /* 11 = U|W|R；整段映射失败则维持旧 break。 */
        if (zero_range(space, old_end, (new_end - old_end) / 4096, 11) != 0)
            return old;
    /* 缩小时归还不再覆盖的完整页，同一页内移动 break 不触发回收。 */
    } else
        /* 从新旧页末界之间回收，仍含有保留字节的那一页不在该区间内。 */
        /* address：当前处理的用户虚拟页的起点。 */
        for (uint64_t address = new_end; address < old_end; address += 4096) {
            /* pa：从物理页台账取得或将要归还的页起始物理地址。 */
            uint64_t pa;
            /* 缩堆必须先断开用户映射、再归还物理页，任一步出错都不能报告新 break。 */
            if (unmap_user(space, address, &pa) != 0 || physical_free(pa, 1, space->user + 3) != 0)
                kernel_fail("回收用户堆失败");
        }
    space->heap_break = requested;
    return requested;
}
