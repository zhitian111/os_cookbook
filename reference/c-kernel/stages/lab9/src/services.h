/** @file
 * @brief 文件服务从陷阱帧取得请求。
 */

#ifndef REFERENCE_SERVICES_H
#define REFERENCE_SERVICES_H
#include "task.h"
#include "memory.h"

int64_t minifs_syscall(struct trap_frame *frame);
#endif
