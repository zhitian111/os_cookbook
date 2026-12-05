/** @file
 * @brief 陷阱入口按调用号选择串口和文件操作。
 */

#ifndef REFERENCE_SERVICES_H
#define REFERENCE_SERVICES_H
#include "task.h"

int64_t write_output(uint64_t fd, uint64_t address, size_t count);
int64_t read_input(uint64_t fd, uint64_t address, size_t count);

int64_t minifs_syscall(struct trap_frame *frame);
#endif
