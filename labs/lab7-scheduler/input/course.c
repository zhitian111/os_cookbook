/* 课程U负载自己的正常可写数据；S只通过普通copy读取，学生不填观察字段。
 * 计算循环没有yield/read/write，未完成便交回S时只能来自实际调度抢占。 */
#include "oslab/syscall.h"
#include "oslab/syscall_contract.h"
#include <stdint.h>
#ifndef SCHED_KIND
#error 缺少课程负载种类
#endif
#ifndef SCHED_COOKIE
#define SCHED_COOKIE 17
#endif
struct sched_result {
  uint64_t entered, progress, phase, done, cookie, before_ticks, after_ticks,
      read_return, byte, stop_requested;
};
__attribute__((section(".data.course_result"))) volatile struct sched_result
    oslab_scheduler_course_result = {0, 0, 0, 0, SCHED_COOKIE, 0, 0, 0, 0, 0};
#if SCHED_KIND == 2
static uint64_t ticks(void) {
  uint64_t value;
  __asm__ volatile("csrr %0,time" : "=r"(value));
  return value;
}
#endif
#if !SCHED_CONTROLLED && (SCHED_KIND == 0 || SCHED_KIND == 1 || SCHED_KIND == 5)
static void burn(unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    oslab_scheduler_course_result.progress += 1;
}
#endif
__attribute__((noreturn)) void oslab_user_main(void) {
  oslab_scheduler_course_result.entered = 1;
#if SCHED_CONTROLLED
  /* 只在自己的U页计算，不调用任何系统调用。S观察到真实抢占与同伴进展后，
   * 才通过普通空间复制写入结束请求；这不要求学生暴露任何私有调度信息。 */
  while (!oslab_scheduler_course_result.stop_requested)
    oslab_scheduler_course_result.progress += 1;
  int good = oslab_scheduler_course_result.progress > 0;
#elif SCHED_KIND == 0
  burn(4000000);
  int good = oslab_scheduler_course_result.progress == 4000000;
#elif SCHED_KIND == 1
  for (unsigned i = 0; i < 3; ++i) {
    burn(1000000);
    oslab_scheduler_course_result.phase = i + 1;
  }
  int good = oslab_scheduler_course_result.progress == 3000000;
#elif SCHED_KIND == 2
  static const struct oslab_sys_timespec delay = {0, 200000000};
  oslab_scheduler_course_result.before_ticks = ticks();
  /* 时间样本先就绪，再发布阶段；两条用户指令之间也可能被计时器抢占。 */
  oslab_scheduler_course_result.phase = 1;
  int64_t rc = oslab_sys_sleep(&delay, 0);
  oslab_scheduler_course_result.after_ticks = ticks();
  oslab_scheduler_course_result.read_return = (uint64_t)rc;
  oslab_scheduler_course_result.phase = 2;
  int good = rc == 0;
#elif SCHED_KIND == 3
  static char byte;
  oslab_scheduler_course_result.phase = 1;
  int64_t rc = oslab_sys_read(0, &byte, 1);
  oslab_scheduler_course_result.read_return = (uint64_t)rc;
  oslab_scheduler_course_result.byte = (uint8_t)byte;
  oslab_scheduler_course_result.phase = 2;
  int good = rc == 1 && byte == 'q';
#elif SCHED_KIND == 4
  int good = 1;
#elif SCHED_KIND == 5
  for (unsigned i = 0; i < 3; ++i) {
    burn(100000);
    oslab_scheduler_course_result.phase = i + 1;
  }
  int good = oslab_scheduler_course_result.progress == 300000;
#else
#error 未登记的课程调度负载
#endif
  good &= oslab_scheduler_course_result.cookie == SCHED_COOKIE;
  oslab_scheduler_course_result.done = 1;
#if SCHED_KIND == 4
  /* 两个角色分别提交负数和超过255的状态；正式Task只保留低8位，均为23。 */
  const int normal = SCHED_COOKIE == 17 ? -233 : 0x117;
#else
  const int normal = 0;
#endif
  oslab_sys_exit(good ? normal : 7);
}
