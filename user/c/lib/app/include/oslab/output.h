/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_OUTPUT_H
#define OSLAB_OUTPUT_H

#include "oslab/string.h"
#include "oslab/syscall.h"
#include "oslab/syscall_contract.h"

/* 一次 write 可能只接受部分字节。从第一个没写出的字节继续。
 * 全部写完返回 1。若再无进展或返回的长度不合理，返回 0。 */
static inline int oslab_write_all(const void *buffer, uint64_t length) {
  const uint8_t *bytes = (const uint8_t *)buffer;
  while (length != 0) {
    int64_t written = oslab_sys_write(OSLAB_CONTRACT_STDOUT_FD, bytes, length);
    if (written <= 0 || (uint64_t)written > length) return 0;
    bytes += written;
    length -= (uint64_t)written;
  }
  return 1;
}

/* 诊断文字以 NUL 结尾。文件内容可能含零字节，要直接用 oslab_write_all。 */
static inline int oslab_write_text(const char *text) {
  return oslab_write_all(text, oslab_strlen(text));
}

#endif
