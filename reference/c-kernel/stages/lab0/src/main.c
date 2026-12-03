/** @file
 * @brief 启动记录打印完后，我们在内核入口请求关机。
 */

#include <oslab/framework.h>

/** @brief 两个零分别指定关机和正常原因。固件只在关机失败时返回。 */
_Noreturn void oslab_main(void) {
    (void)oslab_sbi_system_reset(0, 0);
    for (;;)
        __asm__ volatile("wfi");
}
