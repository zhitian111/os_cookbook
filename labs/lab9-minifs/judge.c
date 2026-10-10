/* 文件系统实验只调用MiniFS与Rust文件封装的公开检查。 */
#include "../support/judge/protocol.h"
void oslab_judge_lab_9_group_minifs_testcase(void);
void oslab_judge_lab_9_group_minifs_interop_testcase(void);
void oslab_judge_lab_9_testcase(void) {
    oslab_judge_text("[实验九课程] 开始MiniFS文件操作、镜像校验与Rust封装34个测试用例\n");
    oslab_judge_lab_9_group_minifs_testcase();
    oslab_judge_lab_9_group_minifs_interop_testcase();
    oslab_judge_text("[实验九课程] 所有检查已返回\n");
}
