/** @file
 * @brief 内核启动入口与本阶段使用的基本运行操作。
 */
#include <oslab/framework.h>
#include <oslab/lab_api.h>

/* 学生内核的入口：boot/start.S 已启用 Sv39，建立正式栈并初始化固定堆。
 * 我们从这里接入自己实现的 UART、陷阱、页管理、任务与系统调用，
 * 可以按自己的设计组织 src 文件，不必照着接口头文件名称拆模块。
 * 当前函数只等待中断，没有完成任何实验功能；能到达这个循环只说明启动
 * 交接成功。函数按 noreturn 约定不返回，实验测试入口由学生在合适位置调用。 */
/* 接手框架准备好的栈、地址映射和固定堆，从此处开始本内核的工作。 */
__attribute__((noreturn)) void oslab_main(void)
{
    /* 框架交接完成后驻留，等待后续实验把自己的工作接入此入口。 */
    for (;;) {
        __asm__ volatile("wfi" ::: "memory");
    }
}
