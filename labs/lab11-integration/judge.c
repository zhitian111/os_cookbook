/* 实验十一总入口：我们已准备正常用户任务、文件、IPC与时钟以后主动调用。
 * 各组使用自己的真实任务/镜像，并在返回前检查回收；不等待宿主选择。
 * 最后运行2048个真实子任务的综合压力场景，结束后由内核决定后续动作。 */
#include "../support/judge/protocol.h"
extern void oslab_judge_lab_11_group_concurrency_testcase(void);
extern void oslab_judge_lab_11_group_lifecycle_testcase(void);
extern void oslab_judge_lab_11_group_shell_file_testcase(void);
extern void oslab_judge_lab_11_group_shell_recovery_testcase(void);
extern void oslab_judge_lab_11_group_soak_testcase(void);

void oslab_judge_lab_11_testcase(void) {
  oslab_judge_text("[实验十一课程] 开始16个测试用例：并发隔离→生命周期→文件交互→错误恢复→综合压力\n");
  oslab_judge_lab_11_group_concurrency_testcase();
  oslab_judge_lab_11_group_lifecycle_testcase();
  oslab_judge_lab_11_group_shell_file_testcase();
  oslab_judge_lab_11_group_shell_recovery_testcase();
  oslab_judge_lab_11_group_soak_testcase();
  oslab_judge_text("[实验十一课程] 各组已经返回，后续运行由内核决定\n");
}
