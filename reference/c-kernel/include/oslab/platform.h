/** @file
 * 固定 RV64 QEMU 课程平台的硬件常量，与平台规范保持一致。
 * RAM/UART/RTC 的 BASE 是物理地址：启用分页后要使用有效映射才能访问，
 * 不能把任意物理地址直接当成高位内核指针。 */
#ifndef OSLAB_PLATFORM_H
#define OSLAB_PLATFORM_H

/** 固定 QEMU virt 的内存从物理地址 0x80000000 开始。 */
#define OSLAB_RAM_BASE 2147483648
/** 课程虚拟机给 guest 分配 256 MiB，乘以 1024 的平方即字节数。 */
#define OSLAB_RAM_SIZE 268435456
/** RAM 物理起点加 256 MiB，得到不包含在内存区间内的右端点。 */
#define OSLAB_RAM_END 2415919104
/* UART MMIO 范围、输入时钟和中断源，用于学生编写串口驱动。 */
/** 固定 virt 平台的第一路串口位于物理地址 0x10000000。 */
#define OSLAB_UART0_BASE 268435456
/** 平台为 UART 寄存器窗口声明 0x100 字节；访问前映射相应 MMIO 页。 */
#define OSLAB_UART0_SIZE 256
/** UART 输入时钟为平台提供的 3.6864 MHz，单位为每秒周期数。 */
#define OSLAB_UART0_INPUT_CLOCK_HZ 3686400
/** 平台为第一路 UART 分配 PLIC 中断源 10。 */
#define OSLAB_UART0_INTERRUPT 10
/* RTC MMIO 及启动器固定的时间参数；TIMEBASE 是 time CSR 的计数频率，
 * 不应与 UART 输入时钟混用。 */
/** virt 平台 RTC 的物理寄存器窗口位于 0x101000。 */
#define OSLAB_RTC_BASE 1052672
/** RTC 的 MMIO 窗口占一个 4 KiB 页。 */
#define OSLAB_RTC_SIZE 4096
/** 课程启动器选用固定起始日期以复现虚拟机时钟。 */
#define OSLAB_RTC_BASE_TIME "2000-01-01T00:00:00"
/** 课程将 RTC 关联到 QEMU 的虚拟时钟。 */
#define OSLAB_RTC_CLOCK "vm"
/** 课程启动配置选择 none，不启用额外的 RTC 漂移补偿。 */
#define OSLAB_RTC_DRIFTFIX "none"
/** 课程平台的 time 计数器每秒增加一千万 tick，换算秒数时使用此频率。 */
#define OSLAB_TIMEBASE_FREQUENCY_HZ 10000000

#endif /* OSLAB_PLATFORM_H */
