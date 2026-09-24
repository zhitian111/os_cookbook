/* SPDX-License-Identifier: MIT */
#include "oslab/shell_parser.h"
#include "oslab/syscall.h"
#include "oslab/mq.h"
#include "oslab/spawn.h"
#include "oslab/string.h"

static int write_all(const char *bytes, uint64_t length) {
  uint64_t offset = 0;
  while (offset < length) {
    int64_t written = oslab_sys_write(1, bytes + offset, length - offset);
    if (written <= 0) return 0;
    offset += (uint64_t)written;
  }
  return 1;
}

static int write_text(const char *text) {
  return write_all(text, oslab_strlen(text));
}

/* 行编辑属于shell：内核read仍原样交付按键，editor等程序可以自行解释。
 * 每个字符立即回显，回车才提交；超长行读到行末后整行拒绝。 */
static int read_line(char *line, uint64_t capacity, uint64_t *length) {
  /* GNOME Terminal的Enter通常是CR，脚本也可发送LF。shell再次读入时，
   * 跳过紧随CR的LF；不额外阻塞读取一个可能不存在的换行字节。 */
  static int after_cr = 0;
  uint64_t used = 0;
  int overflow = 0;
  for (;;) {
    char byte;
    int64_t count = oslab_sys_read(0, &byte, 1);
    if (count < 0) return -1;
    if (count == 0) return 0;
    if (after_cr) {
      after_cr = 0;
      if (byte == '\n') continue;
    }
    if (byte == '\r' || byte == '\n') {
      after_cr = byte == '\r';
      if (!write_text("\n")) return -1;
      break;
    }
    if (byte == '\b' || byte == '\x7f') {
      /* 不越过提示符；溢出后没有保存完整行，继续等待回车并报错。 */
      if (used != 0 && !overflow) {
        --used;
        if (!write_text("\b \b")) return -1;
      }
      continue;
    }
    /* 三种空白分隔符都显示为一个空格，删除时也只退一列。 */
    if (byte == '\t' || byte == '\v' || byte == '\f') byte = ' ';
    /* 为解析器随后写入的字符串结尾预留一个字节。 */
    if (used + 1 < capacity) line[used++] = byte;
    else overflow = 1;
    if (!write_all(&byte, 1)) return -1;
  }
  *length = used;
  return overflow ? 2 : 1;
}

static int valid_completion(const struct oslab_mq_record *event,
                           uint64_t child_id) {
  if (!oslab_mq_is_completion(event) || event->payload_length != 0 ||
      event->source_task_id != child_id || event->reserved_zero != 0 ||
      (event->completion_reason != OSLAB_MQ_COMPLETION_REASON_NORMAL_EXIT &&
       event->completion_reason != OSLAB_MQ_COMPLETION_REASON_TASK_TRAP))
    return 0;
  for (uint64_t i = 0; i < sizeof(event->payload); ++i)
    if (event->payload[i] != 0) return 0;
  return 1;
}

int main(void) {
  static struct oslab_shell_command command;
  static const char prompt[] = "oslab> ";
  static const char bad_input[] = "shell: input error\n";
  static const char long_line[] = "shell: command line too long\n";
  static const char bad_syntax[] = "shell: invalid command syntax\n";
  static const char bad_name[] = "shell: invalid program name\n";
  static const char bad_args[] = "shell: argument limit exceeded\n";
  static const char spawn_failed[] = "shell: spawn failed\n";
  static const char queue_failed[] = "shell: completion queue unavailable\n";
  static const char completion_failed[] = "shell: invalid completion event\n";

  int64_t queue_id = oslab_sys_mq_create();
  if (queue_id < 0) {
    (void)write_text(queue_failed);
    return 1;
  }

  for (;;) {
    if (!write_text(prompt)) return 1;
    uint64_t length = 0;
    int input = read_line(command.line, sizeof(command.line), &length);
    if (input == 0) return 0;
    if (input < 0) {
      if (!write_text(bad_input)) return 1;
      return 1;
    }
    if (input == 2) {
      if (!write_text(long_line)) return 1;
      continue;
    }

    enum oslab_shell_result parsed = oslab_shell_parse(&command, length);
    if (parsed == OSLAB_SHELL_EMPTY) continue;
    if (parsed == OSLAB_SHELL_EXIT) return 0;
    if (parsed != OSLAB_SHELL_SPAWN) {
      const char *diagnostic = parsed == OSLAB_SHELL_BAD_NAME
                                   ? bad_name
                                   : parsed == OSLAB_SHELL_TOO_MANY_ARGS ||
                                             parsed == OSLAB_SHELL_ARG_TOO_LONG ||
                                             parsed == OSLAB_SHELL_ARG_BYTES
                                         ? bad_args
                                         : bad_syntax;
      if (!write_text(diagnostic)) return 1;
      continue;
    }

    int64_t child_id = oslab_sys_spawn(
        command.program_name, command.program_name_length,
        command.argument_count == 0 ? 0 : command.arguments,
        command.argument_count + 1, (uint64_t)queue_id);
    if (child_id < 0) {
      if (!write_text(spawn_failed)) return 1;
      continue;
    }

    struct oslab_mq_record event;
    if (oslab_sys_mq_recv((uint64_t)queue_id, &event) != 0) {
      /* Do not read fd 0 without a confirmed completion/owner restoration. */
      (void)write_text(completion_failed);
      return 1;
    }
    if (!valid_completion(&event, (uint64_t)child_id)) {
      (void)write_text(completion_failed);
      return 1;
    }
  }
}
