/* 从正常shell开始执行完整文件交互。全部应用都是课程提供的普通程序，
 * 用例不修改shell/editor行为，不要求学生埋点或暴露内部任务状态。 */
#include "../../support/course-resources/course-resources.h"
#include "../../support/judge/protocol.h"
#include "../common/capacity.h"
#include "scenario.h"
static unsigned unavailable;
static int check(const char *id, const char *label, int64_t expected,
                 int64_t actual) {
  if (actual == -38)
    unavailable = 1;
  return oslab_judge_check_i64(id, label, expected, actual);
}
static void scenario(unsigned index) {
  unavailable = 0;
  const struct scenario *scene = &scenarios[index];
  oslab_judge_case_begin(11, "shell-file", "shell.file-roundtrip",
                         0, scene->name, "main");
  oslab_judge_text("[文件综合] 从普通shell运行Rust编辑器、C cat和Rust "
                   "rm；按真实提示依次输入，检查精确文件字节和终端画面。\n");
  void *warm = NULL;
  uint8_t *image = NULL;
  uint64_t task = 0;
  int mounted = 0;
  int64_t pages = -1, queues = -1;
  int32_t status = -99;
  uint32_t reason = 99;
  if (!check("warm.create", oslab_judge_label("warm.create"), oslab_judge_expected("warm.create"), oslab_space_create(&warm)))
    goto cleanup;
  if (!check("warm.destroy", oslab_judge_label("warm.destroy"), oslab_judge_expected("warm.destroy"), oslab_space_destroy(warm)))
    goto cleanup;
  warm = NULL;
  pages = page_capacity();
  queues = queue_capacity();
  if (!check("pages.positive", oslab_judge_label("pages.positive"), oslab_judge_expected("pages.positive"), pages > 0))
    goto cleanup;
  if (!check("queues.available", oslab_judge_label("queues.available"), oslab_judge_expected("queues.available"), queues))
    goto cleanup;
  image = oslab_heap_alloc(IMAGE_BYTES, 16);
  if (!check("fixture.buffer", oslab_judge_label("fixture.buffer"), oslab_judge_expected("fixture.buffer"), image != NULL))
    goto cleanup;
  if (!check("fixture.input", oslab_judge_label("fixture.input"), IMAGE_BYTES, oslab_course_input_copy(
                 "lab11-integration/shell-file/inputs/ramdisk.img", image,
                 IMAGE_BYTES)))
    goto cleanup;
  if (!check("fs.mount", oslab_judge_label("fs.mount"), oslab_judge_expected("fs.mount"), oslab_minifs_mount(image, IMAGE_BYTES)))
    goto cleanup;
  mounted = 1;
  const uint8_t *elf = NULL;
  uint64_t bytes = 0;
  if (!check("shell.lookup", oslab_judge_label("shell.lookup"), oslab_judge_expected("shell.lookup"), oslab_minifs_lookup((const uint8_t *)"shell", 5, &elf, &bytes)))
    goto cleanup;
  const struct oslab_argument arg = {(const uint8_t *)"shell", 5};
  if (!check("shell.create", oslab_judge_label("shell.create"), oslab_judge_expected("shell.create"), oslab_task_create_args(elf, bytes, 1, &arg, &task)))
    goto cleanup;
  check("stdin.owner", oslab_judge_label("stdin.owner"), oslab_judge_expected("stdin.owner"), oslab_task_set_stdin_owner(task));
  for (unsigned i = 0; i < scene->count; i++) {
    oslab_judge_text("[文件综合] 登记顺序输入步骤 ");
    oslab_judge_u64(i + 1);
    oslab_judge_text(" / ");
    oslab_judge_u64(scene->count);
    oslab_judge_text("；仅在真实输出出现所需提示后发送。\n");
    const struct step *step = &scene->steps[i];
    oslab_judge_input_uart_after(step->marker, step->marker_bytes, step->input,
                                 step->input_bytes);
  }
  oslab_judge_observe_begin("shell-file", scene->name);
  int32_t ran = oslab_task_run();
  oslab_judge_output_end();
  check("shell.run", oslab_judge_label("shell.run"), oslab_judge_expected("shell.run"), ran);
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
    check("warm.cleanup", oslab_judge_label("warm.cleanup"), oslab_judge_expected("warm.cleanup"), oslab_space_destroy(warm));
  oslab_heap_free(image);
  check("pages.restored", oslab_judge_label("pages.restored"), pages, page_capacity());
  check("queues.restored", oslab_judge_label("queues.restored"), queues, queue_capacity());
  if (unavailable)
    oslab_judge_case_incomplete("UNIMPLEMENTED",
                                "正常内存、任务或文件接口实际返回-38");
  else
    oslab_judge_case_end();
}
void oslab_judge_lab_11_case_shell_file_roundtrip_testcase(void) {
  for (unsigned i = 0; i < 3; i++)
    scenario(i);
}
void oslab_judge_lab_11_group_shell_file_testcase(void) {
  oslab_judge_lab_11_case_shell_file_roundtrip_testcase();
}
