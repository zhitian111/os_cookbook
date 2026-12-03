/** @file
 * @brief 内核里的地址、寄存器和陷阱帧。汇编按相同的字节偏移读写这份现场。
 */

#ifndef REFERENCE_KERNEL_H
#define REFERENCE_KERNEL_H

#include <oslab/framework.h>
#include <oslab/judge.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/** @brief 关闭当前 hart 的 S 态中断，保留 sstatus 中的其他位。 */
static inline void irq_off(void) {
    __asm__ volatile("csrci sstatus, 2" ::: "memory");
}

_Noreturn void kernel_shutdown(void);
_Noreturn void kernel_fail(const char *message);

/** @brief 按长度输出一段内核数据，允许其中包含零字节。
 * @param bytes 可供内核读取的缓冲区。
 * @param length 要发送的字节数。
 */
void uart_write(const void *bytes, size_t length);

/** @brief 和 trap.S 对照。例如，保存 x5 的那条 sd 使用偏移 40。 */
struct trap_frame {
    uint64_t x[32],    /**< x[n] 在起点往后 8n 字节处。 */
        sstatus,       /**< +256。第 8 位记录原来的特权级。 */
        sepc,          /**< +264。sret 回到这里。 */
        scause,        /**< +272。最高位区分中断和同步异常。 */
        stval,         /**< +280。例如，缺页时可在这里找到出错地址。 */
        kernel_sp;     /**< +288。这次只在 S 态运行，留到进入 U 态时使用。 */
} __attribute__((aligned(16)));

/* 和 trap.S 中的 sd、ld 对照。只看总大小，发现不了两个字段写反了。 */
_Static_assert(offsetof(struct trap_frame, sstatus) == 256, "sstatus 的偏移须与汇编一致");
_Static_assert(offsetof(struct trap_frame, sepc) == 264, "sepc 的偏移须与汇编一致");
_Static_assert(offsetof(struct trap_frame, scause) == 272, "scause 的偏移须与汇编一致");
_Static_assert(offsetof(struct trap_frame, stval) == 280, "stval 的偏移须与汇编一致");
_Static_assert(offsetof(struct trap_frame, kernel_sp) == 288, "kernel_sp 的偏移须与汇编一致");
_Static_assert(sizeof(struct trap_frame) == 304, "陷阱帧须与汇编一致");

/** @brief 读取 time 计数器。这台机器每毫秒走 10000 拍。 */
static inline uint64_t ticks_now(void) {
    uint64_t n;
    __asm__ volatile("rdtime %0" : "=r"(n));
    return n;
}
void trap_install(void);
unsigned clock_count(void);

/** @brief 取得已分配物理页的内核映射。归还这张页以后，调用者就要丢弃这个指针。 */
void *kernel_ptr(uintptr_t pa);

#endif
