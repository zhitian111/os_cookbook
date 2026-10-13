/* 普通shell的课程输入包装。shell/parser仍使用生产源码。
 * GNU链接包装只在这个公开用户ELF中生效，学生内核不提供任何hook。
 * 主动yield是普通用户调用，方便S调用者在真实资源不足后归还自己持有的页。 */
#include "oslab/mq.h"
#include "oslab/spawn.h"
#include "oslab/syscall.h"
#include "shell-result.h"
volatile struct shell_result oslab_course_shell_result;
extern int oslab_shell_main(void);
extern int64_t __real_oslab_sys_spawn(const char *, uint64_t,
                                      const struct oslab_spawn_arg *, uint64_t,
                                      uint64_t);
extern int64_t __real_oslab_sys_mq_recv(uint64_t, struct oslab_mq_record *);
static void text(const char *s) {
  uint64_t n = 0;
  while (s[n])
    n++;
  (void)oslab_sys_write(1, s, n);
}
static void number(int64_t value) {
  char digits[24];
  unsigned n = 0;
  uint64_t v = value < 0 ? 0 - (uint64_t)value : (uint64_t)value;
  do {
    digits[n++] = (char)('0' + v % 10);
    v /= 10;
  } while (v);
  if (value < 0)
    digits[n++] = '-';
  for (unsigned i = 0; i < n / 2; i++) {
    char c = digits[i];
    digits[i] = digits[n - 1 - i];
    digits[n - 1 - i] = c;
  }
  (void)oslab_sys_write(1, digits, n);
}
static volatile struct shell_event *next(void) {
  uint64_t n = oslab_course_shell_result.count;
  return n < SHELL_EVENTS ? &oslab_course_shell_result.events[n] : 0;
}
int64_t __wrap_oslab_sys_spawn(const char *name, uint64_t length,
                               const struct oslab_spawn_arg *argv,
                               uint64_t argc, uint64_t queue) {
  int64_t rc = __real_oslab_sys_spawn(name, length, argv, argc, queue);
  volatile struct shell_event *event = next();
  if (event) {
    event->kind = 1;
    event->returned = rc;
    event->queue = queue;
    event->name_length = length;
    for (unsigned i = 0; i < length && i < 32; i++)
      event->name[i] = name[i];
    oslab_course_shell_result.count++;
  }
  text("[shell场景] spawn返回：");
  number(rc);
  text("\n");
  oslab_sys_yield();
  return rc;
}
int64_t __wrap_oslab_sys_mq_recv(uint64_t queue,
                                 struct oslab_mq_record *message) {
  int64_t rc = __real_oslab_sys_mq_recv(queue, message);
  volatile struct shell_event *event = next();
  if (event) {
    event->kind = 2;
    event->returned = rc;
    event->queue = queue;
    if (rc == 0)
      for (unsigned i = 0; i < 96; i++)
        event->message[i] = ((unsigned char *)message)[i];
    oslab_course_shell_result.count++;
  }
  text("[shell场景] mq_recv返回：");
  number(rc);
  text("\n");
  oslab_sys_yield();
  return rc;
}
int main(void) {
  oslab_course_shell_result.entered = 1;
  oslab_sys_yield();
  int rc = oslab_shell_main();
  oslab_course_shell_result.status = rc;
  oslab_course_shell_result.completed = 1;
  return rc;
}
