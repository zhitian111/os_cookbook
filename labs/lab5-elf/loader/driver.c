/* 真正装载、运行、销毁；ELF格式拒绝由正常-ENOEXEC与干净重试闭合。
 * 文件/内存比较从课程持有的原始输入和正常copy API取得，绝不读私有PTE。 */
#include "../course-elf.h"
#include "cases.h"
static uint8_t *file, *saved;
static uint8_t observed[4096];
static uint64_t word(const uint8_t *p) {
  uint64_t out = 0;
  for (unsigned i = 0; i < 8; ++i)
    out |= (uint64_t)p[i] << (i * 8);
  return out;
}
static int expected_bytes(void *space, uint64_t va, const uint8_t *source,
                          uint64_t bytes, int zero) {
  uint64_t offset = 0;
  while (offset < bytes) {
    uint64_t count = bytes - offset;
    if (count > sizeof observed)
      count = sizeof observed;
    int64_t rc = oslab_space_copy_in(space, observed, va + offset, count);
    if (rc != (int64_t)count) {
      oslab_judge_signed_fact("copy_return", rc);
      return 0;
    }
    for (uint64_t i = 0; i < count; ++i)
      if (observed[i] != (zero ? 0 : source[offset + i])) {
        oslab_judge_fact("first_difference_va", va + offset + i);
        oslab_judge_fact("expected_byte", zero ? 0 : source[offset + i]);
        oslab_judge_fact("actual_byte", observed[i]);
        return 0;
      }
    offset += count;
  }
  return 1;
}
/* 课程输入是三个有界PT_LOAD。字段从课程自己的ELF字节读取，
 * 正常lookup只表达PA/语义权限；完整初始化与BSS逐字节比对。 */
static int image_contents(void *space, const uint8_t *elf) {
  uint64_t ph = word(elf + 32);
  unsigned count = elf[56] | (unsigned)elf[57] << 8;
  for (unsigned i = 0; i < count; ++i) {
    const uint8_t *p = elf + ph + i * 56;
    uint64_t offset = word(p + 8), va = word(p + 16), filesz = word(p + 32),
             memsz = word(p + 40);
    if (!expected_bytes(space, va, elf + offset, filesz, 0) ||
        !expected_bytes(space, va + filesz, 0, memsz - filesz, 1))
      return 0;
  }
  return 1;
}
static int image_permissions(void *space, const uint8_t *elf) {
  uint64_t ph = word(elf + 32);
  unsigned count = elf[56] | (unsigned)elf[57] << 8;
  for (unsigned i = 0; i < count; ++i) {
    const uint8_t *p = elf + ph + i * 56;
    unsigned flags = p[4];
    uint64_t expected = 8 | ((flags & 4) ? 1 : 0) | ((flags & 2) ? 2 : 0) |
                        ((flags & 1) ? 4 : 0);
    for (uint64_t va = word(p + 16); va < word(p + 16) + word(p + 40);
         va = (va & ~UINT64_C(4095)) + 4096) {
      struct oslab_mapping map = {0};
      if (oslab_space_lookup(space, va, &map) != 0 ||
          map.permissions != expected || map.page_bytes != 4096)
        return 0;
    }
  }
  struct oslab_mapping map = {0};
  return oslab_space_lookup(space, UINT64_C(0x3ffffe0000), &map) == 0 &&
         map.permissions == 11 &&
         oslab_space_lookup(space, UINT64_C(0x3ffffdf000), &map) == -2;
}
static int finish_task(uint64_t id, const char *prefix, int32_t status_expected,
                       uint32_t reason_expected) {
  int32_t status = -1;
  uint32_t reason = 0;
  oslab_judge_text(
      "[ELF步骤] 即将正常join此前发布的任务，等待真正退出与资源回收。\n");
  int rc = oslab_task_join(id, &status, &reason);
  oslab_judge_signed_fact(prefix, rc);
  if (rc) {
    oslab_elf_course_stop("课程任务join失败，仍可能借用程序页");
    return 0;
  }
  return status == status_expected && reason == reason_expected;
}
static void run_case_inner(unsigned index) {
  const struct elf_case *row = &cases[index];
  oslab_judge_case_begin(5, "loader", row->id, row->name, "default", "main");
  if (oslab_elf_course_blocked()) {
    oslab_judge_case_incomplete("PREREQUISITE", oslab_elf_course_blocked());
    return;
  }
  if (!file || !saved) {
    oslab_judge_case_incomplete("INVALID", "课程固定堆不足以准备ELF与输入备份");
    return;
  }
  int rc = oslab_elf_course_warm();
  if (rc) {
    oslab_judge_case_incomplete(rc == -38 ? "UNIMPLEMENTED" : "PREREQUISITE",
                                "普通空间尚不能建立ELF测试前置");
    return;
  }
  uint64_t before = 0, after = 0;
  rc = oslab_elf_course_capacity(&before);
  if (rc) {
    oslab_judge_case_incomplete(rc == -38 ? "UNIMPLEMENTED" : "FAIL",
                                "真实普通页容量查询失败");
    return;
  }
  int64_t bytes = oslab_course_input_copy(row->path, file, COURSE_ELF_MAX);
  if (bytes <= 0 || (uint64_t)bytes != row->bytes) {
    oslab_judge_case_incomplete("INVALID", "随包ELF输入缺失或长度不符");
    return;
  }
  for (int64_t i = 0; i < bytes; ++i)
    saved[i] = file[i];
  uint64_t task = 0;
  rc = oslab_task_create(file, (uint64_t)bytes, &task);
  if (rc == -38) {
    oslab_judge_case_incomplete("UNIMPLEMENTED", "普通ELF任务创建接口尚未实现");
    return;
  }
  oslab_judge_check_i64("load.return", oslab_judge_label("load.return"), oslab_judge_expected("load.return"), rc);
  oslab_judge_check_u64("load.task_id", oslab_judge_label("load.task_id"), oslab_judge_expected("load.task_id"), row->rejected ? task == 0 : task != 0);
  int unchanged = 1;
  for (int64_t i = 0; i < bytes; ++i)
    unchanged &= file[i] == saved[i];
  oslab_judge_check_u64("input.unchanged", oslab_judge_label("input.unchanged"), oslab_judge_expected("input.unchanged"), (uint64_t)unchanged);
  if (row->rejected) {
    if (task && !finish_task(task, "unexpected_task_join", 0, 1))
      goto end;
    rc = oslab_elf_course_capacity(&after);
    oslab_judge_check_i64("pages.query", oslab_judge_label("pages.query"), oslab_judge_expected("pages.query"), rc);
    oslab_judge_check_u64("pages.unchanged", oslab_judge_label("pages.unchanged"), before, after);
    bytes = oslab_course_input_copy("lab5-elf/loader/inputs/elf.load-c.elf",
                                    file, COURSE_ELF_MAX);
    task = 0;
    rc = bytes > 0 ? oslab_task_create(file, (uint64_t)bytes, &task) : -22;
    oslab_judge_check_i64("retry.load", oslab_judge_label("retry.load"), oslab_judge_expected("retry.load"), rc);
    if (rc)
      goto end;
    oslab_judge_text(
        "[ELF步骤] 即将正常运行有效重试任务；精确窗口内只保留用户write。\n");
    oslab_judge_output_begin();
    rc = oslab_task_run();
    oslab_judge_output_end();
    oslab_judge_check_i64("retry.run", oslab_judge_label("retry.run"), oslab_judge_expected("retry.run"), rc);
    int32_t status = -1;
    uint32_t reason = 0;
    oslab_judge_text("[ELF步骤] 即将正常join取得真实终态并完成安全回收。\n");
    rc = oslab_task_join(task, &status, &reason);
    oslab_judge_check_i64("retry.join", oslab_judge_label("retry.join"), oslab_judge_expected("retry.join"), rc);
    oslab_judge_check_i64("retry.status", oslab_judge_label("retry.status"), oslab_judge_expected("retry.status"), status);
    oslab_judge_check_u64("retry.reason", oslab_judge_label("retry.reason"), oslab_judge_expected("retry.reason"), reason);
    if (rc)
      oslab_elf_course_stop("有效重试join失败");
  } else {
    if (rc)
      goto end;
    void *space = 0;
    rc = oslab_task_address_space(task, &space);
    int borrowed = rc == 0 && space != 0;
    oslab_judge_check_i64("space.borrow", oslab_judge_label("space.borrow"), oslab_judge_expected("space.borrow"), rc);
    oslab_judge_check_u64("image.contents", oslab_judge_label("image.contents"), oslab_judge_expected("image.contents"), borrowed ? (uint64_t)image_contents(space, file) : 0);
    oslab_judge_check_u64("image.permissions", oslab_judge_label("image.permissions"), oslab_judge_expected("image.permissions"), borrowed ? (uint64_t)image_permissions(space, file)
                                  : 0);
    oslab_judge_text(
        "[ELF步骤] 即将正常运行本语言ELF；精确窗口内不输出课程辅助日志。\n");
    oslab_judge_output_begin();
    rc = oslab_task_run();
    oslab_judge_output_end();
    oslab_judge_check_i64("run.return", oslab_judge_label("run.return"), oslab_judge_expected("run.return"), rc);
    if (borrowed && rc == 0) {
      /* run已经返回S态，但join前Space仍归任务；拒绝销毁不能破坏随后回收。 */
      oslab_judge_text("[ELF所有权步骤] 正常run已经返回，任务尚未join；"
                       "现在调用destroy，检查借出空间仍由任务持有。\n");
      int32_t destroyed = oslab_space_destroy(space);
      oslab_judge_check_i64("space.destroy.borrowed", oslab_judge_label("space.destroy.borrowed"), oslab_judge_expected("space.destroy.borrowed"), destroyed);
      if (destroyed != oslab_judge_expected("space.destroy.borrowed")) {
        /* 意外成功后句柄已失效，不能再join、运行或通过分配页探测它。 */
        oslab_elf_course_stop("任务借出空间未按EPERM拒绝外部销毁");
        goto end;
      }
    } else {
      oslab_judge_text("[ELF所有权步骤] 借用空间或正常run的前置未成立，"
                       "不执行销毁观察；继续原有任务清理。\n");
    }
    int32_t status = -1;
    uint32_t reason = 0;
    oslab_judge_text("[ELF步骤] 即将正常join取得真实终态并完成安全回收。\n");
    rc = oslab_task_join(task, &status, &reason);
    oslab_judge_check_i64("join.return", oslab_judge_label("join.return"), oslab_judge_expected("join.return"), rc);
    oslab_judge_check_i64("exit.status", oslab_judge_label("exit.status"), oslab_judge_expected("exit.status"), status);
    oslab_judge_check_u64("exit.reason", oslab_judge_label("exit.reason"), oslab_judge_expected("exit.reason"), reason);
    if (rc) {
      oslab_elf_course_stop("有效任务join失败");
      goto end;
    }
    int protected = 1;
    for (unsigned i = 0; i < 5; ++i) {
      oslab_judge_text("[ELF权限步骤] "
                       "即将创建并运行独立U权限探针，预期真正用户异常终止。\n");
      oslab_judge_fact("本轮权限探针索引", i);
      bytes = oslab_course_input_copy(probe_paths[i], file, COURSE_ELF_MAX);
      task = 0;
      rc = bytes > 0 ? oslab_task_create(file, (uint64_t)bytes, &task) : -22;
      if (rc) {
        protected = 0;
        oslab_judge_signed_fact("permission_probe_load", rc);
        continue;
      }
      oslab_judge_text(
          "[ELF权限步骤] 即将正常run执行实际U访问，不跳过故障指令。\n");
      rc = oslab_task_run();
      if (rc)
        protected = 0;
      status = -1;
      reason = 0;
      oslab_judge_text(
          "[ELF权限步骤] 即将正常join保护探针，读取真实终止原因并回收。\n");
      rc = oslab_task_join(task, &status, &reason);
      oslab_judge_fact("permission_probe_index", i);
      oslab_judge_signed_fact("permission_probe_status", status);
      oslab_judge_fact("permission_probe_reason", reason);
      if (rc || reason != 2)
        protected = 0;
      if (rc) {
        oslab_elf_course_stop("保护探针join失败");
        break;
      }
    }
    oslab_judge_check_u64("protection.faults", oslab_judge_label("protection.faults"), oslab_judge_expected("protection.faults"), (uint64_t)protected);
  }
  rc = oslab_elf_course_capacity(&after);
  oslab_judge_check_i64("pages.final_query", oslab_judge_label("pages.final_query"), oslab_judge_expected("pages.final_query"), rc);
  oslab_judge_check_u64("pages.restored", oslab_judge_label("pages.restored"), before, after);
end:
  oslab_judge_case_end();
}
/* 大输入放既有固定堆，每个测试用例归还；不能为课程缓冲额外扩大boot页表。 */
static void run_case(unsigned index) {
  file = oslab_heap_alloc(COURSE_ELF_MAX, 16);
  saved = oslab_heap_alloc(COURSE_ELF_MAX, 16);
  run_case_inner(index);
  oslab_heap_free(saved);
  oslab_heap_free(file);
  saved = 0;
  file = 0;
}
#define ENTRY(index, slug)                                                     \
  void oslab_judge_lab_5_case_##slug##_testcase(void) { run_case(index); }
OSLAB_ELF_ENTRIES(ENTRY)
#undef ENTRY
void oslab_judge_lab_5_group_loader_testcase(void) {
  for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    run_case(i);
}
