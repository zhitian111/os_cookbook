/** @file
 * @brief 把字节交给串口，把关机请求交给固件。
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

#endif
