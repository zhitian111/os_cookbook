/* 实验二已提供组件练习；八项组件练习均返回，普通关机体验由学生在运行结束时自行安排。 */
#ifndef OSLAB_LAB2_PRACTICE_H
#define OSLAB_LAB2_PRACTICE_H
#include <stdint.h>
typedef uint64_t (*oslab_linking_callback_t)(uint64_t);
uint64_t oslab_linking_external_add(uint64_t);
uint64_t oslab_linking_external_callback(uint64_t, oslab_linking_callback_t);
void oslab_judge_lab_2_testcase(void);
void oslab_judge_lab_2_group_practice_testcase(void);
void oslab_judge_lab_2_case_interfaces_direct_testcase(void);
void oslab_judge_lab_2_case_interfaces_callback_testcase(void);
void oslab_judge_lab_2_case_interfaces_resource_boundaries_testcase(void);
void oslab_judge_lab_2_case_heap_allocate_read_testcase(void);
void oslab_judge_lab_2_case_heap_invalid_preserve_testcase(void);
void oslab_judge_lab_2_case_heap_exhaust_preserve_testcase(void);
void oslab_judge_lab_2_case_heap_release_reuse_testcase(void);
void oslab_judge_lab_2_case_heap_restore_sie_testcase(void);
#endif
