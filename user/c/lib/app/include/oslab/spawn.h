/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_SPAWN_H
#define OSLAB_SPAWN_H

#include <stdint.h>
#include "oslab_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* the spawn ABI: argc includes argv0, which the kernel creates from program_name.
 * Pass argc-1 descriptors for argv[1..]; argc==1 requires arguments==NULL.
 * The queue must be caller-owned and empty. Returns positive task ID or a
 * raw negative OSLAB_E*; no errno conversion or hidden allocation occurs. */
int64_t oslab_sys_spawn(const char *program_name, uint64_t name_length,
                        const struct oslab_spawn_arg *arguments,
                        uint64_t argc, uint64_t completion_queue_id);

#ifdef __cplusplus
}
#endif

#endif
