/* 恢复测试用例通过正常API制造真实压力与同页复用。课程安排B使用已回收PA，
 * 不要求loader选择某种搜索顺序，也不把某条fence实现当作公开义务。 */
#include "../course-elf.h"
#include "cases.h"
static uint8_t *elf;

extern int32_t oslab_elf_course_recycle_rust(uint64_t target, uint64_t *out);
static uint64_t word(const uint8_t *p) {
  uint64_t result = 0;
  for (unsigned i = 0; i < 8; ++i)
    result |= (uint64_t)p[i] << (i * 8);
  return result;
}
static int recycle_c(uint64_t target, uint64_t *out) {
  uint64_t *temporary = oslab_heap_alloc(OSLAB_JUDGE_POOL_PAGES * sizeof *temporary, 16);
  if (!temporary)
    return -12;
  unsigned count = 0;
  int result = -12;
  uint64_t selected = 0;
  while (count < OSLAB_JUDGE_POOL_PAGES) {
    uint64_t pa = 0;
    int rc = oslab_page_alloc(&pa);
    if (rc) {
      result = rc;
      break;
    }
    if (pa == target) {
      selected = pa;
      result = 0;
      break;
    }
    temporary[count++] = pa;
  }
  while (count) {
    int rc = oslab_page_free(temporary[--count]);
    if (rc)
      result = rc;
  }
  oslab_heap_free(temporary);
  if (!result)
    *out = selected;
  else if (selected)
    (void)oslab_page_free(selected);
  return result;
}
static int read_input(const char *path, uint64_t *bytes) {
  int64_t actual = oslab_course_input_copy(path, elf, COURSE_ELF_MAX);
  if (actual <= 0)
    return -22;
  *bytes = (uint64_t)actual;
  return 0;
}
static int finish(uint64_t task, int32_t expected) {
  int32_t status = -1;
  uint32_t reason = 0;
  int rc = oslab_task_join(task, &status, &reason);
  oslab_judge_signed_fact("task_join", rc);
  oslab_judge_signed_fact("task_status", status);
  oslab_judge_fact("task_reason", reason);
  if (rc)
    oslab_elf_course_stop("ELF恢复任务join失败，程序仍可能借用课程输入");
  return rc == 0 && status == expected && reason == 1;
}
static void run_case_inner(unsigned index, const char *variant, int zero_free) {
  const struct recovery_case *row = &cases[index];
  oslab_judge_case_begin(5, "recovery", row->id, row->name, variant,
                         zero_free ? "zero-free" : "main");
  if (oslab_elf_course_blocked()) {
    oslab_judge_case_incomplete("PREREQUISITE", oslab_elf_course_blocked());
    return;
  }
  if (!elf) {
    oslab_judge_case_incomplete("INVALID", "课程固定堆不足以准备ELF");
    return;
  }
  int rc = oslab_elf_course_warm();
  if (rc) {
    oslab_judge_case_incomplete(rc == -38 ? "UNIMPLEMENTED" : "PREREQUISITE",
                                "普通Task/Space/Page前置尚未就绪");
    return;
  }
  uint64_t before = 0, after = 0, bytes = 0, task = 0, owned = 0;
  rc = oslab_elf_course_capacity(&before);
  if (rc) {
    oslab_judge_case_incomplete(rc == -38 ? "UNIMPLEMENTED" : "FAIL",
                                "真实普通页容量查询失败");
    return;
  }
  if (index == 0) {
    const char *path =
        variant[0] == 'R'
            ? "lab5-elf/recovery/inputs/positive/rust/oslab-rust-user.elf"
            : "lab5-elf/recovery/inputs/positive/c/oslab-c-user.elf";
    if (read_input(path, &bytes)) {
      oslab_judge_case_incomplete("INVALID", "恢复测试用例有效C/R ELF输入缺失");
      return;
    }
    uint64_t free = 0;
    rc = oslab_elf_course_hold(zero_free ? 0 : 1, &free);
    oslab_judge_check_i64("pressure.prepare", oslab_judge_label("pressure.prepare"), oslab_judge_expected("pressure.prepare"), rc);
    if (rc)
      goto end;
    oslab_judge_check_u64("pressure.free", oslab_judge_label("pressure.free"), oslab_judge_expected("pressure.free"), free);
    task = 0;
    rc = oslab_task_create(elf, bytes, &task);
    oslab_judge_check_i64("load.oom", oslab_judge_label("load.oom"), oslab_judge_expected("load.oom"), rc);
    oslab_judge_check_u64("load.task_id", oslab_judge_label("load.task_id"), oslab_judge_expected("load.task_id"), task);
    uint64_t available = 0;
    int extra = oslab_page_alloc(&available);
    oslab_judge_check_i64("rollback.available", oslab_judge_label("rollback.available"), oslab_judge_expected("rollback.available"), extra);
    if (extra == 0) {
      oslab_judge_check_i64("rollback.release", oslab_judge_label("rollback.release"), oslab_judge_expected("rollback.release"), oslab_page_free(available));
    }
    rc = oslab_elf_course_release();
    oslab_judge_check_i64("pressure.release", oslab_judge_label("pressure.release"), oslab_judge_expected("pressure.release"), rc);
    if (task && !finish(task, 0))
      goto end;
    task = 0;
    rc = oslab_task_create(elf, bytes, &task);
    oslab_judge_check_i64("retry.load", oslab_judge_label("retry.load"), oslab_judge_expected("retry.load"), rc);
    if (rc)
      goto end;
    oslab_judge_output_begin();
    rc = oslab_task_run();
    oslab_judge_output_end();
    oslab_judge_check_i64("retry.run", oslab_judge_label("retry.run"), oslab_judge_expected("retry.run"), rc);
    oslab_judge_check_u64("retry.terminal", oslab_judge_label("retry.terminal"), oslab_judge_expected("retry.terminal"), (uint64_t)finish(task, 0));
  } else if (index == 1) {
    if (read_input("lab5-elf/recovery/inputs/positive/c/oslab-c-user.elf",
                   &bytes)) {
      oslab_judge_case_incomplete("INVALID", "重复装载有效输入缺失");
      return;
    }
    int loaded = 1, ran = 1, joined = 1;
    oslab_judge_output_begin();
    for (unsigned i = 0; i < 3; ++i) {
      task = 0;
      rc = oslab_task_create(elf, bytes, &task);
      if (rc) {
        loaded = 0;
        break;
      }
      if (oslab_task_run())
        ran = 0;
      int32_t status = -1;
      uint32_t reason = 0;
      rc = oslab_task_join(task, &status, &reason);
      if (rc || status != 0 || reason != 1)
        joined = 0;
      if (rc) {
        oslab_elf_course_stop("重复装载join失败");
        break;
      }
    }
    oslab_judge_output_end();
    oslab_judge_check_u64("repeat.loads", oslab_judge_label("repeat.loads"), oslab_judge_expected("repeat.loads"), (uint64_t)loaded);
    oslab_judge_check_u64("repeat.runs", oslab_judge_label("repeat.runs"), oslab_judge_expected("repeat.runs"), (uint64_t)ran);
    oslab_judge_check_u64("repeat.joins", oslab_judge_label("repeat.joins"), oslab_judge_expected("repeat.joins"), (uint64_t)joined);
  } else {
    if (read_input("lab5-elf/recovery/inputs/variants/variant-a.elf", &bytes)) {
      oslab_judge_case_incomplete("INVALID", "A/B指令输入缺失");
      return;
    }
    rc = oslab_task_create(elf, bytes, &task);
    oslab_judge_check_i64("a.load", oslab_judge_label("a.load"), oslab_judge_expected("a.load"), rc);
    if (rc)
      goto end;
    void *space = 0;
    struct oslab_mapping a = {0};
    rc = oslab_task_address_space(task, &space);
    oslab_judge_check_i64("a.space", oslab_judge_label("a.space"), oslab_judge_expected("a.space"), rc);
    if (rc)
      goto end;
    rc = oslab_space_lookup(space, UINT64_C(0x10000), &a);
    oslab_judge_check_i64("a.lookup", oslab_judge_label("a.lookup"), oslab_judge_expected("a.lookup"), rc);
    if (rc)
      goto end;
    rc = oslab_task_run();
    oslab_judge_check_i64("a.run", oslab_judge_label("a.run"), oslab_judge_expected("a.run"), rc);
    oslab_judge_check_u64("a.terminal", oslab_judge_label("a.terminal"), oslab_judge_expected("a.terminal"), (uint64_t)finish(task, 33));
    rc = variant[0] == 'R' ? oslab_elf_course_recycle_rust(a.physical, &owned)
                           : recycle_c(a.physical, &owned);
    oslab_judge_check_i64("reuse.acquire", oslab_judge_label("reuse.acquire"), oslab_judge_expected("reuse.acquire"), rc);
    if (rc)
      goto end;
    oslab_judge_check_u64("reuse.same_pa", oslab_judge_label("reuse.same_pa"), a.physical, owned);
    if (read_input("lab5-elf/recovery/inputs/variants/variant-b.elf", &bytes))
      goto cleanup;
    task = 0;
    rc = oslab_task_create(elf, bytes, &task);
    oslab_judge_check_i64("b.load", oslab_judge_label("b.load"), oslab_judge_expected("b.load"), rc);
    if (rc)
      goto cleanup;
    space = 0;
    rc = oslab_task_address_space(task, &space);
    oslab_judge_check_i64("b.space", oslab_judge_label("b.space"), oslab_judge_expected("b.space"), rc);
    if (rc)
      goto cleanup;
    uint64_t replaced = 0;
    rc = oslab_space_unmap(space, UINT64_C(0x10000), &replaced);
    oslab_judge_check_i64("b.unmap", oslab_judge_label("b.unmap"), oslab_judge_expected("b.unmap"), rc);
    if (rc)
      goto cleanup;
    oslab_judge_check_i64("b.release", oslab_judge_label("b.release"), oslab_judge_expected("b.release"), oslab_page_free(replaced));
    rc = oslab_space_map(space, UINT64_C(0x10000), owned, 11);
    oslab_judge_check_i64("b.map_write", oslab_judge_label("b.map_write"), oslab_judge_expected("b.map_write"), rc);
    if (rc)
      goto cleanup;
    owned = 0;
    uint64_t ph = word(elf + 32), offset = word(elf + ph + 8),
             code = word(elf + ph + 32);
    oslab_judge_check_i64("b.copy", oslab_judge_label("b.copy"), oslab_judge_expected("b.copy"), oslab_space_copy_out(space, UINT64_C(0x10000), elf + offset, code));
    rc = oslab_space_unmap(space, UINT64_C(0x10000), &owned);
    oslab_judge_check_i64("b.revoke_write", oslab_judge_label("b.revoke_write"), oslab_judge_expected("b.revoke_write"), rc);
    if (rc)
      goto cleanup;
    rc = oslab_space_map(space, UINT64_C(0x10000), owned, 13);
    oslab_judge_check_i64("b.map_rx", oslab_judge_label("b.map_rx"), oslab_judge_expected("b.map_rx"), rc);
    if (rc)
      goto cleanup;
    owned = 0;
    struct oslab_mapping b = {0};
    rc = oslab_space_lookup(space, UINT64_C(0x10000), &b);
    oslab_judge_check_i64("b.lookup", oslab_judge_label("b.lookup"), oslab_judge_expected("b.lookup"), rc);
    oslab_judge_check_u64("b.same_pa", oslab_judge_label("b.same_pa"), a.physical, b.physical);
    oslab_judge_check_u64("b.rx", oslab_judge_label("b.rx"), oslab_judge_expected("b.rx"), b.permissions);
    rc = oslab_task_run();
    oslab_judge_check_i64("b.run", oslab_judge_label("b.run"), oslab_judge_expected("b.run"), rc);
    oslab_judge_check_u64("b.terminal", oslab_judge_label("b.terminal"), oslab_judge_expected("b.terminal"), (uint64_t)finish(task, 66));
    task = 0;
  cleanup:
    if (owned)
      oslab_judge_check_i64("reuse.cleanup", oslab_judge_label("reuse.cleanup"), oslab_judge_expected("reuse.cleanup"), oslab_page_free(owned));
    if (task && !finish(task, 66))
      oslab_elf_course_stop("复用B准备失败后的join未闭合");
  }
  rc = oslab_elf_course_capacity(&after);
  oslab_judge_check_i64("pages.query", oslab_judge_label("pages.query"), oslab_judge_expected("pages.query"), rc);
  oslab_judge_check_u64("pages.restored", oslab_judge_label("pages.restored"), before, after);
end:
  oslab_judge_case_end();
}
static void run_case(unsigned index, const char *variant, int zero_free) {
  elf = oslab_heap_alloc(COURSE_ELF_MAX, 16);
  run_case_inner(index, variant, zero_free);
  oslab_heap_free(elf);
  elf = 0;
}
#define ENTRY(index, slug)                                                     \
  void oslab_judge_lab_5_case_##slug##_C_testcase(void) {                      \
    run_case(index, "C", 0);                                                   \
    if (index == 0)                                                            \
      run_case(index, "C", 1);                                                 \
  }                                                                            \
  void oslab_judge_lab_5_case_##slug##_Rust_testcase(void) {                   \
    run_case(index, "Rust", 0);                                                \
    if (index == 0)                                                            \
      run_case(index, "Rust", 1);                                              \
  }                                                                            \
  void oslab_judge_lab_5_case_##slug##_testcase(void) {                        \
    if (index == 1)                                                            \
      run_case(index, "default", 0);                                           \
    else {                                                                     \
      oslab_judge_lab_5_case_##slug##_C_testcase();                            \
      oslab_judge_lab_5_case_##slug##_Rust_testcase();                         \
    }                                                                          \
  }
OSLAB_RECOVERY_ENTRIES(ENTRY)
#undef ENTRY
void oslab_judge_lab_5_group_recovery_testcase(void) {
  oslab_judge_lab_5_case_elf_oom_rollback_testcase();
  oslab_judge_lab_5_case_elf_load_repeat_testcase();
  oslab_judge_lab_5_case_elf_physical_reuse_testcase();
  oslab_judge_lab_5_case_elf_new_code_visible_testcase();
}
