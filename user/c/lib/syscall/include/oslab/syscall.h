/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_SYSCALL_H
#define OSLAB_SYSCALL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Exact 16-byte the basic syscall ABI __kernel_timespec wire layout. */
struct oslab_sys_timespec {
  int64_t tv_sec;
  int64_t tv_nsec;
};

int64_t oslab_sys_read(int32_t fd, void *buffer, uint64_t count);
int64_t oslab_sys_write(int32_t fd, const void *buffer, uint64_t count);
void oslab_sys_exit(int32_t status) __attribute__((noreturn));
int64_t oslab_sys_sleep(const struct oslab_sys_timespec *request,
                        struct oslab_sys_timespec *remainder);
int64_t oslab_sys_yield(void);

#ifdef __cplusplus
}
#endif

#endif
