/** @file
 * @brief 先在内核里找到 cat 的前四个字节，再试 26 次换根。
 */

#include "kernel.h"
#include <pages-c.h>

/* 结束符号指向实际数据之后，不能把整段预留区作为文件系统。 */
extern uint8_t __ramdisk_start[], __ramdisk_used_end[];

/** @brief 挂载课程提供的内存盘。 */
static int32_t mount_course(void) {
    uintptr_t start = (uintptr_t)__ramdisk_start;
    uintptr_t end = (uintptr_t)__ramdisk_used_end;
    if (end < start) return -22;
    return oslab_minifs_mount(__ramdisk_start, end - start);
}

/** @brief 查到后只读四个字节，卸载前就用完这个指针。 */
static void show_cat(void) {
    const uint8_t *p = NULL;
    uint64_t n = 0;
    int32_t rc = oslab_minifs_lookup((const uint8_t *)"cat", 3,
                                      &p, &n);
    oslab_printf("cat lookup=%d bytes=%u\n", rc, (unsigned)n);
    if (rc == 0 && p && n >= 4)
        oslab_printf("%x %x %x %x\n", (unsigned)p[0],
                     (unsigned)p[1], (unsigned)p[2], (unsigned)p[3]);
}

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
    int32_t rc = mount_course();
    oslab_printf("mount=%d\n", rc);
    if (rc == 0) {
        show_cat();
        rc = oslab_minifs_unmount();
        oslab_printf("unmount=%d\n", rc);
    }
    if (rc != 0)
        kernel_fail("检查挂载或卸载的返回值");
    oslab_judge_lab_9_group_mount_testcase();
    kernel_shutdown();
}
