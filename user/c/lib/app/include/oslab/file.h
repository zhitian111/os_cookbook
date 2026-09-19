/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_FILE_H
#define OSLAB_FILE_H

#include <stdint.h>
#include "oslab_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* the whole-file ABI whole-file operations. Names are byte spans, not paths or C strings.
 * Returns zero/length on success and a raw negative OSLAB_E* on failure. */
int64_t oslab_sys_file_create(const char *name, uint64_t name_length);
int64_t oslab_sys_file_delete(const char *name, uint64_t name_length);
int64_t oslab_sys_file_read(const char *name, uint64_t name_length,
                            void *buffer, uint64_t capacity);
int64_t oslab_sys_file_write(const char *name, uint64_t name_length,
                             const void *buffer, uint64_t length);

#ifdef __cplusplus
}
#endif

#endif
