/** @file
 * @brief 文件和队列各自解释系统调用参数。任务退出时，队列还要清理等待关系。
 */

#ifndef REFERENCE_SERVICES_H
#define REFERENCE_SERVICES_H
#include "kernel.h"
#include "memory.h"
#include "task.h"

int64_t mq_syscall(struct trap_frame *frame);

/** @brief 撤掉退出者的等待，销毁它拥有的队列。 */
void mq_task_exit(uint64_t id);

int64_t write_output(uint64_t fd, uint64_t address, size_t count);
int64_t read_input(uint64_t fd, uint64_t address, size_t count);

int64_t minifs_syscall(struct trap_frame *frame);
#endif
