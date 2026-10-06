/* brk五个测试用例使用普通任务与借用空间；U数据页是课程自己的结果存储。
 * BRK-01还先用独立普通Space检查初始化，随后正常销毁，不操作Task借用空间。
 * 真实保护错误终止任务，不靠评分hook跳过fault继续执行。 */
#include <oslab/memory.h>
#include "../lab5-elf/course-elf.h"
#include "cases.h"
extern int32_t oslab_elf_course_recycle_rust(uint64_t target, uint64_t *out);
static uint64_t result[32];
static int read_result(void *space) {
  int64_t rc =
      oslab_space_copy_in(space, result, UINT64_C(0x12000), sizeof result);
  if (rc != (int64_t)sizeof result) {
    oslab_judge_signed_fact("result_copy", rc);
    return 0;
  }
  return 1;
}
static int values(const uint64_t *expected, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    if (result[i] != expected[i]) {
      oslab_judge_fact("first_user_fact", i);
      oslab_judge_signed_fact("expected_user_value", (int64_t)expected[i]);
      oslab_judge_signed_fact("actual_user_value", (int64_t)result[i]);
      return 0;
    }
  return 1;
}
/* 等待课程负载明确写出的普通阶段；没有伪造调度次数或任意限次PASS。
 * 若任务提前终止，下一真实run_once返回失败，课程不会继续制造压力。 */
static int reach(void *space, uint64_t stage) {
  oslab_judge_text(
      "[brk步骤] 即将通过正常调度回合等待课程U程序写出自己的阶段结果。\n");
  oslab_judge_fact("目标用户阶段", stage);
  while (1) {
    int rc = oslab_task_run_once();
    if (rc) {
      oslab_judge_signed_fact("stage_run_once", rc);
      return 0;
    }
    if (!read_result(space))
      return 0;
    if (result[30] == stage)
      return 1;
  }
}
static int terminal(uint64_t task, uint32_t expected_reason) {
  int32_t status = -1;
  uint32_t reason = 0;
  oslab_judge_text("[brk步骤] 即将正常join本任务，等待真实终态与安全回收。\n");
  int rc = oslab_task_join(task, &status, &reason);
  oslab_judge_signed_fact("join_return", rc);
  oslab_judge_signed_fact("terminal_status", status);
  oslab_judge_fact("terminal_reason", reason);
  if (rc)
    oslab_elf_course_stop("brk任务join失败，借用空间尚未回收");
  return rc == 0 && reason == expected_reason &&
         (expected_reason == 2 || status == 0);
}
static int check_brk_initialization(void) {
  void *space = 0;
  oslab_judge_text(
      "[brk步骤] 新建独立普通Space，以0x13000初始化，再以合法的0x14000重复初始化；检查EEXIST和旧break。\n");
  int rc = oslab_space_create(&space);
  oslab_judge_check_i64("brk.space.create", oslab_judge_label("brk.space.create"), oslab_judge_expected("brk.space.create"), rc);
  if (rc)
    return 0;
  rc = oslab_space_brk_init(space, UINT64_C(0x13000));
  oslab_judge_check_i64("brk.init.first", oslab_judge_label("brk.init.first"), oslab_judge_expected("brk.init.first"), rc);
  int initialized = rc == 0;
  if (initialized) {
    /* 两个初值均合法，只观察重复初始化，不混入无效参数的判错顺序。 */
    rc = oslab_space_brk_init(space, UINT64_C(0x14000));
    oslab_judge_check_i64("brk.init.repeat", oslab_judge_label("brk.init.repeat"), oslab_judge_expected("brk.init.repeat"), rc);
    oslab_judge_check_u64("brk.init.current", oslab_judge_label("brk.init.current"), oslab_judge_expected("brk.init.current"), oslab_space_brk(space, 0));
  }
  /* 独立Space未交给Task，也从未激活；正常销毁后再继续原U负载。
   * 错误errno仍保留为本用例FAIL，不妨碍观察旧break及正常回收。 */
  rc = oslab_space_destroy(space);
  oslab_judge_check_i64("brk.space.destroy", oslab_judge_label("brk.space.destroy"), oslab_judge_expected("brk.space.destroy"), rc);
  if (rc) {
    oslab_elf_course_stop("brk独立空间销毁失败，后续资源前置未恢复");
    return 0;
  }
  return initialized;
}
static void run_case(unsigned index) {
  const struct brk_case *row = &cases[index];
  oslab_judge_case_begin(6, "brk", row->id, row->name, "default", "main");
  if (oslab_elf_course_blocked()) {
    oslab_judge_case_incomplete("PREREQUISITE", oslab_elf_course_blocked());
    return;
  }
  int rc = oslab_elf_course_warm();
  if (rc) {
    oslab_judge_case_incomplete(rc == -38 ? "UNIMPLEMENTED" : "PREREQUISITE",
                                "普通Task/Space/Page前置尚未就绪");
    return;
  }
  uint8_t *file = oslab_heap_alloc(COURSE_ELF_MAX, 16);
  uint64_t before = 0, after = 0, task = 0;
  if (!file) {
    oslab_judge_case_incomplete("INVALID", "课程固定堆不足以准备brk ELF");
    return;
  }
  rc = oslab_elf_course_capacity(&before);
  if (rc) {
    oslab_judge_case_incomplete(rc == -38 ? "UNIMPLEMENTED" : "FAIL",
                                "普通页容量查询失败");
    goto free;
  }
  if (index == 0 && !check_brk_initialization())
    goto end;
  int64_t bytes = oslab_course_input_copy(row->path, file, COURSE_ELF_MAX);
  if (bytes <= 0) {
    oslab_judge_case_incomplete("INVALID", "随包brk ELF缺失");
    goto free;
  }
  rc = oslab_task_create(file, (uint64_t)bytes, &task);
  if (rc == -38) {
    oslab_judge_case_incomplete("UNIMPLEMENTED", "普通ELF任务接口尚未实现");
    goto free;
  }
  oslab_judge_check_i64("task.create", oslab_judge_label("task.create"), oslab_judge_expected("task.create"), rc);
  if (rc)
    goto end;
  void *space = 0;
  rc = oslab_task_address_space(task, &space);
  oslab_judge_check_i64("task.space", oslab_judge_label("task.space"), oslab_judge_expected("task.space"), rc);
  if (rc)
    goto cleanup;
  if (index == 3) {
    oslab_judge_text(
        "[brk步骤] 即将运行跨页write；精确字节窗口内不插辅助日志。\n");
    oslab_judge_output_begin();
    rc = oslab_task_run();
    oslab_judge_output_end();
    oslab_judge_check_i64("task.run", oslab_judge_label("task.run"), oslab_judge_expected("task.run"), rc);
    int read = read_result(space);
    oslab_judge_check_u64("user.values", oslab_judge_label("user.values"), oslab_judge_expected("user.values"), read ? (uint64_t)values(row->expected, row->count) : 0);
    oslab_judge_check_u64("task.terminal", oslab_judge_label("task.terminal"), oslab_judge_expected("task.terminal"), (uint64_t)terminal(task, 1));
    task = 0;
  } else {
    int reached = reach(space, 1);
    oslab_judge_check_u64("stage.ready", oslab_judge_label("stage.ready"), oslab_judge_expected("stage.ready"), (uint64_t)reached);
    if (!reached)
      goto cleanup;
    if (index == 2) {
      uint64_t available = 0;
      rc = oslab_elf_course_hold(1, &available);
      oslab_judge_check_i64("pressure.prepare", oslab_judge_label("pressure.prepare"), oslab_judge_expected("pressure.prepare"), rc);
      if (rc)
        goto cleanup;
      reached = reach(space, 2);
      oslab_judge_check_u64("stage.oom", oslab_judge_label("stage.oom"), oslab_judge_expected("stage.oom"), (uint64_t)reached);
      struct oslab_mapping mapping = {0};
      oslab_judge_check_i64("rollback.page1", oslab_judge_label("rollback.page1"), oslab_judge_expected("rollback.page1"), oslab_space_lookup(space, UINT64_C(0x14000), &mapping));
      oslab_judge_check_i64("rollback.page2", oslab_judge_label("rollback.page2"), oslab_judge_expected("rollback.page2"), oslab_space_lookup(space, UINT64_C(0x15000), &mapping));
      uint64_t pa = 0;
      rc = oslab_page_alloc(&pa);
      oslab_judge_check_i64("rollback.capacity", oslab_judge_label("rollback.capacity"), oslab_judge_expected("rollback.capacity"), rc);
      if (rc == 0)
        oslab_judge_check_i64("rollback.release", oslab_judge_label("rollback.release"), oslab_judge_expected("rollback.release"), oslab_page_free(pa));
      oslab_judge_check_i64("pressure.release", oslab_judge_label("pressure.release"), oslab_judge_expected("pressure.release"), oslab_elf_course_release());
    }
    oslab_judge_check_u64("user.values", oslab_judge_label("user.values"), oslab_judge_expected("user.values"), (uint64_t)values(row->expected, row->count));
    if (index == 4) {
      struct oslab_mapping old = {0};
      rc = oslab_space_lookup(space, UINT64_C(0x13000), &old);
      oslab_judge_check_i64("heap.lookup", oslab_judge_label("heap.lookup"), oslab_judge_expected("heap.lookup"), rc);
      if (rc)
        goto cleanup;
      uint8_t page[4096];
      int64_t copied =
          oslab_space_copy_in(space, page, UINT64_C(0x13000), sizeof page);
      int filled = copied == sizeof page;
      for (unsigned i = 0; i < sizeof page; ++i)
        filled &= page[i] == 0xa5;
      oslab_judge_check_u64("heap.filled", oslab_judge_label("heap.filled"), oslab_judge_expected("heap.filled"), (uint64_t)filled);
      oslab_judge_text("[brk步骤] 即将正常run继续真实U代码直到本任务终止。\n");
      rc = oslab_task_run();
      oslab_judge_check_i64("a.run", oslab_judge_label("a.run"), oslab_judge_expected("a.run"), rc);
      oslab_judge_check_u64("a.terminal", oslab_judge_label("a.terminal"), oslab_judge_expected("a.terminal"), (uint64_t)terminal(task, 1));
      task = 0;
      uint64_t recycled = 0;
      rc = oslab_elf_course_recycle_rust(old.physical, &recycled);
      oslab_judge_check_i64("heap.recycle", oslab_judge_label("heap.recycle"), oslab_judge_expected("heap.recycle"), rc);
      if (rc)
        goto end;
      oslab_judge_check_u64("heap.same_pa", oslab_judge_label("heap.same_pa"), old.physical, recycled);
      bytes = oslab_course_input_copy(
          "lab6-user-heap/inputs/brk.exit-hygiene-b.elf", file, COURSE_ELF_MAX);
      rc = bytes > 0 ? oslab_task_create(file, (uint64_t)bytes, &task) : -22;
      oslab_judge_check_i64("b.create", oslab_judge_label("b.create"), oslab_judge_expected("b.create"), rc);
      if (rc) {
        (void)oslab_page_free(recycled);
        goto end;
      }
      space = 0;
      rc = oslab_task_address_space(task, &space);
      oslab_judge_check_i64("b.space", oslab_judge_label("b.space"), oslab_judge_expected("b.space"), rc);
      rc = rc == 0 ? oslab_space_map(space, UINT64_C(0x20000), recycled,
                                     OSLAB_MEM_READ | OSLAB_MEM_WRITE |
                                         OSLAB_MEM_USER)
                   : rc;
      oslab_judge_check_i64("b.map", oslab_judge_label("b.map"), oslab_judge_expected("b.map"), rc);
      if (rc) {
        (void)oslab_page_free(recycled);
        goto cleanup;
      }
      oslab_judge_text("[brk步骤] 即将正常run继续真实U代码直到本任务终止。\n");
      rc = oslab_task_run();
      oslab_judge_check_i64("b.run", oslab_judge_label("b.run"), oslab_judge_expected("b.run"), rc);
      static const uint64_t expected[] = {UINT64_C(0x13001), 0, 0};
      oslab_judge_check_u64("b.zeroed", oslab_judge_label("b.zeroed"), oslab_judge_expected("b.zeroed"), read_result(space) ? (uint64_t)values(expected, 3)
                                               : 0);
      oslab_judge_check_u64("b.terminal", oslab_judge_label("b.terminal"), oslab_judge_expected("b.terminal"), (uint64_t)terminal(task, 1));
      task = 0;
    } else {
      oslab_judge_text("[brk步骤] 即将正常run继续真实U代码直到本任务终止。\n");
      rc = oslab_task_run();
      oslab_judge_check_i64("task.run", oslab_judge_label("task.run"), oslab_judge_expected("task.run"), rc);
      int read = read_result(space);
      oslab_judge_check_u64("fault.before", oslab_judge_label("fault.before"), oslab_judge_expected("fault.before"), read ? result[31] : 0);
      oslab_judge_check_u64("task.terminal", oslab_judge_label("task.terminal"), oslab_judge_expected("task.terminal"), (uint64_t)terminal(task, 2));
      task = 0;
    }
  }
  rc = oslab_elf_course_capacity(&after);
  oslab_judge_check_i64("pages.query", oslab_judge_label("pages.query"), oslab_judge_expected("pages.query"), rc);
  oslab_judge_check_u64("pages.restored", oslab_judge_label("pages.restored"), before, after);
  goto end;
cleanup:
  if (task && !terminal(task, 1))
    oslab_elf_course_stop("brk准备失败后任务尚未干净回收");
end:
  oslab_judge_case_end();
free:
  oslab_heap_free(file);
}
#define ENTRY(index, slug)                                                     \
  void oslab_judge_lab_6_case_##slug##_testcase(void) { run_case(index); }
OSLAB_BRK_ENTRIES(ENTRY)
#undef ENTRY
void oslab_judge_lab_6_group_brk_testcase(void) {
  for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    run_case(i);
}

/* 本章入口仅运行当前实验，结束后返回调用处。 */
void oslab_judge_lab_6_testcase(void) { oslab_judge_lab_6_group_brk_testcase(); }
