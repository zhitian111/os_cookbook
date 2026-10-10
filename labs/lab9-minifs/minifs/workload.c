/* SPDX-License-Identifier: MIT */
/* 公开U负载只调用四文件ABI并完整自断言，不实现文件系统。
 * 用例名在课程构建输入中固定，不要求学生实现argv或spawn。 */
#include "../../support/kernel-test/guest-case.h"
#include "oslab/file.h"
#include "oslab/syscall.h"
#include <stdint.h>

#ifndef OSLAB_MINIFS_CASE
#define OSLAB_MINIFS_CASE "create-delete"
#endif
static const char selected_case[] = OSLAB_MINIFS_CASE;
static const char seed[] = "seed";
static const char fresh[][2] = {"a", "b", "c", "d", "e", "f"};
/* Short-read checks all three bytes, including the sentinel past capacity. */
static unsigned char output[4];
static const unsigned char replacement[3] = {'x', 'y', 'z'};
static volatile unsigned char initialized = 1;

/* 课程ELF自己的阶段输入，producer按真实符号定位文件载荷。
 * 每阶段正常exit，S调用者join后检查自己持有的镜像，再运行下一阶段。
 * 不要求yield检查点、学生状态查询、GDB或额外syscall。 */
__attribute__((used)) volatile uint64_t oslab_minifs_case_stage = UINT64_MAX;
static void value(int64_t actual) {
  char buffer[24];
  unsigned n = 0;
  uint64_t v = actual < 0 ? (uint64_t)(-(actual + 1)) + 1 : (uint64_t)actual;
  do {
    buffer[n++] = (char)('0' + v % 10);
    v /= 10;
  } while (v);
  if (actual < 0)
    (void)oslab_sys_write(1, "-", 1);
  while (n)
    (void)oslab_sys_write(1, &buffer[--n], 1);
}
static void returned(const char *operation, uint64_t length, int64_t actual) {
  (void)oslab_sys_write(1, "[MiniFS U] ", 11);
  unsigned n = 0;
  while (operation[n])
    ++n;
  (void)oslab_sys_write(1, operation, n);
  (void)oslab_sys_write(1, " 长度=", 8);
  value((int64_t)length);
  (void)oslab_sys_write(1, " 实际返回=", 14);
  value(actual);
  (void)oslab_sys_write(1, "\n", 1);
}
static int64_t file_create(const char *name, uint64_t length) {
  int64_t result = oslab_sys_file_create(name, length);
  returned("创建", length, result);
  return result;
}
static int64_t file_delete(const char *name, uint64_t length) {
  int64_t result = oslab_sys_file_delete(name, length);
  returned("删除", length, result);
  return result;
}
static int64_t file_read(const char *name, uint64_t n, void *output,
                         uint64_t capacity) {
  int64_t result = oslab_sys_file_read(name, n, output, capacity);
  returned("读取", capacity, result);
  return result;
}
static int64_t file_write(const char *name, uint64_t n, const void *input,
                          uint64_t bytes) {
  int64_t result = oslab_sys_file_write(name, n, input, bytes);
  returned("整写", bytes, result);
  return result;
}

/* Each case boots a fresh image with seed=abc and workload.elf; no UART PASS
 * text is emitted. */
static int same3(const unsigned char *p, const char *q) {
  return p[0] == (unsigned char)q[0] && p[1] == (unsigned char)q[1] &&
         p[2] == (unsigned char)q[2];
}

static int original(void) {
  output[0] = output[1] = output[2] = 0;
  return file_read(seed, 4, output, 3) == 3 && same3(output, "abc");
}

static int create_delete(void) {
  if (oslab_minifs_case_stage == 0) {
    if (file_create("new", 3) != 0)
      return 1;
    if (file_create("new", 3) != -OSLAB_EEXIST)
      return 2;
    return file_read("new", 3, output, 0) == 0 ? 0 : 3;
  }
  if (oslab_minifs_case_stage == 1) {
    if (file_delete("new", 3) != 0)
      return 4;
    return file_read("new", 3, output, 3) == -OSLAB_ENOENT ? 0 : 5;
  }
  if (oslab_minifs_case_stage == 2) {
    if (file_create("new", 3) != 0)
      return 6;
    return original() ? 0 : 7;
  }
  /* "new" starts absent: create an empty file, reject its duplicate, then
   * remove it. */
  if (file_create("new", 3) != 0)
    return 1;
  if (file_create("new", 3) != -OSLAB_EEXIST)
    return 2;
  /* Capacity zero verifies that an empty file reads without requiring output
   * bytes. */
  if (file_read("new", 3, output, 0) != 0)
    return 3;
  if (file_delete("new", 3) != 0)
    return 4;
  if (file_read("new", 3, output, 3) != -OSLAB_ENOENT)
    return 5;
  if (file_create("new", 3) != 0)
    return 6;
  return original() ? 0 : 7;
}

static int capacity(void) {
  if (oslab_minifs_case_stage < 6) {
    unsigned i = (unsigned)oslab_minifs_case_stage;
    return file_create(fresh[i], 1) == 0 ? 0 : 10 + (int)i;
  }
  if (oslab_minifs_case_stage == 6) {
    if (file_create("g", 1) != -OSLAB_ENOSPC)
      return 20;
    for (unsigned i = 0; i < 6; ++i)
      if (file_read(fresh[i], 1, 0, 0) != 0)
        return 25 + (int)i;
    return 0;
  }
  if (oslab_minifs_case_stage == 7)
    return file_delete("d", 1) == 0 ? 0 : 21;
  if (oslab_minifs_case_stage == 8) {
    if (file_create("g", 1) != 0)
      return 22;
    if (file_read("d", 1, output, 0) != -OSLAB_ENOENT)
      return 23;
    return original() ? 0 : 24;
  }
  /* seed and workload.elf occupy two of eight entries; a-f fill the remaining
   * six. */
  for (unsigned i = 0; i < 6; ++i)
    if (file_create(fresh[i], 1) != 0)
      return 10 + (int)i;
  /* A full-table failure must preserve all six empty files; deleting d frees
   * one entry. */
  if (file_create("g", 1) != -OSLAB_ENOSPC)
    return 20;
  for (unsigned i = 0; i < 6; ++i)
    if (file_read(fresh[i], 1, 0, 0) != 0)
      return 25 + (int)i;
  if (file_delete("d", 1) != 0)
    return 21;
  if (file_create("g", 1) != 0)
    return 22;
  if (file_read("d", 1, output, 0) != -OSLAB_ENOENT)
    return 23;
  return original() ? 0 : 24;
}

static int overwrite(void) {
  if (!original())
    return 30;
  /* Replace the whole file, verify its bytes, then use NULL/0 for empty
   * replacement/read. */
  if (file_write(seed, 4, replacement, 3) != 0)
    return 31;
  if (file_read(seed, 4, output, 3) != 3 || !same3(output, "xyz"))
    return 32;
  if (file_write(seed, 4, 0, 0) != 0)
    return 33;
  return file_read(seed, 4, 0, 0) == 0 ? 0 : 34;
}

static int short_read(void) {
  /* A 2-byte capacity cannot hold seed's 3 bytes; EMSGSIZE must write no
   * prefix. */
  output[0] = output[1] = output[2] = 0x5a;
  if (file_read(seed, 4, output, 2) != -OSLAB_EMSGSIZE)
    return 40;
  if (output[0] != 0x5a || output[1] != 0x5a || output[2] != 0x5a)
    return 41;
  return original() ? 0 : 42;
}

static int bad_read_pointer(void) {
  /* 0x1000 is unmapped in this U-mode image; failed copy-out must leave seed
   * intact. */
  if (file_read(seed, 4, (void *)(uintptr_t)0x1000, 3) != -OSLAB_EFAULT)
    return 50;
  return original() ? 0 : 51;
}

static int bad_write_pointer(void) {
  /* The source is unmapped; EFAULT must be atomic and preserve the prior file
   * bytes. */
  if (file_write(seed, 4, (void *)(uintptr_t)0x1000, 3) != -OSLAB_EFAULT)
    return 60;
  return original() ? 0 : 61;
}

static int oversized_write(void) {
  /* 102401 exceeds the 102400-byte slot: EFBIG precedes checking this bad
   * source pointer. */
  if (file_write(seed, 4, (void *)(uintptr_t)0x1000, 102401) != -OSLAB_EFBIG)
    return 70;
  return original() ? 0 : 71;
}

static int bad_names(void) {
  /* Empty and slash names are invalid; length 49 is rejected before name bytes
   * are copied. */
  if (file_create("", 0) != -OSLAB_EINVAL)
    return 80;
  if (file_create("bad/name", 8) != -OSLAB_EINVAL)
    return 81;
  if (file_create("missing", 49) != -OSLAB_ENAMETOOLONG)
    return 82;
  if (file_delete("missing", 7) != -OSLAB_ENOENT)
    return 83;
  return original() ? 0 : 84;
}

static int equal(const char *a, const char *b) {
  while (*a && *b && *a == *b) {
    ++a;
    ++b;
  }
  return *a == *b;
}

static int run(void) {
  if (initialized != 1)
    return 94;
  if (equal(selected_case, "create-delete"))
    return create_delete();
  if (equal(selected_case, "capacity"))
    return capacity();
  if (equal(selected_case, "overwrite"))
    return overwrite();
  if (equal(selected_case, "short-read"))
    return short_read();
  if (equal(selected_case, "bad-read-pointer"))
    return bad_read_pointer();
  if (equal(selected_case, "bad-write-pointer"))
    return bad_write_pointer();
  if (equal(selected_case, "oversized-write"))
    return oversized_write();
  if (equal(selected_case, "bad-names"))
    return bad_names();
  return 96;
}

int main(int argc, char **argv) {
  (void)argc;
  (void)argv;
  oslab_guest_case_start(selected_case, "");
  int status = run();
  oslab_guest_case_end(selected_case, "", status);
  return status;
}
