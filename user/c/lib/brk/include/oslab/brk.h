/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_BRK_H
#define OSLAB_BRK_H

#include <stdint.h>

/* 传 0 查询当前堆尾。内核拒绝新地址时返回未改变的堆尾。 */
uintptr_t oslab_sys_brk(uintptr_t requested);

/* 先查询堆尾，再按有符号增量申请调整。成功返回调整前的地址。
 * 失败返回 (void *)-1，oslab_errno 置为 ENOMEM。成功时保留旧的错误号。 */
void *oslab_sbrk(int64_t increment);
extern int oslab_errno;

#endif
