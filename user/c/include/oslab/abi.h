/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_PUBLIC_ABI_H
#define OSLAB_PUBLIC_ABI_H

/* Public wire types and constants, used by user programs.
 * The local build supplies this include directory automatically.
 * No syscall implementation, allocator or platform driver is included here.
 * Wire pointers are uint64_t addresses, not pointers safe to dereference.
 * Validate user ranges and reserved fields before using incoming records. */
#include "oslab_abi.h"

#endif
