/** @file
 * @brief 把键盘和显示接好，再从 shell 启动 mGBA。
 */

#include "kernel.h"
#include <pages-c.h>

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
    /* shell 等串口输入时，也收一下图形窗口里的按键。 */
    graphics_poll();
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
    oslab_printf("[C参考内核] 内核错误：%s\n", message);
    kernel_shutdown();
}

/** @brief 测试和手动运行共用同一台机器，最后保留交互所需的设备。 */
_Noreturn void oslab_main(void) {
    trap_install();
    if (teaching_map_pool() != 0)
        kernel_fail("请在启动页表上、开中断之前映射页池");
    if (devices_init() != 0)
        kernel_fail("设备窗口准备失败");
    timer_start();
    if (input_init() != 0)
        kernel_fail("键盘初始化失败");
    oslab_judge_lab_12_testcase();

    /* 图形用例已经关闭显示服务，交互用的 shell 还要再启动一次。 */
    if (oslab_display_start() != 0)
        kernel_fail("显示服务初始化失败");
    oslab_printf(
        "[实验十二] 出现 shell 提示符后可输入 mgba pokemon.gba --frames 50，回到 shell 后输入 exit 关机。\n");
    services_run_shell();
}
