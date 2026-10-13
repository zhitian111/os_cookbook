/* shell恢复通过真正的用户程序验证：普通错误返回、完整MQ记录、下一条命令。
 * ENOMEM由课程S函数持有真实页制造，不使用内核测试开关。 */
#include "../../support/course-resources/course-resources.h"
#include "../../support/judge/protocol.h"
#include "../common/capacity.h"
#include "../common/shell-result.h"
#include "scenario.h"
static unsigned unavailable;
static int different(const void *a, const void *b, unsigned n) {
  const unsigned char *x = a, *y = b;
  for (unsigned i = 0; i < n; i++)
    if (x[i] != y[i])
      return 1;
  return 0;
}
static int check(const char *id, const char *label, int64_t want, int64_t got) {
  if (got == -38)
    unavailable = 1;
  return oslab_judge_check_i64(id, label, want, got);
}
static uint64_t length(const char *s) {
  uint64_t n = 0;
  while (s[n])
    n++;
  return n;
}
static int full_completion(const struct shell_event *e, uint64_t task,
                           int32_t status, uint32_t reason) {
  struct {
    uint32_t kind, length;
    uint64_t source;
    int32_t status;
    uint32_t reason;
    uint64_t reserved;
    uint8_t payload[64];
  } record;
  for (unsigned i = 0; i < 96; i++)
    ((unsigned char *)&record)[i] = e->message[i];
  if (e->kind != 2 || e->returned != 0 || record.kind != 2 || record.length ||
      record.source != task || record.status != status ||
      record.reason != reason || record.reserved)
    return 0;
  for (unsigned i = 0; i < 64; i++)
    if (record.payload[i])
      return 0;
  return 1;
}
static void run_case(unsigned index) {
  unavailable = 0;
  const struct recovery_case *c = &recovery_cases[index];
  oslab_judge_case_begin(11, "shell-recovery", c->id, c->name, "default",
                         "main");
  oslab_judge_text("[shell恢复] "
                   "运行真实shell：先触发指定错误，再执行cat并用exit结束；检查"
                   "实际返回、完成记录和容量。\n");
  void *warm = 0, *space = 0;
  uint8_t *image = 0;
  uint64_t task = 0, *held = 0;
  unsigned held_count = 0;
  int mounted = 0, window = 0;
  int64_t pages = -1, queues = -1;
  int32_t status = -99;
  uint32_t reason = 99;
  struct shell_result *result = 0;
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
  held = oslab_heap_alloc(OSLAB_JUDGE_POOL_PAGES * sizeof(*held), 16);
  if (!check("fixture.buffer", oslab_judge_label("fixture.buffer"), oslab_judge_expected("fixture.buffer"), image && result && held))
    goto cleanup;
  memset(result, 0, sizeof(*result));
  if (!check("fixture.input", oslab_judge_label("fixture.input"), IMAGE_BYTES, oslab_course_input_copy(
                 "lab11-integration/shell-recovery/inputs/ramdisk.img", image,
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
  int32_t ran = 0, copied = 0;
  unsigned rounds = 0;
  while (!result->entered && rounds++ < 10000) {
    ran = oslab_task_run_once();
    if (ran)
      break;
    copied =
        oslab_space_copy_in(space, result, SHELL_RESULT_VA, sizeof(*result));
    if (copied != (int64_t)sizeof(*result))
      break;
  }
  if (!check("shell.entered", oslab_judge_label("shell.entered"), oslab_judge_expected("shell.entered"), result->entered == 1 && ran == 0 &&
                 copied == (int64_t)sizeof(*result)))
    goto cleanup;
  int32_t pressure = -12;
  if (index == 2) {
    oslab_judge_text("[shell恢复] "
                     "shell已装载；通过普通page_"
                     "alloc持有全部剩余页，等待真实spawn返回-ENOMEM后归还。\n");
    while (held_count < OSLAB_JUDGE_POOL_PAGES) {
      uint64_t pa = 0;
      pressure = oslab_page_alloc(&pa);
      if (pressure)
        break;
      held[held_count++] = pa;
    }
    if (!check("pressure.exhausted", oslab_judge_label("pressure.exhausted"), oslab_judge_expected("pressure.exhausted"), pressure))
      goto cleanup;
    if (!check("pressure.held", oslab_judge_label("pressure.held"), oslab_judge_expected("pressure.held"), held_count > 0))
      goto cleanup;
  }
  const uint8_t prompt[] = "oslab> ";
  oslab_judge_input_uart_after(prompt, 7, (const uint8_t *)c->command,
                               length(c->command));
  oslab_judge_input_uart_after(prompt, 7,
                               (const uint8_t *)"cat recovery-missing\n", 21);
  oslab_judge_input_uart_after(prompt, 7, (const uint8_t *)"exit\n", 5);
  oslab_judge_observe_begin("shell-recovery", "default");
  window = 1;
  rounds = 0;
  int32_t release = 0;
  while (!result->completed && rounds++ < 20000) {
    ran = oslab_task_run_once();
    if (ran)
      break;
    copied =
        oslab_space_copy_in(space, result, SHELL_RESULT_VA, sizeof(*result));
    if (copied != (int64_t)sizeof(*result))
      break;
    if (result->count) {
      while (held_count) {
        int32_t rc = oslab_page_free(held[--held_count]);
        if (rc)
          release = rc;
      }
    }
  }
  oslab_judge_output_end();
  window = 0;
  check("shell.run", oslab_judge_label("shell.run"), oslab_judge_expected("shell.run"), ran);
  check("shell.copy", oslab_judge_label("shell.copy"), sizeof(*result), copied);
  check("shell.completed", oslab_judge_label("shell.completed"), oslab_judge_expected("shell.completed"), result->completed);
  check("shell.return", oslab_judge_label("shell.return"), oslab_judge_expected("shell.return"), result->status);
  if (index == 2)
    check("pressure.release", oslab_judge_label("pressure.release"), oslab_judge_expected("pressure.release"), release);
  const unsigned follow = index == 3 ? 2 : 1, completion = follow + 1;
  check("events.count", oslab_judge_label("events.count"), index == 3 ? 4 : 3, result->count);
  check("first.spawn", oslab_judge_label("first.spawn"), oslab_judge_expected("first.spawn"), c->result > 0
            ? (result->events[0].returned > 0 ? 1 : result->events[0].returned)
            : result->events[0].returned);
  check("first.program", oslab_judge_label("first.program"), oslab_judge_expected("first.program"), result->events[0].kind == 1 &&
            result->events[0].name_length == length(c->program) &&
            different(result->events[0].name, c->program, length(c->program)) ==
                0);
  if (index == 3)
    check("trap.completion", oslab_judge_label("trap.completion"), oslab_judge_expected("trap.completion"), full_completion(&result->events[1], result->events[0].returned, -1, 2));
  check("followup.spawn", oslab_judge_label("followup.spawn"), oslab_judge_expected("followup.spawn"), result->events[follow].kind == 1 &&
            result->events[follow].returned > 0 &&
            result->events[follow].name_length == 3 &&
            different(result->events[follow].name, "cat", 3) == 0);
  check("followup.completion", oslab_judge_label("followup.completion"), oslab_judge_expected("followup.completion"), full_completion(&result->events[completion],
                        result->events[follow].returned, 1, 1));
  int same_queue = result->events[0].queue > 0;
  for (unsigned i = 1; i < result->count && i < SHELL_EVENTS; i++)
    if (result->events[i].queue != result->events[0].queue)
      same_queue = 0;
  check("queue.same", oslab_judge_label("queue.same"), oslab_judge_expected("queue.same"), same_queue);
cleanup:
  if (window)
    oslab_judge_output_end();
  while (held_count)
    oslab_page_free(held[--held_count]);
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
  oslab_heap_free(held);
  oslab_heap_free(result);
  oslab_heap_free(image);
  check("pages.restored", oslab_judge_label("pages.restored"), pages, page_capacity());
  check("queues.restored", oslab_judge_label("queues.restored"), queues, queue_capacity());
  if (unavailable)
    oslab_judge_case_incomplete("UNIMPLEMENTED",
                                "正常内存、文件或任务接口实际返回-38");
  else
    oslab_judge_case_end();
}
void oslab_judge_lab_11_case_shell_recovery_missing_file_testcase(void) {
  run_case(0);
}
void oslab_judge_lab_11_case_shell_recovery_bad_elf_testcase(void) {
  run_case(1);
}
void oslab_judge_lab_11_case_shell_recovery_memory_exhaustion_testcase(void) {
  run_case(2);
}
void oslab_judge_lab_11_case_shell_recovery_task_trap_testcase(void) {
  run_case(3);
}
void oslab_judge_lab_11_group_shell_recovery_testcase(void) {
  for (unsigned i = 0; i < 4; i++)
    run_case(i);
}
