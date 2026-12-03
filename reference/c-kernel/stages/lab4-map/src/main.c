/** @file
 * @brief 仍在 S 态。换一次根表，在两个空间里读同一地址，再试一次跨页写。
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

#define REQUIRE(expr) do { if (!(expr)) kernel_fail(#expr); } while (0)

/** @brief 写完两个字母才读回第一个。这样两个空间共用一张物理页的错误就藏不住了。 */
static void compare_spaces(void *a, void *b) {
    struct oslab_mapping first, second;
    REQUIRE(oslab_space_lookup(a, 0x20000, &first) == 0);
    REQUIRE(oslab_space_lookup(b, 0x20000, &second) == 0);
    REQUIRE(first.physical != second.physical);
    uint8_t x = 'A', y = 'B', p = 0, q = 0;
    REQUIRE(oslab_space_copy_out(a, 0x20000, &x, 1) == 1);
    REQUIRE(oslab_space_copy_out(b, 0x20000, &y, 1) == 1);
    REQUIRE(oslab_space_copy_in(a, &p, 0x20000, 1) == 1);
    REQUIRE(oslab_space_copy_in(b, &q, 0x20000, 1) == 1);
    oslab_printf("A 读到 %c，B 读到 %c\n", p, q);
    REQUIRE(p == 'A' && q == 'B');
}

/** @brief 从 0x20ffe 开始只能在第一页再写两个字节。后半段不可写时，前半段也要保持原样。 */
static void try_blocked_write(void *a) {
    uint8_t first[2];
    int64_t rc = oslab_space_copy_out(a, 0x20ffe, "WXYZ", 4);
    REQUIRE(rc == -14);
    REQUIRE(oslab_space_copy_in(a, first, 0x20ffe, 2) == 2);
    REQUIRE(first[0] == 'A' && first[1] == 'B');
    oslab_printf("跨页失败 %d，前两个字节仍是 %c%c\n", (int)rc, first[0], first[1]);
}

/** @brief 只改第二页的权限，保持写入地址和数据不变。 */
static void cross_page(void *a) {
    REQUIRE(oslab_space_copy_out(a, 0x20ffe, "AB", 2) == 2);
    oslab_printf("第二页缺失\n");
    try_blocked_write(a);
    REQUIRE(oslab_space_map_zeroed_range(a, 0x21000, 1, 9) == 0);
    oslab_printf("第二页只读\n");
    try_blocked_write(a);
    uint64_t pa;

    /* 撤销后页归调用者。现在用可写权限把原页再交给 A。 */
    REQUIRE(oslab_space_unmap(a, 0x21000, &pa) == 0);
    REQUIRE(oslab_space_map(a, 0x21000, pa, 11) == 0);
    REQUIRE(oslab_space_copy_out(a, 0x20ffe, "WXYZ", 4) == 4);
    uint8_t bytes[4];
    REQUIRE(oslab_space_copy_in(a, bytes, 0x20ffe, 4) == 4);
    REQUIRE(memcmp(bytes, "WXYZ", 4) == 0);
    oslab_printf("补上可写页后读到 %c%c%c%c\n", bytes[0], bytes[1], bytes[2], bytes[3]);
}

/** @brief 创建两个空间之前先检查整个空闲页池。 */
_Noreturn void oslab_main(void) {
    trap_install();
    if (teaching_map_pool() != 0)
        kernel_fail("请在启动页表上、开中断之前映射页池");
    oslab_judge_lab_4_group_physical_pages_testcase();
    /* 只检查内核里的复制。还不需要 sret 或用户态 read。 */
    oslab_judge_lab_4_case_vm_bad_pointer_testcase();

    void *a = NULL, *b = NULL;
    REQUIRE(oslab_space_create(&a) == 0);
    REQUIRE(oslab_space_create(&b) == 0);

    /* 换到 A 之后，内核栈、代码和串口仍应可用。 */
    REQUIRE(oslab_space_activate(a) == 0);
    oslab_printf("已切到 A");
    REQUIRE(oslab_space_destroy(a) == -16);
    REQUIRE(oslab_space_activate(NULL) == 0);
    oslab_printf("，回到内核根\n");
    REQUIRE(oslab_space_map_zeroed_range(a, 0x20000, 1, 11) == 0);
    REQUIRE(oslab_space_map_zeroed_range(b, 0x20000, 1, 11) == 0);
    compare_spaces(a, b);
    cross_page(a);
    REQUIRE(oslab_space_destroy(b) == 0);
    REQUIRE(oslab_space_destroy(a) == 0);
    kernel_shutdown();
}
