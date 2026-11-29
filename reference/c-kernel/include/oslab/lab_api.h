/** @file
 * @brief 在 src/main.c 中包含这个文件即可使用实验接口。
 *
 * 测试入口见 judge.h。内存和用户程序执行见 memory.h。
 * 任务、MiniFS 和队列见 core-services.h。选做的图形实验见 graphics.h。
 * 下列四个函数由课程提供，实验五开始可以用它们取出用户程序。
 */
#ifndef OSLAB_LAB_API_H
#define OSLAB_LAB_API_H

#include "judge.h"
#include "user-entry.h"
#include "memory.h"
#include "core-services.h"
#include "graphics.h"

#ifndef OSLAB_COURSE_RESOURCES_H
#define OSLAB_COURSE_RESOURCES_H
#include <stddef.h>
#include <stdint.h>

/** @brief 只读输入目录的项数。下标从 0 开始。 */
size_t oslab_course_input_count(void);

/** @brief 借用一项输入的名称。名称以 NUL 结尾，下标越界时返回 NULL。 */
const char *oslab_course_input_name(size_t index);

/** @brief 返回这一项的文件长度，单位为字节。下标越界时返回 0。 */
size_t oslab_course_input_size(size_t index);

/**
 * @brief 按名称复制一个完整文件。目录里也有故意写错的 ELF 和 MiniFS，使用前要校验。
 * @param name 以 NUL 结尾的目录名称，路径从 labs 下一级开始。
 * @param destination 内核可写缓冲区，不能和只读输入区重叠。
 * @param capacity 缓冲区能容纳的字节数。
 * @return 成功返回复制的字节数。指针为空、名称不存在或空间不够时返回 -1。
 */
int64_t oslab_course_input_copy(const char *name, void *destination, size_t capacity);
#endif

#endif
