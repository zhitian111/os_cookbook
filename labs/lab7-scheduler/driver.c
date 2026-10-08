/* 普通调度回合+课程U自有结果页：验证实际进展、阻塞的外部语义与回收。
 * 不把counter变化冒称精确等quantum，不要求学生输出私有调度/CSR记录。 */
#include "../lab5-elf/course-elf.h"
#include "cases.h"
#include <stddef.h>
struct user_result {
  uint64_t entered, progress, phase, done, cookie, before_ticks, after_ticks,
      read_return, byte, stop_requested;
};
extern const char *oslab_judge_core_services_block_reason(void);
static int sample(void *space, uint64_t va, struct user_result *out) {
  int64_t rc = oslab_space_copy_in(space, out, va, sizeof *out);
  if (rc != (int64_t)sizeof *out) {
    oslab_judge_signed_fact("user_result_copy", rc);
    return 0;
  }
  return 1;
}
/* 每次都实际调度并通过正常Space接口采样；测量窗口不插串口日志。 */
static int run_round(unsigned count, void *spaces[2],
                     const struct scheduler_program *program,
                     struct user_result actual[2]) {
  int rc = oslab_task_run_once();
  if (rc) {
    oslab_judge_signed_fact("run_once_return", rc);
    return 0;
  }
  int copied = 1;
  for (unsigned i = 0; i < count; ++i)
    copied &= sample(spaces[i], program[i].result_va, &actual[i]);
  return copied;
}
/* 时间权限只供课程U负载读取标准counter；保存并恢复原scounteren，
 * 不修改TIME deadline、scheduler quantum、任务上下文或学生私有实现。 */
static uint64_t enable_user_time(void) {
  uint64_t previous;
  __asm__ volatile("csrr %0,scounteren" : "=r"(previous));
  uint64_t next = previous | UINT64_C(2);
  __asm__ volatile("csrw scounteren,%0" ::"r"(next) : "memory");
  return previous;
}
static uint64_t ticks(void) {
  uint64_t value;
  __asm__ volatile("csrr %0,time" : "=r"(value));
  return value;
}
static void restore_user_time(uint64_t previous) {
  __asm__ volatile("csrw scounteren,%0" ::"r"(previous) : "memory");
}
static void run_case(unsigned index, unsigned language) {
  const struct scheduler_case *row = &cases[index];
  int controlled = index == 0 || index == 1 || index == 5;
  const struct scheduler_program *program = row->programs[language];
  const char *variant = language ? "Rust" : "C";
  oslab_judge_case_begin(7, "scheduler", row->id, row->name, variant, "main");
  const char *blocked = oslab_elf_course_blocked();
  if (!blocked)
    blocked = oslab_judge_core_services_block_reason();
  if (blocked) {
    oslab_judge_case_incomplete("PREREQUISITE", blocked);
    return;
  }
  int rc = oslab_elf_course_warm();
  if (rc) {
    oslab_judge_case_incomplete(rc == -38 ? "UNIMPLEMENTED" : "PREREQUISITE",
                                "正常Task/Space/Page调度前置尚未就绪");
    return;
  }
  uint8_t *file = oslab_heap_alloc(COURSE_ELF_MAX, 16);
  if (!file) {
    oslab_judge_case_incomplete("INVALID", "课程固定堆不足以准备调度ELF");
    return;
  }
  uint64_t before = 0, after = 0, tasks[2] = {0}, counter = enable_user_time();
  void *spaces[2] = {0};
  struct user_result actual[2] = {{0}}, first[2] = {{0}};
  rc = oslab_elf_course_capacity(&before);
  if (rc) {
    oslab_judge_case_incomplete(rc == -38 ? "UNIMPLEMENTED" : "FAIL",
                                "调度前普通页容量查询失败");
    goto free;
  }
  int created = 1, borrowed = 1;
  for (unsigned i = 0; i < row->count; ++i) {
    int64_t bytes =
        oslab_course_input_copy(program[i].path, file, COURSE_ELF_MAX);
    rc = bytes > 0 ? oslab_task_create(file, (uint64_t)bytes, &tasks[i]) : -22;
    oslab_judge_fact("course_role", i);
    oslab_judge_signed_fact("create_return", rc);
    oslab_judge_fact("actual_task_id", tasks[i]);
    if (rc) {
      created = 0;
      break;
    }
    rc = oslab_task_address_space(tasks[i], &spaces[i]);
    if (rc)
      borrowed = 0;
  }
  if (!created && rc == -38 && !tasks[0]) {
    oslab_judge_case_incomplete("UNIMPLEMENTED", "正常ELF任务创建接口尚未实现");
    goto free;
  }
  oslab_judge_check_u64("tasks.create", oslab_judge_label("tasks.create"), oslab_judge_expected("tasks.create"), (uint64_t)created);
  oslab_judge_check_u64("spaces.borrow", oslab_judge_label("spaces.borrow"), oslab_judge_expected("spaces.borrow"), (uint64_t)borrowed);
  if (!created || !borrowed) {
    if (tasks[0])
      oslab_elf_course_stop("调度角色准备失败，已有任务无法按本测试用例业务安全完成");
    oslab_judge_case_incomplete("FAIL",
                                "实际调度角色或空间准备失败，后续测试用例前置不成立");
    goto free;
  }
  if (index == 4) {
    rc = oslab_task_set_stdin_owner(tasks[0]);
    oslab_judge_check_i64("input.owner", oslab_judge_label("input.owner"), oslab_judge_expected("input.owner"), rc);
  }
  int rounds = 1;
  uint64_t observed_rounds = 0;
  if (index != 6) {
    oslab_judge_text(
        "[调度步骤] 静默推进真实调度回合，观察用户进度和等待阶段。\n");
    /* 一次真实抢占可能发生在U入口，尚未执行用户指令。只根据结果页
     * 观察所需事件，不把第几个回合、内核准备或模拟器速度当作接口要求。
     * 若实现始终没有进展，仍由本测试用例原有的宿主时限结束，不伪造成功。 */
    if (index == 0) {
      int partial = 0, peer = 0;
      while (rounds && !actual[0].done && !(partial && peer)) {
        rounds = run_round(row->count, spaces, program, actual);
        ++observed_rounds;
        partial |= actual[0].entered == 1 && actual[0].progress > 0 &&
                   !actual[0].done;
        peer |= !actual[0].done && actual[1].progress > 0;
      }
      oslab_judge_check_u64("preempt.partial", oslab_judge_label("preempt.partial"), oslab_judge_expected("preempt.partial"), (uint64_t)partial);
      oslab_judge_check_u64("preempt.peer_progress", oslab_judge_label("preempt.peer_progress"), oslab_judge_expected("preempt.peer_progress"), (uint64_t)peer);
    } else if (index == 1 || index == 5) {
      int partial = 0, twoway = 0;
      while (rounds && !actual[0].done && !actual[1].done && !partial) {
        rounds = run_round(row->count, spaces, program, actual);
        ++observed_rounds;
        partial = actual[0].progress > 0 && actual[1].progress > 0 &&
                  !actual[0].done && !actual[1].done;
      }
      first[0] = actual[0];
      first[1] = actual[1];
      while (rounds && partial && !twoway &&
             !(actual[0].done && actual[1].done)) {
        rounds = run_round(row->count, spaces, program, actual);
        ++observed_rounds;
        twoway = actual[0].progress > first[0].progress &&
                 actual[1].progress > first[1].progress;
      }
      oslab_judge_check_u64("rr.partial", oslab_judge_label("rr.partial"), oslab_judge_expected("rr.partial"), (uint64_t)partial);
      oslab_judge_check_u64("rr.twoway", oslab_judge_label("rr.twoway"), oslab_judge_expected("rr.twoway"), (uint64_t)twoway);
      if (index == 5) {
        struct oslab_mapping a = {0}, b = {0};
        int independent =
            oslab_space_lookup(spaces[0], program[0].result_va, &a) == 0 &&
            oslab_space_lookup(spaces[1], program[1].result_va, &b) == 0 &&
            (a.physical & ~UINT64_C(4095)) != (b.physical & ~UINT64_C(4095));
        oslab_judge_check_u64("space.independent", oslab_judge_label("space.independent"), oslab_judge_expected("space.independent"), (uint64_t)independent);
      }
    } else {
      /* 先等负载真正进入sleep/read。进入U即被抢占不是调用已阻塞，
       * 同样不能把尚未执行到调用误报成调用提前完成。 */
      while (rounds && actual[0].phase == 0 && !actual[0].done) {
        rounds = run_round(row->count, spaces, program, actual);
        ++observed_rounds;
      }
      if (index == 2 || index == 3) {
        int pending = actual[0].phase == 1 && !actual[0].done &&
                      actual[0].before_ticks != 0 && actual[0].after_ticks == 0;
        int peer = 0;
        while (index == 2 && rounds && pending && !peer &&
               actual[0].phase == 1 && !actual[0].done) {
          rounds = run_round(row->count, spaces, program, actual);
          ++observed_rounds;
          /* phase尚未回写也可能只是U返回尾部被抢占；同时确认期限未到，
           * 才能把同伴进度作为睡眠期间已释放CPU的证据。 */
          peer = actual[0].phase == 1 && !actual[0].done &&
                 actual[1].progress > 0 &&
                 ticks() - actual[0].before_ticks < UINT64_C(2000000);
        }
        oslab_judge_check_u64("sleep.pending", oslab_judge_label("sleep.pending"),
                              oslab_judge_expected("sleep.pending"), (uint64_t)pending);
        if (index == 2)
          oslab_judge_check_u64("sleep.peer", oslab_judge_label("sleep.peer"),
                                oslab_judge_expected("sleep.peer"), (uint64_t)peer);
      } else if (index == 4) {
        int pending = actual[0].phase == 1 && !actual[0].done;
        while (rounds && pending && !actual[1].done &&
               actual[0].phase == 1 && !actual[0].done) {
          rounds = run_round(row->count, spaces, program, actual);
          ++observed_rounds;
        }
        oslab_judge_check_u64("input.pending", oslab_judge_label("input.pending"), oslab_judge_expected("input.pending"), (uint64_t)pending);
        oslab_judge_check_u64("input.peer", oslab_judge_label("input.peer"), oslab_judge_expected("input.peer"), actual[0].phase == 1 && !actual[0].done && actual[1].done == 1 &&
                                  actual[1].progress == program[1].total);
        if (actual[0].phase == 1 && !actual[0].done) {
          static const uint8_t byte[] = {'q'};
          oslab_judge_input_uart(byte, sizeof byte);
        }
      }
    }
    /* 受控角色一直计算到此处。只操作测试负载自己的用户页，学生仅实现
     * 正常copy_out；不读取或填写学生内核的调度器、计数器或监控结构。 */
    if (controlled) {
      oslab_judge_text("[调度步骤] 观测结束，向课程用户页写结束请求，再正常等待退出。\n");
      const uint64_t stop = 1;
      for (unsigned i = 0; i < row->count; ++i) {
        int64_t copied = oslab_space_copy_out(
            spaces[i], program[i].result_va + offsetof(struct user_result, stop_requested),
            &stop, sizeof stop);
        if (copied != (int64_t)sizeof stop) {
          oslab_judge_signed_fact("stop_request_copy", copied);
          rounds = 0;
        }
      }
    }
    oslab_judge_fact("observed_rounds", observed_rounds);
    oslab_judge_check_u64("rounds.real", oslab_judge_label("rounds.real"), oslab_judge_expected("rounds.real"), (uint64_t)rounds);
  }
  oslab_judge_text(
      "[调度步骤] 即将正常run等待余下角色真正结束，再读取课程U自有结果。\n");
  rc = oslab_task_run();
  oslab_judge_check_i64("task.run", oslab_judge_label("task.run"), oslab_judge_expected("task.run"), rc);
  int totals = 1;
  for (unsigned i = 0; i < row->count; ++i) {
    int read = sample(spaces[i], program[i].result_va, &actual[i]);
    oslab_judge_fact("course_role", i);
    oslab_judge_fact("user_progress", actual[i].progress);
    oslab_judge_fact("user_done", actual[i].done);
    oslab_judge_fact("user_cookie", actual[i].cookie);
    totals &= read && actual[i].entered == 1 && actual[i].done == 1 &&
              (controlled ? actual[i].progress > 0 && actual[i].stop_requested == 1 :
                            actual[i].progress == program[i].total) &&
              actual[i].cookie == program[i].cookie;
  }
  oslab_judge_check_u64("user.totals", oslab_judge_label("user.totals"), oslab_judge_expected("user.totals"), (uint64_t)totals);
  if (index == 2 || index == 3) {
    uint64_t elapsed = actual[0].after_ticks - actual[0].before_ticks;
    oslab_judge_fact("actual_sleep_ticks", elapsed);
    oslab_judge_check_u64("sleep.not_early", oslab_judge_label("sleep.not_early"), oslab_judge_expected("sleep.not_early"), actual[0].read_return == 0 && actual[0].phase == 2 &&
                              actual[0].after_ticks >= actual[0].before_ticks &&
                              elapsed >= 2000000);
  }
  if (index == 4)
    oslab_judge_check_u64("input.byte", oslab_judge_label("input.byte"), oslab_judge_expected("input.byte"), actual[0].phase == 2 && actual[0].read_return == 1 &&
                              actual[0].byte == 'q');
  int joined = 1;
  for (unsigned i = 0; i < row->count; ++i) {
    int32_t status = -1;
    uint32_t reason = 0;
    oslab_judge_text(
        "[调度步骤] 即将正常join本角色，确认终态并安全归还其资源。\n");
    rc = oslab_task_join(tasks[i], &status, &reason);
    oslab_judge_fact("course_role", i);
    oslab_judge_signed_fact("actual_join_return", rc);
    oslab_judge_signed_fact("actual_exit_status", status);
    oslab_judge_fact("actual_exit_reason", reason);
    joined &= rc == 0 && status == (index == 6 ? 23 : 0) && reason == 1;
    if (rc)
      oslab_elf_course_stop("调度join未真正回收，后续case前置不成立");
  }
  oslab_judge_check_u64("task.joins", oslab_judge_label("task.joins"), oslab_judge_expected("task.joins"), (uint64_t)joined);
  rc = oslab_elf_course_capacity(&after);
  oslab_judge_check_i64("pages.query", oslab_judge_label("pages.query"), oslab_judge_expected("pages.query"), rc);
  oslab_judge_check_u64("pages.restored", oslab_judge_label("pages.restored"), before, after);
  oslab_judge_case_end();
free:
  restore_user_time(counter);
  oslab_heap_free(file);
}
#define ENTRY(index, slug)                                                     \
  void oslab_judge_lab_7_case_##slug##_C_testcase(void) {                      \
    run_case(index, 0);                                                        \
  }                                                                            \
  void oslab_judge_lab_7_case_##slug##_Rust_testcase(void) {                   \
    run_case(index, 1);                                                        \
  }                                                                            \
  void oslab_judge_lab_7_case_##slug##_testcase(void) {                        \
    run_case(index, 0);                                                        \
    run_case(index, 1);                                                        \
  }
OSLAB_SCHEDULER_ENTRIES(ENTRY)
#undef ENTRY
void oslab_judge_lab_7_group_scheduler_testcase(void) {
  for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
    run_case(i, 0);
    run_case(i, 1);
  }
}

/* 本章入口仅运行当前实验，结束后返回调用处。 */
void oslab_judge_lab_7_testcase(void) { oslab_judge_lab_7_group_scheduler_testcase(); }
