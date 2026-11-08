/** @file
 * @brief 建立固定 virt 平台的 MMIO 窗口映射并按设备 ID 探测。
 */
/* 固定机器的8个MMIO窗口逐个探测；窗口编号不代表设备身份。 */
#include "devices.h"
#include "memory.h"
/** @brief 映射设备窗口的 L1，512 个八字节条目恰好一页。 */
static uint64_t device_l1[512] __attribute__((aligned(4096)));
/** @brief 每项映射一个 4 KiB MMIO 窗口的 L0。 */
static uint64_t device_l0[512] __attribute__((aligned(4096)));
/** @brief 标记共享设备映射已经可以使用。 */
static bool ready;
/** @brief 链接脚本保留的启动根表，作为高位设备根项的发布位置。 */
extern uint64_t __boot_page_tables_start[];
/** @brief 设备窗口高位基址，与 Sv39 根索引 258 对应，供内核通过 MMIO 访问。 */
#define DEVICE_VA UINT64_C(0xffffffc080000000)
/**
 * @brief 将静态内核页表的高位地址换算成子表物理页号。
 * @param table 正被遍历或检查的页表。
 * @return 只置 V 的非叶子 PTE。
 */
static uint64_t table_pointer(const void *table) {
    return ((((uint64_t)table - KERNEL_OFFSET) >> 12) << 10) | 1;
}
/* 为固定机器上的 VirtIO MMIO 窗口建立内核映射并同步 TLB。 */
int devices_init(void) {
    /* 映射已安装时直接复用，避免再写活动表。 */
    if (ready)
        return 0;
    /* 共享 DMA 根坏了时后续设备不能取得稳定缓冲区。 */
    if (physical_dma_root_pte() == 0)
        return -5;
    device_l1[0] = table_pointer(device_l0);
    /* 固定 virt 机器的八个连续 MMIO 窗口每个占一张 4 KiB 页。 */
    /* i：固定八个设备窗口中的序号。 */
    for (size_t i = 0; i < 8; i++) {
        /* pa：窗口物理基址，以 0x10001000 为首，每槽相隔一页。 */
        uint64_t pa = UINT64_C(0x10001000) + i * 4096;
        /* 页号左移 10 留出标志，0xc7 对应 V、R、W、A、D 位。 */
        device_l0[i] = ((pa >> 12) << 10) | UINT64_C(0xc7);
    }
    __boot_page_tables_start[258] = table_pointer(device_l1);
    tlb_all();
    ready = true;
    return 0;
}
/* 从游标指定的 MMIO 槽开始探测，匹配现代传输版本及设备 ID。 */
volatile uint32_t *device_find(uint32_t id, size_t *cursor) {
    /* 游标单调向后，达到 8 即已走完本机全部窗口。 */
    while (*cursor < 8) {
        /* r：当前探测窗口，寄存器访问宽度为 32 位。 */
        volatile uint32_t *r = (volatile uint32_t *)(DEVICE_VA + (*cursor)++ * 4096);
        /* offset 0 是小端“virt”魔数，下两个 32 位寄存器分别为现代版本 2 和设备类型编号。 */
        if (r[0] == UINT32_C(0x74726976) && r[1] == 2 && r[2] == id)
            return r;
    }
    return NULL;
}
