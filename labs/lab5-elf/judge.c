/* 页记录上限由平台实际普通页集合生成。课程容量检查真实申请到ENOMEM，
 * 随后逐页归还；不需要学生暴露allocator数组、计数器或评分hook。 */
#include "course-elf.h"
static uint64_t *held;
static unsigned held_count;
static const char *blocked;
void oslab_elf_course_stop(const char *reason) { blocked = reason; }
const char *oslab_elf_course_blocked(void) { return blocked; }
int oslab_elf_course_release(void) {
  int first = 0;
  oslab_judge_text("[普通页步骤] 即将逐页归还课程实际持有的所有压力页。\n");
  while (held_count) {
    int rc = oslab_page_free(held[--held_count]);
    if (!first && rc)
      first = rc;
  }
  oslab_heap_free(held);
  held = 0;
  if (first)
    blocked = "课程普通页归还失败，后续测试用例前置不成立";
  return first;
}
int oslab_elf_course_hold(uint64_t leave, uint64_t *out_free) {
  if (held_count)
    return -16;
  held = oslab_heap_alloc(OSLAB_JUDGE_POOL_PAGES * sizeof *held, 16);
  if (!held)
    return -12;
  int rc;
  oslab_judge_text(
      "[普通页步骤] "
      "即将反复调用正常page_alloc直到真实ENOMEM，再放回本测试用例要求的可用页。\n");
  while (held_count < OSLAB_JUDGE_POOL_PAGES) {
    uint64_t frame = 0;
    rc = oslab_page_alloc(&frame);
    if (rc)
      break;
    held[held_count++] = frame;
  }
  if (held_count == OSLAB_JUDGE_POOL_PAGES) {
    /* 合法库存可能恰好填满记录区；必须再调用一次取得真实ENOMEM。
     * 意外多交付的页也属于本次调用，先归还后报告越界，避免泄漏。 */
    uint64_t extra = 0;
    rc = oslab_page_alloc(&extra);
    if (!rc) {
      int released = oslab_page_free(extra);
      rc = released ? released : -75;
    }
  }
  if (rc != -12) {
    (void)oslab_elf_course_release();
    return rc;
  }
  if (leave > held_count) {
    (void)oslab_elf_course_release();
    return -12;
  }
  for (uint64_t i = 0; i < leave; ++i) {
    rc = oslab_page_free(held[--held_count]);
    if (rc) {
      (void)oslab_elf_course_release();
      return rc;
    }
  }
  *out_free = leave;
  return 0;
}
int oslab_elf_course_capacity(uint64_t *out) {
  uint64_t unused = 0;
  int rc = oslab_elf_course_hold(0, &unused);
  if (rc)
    return rc;
  *out = held_count;
  return oslab_elf_course_release();
}
int oslab_elf_course_warm(void) {
  void *space = 0;
  int rc = oslab_space_create(&space);
  if (rc)
    return rc;
  return oslab_space_destroy(space);
}
extern void oslab_judge_lab_5_group_loader_testcase(void);
extern void oslab_judge_lab_5_group_recovery_testcase(void);
void oslab_judge_lab_5_testcase(void) {
  oslab_judge_text("[实验五入口] "
                   "开始顺序调用十九个测试用例：先执行ELF装载与格式拒绝组，再执行故障恢"
                   "复与代码复用组。\n");
  oslab_judge_lab_5_group_loader_testcase();
  oslab_judge_text(
      "[实验五入口] ELF装载组已返回；即将调用故障恢复与代码复用组。\n");
  oslab_judge_lab_5_group_recovery_testcase();
  oslab_judge_text(
      "[实验五入口] 恢复组已返回；课程入口现在返回调用它的内核。\n");
}
