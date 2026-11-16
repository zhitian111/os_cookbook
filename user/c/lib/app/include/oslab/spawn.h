/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_SPAWN_H
#define OSLAB_SPAWN_H

#include <stdint.h>
#include "oslab_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* argc 包含内核根据 program_name 填入的 argv[0]。
 * arguments 只描述其余的 argc - 1 项。只有程序名时，传 argc=1、arguments=NULL。
 * 调用者用自己的一条空队列等通知。成功返回正任务号，失败返回负错误码。 */
int64_t oslab_sys_spawn(const char *program_name, uint64_t name_length,
                        const struct oslab_spawn_arg *arguments,
                        uint64_t argc, uint64_t completion_queue_id);

#ifdef __cplusplus
}
#endif

#endif
