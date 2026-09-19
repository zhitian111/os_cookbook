/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_BRK_H
#define OSLAB_BRK_H

#include <stdint.h>

/* Raw the brk/sbrk ABI brk: zero queries; failure returns the unchanged break. */
uintptr_t oslab_sys_brk(uintptr_t requested);

/* User-library wrapper, not a syscall. Failure returns (void *)-1 and sets
 * oslab_errno to ENOMEM. Successful calls leave oslab_errno unchanged. */
void *oslab_sbrk(int64_t increment);
extern int oslab_errno;

#endif
