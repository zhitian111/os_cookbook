/** @file
 * @brief 文件和队列处理各自的系统调用。spawn 和任务退出还要一起维护前台归属和完成通知。
 */

#ifndef REFERENCE_SERVICES_H
#define REFERENCE_SERVICES_H
#include "kernel.h"
#include "memory.h"
#include "task.h"

int64_t write_output(uint64_t fd, uint64_t address, size_t count);
int64_t read_input(uint64_t fd, uint64_t address, size_t count);
int64_t spawn(struct trap_frame *frame);

int64_t minifs_syscall(struct trap_frame *frame);

int64_t mq_syscall(struct trap_frame *frame);

/** @brief 只检查队列及其所有者。程序尚未装好，这一步不占用队列。 */
int mq_validate_completion(uint64_t owner, uint64_t queue);

/** @brief 为一个孩子留住队列，直到通知被领走或队列被删掉。 */
int mq_reserve_completion(uint64_t owner, uint64_t queue, uint64_t child);

/** @brief 查找等着收取孩子退出结果的父任务。找不到返回 0。 */
uint64_t mq_foreground_parent(uint64_t child);

/** @brief 孩子退出时投递一次结果。关联已取消时什么也不做。 */
void mq_complete_task(uint64_t child, int32_t status, uint32_t reason);

/** @brief 撤掉退出者的等待，销毁它拥有的队列。 */
void mq_task_exit(uint64_t id);

/** @brief 把本次启动的可写 MiniFS 镜像挂为根。 */
void services_mount_course(void);
#endif
