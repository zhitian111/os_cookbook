/* 实验十的普通S调用入口。课程只准备输入、调用正常API、读取自己U程序的数据。
 * 结果页不是学生内核的结构；不读任务表、TrapFrame、GDB符号或私有清理计数。 */
#include "../../support/course-resources/course-resources.h"
#include "../../support/judge/protocol.h"
#include "cases.h"
#include "result.h"
#include <oslab/core_services.h>
#include <oslab/framework.h>
#include <oslab/memory.h>
#define POOL OSLAB_JUDGE_POOL_PAGES
static uint64_t held[POOL];
static uint8_t seen[POOL];
static unsigned unavailable;
static int check(const char *id, const char *label, int64_t expected,
                 int64_t actual) {
  if (actual == -38)
    unavailable = 1;
  return oslab_judge_check_i64(id, label, expected, actual);
}
static int64_t capacity(void) {
  /* 申请至真实ENOMEM再归还，不增加学生的库存查询接口，也不假定分配次序。 */
  for (unsigned i = 0; i < POOL; i++)
    seen[i] = 0;
  oslab_judge_text("[实验十容量步骤] "
                   "即将逐页申请直到真实ENOMEM，再归还全部实际取得的页。\n");
  unsigned count = 0;
  int bad = 0;
  int32_t status = 0;
  while (count < POOL) {
    uint64_t pa = 0;
    status = oslab_page_alloc(&pa);
    if (status)
      break;
    if (pa < OSLAB_JUDGE_POOL_START || pa >= OSLAB_JUDGE_RAM_END || (pa & 4095)) {
      bad = 1;
      break;
    }
    unsigned index = (pa - OSLAB_JUDGE_POOL_START) / 4096;
    if (seen[index]) {
      bad = 1;
      break;
    }
    seen[index] = 1;
    held[count++] = pa;
  }
  if (count == POOL) {
    uint64_t extra = 0;
    status = oslab_page_alloc(&extra);
    if (status == 0)
      bad = 1;
  }
  for (unsigned i = 0; i < count; i++)
    if (oslab_page_free(held[i]))
      bad = 1;
  return !bad && status == -12 ? (int64_t)count : status ? status : -5;
}
static void run_case(unsigned index, unsigned rust) {
  const struct app_case *c = &cases[index];
  const struct app_input *input = &c->inputs[rust];
  unavailable = 0;
  oslab_judge_case_begin(10, APP_GROUP, c->id, c->name, rust ? "rust" : "c",
                         "main");
  oslab_judge_text(
      "[实验十] 准备本测试用例使用的真实ELF及初始argv；初始化由调用本函数的内核完成。\n");
  uint8_t *bytes = NULL;
  uint64_t task = 0;
  void *warm = NULL, *space = NULL;
  int mounted = 0;
  int64_t baseline = -1;
  int32_t status = -99;
  uint32_t reason = 99;
  if (!check("warm.create", oslab_judge_label("warm.create"), oslab_judge_expected("warm.create"), oslab_space_create(&warm)))
    goto cleanup;
  if (!check("warm.destroy", oslab_judge_label("warm.destroy"), oslab_judge_expected("warm.destroy"), oslab_space_destroy(warm)))
    goto cleanup;
  warm = NULL;
  baseline = capacity();
  if (!check("capacity.positive", oslab_judge_label("capacity.positive"), oslab_judge_expected("capacity.positive"), baseline > 0))
    goto cleanup;
  bytes = oslab_heap_alloc(2 * 1024 * 1024, 16);
  if (!check("fixture.buffer", oslab_judge_label("fixture.buffer"), oslab_judge_expected("fixture.buffer"), bytes != NULL))
    goto cleanup;
  int64_t length = oslab_course_input_copy(input->path, bytes, 2 * 1024 * 1024);
  if (!check("fixture.input", oslab_judge_label("fixture.input"), input->bytes, length))
    goto cleanup;
  const uint8_t *elf = bytes;
  uint64_t elf_bytes = length;
  if (input->image) {
    if (!check("fs.mount", oslab_judge_label("fs.mount"), oslab_judge_expected("fs.mount"), oslab_minifs_mount(bytes, length)))
      goto cleanup;
    mounted = 1;
    if (!check("fs.lookup", oslab_judge_label("fs.lookup"), oslab_judge_expected("fs.lookup"), oslab_minifs_lookup((const uint8_t *)input->program,
                                   input->program_bytes, &elf, &elf_bytes)))
      goto cleanup;
  }
  uint8_t choice = (uint8_t)('0' + index);
  struct oslab_argument args[2] = {
      {(const uint8_t *)input->program, input->program_bytes}, {&choice, 1}};
  if (!check("task.create", oslab_judge_label("task.create"), oslab_judge_expected("task.create"), oslab_task_create_args(elf, elf_bytes, c->argc, args, &task)))
    goto cleanup;
  check("task.id", oslab_judge_label("task.id"), oslab_judge_expected("task.id"), task > 0);
  if (!check("task.space", oslab_judge_label("task.space"), oslab_judge_expected("task.space"), oslab_task_address_space(task, &space)))
    goto execute;
  uint64_t page = 0;
  if (!check("result.alloc", oslab_judge_label("result.alloc"), oslab_judge_expected("result.alloc"), oslab_page_alloc(&page)))
    goto execute;
  int32_t mapped =
      oslab_space_map(space, APP_RESULT_VA, page,
                      OSLAB_MEM_READ | OSLAB_MEM_WRITE | OSLAB_MEM_USER);
  check("result.map", oslab_judge_label("result.map"), oslab_judge_expected("result.map"), mapped);
  if (mapped) {
    oslab_page_free(page);
    goto execute;
  }
  struct app_case_result zero = {0};
  check("result.zero", oslab_judge_label("result.zero"), sizeof(zero), oslab_space_copy_out(space, APP_RESULT_VA, &zero, sizeof(zero)));
execute:
  check("stdin.owner", oslab_judge_label("stdin.owner"), oslab_judge_expected("stdin.owner"), oslab_task_set_stdin_owner(task));
  if (c->echo) {
    oslab_judge_text(
        "[实验十] 通过共同运行层输入X；窗口内只允许用户write实际回显一个X。\n");
    oslab_judge_input_uart((const uint8_t *)"X", 1);
    oslab_judge_output_begin();
  } else {
    oslab_judge_text(
        "[实验十步骤] 即将正常run执行本测试用例的真实U代码，等待任务实际终止。\n");
  }
  int32_t ran = oslab_task_run();
  if (c->echo)
    oslab_judge_output_end();
  check("task.run", oslab_judge_label("task.run"), oslab_judge_expected("task.run"), ran);
  struct app_case_result result = {0};
  check("result.copy", oslab_judge_label("result.copy"), sizeof(result), space
            ? oslab_space_copy_in(space, &result, APP_RESULT_VA, sizeof(result))
            : -5);
  check("user.entered", oslab_judge_label("user.entered"), oslab_judge_expected("user.entered"), result.entered);
  for (unsigned i = 0; i < c->count; i++) {
    const struct app_fact *f = &c->facts[i];
    if ((int64_t)i >= result.count) {
      /* 未记录的步骤没有数值结果，只说明停止位置；下面仍用实际count判失败，
       * 并继续完成任务回收，保留此前检查发现的第一个错误。 */
      oslab_judge_text("[实验十] 用户程序提前结束，未记录后续步骤；首个未记录步骤=");
      oslab_judge_text(f->id);
      oslab_judge_text("（");
      oslab_judge_text(f->label);
      oslab_judge_text("）。\n");
      oslab_judge_signed_fact("user.recorded_steps", result.count);
      oslab_judge_signed_fact("user.expected_steps", c->count);
      break;
    }
    int64_t actual = result.values[i];
    if (f->positive) {
      oslab_judge_text("[实验十] ");
      oslab_judge_text(f->label);
      oslab_judge_text("；真实返回值=");
      oslab_judge_signed_fact("return", actual);
      if (actual > 0)
        actual = 1;
    }
    check(f->id, f->label, rust ? f->rust : f->c, actual);
  }
  check("user.completed", oslab_judge_label("user.completed"), oslab_judge_expected("user.completed"), result.completed);
  check("user.count", oslab_judge_label("user.count"), c->count, result.count);
cleanup:
  if (task) {
    oslab_judge_text(
        "[实验十步骤] 即将正常join父任务，等待安全回收后再测容量。\n");
    check("task.join", oslab_judge_label("task.join"), oslab_judge_expected("task.join"), oslab_task_join(task, &status, &reason));
    check("task.status", oslab_judge_label("task.status"), oslab_judge_expected("task.status"), status);
    check("task.reason", oslab_judge_label("task.reason"), oslab_judge_expected("task.reason"), reason);
  }
  check("stdin.release", oslab_judge_label("stdin.release"), oslab_judge_expected("stdin.release"), oslab_task_set_stdin_owner(0));
  if (mounted)
    check("fs.unmount", oslab_judge_label("fs.unmount"), oslab_judge_expected("fs.unmount"), oslab_minifs_unmount());
  if (warm)
    check("warm.cleanup", oslab_judge_label("warm.cleanup"), oslab_judge_expected("warm.cleanup"), oslab_space_destroy(warm));
  oslab_heap_free(bytes);
  check("capacity.restored", oslab_judge_label("capacity.restored"), baseline, capacity());
  if (unavailable)
    oslab_judge_case_incomplete("UNIMPLEMENTED", "正常功能API实际返回-38");
  else
    oslab_judge_case_end();
}
#define APP_CASE(index, slug)                                                  \
  void oslab_judge_lab_10_case_##slug##_testcase(void) {                        \
    run_case(index, 0);                                                        \
    run_case(index, 1);                                                        \
  }
APP_ENTRIES(APP_CASE)
void APP_GROUP_ENTRY(void) {
  for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    run_case(i, 0);
    run_case(i, 1);
  }
}
#ifdef APP_LAB_ENTRY
void oslab_judge_lab_10_group_app_abi_testcase(void);
void oslab_judge_lab_10_group_completion_testcase(void);
void oslab_judge_lab_10_testcase(void) {
  oslab_judge_lab_10_group_app_abi_testcase();
  APP_GROUP_ENTRY();
  oslab_judge_lab_10_group_completion_testcase();
}
#endif
