#ifndef OSLAB_COURSE_RESOURCES_H
#define OSLAB_COURSE_RESOURCES_H
#include <stddef.h>
#include <stdint.h>
/* 全部课程输入的只读索引，包含正常教学ELF及故意损坏的验收输入。
 * name是公开稳定逻辑名，不是宿主文件路径；维护者迁移成品目录不会改变它。
 * copy只提供原始字节，装载、文件系统与用户态执行由我们的内核实现。 */
size_t oslab_course_input_count(void);
const char *oslab_course_input_name(size_t index);
size_t oslab_course_input_size(size_t index);
/* Returns exact byte length, or -1 for an unknown name/insufficient capacity.
 * The destination must be writable, must not overlap the immutable index, and
 * 课程控制器使用自己的临时缓冲，或正常映射的MiniFS镜像。 */
int64_t oslab_course_input_copy(const char *name, void *destination, size_t capacity);
#endif
