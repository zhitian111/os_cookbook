/** @file
 * @brief 在 S 态打断一个循环三次。开中断前先装好陷阱入口。
 */

#include "kernel.h"

/** @brief 按长度发送。缓冲区里的零字节也照发。 */
void uart_write(const void *bytes, size_t length) {
    const uint8_t *p = bytes;
    for (size_t i = 0; i < length; i++)
        oslab_uart_put(p[i]);
}

/** @brief 等发送保持寄存器空出来，再写一个字节。设备随时可能改变状态，所以通过 volatile 指针读取。 */
void oslab_uart_put(uint8_t byte) {
    volatile uint8_t *uart = (volatile uint8_t *)(uintptr_t)OSLAB_UART0_BASE;
    /* 偏移 5 是线路状态寄存器。第 5 位为 1，允许再写一个字节。 */
    while ((uart[5] & 0x20) == 0)
        __asm__ volatile("nop");
    uart[0] = byte;
}

/** @brief 只试一次。没有输入时返回 -1，这样能和真正收到的字节 0 区分开。 */
int32_t oslab_uart_try_get(void) {
    volatile uint8_t *uart = (volatile uint8_t *)(uintptr_t)OSLAB_UART0_BASE;
    /* 第 0 位为 1 才读偏移 0。读一次就取走一个字节。 */
    return (uart[5] & 1) != 0 ? (int32_t)uart[0] : -1;
}

/** @brief 关机前还得等移位寄存器送完最后几位。此时线路状态的第 6 位才会变成 1。 */
void oslab_uart_flush(void) {
    volatile uint8_t *uart = (volatile uint8_t *)(uintptr_t)OSLAB_UART0_BASE;
    while ((uart[5] & 0x40) == 0)
        __asm__ volatile("nop");
}

/** @brief 排空串口后请求关机。固件若意外返回，就停在这里。 */
_Noreturn void kernel_shutdown(void) {
    irq_off();
    oslab_uart_flush();
    (void)oslab_sbi_system_reset(0, 0);
    for (;;)
        __asm__ volatile("wfi");
}

/** @brief 把失败原因留在串口上，再关机。 */
_Noreturn void kernel_fail(const char *message) {
    oslab_printf("[C阶段参考] 内核错误：%s\n", message);
    kernel_shutdown();
}

/** @brief 主循环只读计数。真正改写计数、设置下一次期限的是陷阱处理函数。 */
_Noreturn void oslab_main(void) {
    uint64_t old_status, old_sie;
    __asm__ volatile("csrrci %0, sstatus, 2\ncsrr %1, sie"
                     : "=r"(old_status), "=r"(old_sie)::"memory");
    trap_install();
    oslab_printf("before: ticks=%u\n", clock_count());
    /* 10 MHz 下，一万拍是一毫秒。一秒后仍没数到三也要退出，留下读数。 */
    uint64_t start = ticks_now();
    if (oslab_sbi_time_set_timer(start + 10000).error)
        kernel_fail("TIME 设置失败");
    __asm__ volatile("csrw sie, %0\ncsrsi sstatus, 2" ::"r"(UINT64_C(32)) : "memory");
    while (clock_count() < 3 && ticks_now() - start < 10000000)
        __asm__ volatile("nop");
    irq_off();
    /* 撤掉期限，再恢复进来时的两个中断开关。 */
    if (oslab_sbi_time_set_timer(UINT64_MAX).error)
        kernel_fail("取消 TIME 失败");
    __asm__ volatile("csrw sie, %0" ::"r"(old_sie) : "memory");
    if (old_status & 2)
        __asm__ volatile("csrsi sstatus, 2" ::: "memory");
    oslab_printf("after: ticks=%u\n", clock_count());
    kernel_shutdown();
}
