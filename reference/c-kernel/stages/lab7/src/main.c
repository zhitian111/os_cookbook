/** @file
 * @brief 先让任务主动让出处理器，再让时钟打断计算，最后让两个程序接力读写文件。
 */

#include "kernel.h"
#include <pages-c.h>
#include <kernel-c.h>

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

/** @brief 主动让出时还没设定时间片。是哪一行让抢占开始生效的？ */
_Noreturn void oslab_main(void) {
    trap_install();
    if (teaching_map_pool() != 0)
        kernel_fail("请在启动页表上、开中断之前映射页池");
    if (teaching_run("yield"))
        kernel_fail("两个任务分别让出处理器失败");
    timer_start();
    if (teaching_run("timer"))
        kernel_fail("时钟打断计算失败");
    if (teaching_run("sleep"))
        kernel_fail("等候 200 毫秒失败");
    extern uint8_t __ramdisk_start[], __ramdisk_used_end[];
    size_t length = (uintptr_t)__ramdisk_used_end - (uintptr_t)__ramdisk_start;
    if (oslab_minifs_mount(__ramdisk_start, length))
        kernel_fail("无法挂载随包镜像");
    /* 不要在两次运行之间重新挂载。cat 要读的是前一个程序写下的文件。 */
    int failed = teaching_run("files-rw") || teaching_run("cat-notes");
    /* 先卸载课程镜像，接下来的用例会挂载各自的小镜像。 */
    if (oslab_minifs_unmount() || failed)
        kernel_fail("检查文件内容和卸载结果");
    oslab_judge_lab_7_testcase();
    kernel_shutdown();
}
