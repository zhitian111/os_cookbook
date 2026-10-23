/** @file
 * 课程检测入口、资源和正常功能的C ABI声明。
 * oslab_judge_lab_N_testcase由课程对象提供；normal memory/task/MiniFS/MQ
 * 等功能由我们在src实现，完成必要初始化后供课程driver调用。 */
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
/* 完整公开输入的只读目录，包含故意损坏的 ELF/MiniFS 测试数据。
 * 名称是相对于 labs 的公开输入路径；枚举和复制仅提供字节。
 * 学生仍需实现 ELF 加载、文件系统和对应内核行为。 */
/**
 * @brief 枚举内核随附的只读课程资源目录。
 * @return 返回目录中可按下标访问的项数。
 */
size_t oslab_course_input_count(void);
const char *oslab_course_input_name(size_t index);
/**
 * @brief 查询原始输入的完整文件长度。
 * @param index 从 0 开始的课程资源目录项下标。
 * @return 有效项返回字节数，越界返回零。
 */
size_t oslab_course_input_size(size_t index);
/* 成功返回实际复制字节数；名称不存在或容量不足返回 -1。
 * destination 必须已可写且不与只读目录重叠，可以使用已映射的 ramdisk
 * 或提供堆中分配的缓冲；复制成功不表示这些字节已经过解析或验证。 */
/**
 * @brief 按目录名称把原始文件字节复制到调用者提供的缓冲。
 * @param name 要查找的名称字节。
 * @param destination 容纳完整结果的可写目的区间。
 * @param capacity 缓冲区可容纳的总字节数。
 * @return 成功返回实际长度，文件不存在或容量不足时返回 -1。
 */
int64_t oslab_course_input_copy(const char *name, void *destination, size_t capacity);
#endif

#endif /* OSLAB_LAB_API_H */
