/* SPDX-License-Identifier: MIT */
#ifndef PLAY_CONSOLE_H
#define PLAY_CONSOLE_H
#include "oslab/string.h"
#include "oslab/syscall.h"

static inline void print_bytes(const char *text, size_t size) {
    while (size > 0) {
        int64_t sent = oslab_sys_write(1, text, size);
        if (sent <= 0 || (uint64_t)sent > size) return;
        text += sent;
        size -= (size_t)sent;
    }
}

static inline void print(const char *text) {
    print_bytes(text, oslab_strlen(text));
}
#endif
