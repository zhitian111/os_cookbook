/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_SYSCALL_H
#define OSLAB_SYSCALL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 睡眠时长共 16 字节。纳秒部分取 0 到 999999999。 */
struct oslab_sys_timespec {
  int64_t tv_sec;
  int64_t tv_nsec;
};

/* 从 fd 0 读，向 fd 1 或 2 写。成功返回实际传送的字节数，失败返回负错误码。 */
int64_t oslab_sys_read(int32_t fd, void *buffer, uint64_t count);
int64_t oslab_sys_write(int32_t fd, const void *buffer, uint64_t count);
/* 结束当前任务。父任务从完成通知中拿到正常退出值的低 8 位。 */
void oslab_sys_exit(int32_t status) __attribute__((noreturn));
/* remainder 可以为空。睡眠被打断时，非空的 remainder 接收剩余时长。 */
int64_t oslab_sys_sleep(const struct oslab_sys_timespec *request,
                        struct oslab_sys_timespec *remainder);
/* 主动让出处理器。再次轮到本任务时返回 0。 */
int64_t oslab_sys_yield(void);

#ifdef __cplusplus
}
#endif

#endif
