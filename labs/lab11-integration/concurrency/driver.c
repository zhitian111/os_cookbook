/* 完整并发工作负载。S入口仅读取课程自己的U数据，API不暴露调度器私有状态。 */
#include "../../support/course-resources/course-resources.h"
#include "../../support/judge/protocol.h"
#include "../common/capacity.h"
#include "../common/shell-result.h"
#include "scenario.h"
static unsigned unavailable;
static int check(const char *id, const char *label, int64_t want, int64_t got) {
  if (got == -38)
    unavailable = 1;
  return oslab_judge_check_i64(id, label, want, got);
}
static int completion(const struct shell_event *event, uint64_t child) {
  struct oslab_mq_record record;
  for (unsigned i = 0; i < 96; i++)
    ((unsigned char *)&record)[i] = event->message[i];
  if (event->kind != 2 || event->returned || record.kind != 2 ||
      record.payload_length || record.source_task_id != child ||
      record.completion_status || record.completion_reason != 1 ||
      record.reserved_zero)
    return 0;
  for (unsigned i = 0; i < 64; i++)
    if (record.payload[i])
      return 0;
  return 1;
}
void oslab_judge_lab_11_case_scheduler_concurrent_isolation_testcase(void) {
  unavailable = 0;
  oslab_judge_case_begin(11, "concurrency", "scheduler.concurrent-isolation",
                         0, "default", "main");
  oslab_judge_text(
      "[并发综合] "
      "C程序执行无系统调用的纯计算，Rust程序休眠后改写私有同VA数据。逐次读取课"
      "程U输入自身进度，确认计算尚未结束时另一个任务已经推进。\n");
  void *warm = 0, *space = 0;
  uint64_t task = 0;
  uint8_t *image = 0;
  struct shell_result *result = 0;
  int mounted = 0;
  int64_t pages = -1, queues = -1;
  int32_t status = -99;
  uint32_t reason = 99;
  if (!check("warm.create", oslab_judge_label("warm.create"), oslab_judge_expected("warm.create"), oslab_space_create(&warm)))
    goto cleanup;
  if (!check("warm.destroy", oslab_judge_label("warm.destroy"), oslab_judge_expected("warm.destroy"), oslab_space_destroy(warm)))
    goto cleanup;
  warm = 0;
  pages = page_capacity();
  queues = queue_capacity();
  if (!check("pages.positive", oslab_judge_label("pages.positive"), oslab_judge_expected("pages.positive"), pages > 0))
    goto cleanup;
  if (!check("queues.available", oslab_judge_label("queues.available"), oslab_judge_expected("queues.available"), queues))
    goto cleanup;
  image = oslab_heap_alloc(IMAGE_BYTES, 16);
  result = oslab_heap_alloc(sizeof(*result), 16);
  if (!check("fixture.buffer", oslab_judge_label("fixture.buffer"), oslab_judge_expected("fixture.buffer"), image && result))
    goto cleanup;
  memset(result, 0, sizeof(*result));
  if (!check("fixture.input", oslab_judge_label("fixture.input"), IMAGE_BYTES, oslab_course_input_copy(
                 "lab11-integration/concurrency/inputs/ramdisk.img", image,
                 IMAGE_BYTES)))
    goto cleanup;
  if (!check("fs.mount", oslab_judge_label("fs.mount"), oslab_judge_expected("fs.mount"), oslab_minifs_mount(image, IMAGE_BYTES)))
    goto cleanup;
  mounted = 1;
  const uint8_t *elf = 0;
  uint64_t bytes = 0;
  if (!check("shell.lookup", oslab_judge_label("shell.lookup"), oslab_judge_expected("shell.lookup"), oslab_minifs_lookup((const uint8_t *)"shell", 5, &elf, &bytes)))
    goto cleanup;
  const struct oslab_argument arg = {(const uint8_t *)"shell", 5};
  if (!check("shell.create", oslab_judge_label("shell.create"), oslab_judge_expected("shell.create"), oslab_task_create_args(elf, bytes, 1, &arg, &task)))
    goto cleanup;
  if (!check("shell.space", oslab_judge_label("shell.space"), oslab_judge_expected("shell.space"), oslab_task_address_space(task, &space)))
    goto cleanup;
  if (!check("stdin.owner", oslab_judge_label("stdin.owner"), oslab_judge_expected("stdin.owner"), oslab_task_set_stdin_owner(task)))
    goto cleanup;
  const uint8_t prompt[] = "oslab> ";
  oslab_judge_input_uart_after(prompt, 7, (const uint8_t *)"concurrent-run\n",
                               15);
  oslab_judge_input_uart_after(prompt, 7, (const uint8_t *)"exit\n", 5);
  oslab_judge_observe_begin("concurrency", "default");
  int32_t ran = 0;
  int64_t copied = 0;
  unsigned rounds = 0, samples = 0, progress = 0, isolation = 0;
  uint64_t previous_counter = 0, previous_stage = 0;
  while (!result->completed && rounds++ < 20000) {
    ran = oslab_task_run_once();
    if (ran)
      break;
    copied =
        oslab_space_copy_in(space, result, SHELL_RESULT_VA, sizeof(*result));
    if (copied != (int64_t)sizeof(*result))
      break;
    if (result->count && result->events[0].returned > 0) {
      /* spawned任务退出即回收，每个回合重新借用，绝不跨回合保存悬空句柄。 */
      void *parent_space = 0, *child_space = 0;
      uint64_t parent[6], child[6];
      if (oslab_task_address_space(result->events[0].returned, &parent_space) ==
              0 &&
          oslab_space_copy_in(parent_space, parent, 0x40000, sizeof(parent)) ==
              sizeof(parent) &&
          parent[1] && parent[2] && !parent[4] && parent[3] > 0 &&
          oslab_task_address_space(parent[1], &child_space) == 0 &&
          oslab_space_copy_in(child_space, child, 0x40000, sizeof(child)) ==
              sizeof(child)) {
        if (samples && parent[3] > previous_counter &&
            child[1] > previous_stage)
          progress = 1;
        if (parent[0] == 0x504152454e545f31ULL &&
            child[0] == 0x4143544f525f3031ULL && child[1] >= 2)
          isolation = 1;
        /* 两个任务在不同调度回合推进；比较整个计算区间的首个样本，
         * 不能错误要求两者在相邻的同一个回合同时改变。 */
        if (!samples) {
          previous_counter = parent[3];
          previous_stage = child[1];
        }
        samples++;
      }
    }
  }
  oslab_judge_output_end();
  check("shell.run", oslab_judge_label("shell.run"), oslab_judge_expected("shell.run"), ran);
  check("shell.copy", oslab_judge_label("shell.copy"), sizeof(*result), copied);
  check("shell.completed", oslab_judge_label("shell.completed"), oslab_judge_expected("shell.completed"), result->completed);
  check("shell.return", oslab_judge_label("shell.return"), oslab_judge_expected("shell.return"), result->status);
  check("compute.observed", oslab_judge_label("compute.observed"), oslab_judge_expected("compute.observed"), samples > 0);
  check("compute.preempted", oslab_judge_label("compute.preempted"), oslab_judge_expected("compute.preempted"), progress);
  check("space.isolated", oslab_judge_label("space.isolated"), oslab_judge_expected("space.isolated"), isolation);
  check("events.count", oslab_judge_label("events.count"), 2, result->count);
  check("parent.spawn", oslab_judge_label("parent.spawn"), oslab_judge_expected("parent.spawn"), result->events[0].kind == 1 && result->events[0].returned > 0);
  check("parent.completion", oslab_judge_label("parent.completion"), oslab_judge_expected("parent.completion"), completion(&result->events[1], result->events[0].returned));
  check("queue.same", oslab_judge_label("queue.same"), oslab_judge_expected("queue.same"), result->events[0].queue > 0 &&
            result->events[0].queue == result->events[1].queue);
cleanup:
  if (task) {
    check("shell.join", oslab_judge_label("shell.join"), oslab_judge_expected("shell.join"), oslab_task_join(task, &status, &reason));
    check("shell.status", oslab_judge_label("shell.status"), oslab_judge_expected("shell.status"), status);
    check("shell.reason", oslab_judge_label("shell.reason"), oslab_judge_expected("shell.reason"), reason);
  }
  check("stdin.release", oslab_judge_label("stdin.release"), oslab_judge_expected("stdin.release"), oslab_task_set_stdin_owner(0));
  if (mounted)
    check("fs.unmount", oslab_judge_label("fs.unmount"), oslab_judge_expected("fs.unmount"), oslab_minifs_unmount());
  if (warm)
    oslab_space_destroy(warm);
  oslab_heap_free(result);
  oslab_heap_free(image);
  check("pages.restored", oslab_judge_label("pages.restored"), pages, page_capacity());
  check("queues.restored", oslab_judge_label("queues.restored"), queues, queue_capacity());
  if (unavailable)
    oslab_judge_case_incomplete("UNIMPLEMENTED", "普通功能API实际返回-38");
  else
    oslab_judge_case_end();
}
void oslab_judge_lab_11_group_concurrency_testcase(void) {
  oslab_judge_lab_11_case_scheduler_concurrent_isolation_testcase();
}
