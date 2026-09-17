/** @file
 * 固定单 hart 平台的堆临界区：保存 SIE、禁止中断，结束后恢复原状态。
 * 防止时钟/异常路径重入空闲链表；它不是多 hart 的互斥锁。 */
#ifndef OSLAB_HEAP_PORT_H
#define OSLAB_HEAP_PORT_H

#include <stdint.h>

/** RISC-V 将 sstatus.SIE 放在第 1 位，掩码 1 左移 1 位可单独选择它。 */
#define OSLAB_SSTATUS_SIE ((uintptr_t)1U << 1)

#if defined(__riscv) && (__riscv_xlen == 64)

/* csrrc 原子读取 sstatus 并清 SIE；只返回需恢复的 SIE 位。 */
/**
 * @brief 原子保存并清除本 hart 的 SIE，以保护空闲链表操作。
 * @return 返回原 SIE 位，用于恢复进入临界区时的中断状态。
 */
static inline uintptr_t oslab_heap_irq_save_disable(void)
{
    /* prior 接收清位之前的完整 sstatus，mask 只选中允许 S 态中断的位。 */
    uintptr_t prior;
    uintptr_t mask = OSLAB_SSTATUS_SIE;

    __asm__ volatile("csrrc %0, sstatus, %1"
                     : "=r"(prior)
                     : "r"(mask)
                     : "memory");
    return prior & OSLAB_SSTATUS_SIE;
}

/* 原先关闭的中断保持关闭，原先开启的才重新开启。 */
/**
 * @brief 仅按保存位恢复本 hart 的 SIE，保留 sstatus 的其他位。
 * @param saved_sie 进入临界区时从 sstatus 保存的 SIE 位。
 */
static inline void oslab_heap_irq_restore(uintptr_t saved_sie)
{
    /* 临界区原先允许中断才重设 SIE；若原先关闭，保留屏障而不改变 CSR。 */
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
