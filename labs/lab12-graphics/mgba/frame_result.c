/* 课程自身用户包装器：真实提交成功后写自己的普通结果页并yield。
 * mGBA仍执行正式ROM和正常API；这里没有内核/GPU私有对象或调度器观察。 */
#include "../graphics-workloads/result.h"
#include <oslab/syscall.h>
#include <stdint.h>
volatile struct graphics_result oslab_graphics_result;
extern int __real_oslab_graphics_display_submit(const uint8_t *, uint64_t,
                                                uint32_t, uint32_t, uint32_t);
int __wrap_oslab_graphics_display_submit(const uint8_t *p, uint64_t n,
                                         uint32_t w, uint32_t h, uint32_t f) {
  int rc = __real_oslab_graphics_display_submit(p, n, w, h, f);
  oslab_graphics_result.returned = rc;
  ++oslab_graphics_result.calls;
  oslab_graphics_result.phase = rc == 0 ? 1 : 2;
  oslab_sys_yield();
  return rc;
}
