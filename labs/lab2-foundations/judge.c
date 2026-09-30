/* 工程基础练习：先观察对象/固件/堆，再认识平台及资源边界。 */
#include "../support/judge/protocol.h"
void oslab_judge_lab_2_group_practice_testcase(void);
void oslab_judge_lab_2_group_platform_testcase(void);
void oslab_judge_lab_2_testcase(void) {
    oslab_judge_text("[实验二课程] 开始接口、内核堆与平台的11项练习\n");
    oslab_judge_lab_2_group_practice_testcase();
    oslab_judge_lab_2_group_platform_testcase();
    oslab_judge_text("[实验二课程] 全部练习已返回，可继续运行自己的内核\n");
}
