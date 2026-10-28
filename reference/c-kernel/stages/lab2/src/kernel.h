/** @file
 * @brief C 内核共用的地址布局、寄存器访问及内部函数声明。
 */
/* C参考实现的内部公共定义。公开ABI仍以include/oslab头文件为准。 */
#ifndef REFERENCE_KERNEL_H
#define REFERENCE_KERNEL_H
#include <oslab/framework.h>
#include <oslab/judge.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
/** @brief 清除 sstatus.SIE，全局屏蔽当前 hart 在 S 态接收的中断。 */
static inline void irq_off(void) { __asm__ volatile("csrci sstatus, 2" ::: "memory"); }
/** @brief 关闭 S 态中断、排空串口，再通过 SBI 请求关闭机器；固件返回时停驻。 */
_Noreturn void kernel_shutdown(void);
/**
 * @brief 将内核错误原因写到串口并结束本次运行。
 * @param message 说明失败原因的 NUL 结尾内核字符串。
 */
_Noreturn void kernel_fail(const char *message);
/**
 * @brief 按原顺序将内核缓冲区逐字节送入 UART，保留嵌入的零字节。
 * @param bytes 待发送的内核源缓冲区，可以含零字节。
 * @param length 可使用或请求处理的字节数。
 */
void uart_write(const void *bytes, size_t length);
#endif
