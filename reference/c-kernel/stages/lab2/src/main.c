/** @file
 * @brief 传入 7 和 9，分别看看外部函数调用了几次我们的回调。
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

/** @brief 定义在另一个编译单元里，和调用方一起链接。 */
extern uint64_t oslab_linking_external_add(uint64_t value);

/** @brief 把函数地址传给外部函数。回调的参数和返回值都占一个机器字。 */
extern uint64_t oslab_linking_external_callback(uint64_t value, uint64_t (*callback)(uint64_t));

static unsigned calls;

/** @brief 回调收到的数已经比原输入大一。记录次数能发现重复调用。 */
static uint64_t triple(uint64_t x) {
    ++calls;
    return x * 3;
}

/** @brief 同一个输入走两条路，分别得到 x + 5 和 (x + 1) × 3 + 2。 */
static void try_input(uint64_t x) {
    calls = 0;
    uint64_t direct = oslab_linking_external_add(x);
    uint64_t back = oslab_linking_external_callback(x, triple);
    oslab_printf("x=%u direct=%u callback=%u calls=%u\n", (unsigned)x, (unsigned)direct,
                 (unsigned)back, calls);
    if (direct != x + 5 || back != (x + 1) * 3 + 2 || calls != 1)
        kernel_fail("检查回调的参数和次数");
}

/** @brief 启动汇编已准备好页表、内核栈和堆。现在由内核决定运行哪些代码。 */
_Noreturn void oslab_main(void) {
    try_input(7);
    try_input(9);

    /* 先确认 TIME 可用。约好一秒后的中断，随即把期限移到最大值。 */
    OslabSbiRet time = oslab_sbi_base_probe_extension(0x54494d45);
    if (time.error || !time.value)
        kernel_fail("没有可用的 TIME 扩展");
    uint64_t now;
    __asm__ volatile("rdtime %0" : "=r"(now));
    if (oslab_sbi_time_set_timer(now + 10000000).error ||
        oslab_sbi_time_set_timer(UINT64_MAX).error)
        kernel_fail("设置 TIME 失败");

    /* 试写刚分到的最后一个字节。归还后只用读回的数。 */
    volatile uint8_t *bytes = oslab_heap_alloc(32, 16);
    if (!bytes)
        kernel_fail("分配失败");
    bytes[31] = 90;
    unsigned last = bytes[31];
    oslab_heap_free((void *)bytes);
    oslab_printf("TIME available, bytes[31]=%u\n", last);
    if (last != 90)
        kernel_fail("堆对象读回错误");
    oslab_judge_lab_2_testcase();
    kernel_shutdown();
}
