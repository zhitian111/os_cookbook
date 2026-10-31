/** @file
 * @brief 内核启动入口与本阶段使用的基本运行操作。
 */
/* 框架已经建立启动映射并准备好内核栈，从这里接续本章工作。 */
#include "kernel.h"
/* 按原顺序将内核缓冲区逐字节送入 UART，保留嵌入的零字节。 */
void uart_write(const void *bytes, size_t length) {
    /* p：将输入视为无符号字节序列，保留所有位值。 */
    const uint8_t *p = bytes;
    /* i 从首字节推进到 length，每次调用只提交 p[i] 一个字节。 */
    /* i：下一个待发送字节的下标。 */
    for (size_t i = 0; i < length; i++) oslab_uart_put(p[i]);
}
/* 轮询发送保持寄存器，硬件可接收后写入一个字节。 */
void oslab_uart_put(uint8_t byte) {
    /* uart：UART0 的字节宽 MMIO 视图；volatile 保留每次寄存器访问。 */
    volatile uint8_t *uart = (volatile uint8_t *)(uintptr_t)OSLAB_UART0_BASE;
    /* LSR 位于字节偏移 5；位 5（0x20，THRE）为零时发送保持部件还不能接收下一个字节。 */
    while ((uart[5] & 0x20) == 0) __asm__ volatile("nop");
    uart[0] = byte;
}
/* 检查一次接收就绪位并取走一个字节，调用者可以稍后重试。 */
int32_t oslab_uart_try_get(void) {
    /* uart：UART0 的字节宽 MMIO 视图；volatile 保留每次寄存器访问。 */
    volatile uint8_t *uart = (volatile uint8_t *)(uintptr_t)OSLAB_UART0_BASE;
    /* LSR 第 0 位（掩码 1）为一才从偏移 0 的接收寄存器取数；为空时返回 -1，保持 NUL 的值为 0。 */
    return (uart[5] & 1) != 0 ? (int32_t)uart[0] : -1;
}
/* 等待发送保持寄存器和移位寄存器都清空，保证最后一个字节已送出。 */
void oslab_uart_flush(void) {
    /* uart：UART0 的字节宽 MMIO 视图；volatile 保留每次寄存器访问。 */
    volatile uint8_t *uart = (volatile uint8_t *)(uintptr_t)OSLAB_UART0_BASE;
    /* LSR 第 6 位（0x40，TEMT）同时报告保持寄存器和移位寄存器已空，适用于关机前排空。 */
    while ((uart[5] & 0x40) == 0) __asm__ volatile("nop");
}
/* 关闭 S 态中断、排空串口，再通过 SBI 请求关闭机器；固件返回时停驻。 */
_Noreturn void kernel_shutdown(void) {
    irq_off();
    oslab_uart_flush();
    /* SBI SRST 类型 0 为关机，原因 0 表示无额外原因。 */
    (void)oslab_sbi_system_reset(0, 0);
    /* SBI 正常关机应结束运行；若固件返回就继续等待中断，避免从 noreturn 入口落回。 */
    for (;;) __asm__ volatile("wfi");
}
/* 将内核错误原因写到串口并结束本次运行。 */
_Noreturn void kernel_fail(const char *message) {
    oslab_printf("[C阶段参考] 内核错误：%s\n", message);
    kernel_shutdown();
}
/* 接手框架准备好的栈、地址映射和固定堆，从此处开始本内核的工作。 */
_Noreturn void oslab_main(void) {
    trap_install();
    oslab_judge_lab_4_group_physical_pages_testcase();
    oslab_judge_lab_4_group_sv39_testcase();
    oslab_printf("[C阶段参考] 实验四：本章测试已返回。\n");
    kernel_shutdown();
}
