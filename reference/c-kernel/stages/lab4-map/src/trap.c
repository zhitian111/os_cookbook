/** @file
 * @brief 时钟打断 S 态的代码。我们只改计数和下一次中断的时刻，sepc 留给 sret 原样用。
 */

#include "kernel.h"

extern void oslab_trap_entry(void);
void oslab_trap_dispatch(struct trap_frame *frame);
static volatile unsigned ticks;

/** @brief stvec 指向汇编入口。先在这里装好入口，再打开时钟中断。 */
void trap_install(void) {
    __asm__ volatile("csrw stvec, %0" ::"r"(oslab_trap_entry) : "memory");
}

/** @brief 主程序每次读这里，都可能看到中断刚刚更新过的值。 */
unsigned clock_count(void) {
    return ticks;
}

/* 第 1、2 次各约在一毫秒后再来一次。第 3 次之后把期限推到最大值。 */
void oslab_trap_dispatch(struct trap_frame *frame) {
    if (!(frame->sstatus & 0x100u) || frame->scause != ((UINT64_C(1) << 63) | 5))
        kernel_fail("预期在 S 态收到时钟中断");
    ++ticks;
    uint64_t next = ticks < 3 ? ticks_now() + 10000 : UINT64_MAX;
    if (oslab_sbi_time_set_timer(next).error)
        kernel_fail("TIME 设置失败");
}
