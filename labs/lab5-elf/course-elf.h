/* ELF课程的编排工具；全部断言与页压力由公开课程代码持有。
 * 仅通过正常Task/Space/Page接口操作，不能读取学生私有装载日志。 */
#ifndef OSLAB_COURSE_ELF_H
#define OSLAB_COURSE_ELF_H
#include "../lab4-memory/sv39/memory.h"
#include "../lab9-minifs/minifs/include/oslab/core_services.h"
#include "../support/course-resources/course-resources.h"
#include "../support/judge/protocol.h"
#include <oslab/framework.h>
#define COURSE_ELF_MAX UINT64_C(1048576)
int oslab_elf_course_capacity(uint64_t *out);
int oslab_elf_course_hold(uint64_t leave, uint64_t *out_free);
int oslab_elf_course_release(void);
int oslab_elf_course_warm(void);
void oslab_elf_course_stop(const char *reason);
const char *oslab_elf_course_blocked(void);
#endif
