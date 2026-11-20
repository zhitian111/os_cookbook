/** @file
 * @brief 课程平台只运行一个 hart。修改空闲链表时临时关闭 S 态中断，
 * 避免时钟中断在链表只改到一半时又来分配内存。
 * 汇编的 memory 约束阻止编译器把访存移出临界区。多 hart 还需额外的互斥措施。
 */
#ifndef OSLAB_HEAP_PORT_H
#define OSLAB_HEAP_PORT_H

#include <stdint.h>

/** sstatus 的第 1 位。 */
#define OSLAB_SSTATUS_SIE ((uintptr_t)1U << 1)

#if defined(__riscv) && (__riscv_xlen == 64)

/** 一条 csrrc 读出旧的 sstatus 并清除 SIE，只把进入临界区时的 SIE 留给调用者。 */
static inline uintptr_t oslab_heap_irq_save_disable(void)
{
    uintptr_t prior;
    uintptr_t mask = OSLAB_SSTATUS_SIE;
    __asm__ volatile("csrrc %0, sstatus, %1"
                     : "=r"(prior)
                     : "r"(mask)
                     : "memory");
    return prior & OSLAB_SSTATUS_SIE;
}

/** 只恢复 SIE，避免覆盖临界区里对 sstatus 其他位的修改。 */
static inline void oslab_heap_irq_restore(uintptr_t saved_sie)
{
    /* 若分配发生在中断处理过程中，进来时 SIE 已经是 0。离开时也得保持关闭。 */
    if ((saved_sie & OSLAB_SSTATUS_SIE) != 0U) {
        uintptr_t mask = OSLAB_SSTATUS_SIE;
        __asm__ volatile("csrs sstatus, %0" : : "r"(mask) : "memory");
    } else {
        __asm__ volatile("" : : : "memory");
    }
}

#else
#error "kernel heap interrupt discipline requires RV64"
#endif

#endif
