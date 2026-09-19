/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_ENABLE_GRAPHICS_V1
#error "graphics wrappers require explicit graphics v1 opt-in"
#endif
#ifndef OSLAB_GRAPHICS_H
#define OSLAB_GRAPHICS_H

#include <stddef.h>
#include <stdint.h>
#include "oslab/graphics_abi.h"

#if !defined(__BYTE_ORDER__) || !defined(__ORDER_LITTLE_ENDIAN__) || \
    __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "oslab graphics v1 wire ABI requires a little-endian target"
#endif
#if !(defined(__riscv) && defined(__riscv_xlen) && __riscv_xlen == 64)
#error "oslab graphics v1 requires RV64"
#endif
#if UINTPTR_MAX != UINT64_MAX
#error "oslab graphics v1 requires 64-bit pointers"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* The local public declarations own the native layout assertions. The gates above make
 * that layout usable as wire bytes only on supported little-endian targets. */

/* Positive errno from the last failed call; success leaves it unchanged. */
extern int oslab_graphics_errno;

/* Return 0 on success, -1 and set oslab_graphics_errno on failure. */
int oslab_graphics_display_submit(const uint8_t *pixels, uint64_t byte_len,
                                  uint32_t width, uint32_t height,
                                  uint32_t format);

/* Return a complete record count, or -1 and set oslab_graphics_errno. */
int64_t oslab_graphics_input_read(struct oslab_graphics_event *events,
                                  uint64_t capacity, uint64_t flags);

#ifdef __cplusplus
}
#endif
#endif
