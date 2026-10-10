/* MiniFS普通直接调用：课程持有输入与借用镜像，通过真实功能API编排。
 * U分阶段正常退出，S在join后读取自己的目录；无需宿主暂停或学生hook。 */
#include "../../support/course-resources/course-resources.h"
#include "../../support/judge/protocol.h"
#include "cases.h"
#include <oslab/core_services.h>
#include <oslab/framework.h>
extern const char *oslab_judge_core_services_block_reason(void);
extern void oslab_judge_core_services_stop(const char *reason);
#define IMAGE_BYTES UINT64_C(823296)
static void copy(void *destination, const void *source, size_t bytes) {
  uint8_t *out = destination;
  const uint8_t *in = source;
  for (size_t i = 0; i < bytes; ++i)
    out[i] = in[i];
}
static int bytes_equal(const uint8_t *a, const char *b, unsigned length) {
  for (unsigned i = 0; i < length; ++i)
    if (a[i] != (uint8_t)b[i])
      return 0;
  return 1;
}

static int same(const char *a, const char *b) {
  while (*a && *a == *b) {
    ++a;
    ++b;
  }
  return *a == *b;
}
static void put64(uint8_t *p, uint64_t value) {
  for (unsigned i = 0; i < 8; ++i)
    p[i] = (uint8_t)(value >> (8 * i));
}
static void seed_contents(char result[17]) {
  static const char digits[] = "0123456789abcdef";
  const uint8_t *file = 0;
  uint64_t length = 0;
  int32_t returned =
      oslab_minifs_lookup((const uint8_t *)"seed", 4, &file, &length);
  oslab_judge_signed_fact("lookup_seed_return", returned);
  oslab_judge_fact("lookup_seed_bytes", length);
  unsigned n = returned == 0 && file ? (unsigned)(length < 8 ? length : 8) : 0;
  for (unsigned i = 0; i < n; ++i) {
    result[i * 2] = digits[file[i] >> 4];
    result[i * 2 + 1] = digits[file[i] & 15];
  }
  result[n * 2] = 0;
}
/* 根据上一目录和本阶段唯一成功操作构造完整512B期待表。
 * 新文件为完整零长度记录，删除前56B清零且保留数据槽几何；其余记录必须逐字节不变。
 * 固定成功集合不能来自学生自报布尔值，实际比较只读课程借用的image。 */
static int directory_transition(const uint8_t *before, const uint8_t *after,
                                const char *name, int deleting, int no_change) {
  uint8_t expected[512];
  copy(expected, before, sizeof expected);
  if (!no_change) {
    unsigned slot = 8, length = 0;
    while (name[length])
      ++length;
    for (unsigned i = 0; i < 8; ++i) {
      const uint8_t *entry = before + i * 64;
      if (!deleting && entry[0] == 0) {
        slot = i;
        break;
      }
      if (deleting && entry[0] == 1 && entry[1] == length &&
          bytes_equal(entry + 8, name, length)) {
        slot = i;
        break;
      }
    }
    oslab_judge_fact("metadata_expected_slot", slot);
    if (slot == 8)
      return 0;
    memset(expected + slot * 64, 0, 56);
    if (!deleting) {
      expected[slot * 64] = 1;
      expected[slot * 64 + 1] = (uint8_t)length;
      copy(expected + slot * 64 + 8, name, length);
    }
  }
  for (unsigned i = 0; i < sizeof expected; ++i)
    if (expected[i] != after[i]) {
      oslab_judge_fact("metadata_first_difference", i);
      oslab_judge_fact("metadata_expected_byte", expected[i]);
      oslab_judge_fact("metadata_actual_byte", after[i]);
      return 0;
    }
  return 1;
}
static void run_filesystem(unsigned index, int interop) {
  static const struct core_case rust_case = {
      "Rust-wrapper-roundtrip",
      0,
      "lab9-minifs/minifs-interop/inputs/rust-workload.img",
      0,
      IMAGE_BYTES,
      0};
  const struct core_case *selected = interop ? &rust_case : &cases[index];
  oslab_judge_case_begin(9, interop ? "minifs-interop" : "minifs", selected->id,
                         selected->name, "default", "main");
  const char *blocked = oslab_judge_core_services_block_reason();
  if (blocked) {
    oslab_judge_case_incomplete("PREREQUISITE", blocked);
    return;
  }
  oslab_judge_text(
      "[MiniFS课程] 准备独立借用镜像与备份，普通测试用例完成后返回调用者\n");
  uint8_t *clean = oslab_heap_alloc(IMAGE_BYTES, 16);
  uint8_t *input = oslab_heap_alloc(IMAGE_BYTES + 1, 16);
  uint8_t *backup = oslab_heap_alloc(IMAGE_BYTES + 1, 16);
  uint8_t *elf = 0;
  int borrowed = 0;
  unsigned unreaped = 0;
  const char *incomplete = 0, *detail = 0;
  if (!clean || !input || !backup) {
    incomplete = "INVALID";
    detail = "课程提供堆无法准备三份镜像";
    goto cleanup;
  }
  int64_t clean_bytes = oslab_course_input_copy(
      "lab9-minifs/minifs/inputs/create-delete.img", clean, IMAGE_BYTES);
  int64_t bytes =
      oslab_course_input_copy(selected->path, input, IMAGE_BYTES + 1);
  if (clean_bytes != IMAGE_BYTES || bytes <= 0) {
    incomplete = "INVALID";
    detail = "随包课程镜像缺失或范围不符";
    goto cleanup;
  }
  oslab_judge_check_u64("input.bytes", oslab_judge_label("input.bytes"), selected->bytes, (uint64_t)bytes);
  copy(backup, input, (size_t)bytes);
  if (selected->rejected) {
    oslab_judge_text(
        "[MiniFS课程] 先挂载seed=abc，再提交唯一坏格式；本测试用例不创建用户任务\n");
    int32_t mounted = oslab_minifs_mount(clean, IMAGE_BYTES);
    if (mounted == -38) {
      incomplete = "UNIMPLEMENTED";
      detail = "正常mount实际返回 -38";
      goto cleanup;
    }
    borrowed = mounted == 0;
    oslab_judge_check_i64("seed.mount", oslab_judge_label("seed.mount"), oslab_judge_expected("seed.mount"), mounted);
    char contents[17];
    seed_contents(contents);
    oslab_judge_check_text("seed.contents", oslab_judge_label("seed.contents"), 0, contents);
    int32_t rejected = oslab_minifs_mount(input, (uint64_t)bytes);
    oslab_judge_signed_fact("bad_mount_return", rejected);
    if (rejected == 0)
      borrowed = 1;
    oslab_judge_check_u64("bad_mount.rejected", oslab_judge_label("bad_mount.rejected"), oslab_judge_expected("bad_mount.rejected"), rejected < 0);
    uint64_t first = UINT64_MAX;
    for (int64_t i = 0; i < bytes; ++i)
      if (input[i] != backup[i]) {
        first = (uint64_t)i;
        break;
      }
    oslab_judge_check_u64("input.first_changed", oslab_judge_label("input.first_changed"), oslab_judge_expected("input.first_changed"), first);
    seed_contents(contents);
    oslab_judge_check_text("old_root.contents", oslab_judge_label("old_root.contents"), 0, contents);
    int32_t unmounted = oslab_minifs_unmount();
    borrowed = unmounted != 0;
    oslab_judge_check_i64("retry.unmount", oslab_judge_label("retry.unmount"), oslab_judge_expected("retry.unmount"), unmounted);
    int32_t retried = oslab_minifs_mount(clean, IMAGE_BYTES);
    if (retried == 0)
      borrowed = 1;
    oslab_judge_check_i64("retry.mount", oslab_judge_label("retry.mount"), oslab_judge_expected("retry.mount"), retried);
    seed_contents(contents);
    oslab_judge_check_text("retry.contents", oslab_judge_label("retry.contents"), 0, contents);
  } else {
    int32_t mounted = oslab_minifs_mount(input, (uint64_t)bytes);
    if (mounted == -38) {
      incomplete = "UNIMPLEMENTED";
      detail = "正常mount实际返回 -38";
      goto cleanup;
    }
    borrowed = mounted == 0;
    oslab_judge_check_i64("image.mount", oslab_judge_label("image.mount"), oslab_judge_expected("image.mount"), mounted);
    const uint8_t *file = 0;
    uint64_t n = 0;
    int32_t looked =
        mounted == 0
            ? oslab_minifs_lookup(
                  (const uint8_t *)(interop ? "minifs-rust" : "workload.elf"),
                  interop ? 11 : 12, &file, &n)
            : -1;
    oslab_judge_check_i64("image.lookup", oslab_judge_label("image.lookup"), oslab_judge_expected("image.lookup"), looked);
    if (looked != 0 || !file || n > 1048576) {
      incomplete = "FAIL";
      detail = "正常lookup未取得可运行的ELF字节视图";
      goto cleanup;
    }
    elf = oslab_heap_alloc((size_t)n, 16);
    if (!elf) {
      incomplete = "INVALID";
      detail = "课程提供堆无法复制ELF";
      goto cleanup;
    }
    unsigned stages = !interop && same(selected->id, "create-delete") ? 3
                      : !interop && same(selected->id, "capacity")    ? 9
                                                                      : 1;
    unsigned created = 0, joined = 0, exit_matches = 0, normal_exits = 0,
             metadata = 0;
    for (unsigned stage = 0; stage < stages; ++stage) {
      uint8_t before[512];
      copy(before, input + 64, sizeof before);
      copy(elf, file, (size_t)n);
      if (stages > 1) {
        if (selected->stage_offset + 8 > n) {
          incomplete = "INVALID";
          detail = "课程阶段输入不在实际ELF载荷内";
          break;
        }
        put64(elf + selected->stage_offset, stage);
      }
      uint64_t id = 0;
      oslab_judge_fact("user_stage", stage);
      oslab_judge_text("[MiniFS课程] 正常创建无参数任务并等待真实终止和回收\n");
      int32_t made = oslab_task_create(elf, n, &id);
      oslab_judge_signed_fact("task_create_return", made);
      oslab_judge_fact("task_id", id);
      if (made == -38) {
        incomplete = "UNIMPLEMENTED";
        detail = "正常task_create实际返回 -38";
        break;
      }
      if (made == 0)
        ++unreaped;
      if (made != 0 || !id)
        break;
      ++created;
      int32_t status = -999;
      uint32_t reason = 99;
      int32_t result = oslab_task_join(id, &status, &reason);
      oslab_judge_signed_fact("task_join_return", result);
      oslab_judge_signed_fact("task_exit_status", status);
      oslab_judge_fact("task_exit_reason", reason);
      if (result == 0) {
        ++joined;
        --unreaped;
      }
      if (result == 0 && status == 0)
        ++exit_matches;
      if (result == 0 && reason == 1)
        ++normal_exits;
      if (stages > 1) {
        const char *name =
            stages == 3 ? "new"
            : stage < 6
                ? (const char *const[]){"a", "b", "c", "d", "e", "f"}[stage]
            : stage == 7 ? "d"
                         : "g";
        if (directory_transition(before, input + 64, name,
                                 stages == 3 ? stage == 1 : stage == 7,
                                 stages == 9 && stage == 6))
          ++metadata;
      }
      if (result != 0 || status != 0 || reason != 1)
        break;
    }
    oslab_judge_check_u64("tasks.created", oslab_judge_label("tasks.created"), stages, created);
    oslab_judge_check_u64("tasks.joined", oslab_judge_label("tasks.joined"), stages, joined);
    oslab_judge_check_u64("tasks.exit_matches", oslab_judge_label("tasks.exit_matches"), stages, exit_matches);
    oslab_judge_check_u64("tasks.normal_exits", oslab_judge_label("tasks.normal_exits"), stages, normal_exits);
    if (stages > 1)
      oslab_judge_check_u64("metadata.transitions", oslab_judge_label("metadata.transitions"), stages, metadata);
  }
cleanup:
  /* 只有正常unmount成功后才能释放借用镜像；错误实现不得留下悬空根。
   * 堆是课程已提供组件，不替学生实现页回收或FS卸载。 */
  int32_t unmounted = oslab_minifs_unmount();
  if (unmounted == 0)
    borrowed = 0;
  oslab_judge_check_i64("cleanup.unmount", oslab_judge_label("cleanup.unmount"), oslab_judge_expected("cleanup.unmount"), unmounted);
  oslab_heap_free(elf);
  oslab_heap_free(backup);
  if (!borrowed) {
    oslab_heap_free(clean);
    oslab_heap_free(input);
  } else
    oslab_judge_text(
        "[MiniFS课程] 卸载失败，保留仍可能借用的镜像；清理未完成\n");
  if (borrowed || unreaped)
    oslab_judge_core_services_stop(
        "上一个测试用例仍持有镜像借用或未回收任务，后续测试用例缺少干净前置");
  if (incomplete)
    oslab_judge_case_incomplete(incomplete, detail);
  else
    oslab_judge_case_end();
}
void oslab_judge_lab_9_group_minifs_testcase(void) {
  for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    run_filesystem(i, 0);
}
#define OSLAB_MINIFS_ENTRY(index, slug)                                        \
  void oslab_judge_lab_9_case_##slug##_testcase(void) {                        \
    run_filesystem(index, 0);                                                  \
  }
OSLAB_MINIFS_ENTRIES(OSLAB_MINIFS_ENTRY)
#undef OSLAB_MINIFS_ENTRY
void oslab_judge_lab_9_case_Rust_wrapper_roundtrip_testcase(void) {
  run_filesystem(0, 1);
}
void oslab_judge_lab_9_group_minifs_interop_testcase(void) {
  run_filesystem(0, 1);
}
