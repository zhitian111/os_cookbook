/** @file
 * @brief 内核里的地址、寄存器和陷阱帧。汇编按相同的字节偏移读写这份现场。
 */

#ifndef REFERENCE_KERNEL_H
#define REFERENCE_KERNEL_H

#include <oslab/framework.h>
#include <oslab/memory.h>
#include <oslab/core-services.h>
#include <oslab/graphics.h>
#include <oslab/judge.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define PAGE_BYTES UINT64_C(4096)

/* 物理地址加这个差得到高半区的别名。还要查清那一页是否已经建立映射。 */
#define KERNEL_OFFSET UINT64_C(0xffffffbf80000000)

/* 用户地址取左闭右开区间。栈占最高的 16 页，栈下方再留一页不映射。 */
#define USER_LOW UINT64_C(0x10000)
#define USER_HIGH UINT64_C(0x3fffff0000)
#define USER_STACK_LOW UINT64_C(0x3ffffe0000)
#define USER_STACK_TOP UINT64_C(0x3fffff0000)
#define USER_GUARD UINT64_C(0x3ffffdf000)

/** @brief 和 trap.S 对照。例如，用户程序调用内核时，a0 保存在偏移 80，a7 保存在偏移 136。 */
struct trap_frame {
    uint64_t x[32],    /**< x[n] 在起点往后 8n 字节处。 */
        sstatus,       /**< +256。第 8 位记录原来的特权级。 */
        sepc,          /**< +264。sret 回到这里。 */
        scause,        /**< +272。最高位区分中断和同步异常。 */
        stval,         /**< +280。例如，缺页时可在这里找到出错地址。 */
        kernel_sp;     /**< +288。返回 U 态前写入 sscratch 的内核栈顶。 */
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

/** @brief 读到的低 44 位是根页表的物理页号。 */
static inline uint64_t satp_read(void) {
    uint64_t n;
    __asm__ volatile("csrr %0, satp" : "=r"(n));
    return n;
}

/** @brief 关闭当前 hart 的 S 态中断，保留 sstatus 中的其他位。 */
static inline void irq_off(void) {
    __asm__ volatile("csrci sstatus, 2" ::: "memory");
}

/** @brief 本机只有一个 hart。让先前对页表的修改对后续地址翻译生效，包括改过的上级表。 */
static inline void tlb_all(void) {
    __asm__ volatile("sfence.vma" ::: "memory");
}

/** @brief 把程序装进内存后，在本 hart 第一次从这些地址取指前同步。 */
static inline void instruction_fence(void) {
    __asm__ volatile("fence.i" ::: "memory");
}

_Noreturn void kernel_fail(const char *message);
_Noreturn void kernel_shutdown(void);

/** @brief 按长度输出一段内核数据，允许其中包含零字节。
 * @param bytes 可供内核读取的缓冲区。
 * @param length 要发送的字节数。
 */
void uart_write(const void *bytes, size_t length);

void trap_install(void);
void trap_report(const struct trap_frame *frame);
void timer_start(void);

int devices_init(void);
int input_init(void);
void graphics_poll(void);
int64_t graphics_syscall(struct trap_frame *frame);

void services_task_exit(uint64_t id, int32_t status, uint32_t reason);
bool services_poll_stdin(void);
void services_completion_cancelled(uint64_t owner, uint64_t child);
_Noreturn void services_run_shell(void);

#endif
