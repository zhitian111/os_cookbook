/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_STRING_H
#define OSLAB_STRING_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void *oslab_memcpy(void *destination, const void *source, size_t length);
void *oslab_memmove(void *destination, const void *source, size_t length);
void *oslab_memset(void *destination, int value, size_t length);
int oslab_memcmp(const void *left, const void *right, size_t length);
size_t oslab_strlen(const char *string);
int oslab_strcmp(const char *left, const char *right);

#ifdef __cplusplus
}
#endif

#endif
