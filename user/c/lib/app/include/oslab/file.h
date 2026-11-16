/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_FILE_H
#define OSLAB_FILE_H

#include <stdint.h>
#include "oslab_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* MiniFS 名字长 1 到 48 字节。首字节是字母或数字，后面还允许点、下划线和短横线。
 * 命令行程序可先检查名字再提示用户。下面四个系统调用仍把原参数交给内核。 */
static inline int oslab_valid_file_name(const char *name, uint64_t length) {
  if (!name || !length || length > OSLAB_MINIFS_NAME_BYTES) return 0;
  for (uint64_t i = 0; i < length; ++i) {
    unsigned char c = (unsigned char)name[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9')) continue;
    if (i == 0 || (c != '.' && c != '_' && c != '-')) return 0;
  }
  return 1;
}

/* name_length 不含末尾的 NUL。读成功返回整个文件的字节数，
 * 创建、删除、整文件覆盖成功返回 0。失败时直接返回负错误码。 */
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
