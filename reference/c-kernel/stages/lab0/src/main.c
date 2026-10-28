/** @file
 * @brief 内核启动入口与本阶段使用的基本运行操作。
 */
#include <oslab/framework.h>
/* 接手启动框架后通过 SBI 请求正常关机，用于观察实验零的交接。 */
_Noreturn void oslab_main(void) {
    /* 启动日志的最后一步已经交接到这里；实验一再实现自己的UART。 */
    /* SBI SRST 类型 0 请求关机，原因 0 表示无额外原因。 */
    (void)oslab_sbi_system_reset(0, 0);
    /* SBI 正常关机应结束运行；若固件返回就继续等待中断，避免从 noreturn 入口落回。 */
    for (;;) __asm__ volatile("wfi");
}
