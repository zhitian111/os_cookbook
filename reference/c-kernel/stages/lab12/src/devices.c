/** @file
 * @brief 先映射八个 Virtio 窗口，按寄存器报告的设备编号逐个查找。
 */
#include "devices.h"
#include "memory.h"

#define DEVICE_VA UINT64_C(0xffffffc080000000)
#define DEVICE_COUNT 8u
/* DEVICE_VA 的第 38 至 30 位是 258，其余两级的起始下标都是 0。 */
#define ROOT_SLOT ((DEVICE_VA >> 30) & 0x1ffu)

extern uint64_t __boot_page_tables_start[];
static uint64_t device_l1[512] __attribute__((aligned(4096)));
static uint64_t device_l0[512] __attribute__((aligned(4096)));
static bool ready;

static uint64_t table_pointer(const void *table) {
    return ((((uint64_t)table - KERNEL_OFFSET) >> 12) << 10) | 1;
}

/** @brief 用两张静态表映射八个设备窗口。创建任务时整项复制到新根，设备仍然可达。 */
int devices_init(void) {
    if (ready)
        return 0;
    if (__boot_page_tables_start[ROOT_SLOT] != 0)
        return -5;
    for (size_t i = 0; i < DEVICE_COUNT; i++) {
        uint64_t pa = UINT64_C(0x10001000) + i * 4096;
        /* 只置 V、R、W、A、D，不允许用户访问和取指。 */
        device_l0[i] = ((pa >> 12) << 10) | UINT64_C(0xc7);
    }
    device_l1[0] = table_pointer(device_l0);
    __boot_page_tables_start[ROOT_SLOT] = table_pointer(device_l1);
    tlb_all();
    ready = true;
    return 0;
}

volatile uint32_t *device_find(uint32_t id, size_t *cursor) {
    if (!ready || cursor == NULL)
        return NULL;
    while (*cursor < DEVICE_COUNT) {
        volatile uint32_t *r = (volatile uint32_t *)(DEVICE_VA + (*cursor)++ * 4096);
        /* 前三个 32 位寄存器依次是 MagicValue、Version 和 DeviceID。 */
        if (r[0] == UINT32_C(0x74726976) && r[1] == 2 && r[2] == id)
            return r;
    }
    return NULL;
}
