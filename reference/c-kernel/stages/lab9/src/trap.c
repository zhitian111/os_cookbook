/** @file
 * @brief 从 trap.S 进来时，寄存器已经存在栈上。改写帧里的 a0 和 sepc，用户程序就能拿到结果、接着走。
 */

#include "kernel.h"

extern void oslab_trap_entry(void);

void oslab_trap_dispatch(struct trap_frame *frame);

/** @brief oslab_printf 的 %x 只接收 unsigned int。把完整的 64 位数分成 16 个十六进制数字。 */
static void print_csr(uint64_t value) {
    char text[16];
    for (unsigned i = 0; i < sizeof text; i++) {
        text[15 - i] = "0123456789abcdef"[value & 15];
        value >>= 4;
    }
    uart_write(text, sizeof text);
}

/** @brief 先留下原始现场，再决定是结束用户程序还是让内核停下来。 */
void trap_report(const struct trap_frame *frame) {
    oslab_printf("[%s 态陷阱] scause=0x", frame->sstatus & 0x100 ? "S" : "U");
    print_csr(frame->scause);
    oslab_printf(" sepc=0x");
    print_csr(frame->sepc);
    oslab_printf(" stval=0x");
    print_csr(frame->stval);
    oslab_uart_put('\n');
}

/** @brief 内核正在用自己的栈，令 sscratch 为零。进入 U 态以前才把内核栈顶填进去。 */
void trap_install(void) {
    __asm__ volatile("csrw stvec,%0\ncsrw sscratch,zero" ::"r"(oslab_trap_entry) : "memory");
}

/* 时钟可能打断任意指令。只有确认是来自 U 态的 ecall，才能把 sepc 向前移四字节。 */
void oslab_trap_dispatch(struct trap_frame *frame) {
    /* 先让 user_entry.c 检查这是不是由 oslab_space_execute 进入的程序。 */
    if (user_handle_trap(frame))
        return;
    if (frame->scause == ((UINT64_C(1) << 63) | 5)) {
        if (oslab_sbi_time_set_timer(UINT64_MAX).error)
            kernel_fail("清除时钟中断失败");
        return;
    }
    trap_report(frame);
    kernel_fail("无法处理这次陷阱");
}
