/** @file
 * @brief 在用户程序两次读同一字节之间，回到内核运行一段代码。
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

/** @brief 启动汇编已准备好页表、内核栈和堆。现在由内核决定运行哪些代码。 */
_Noreturn void oslab_main(void) {
    trap_install();
    if (teaching_map_pool() != 0)
        kernel_fail("请在启动页表上、开中断之前映射页池");
    if (teaching_run("heap"))
        kernel_fail("伸缩用户堆失败");
    uint64_t id = 0;
    /* 这次自己分开执行 create、run_once 和 join，观察中间停下的地方。 */
    if (teaching_create("teaching/pause.elf", 0, NULL, &id))
        kernel_fail("创建暂停示例失败");
    if (oslab_task_run_once())
        kernel_fail("运行第一个回合失败");
    oslab_printf("[内核] 第一次 run_once 已返回\n");
    int32_t status = -1;
    uint32_t reason = 0;
    int32_t rc = oslab_task_join(id, &status, &reason);
    oslab_printf("[内核] join=%d reason=%u status=%d\n", rc, reason, status);
    if (rc || reason != 1 || status)
        kernel_fail("任务没有从 yield 之后正常运行到退出");
    oslab_judge_lab_6_testcase();
    kernel_shutdown();
}
