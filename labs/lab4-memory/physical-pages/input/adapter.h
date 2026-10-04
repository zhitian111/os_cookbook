/* 公开课程driver只调用真实功能API；学生不提供ops、emit或结果快照。 */
#ifndef OSLAB_PHYSICAL_COURSE_ADAPTER_H
#define OSLAB_PHYSICAL_COURSE_ADAPTER_H
#include "physical-pages.h"
void oslab_phys_course_run_c(void);
void oslab_phys_course_run_rust(void);
void oslab_phys_case_run_rust(unsigned index);
#endif
