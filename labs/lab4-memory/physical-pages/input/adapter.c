/* 完整库存周期：返回地址是唯一评分输入，静态记录属于课程代码且在保留BSS。
 * 同时持有全部合法页后才探测耗尽；仅释放本driver真正取得的合法独占页。
 * 四项均等待真实清理和再次容量测量完成，不能提前把临时成功发布为PASS。 */
#include "adapter.h"
#include "layout.h"
#include "protocol.h"
#include <stdint.h>
static uint64_t held[OSLAB_PHYS_INVENTORY_PAGES + 1];
static uint8_t live[OSLAB_PHYS_INVENTORY_PAGES];
static int retain(uint64_t pa) {
  if (pa < OSLAB_PHYS_START || pa >= OSLAB_PHYS_END || (pa & 4095))
    return 0;
  unsigned i = (unsigned)((pa - OSLAB_PHYS_START) / 4096);
  if (live[i])
    return 0;
  live[i] = 1;
  return 1;
}
/* 课程自己保存当前调用身份；它不是宿主选择区，函数参数由下方普通入口给定。 */
static unsigned case_index;
static uint64_t operations;
static const char *ids[] = {"phys.unique", "phys.exhaustion", "phys.reuse",
                            "phys.reservations"};
static const char *names[] = {0, 0,
                              0, 0};
void oslab_phys_cycle_begin(unsigned index, const char *variant) {
  case_index = index;
  operations = 0;
  oslab_judge_case_begin(4, "physical-pages", ids[index], names[index], variant,
                         "main");
  oslab_judge_text("[物理页] "
                   "前置：普通页尚未供Sv39或业务使用；课程记录位于保留BSS。开始"
                   "真实分配完整库存。\n");
}
void oslab_phys_cycle_emit(unsigned op, int32_t status, uint64_t pa) {
  ++operations;
  if (status || operations % 1024 == 0) {
    oslab_judge_text(op ? "[物理页] 归还页，实际PA="
                        : "[物理页] 分配进度，实际PA=");
    oslab_judge_u64(pa);
    oslab_judge_text("，API返回=");
    if (status < 0)
      oslab_judge_text("-");
    oslab_judge_u64(status < 0 ? -(int64_t)status : status);
    oslab_judge_text("\n");
  }
}
static void event(unsigned op, int32_t status, uint64_t pa) {
  oslab_phys_cycle_emit(op, status, pa);
}
void oslab_phys_cycle_finish(unsigned n, unsigned clean, unsigned restore,
                             unsigned restored_free, unsigned recovered,
                             unsigned unique, unsigned reserved,
                             unsigned exhausted, unsigned reuse,
                             unsigned unimplemented) {
  if (unimplemented) {
    oslab_judge_case_incomplete("UNIMPLEMENTED",
                                "普通物理页分配API实际返回-38");
    return;
  }
  /* 这些数值由刚完成的真实alloc/free循环取得；再次申请整个库存验证清理，
   * 不读学生内部free_count，也不把第一次成功当成库存恢复的证明。 */
  oslab_judge_check_u64("inventory.count", oslab_judge_label("inventory.count"), OSLAB_PHYS_INVENTORY_PAGES, n);
  oslab_judge_check_u64("cleanup.count", oslab_judge_label("cleanup.count"), n, clean);
  oslab_judge_check_u64("restore.count", oslab_judge_label("restore.count"), OSLAB_PHYS_INVENTORY_PAGES, restore);
  oslab_judge_check_u64("restore.free", oslab_judge_label("restore.free"), restore, restored_free);
  oslab_judge_check_u64("restore.complete", oslab_judge_label("restore.complete"), oslab_judge_expected("restore.complete"), recovered);
  if (case_index == 0) {
    oslab_judge_check_u64("allocation.unique", oslab_judge_label("allocation.unique"), oslab_judge_expected("allocation.unique"), unique);
    oslab_judge_check_u64("allocation.aligned", oslab_judge_label("allocation.aligned"), oslab_judge_expected("allocation.aligned"), reserved);
  } else if (case_index == 1)
    oslab_judge_check_u64("allocation.exhausted", oslab_judge_label("allocation.exhausted"), oslab_judge_expected("allocation.exhausted"), exhausted);
  else if (case_index == 2)
    oslab_judge_check_u64("allocation.reused", oslab_judge_label("allocation.reused"), oslab_judge_expected("allocation.reused"), reuse);
  else
    oslab_judge_check_u64("allocation.reservations", oslab_judge_label("allocation.reservations"), oslab_judge_expected("allocation.reservations"), reserved);
  oslab_judge_case_end();
}
static void run_c(unsigned index) {
  oslab_phys_cycle_begin(index, "C");
  for (unsigned i = 0; i < OSLAB_PHYS_INVENTORY_PAGES; ++i)
    live[i] = 0;
  unsigned n = 0, clean = 0, restore = 0;
  int unique = 1, reserved = 1, reuse = 0;
  uint64_t pa = 0, chosen = 0;
  int32_t last = -5;
  while (n <= OSLAB_PHYS_INVENTORY_PAGES) {
    last = oslab_page_alloc(&pa);
    event(0, last, last == 0 ? pa : 0);
    if (last)
      break;
    if (pa < OSLAB_PHYS_START || pa >= OSLAB_PHYS_END || (pa & 4095))
      reserved = 0;
    else if (live[(pa - OSLAB_PHYS_START) / 4096])
      unique = 0;
    if (!retain(pa))
      break;
    held[n++] = pa;
  }
  int exhausted = last == -12 && n == OSLAB_PHYS_INVENTORY_PAGES;
  if (exhausted) {
    unsigned middle = n / 2;
    chosen = held[middle];
    int32_t status = oslab_page_free(chosen);
    event(1, status, chosen);
    if (!status) {
      live[(chosen - OSLAB_PHYS_START) / 4096] = 0;
      held[middle] = 0;
      status = oslab_page_alloc(&pa);
      event(0, status, status == 0 ? pa : 0);
      int same = status == 0 && pa == chosen;
      if (status == 0 && retain(pa))
        held[middle] = pa;
      uint64_t extra = 0;
      status = oslab_page_alloc(&extra);
      event(0, status, status == 0 ? extra : 0);
      reuse = same && status == -12;
      if (status == 0 && retain(extra))
        held[n++] = extra;
    }
  }
  oslab_judge_text("[物理页] 开始归还首轮实际取得的自有物理页。\n");
  for (unsigned i = 0; i < n; ++i)
    if (held[i]) {
      int32_t status = oslab_page_free(held[i]);
      if (!status)
        ++clean;
      else
        oslab_judge_fact("physical.cleanup_error", held[i]);
      held[i] = 0;
    }
  /* 完成后再真实申请全库存并全部归还，验证清理没有泄漏；不读取free_count。 */
  oslab_judge_text("[物理页] 开始复测：重新申请完整库存至NO_PAGE，再全部归还。\n");
  for (unsigned i = 0; i < OSLAB_PHYS_INVENTORY_PAGES; ++i)
    live[i] = 0;
  int32_t restored_terminal = -5;
  while (restore <= OSLAB_PHYS_INVENTORY_PAGES) {
    uint64_t actual = 0;
    restored_terminal = oslab_page_alloc(&actual);
    if (restored_terminal)
      break;
    if (!retain(actual))
      break;
    held[restore++] = actual;
  }
  unsigned restored_free = 0;
  for (unsigned i = 0; i < restore; ++i)
    if (oslab_page_free(held[i]) == 0)
      ++restored_free;
  int recovered = restore == OSLAB_PHYS_INVENTORY_PAGES &&
                  restored_terminal == -12 && restored_free == restore;
  oslab_phys_cycle_finish(n, clean, restore, restored_free, recovered, unique,
                          reserved, exhausted, reuse, last == -38);
}
void oslab_phys_course_run_c(void) {
  for (unsigned index = 0; index < 4; ++index)
    run_c(index);
}
void oslab_phys_course_run_rust(void) {
  for (unsigned index = 0; index < 4; ++index)
    oslab_phys_case_run_rust(index);
}
void oslab_judge_lab_4_group_physical_pages_testcase(void) {
  oslab_phys_course_run_c();
  oslab_phys_course_run_rust();
}
/* 单个测试用例入口也自行准备完整库存与恢复，不依赖此前测试用例留下的fixture。 */
#define PHYSICAL_CASE(slug, index)                                             \
  void oslab_judge_lab_4_case_##slug##_testcase(void) {                        \
    run_c(index);                                                              \
    oslab_phys_case_run_rust(index);                                           \
  }
PHYSICAL_CASE(phys_unique, 0)
PHYSICAL_CASE(phys_exhaustion, 1)
PHYSICAL_CASE(phys_reuse, 2)
PHYSICAL_CASE(phys_reservations, 3)
