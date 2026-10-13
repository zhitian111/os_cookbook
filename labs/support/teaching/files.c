/* 普通用户态文件体验：只调用课程SDK的whole-file ABI和write。
 * notes属于本程序创建的普通文件；读回内容先与原字节比较，再输出实际缓冲。
 * readback 模式在首次读回后退出；无参运行再尝试删除、查缺、重建，供 cat/rm 继续操作。
 * 程序不输出判定协议，不读取内核内部结构；返回0表示本次正常业务完成。 */
#include <stdint.h>
#include "oslab/file.h"
#include "oslab/string.h"
#include "oslab/syscall.h"
#include "oslab_abi.h"

static const char name[] = "notes";
static const uint8_t content[] = "Hello from MiniFS!\n";
static uint8_t readback[64];

static int write_all(const uint8_t *bytes, uint64_t length) {
  uint64_t offset = 0;
  while (offset < length) {
    int64_t written = oslab_sys_write(1, bytes + offset, length - offset);
    if (written <= 0 || (uint64_t)written > length - offset) return -1;
    offset += (uint64_t)written;
  }
  return 0;
}

static int say(const char *text) {
  uint64_t length = 0;
  while (text[length]) ++length;
  return write_all((const uint8_t *)text, length);
}

static int say_integer(int64_t value) {
  char digits[21];
  unsigned start = sizeof(digits);
  uint64_t magnitude = value < 0 ? 0 - (uint64_t)value : (uint64_t)value;
  do {
    digits[--start] = (char)('0' + magnitude % 10);
    magnitude /= 10;
  } while (magnitude);
  if (value < 0) digits[--start] = '-';
  return write_all((const uint8_t *)digits + start, sizeof(digits) - start);
}

static void report_result(const char *api, int64_t actual, int64_t expected) {
  if (say("[文件体验] ") || say(api) || say(" 返回 ") ||
      say_integer(actual) || say("，预期 ") || say_integer(expected)) return;
  (void)say("。\n");
}

static int read_matches(void) {
  int64_t length = oslab_sys_file_read(name, sizeof(name) - 1,
                                      readback, sizeof(readback));
  if (length != (int64_t)(sizeof(content) - 1)) {
    report_result("file_read(notes)", length, sizeof(content) - 1);
    return 0;
  }
  for (uint64_t i = 0; i < sizeof(content) - 1; ++i) {
    if (readback[i] != content[i]) {
      if (say("[文件体验] file_read(notes) 内容偏移 ") || say_integer(i) ||
          say(" 的字节为 ") || say_integer(readback[i]) ||
          say("，预期 ") || say_integer(content[i])) return 0;
      (void)say("。\n");
      return 0;
    }
  }
  return 1;
}

int main(int argc, char **argv) {
  if (say("[文件体验] 创建notes并写入19字节。\n")) return 1;
  /* 先保存返回值，再检查和输出；诊断不能再次执行会改变文件的调用。 */
  int64_t rc = oslab_sys_file_create(name, sizeof(name) - 1);
  if (rc != 0) {
    report_result("file_create(notes)", rc, 0);
    return 2;
  }
  rc = oslab_sys_file_write(name, sizeof(name) - 1, content, sizeof(content) - 1);
  if (rc != 0) {
    report_result("file_write(notes)", rc, 0);
    return 2;
  }
  if (!read_matches()) return 3;
  if (say("[文件体验] 实际读回：") ||
      write_all(readback, sizeof(content) - 1)) return 4;
  if (argc == 2 && oslab_strcmp(argv[1], "readback") == 0) return 0;

  if (say("[文件体验] 删除notes，随后再次读取同名文件。\n")) return 5;
  rc = oslab_sys_file_delete(name, sizeof(name) - 1);
  if (rc != 0) {
    report_result("file_delete(notes)", rc, 0);
    return 6;
  }
  rc = oslab_sys_file_read(name, sizeof(name) - 1, readback, sizeof(readback));
  if (rc != -OSLAB_ENOENT) {
    report_result("file_read(notes)", rc, -OSLAB_ENOENT);
    return 6;
  }
  if (say("[文件体验] 已确认ENOENT，重新创建notes并写入原内容。\n")) return 7;
  rc = oslab_sys_file_create(name, sizeof(name) - 1);
  if (rc != 0) {
    report_result("file_create(notes)", rc, 0);
    return 8;
  }
  rc = oslab_sys_file_write(name, sizeof(name) - 1, content, sizeof(content) - 1);
  if (rc != 0) {
    report_result("file_write(notes)", rc, 0);
    return 8;
  }
  if (!read_matches()) return 8;
  if (say("[文件体验] notes已重新创建，可继续运行cat notes和rm notes。\n"))
    return 9;
  return 0;
}
