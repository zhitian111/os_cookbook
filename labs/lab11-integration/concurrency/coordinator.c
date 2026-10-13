// SPDX-License-Identifier: MIT
#include "oslab/mq.h"
#include "oslab/spawn.h"
#include "oslab/syscall.h"
#include <stdint.h>

#ifndef CONCURRENT_COMPUTE_ITERATIONS
#define CONCURRENT_COMPUTE_ITERATIONS 8000000ULL
#endif
#define CONCURRENT_STRINGIFY_INNER(value) #value
#define CONCURRENT_STRINGIFY(value) CONCURRENT_STRINGIFY_INNER(value)
__asm__(".globl CONCURRENT_COMPUTE_ITERATIONS_CONFIG\n"
        ".set CONCURRENT_COMPUTE_ITERATIONS_CONFIG, " CONCURRENT_STRINGIFY(
            CONCURRENT_COMPUTE_ITERATIONS) "\n");
#define PROBE_INITIAL 0x504152454e545f31ULL

__attribute__((used, section(".concurrent_probe"))) volatile uint64_t
    CONCURRENT_ISOLATION_PROBE[6] = {PROBE_INITIAL, 0, 0, 0, 0, 0};
/* 同VA第一字验证隔离；其余字仅是本用户程序自己的正常进度数据：
 * child、loop_active、counter、loop_done、completed。S通过正常空间读取。 */

__attribute__((noinline, used)) uint64_t concurrent_pure_compute(void) {
  CONCURRENT_ISOLATION_PROBE[3] = 0;
  for (uint64_t i = 0; i < CONCURRENT_COMPUTE_ITERATIONS; ++i)
    CONCURRENT_ISOLATION_PROBE[3] += 1;
  return CONCURRENT_ISOLATION_PROBE[3];
}

static int write_text(const char *text, uint64_t length) {
  return oslab_sys_write(1, text, length) == (int64_t)length;
}

static int run_case(void) {
  static const char start[] = "CONCURRENT COMPUTE_START\n";
  static const char done[] = "CONCURRENT COMPUTE_DONE\n";
  static const char isolated[] = "CONCURRENT ISOLATION_OK\n";
  static const char complete[] = "CONCURRENT COMPLETION_OK\n";
  int64_t queue = oslab_sys_mq_create();
  if (queue <= 0)
    return 31;
  if (!write_text(start, sizeof(start) - 1))
    return 32;
  int64_t child =
      oslab_sys_spawn("concurrent-actor", sizeof("concurrent-actor") - 1, 0, 1,
                      (uint64_t)queue);
  if (child <= 0)
    return 33;
  CONCURRENT_ISOLATION_PROBE[1] = (uint64_t)child;

  static const char step[] = "[并发用例/C] "
                             "执行固定64000000轮纯计算；循环内没有系统调用，等"
                             "待正常定时抢占让另一个任务取得进展\n";
  (void)oslab_sys_write(1, step, sizeof step - 1);
  CONCURRENT_ISOLATION_PROBE[2] = 1;
  uint64_t count = concurrent_pure_compute();
  CONCURRENT_ISOLATION_PROBE[4] = 1;
  if (!write_text(done, sizeof(done) - 1))
    return 34;
  if (count != CONCURRENT_COMPUTE_ITERATIONS ||
      CONCURRENT_ISOLATION_PROBE[0] != PROBE_INITIAL)
    return 35;

  struct oslab_mq_record event;
  event.kind = 0;
  event.payload_length = 0;
  event.source_task_id = 0;
  event.completion_status = 0;
  event.completion_reason = 0;
  event.reserved_zero = 0;
  for (uint64_t i = 0; i < sizeof(event.payload); ++i)
    event.payload[i] = 0;
  if (oslab_sys_mq_recv((uint64_t)queue, &event) != 0 ||
      !oslab_mq_is_completion(&event) ||
      event.source_task_id != (uint64_t)child || event.completion_status != 0 ||
      event.completion_reason != OSLAB_MQ_COMPLETION_REASON_NORMAL_EXIT ||
      event.payload_length != 0 || event.reserved_zero != 0)
    return 36;
  for (unsigned i = 0; i < sizeof(event.payload); i++)
    if (event.payload[i])
      return 36;
  if (oslab_sys_mq_destroy((uint64_t)queue) != 0)
    return 37;
  if (!write_text(isolated, sizeof(isolated) - 1) ||
      !write_text(complete, sizeof(complete) - 1))
    return 38;
  return 0;
}

int main(void) {
  int status = run_case();
  CONCURRENT_ISOLATION_PROBE[5] = status == 0;
  return status;
}
