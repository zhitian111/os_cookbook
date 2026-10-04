/* 实验四完整入口：基础10项及登记的真实用户ABI阶段。
 * 所有初始化由内核完成；课程只串行调用普通组函数，结束后返回原调用者。
 * 我们尚未完成后期装载/系统调用时，可直接调用对应的模块或基础组入口。
 * 物理页全库存组必须先于首次用户空间/任务分配，故这里把它放在最前。 */
#include "protocol.h"
extern void oslab_judge_lab_4_group_physical_pages_testcase(void);
extern void oslab_judge_lab_4_group_sv39_testcase(void);
extern void oslab_judge_lab_4_group_sv39_abi_testcase(void);
void oslab_judge_lab_4_testcase(void) {
  oslab_judge_text("[实验四] 开始完整内存测试：物理页与Sv39。\n"
                   "[实验四] 本入口包含基础模块与用户ABI阶段，需要普通陷阱、任务和系统调用均已初始化。\n");
  oslab_judge_lab_4_group_physical_pages_testcase();
  oslab_judge_lab_4_group_sv39_testcase();
  oslab_judge_lab_4_group_sv39_abi_testcase();
  oslab_judge_text("[实验四] 各组函数均已返回；具体通过与否见本次实际检查结果。\n");
}
