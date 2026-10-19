/* 实验十二公开S编排。每个测试用例只调用正常任务/空间/页/DMA服务；用户结果页由
 * 课程自己的U程序填写，内核仅执行普通copy，不要求任何测试监控结构。 */
#include "direct.h"
#include "graphics_inputs.h"
#define POOL OSLAB_JUDGE_POOL_PAGES
static uint64_t held[POOL + 1];
static int unimplemented, ack_error;
extern int64_t oslab_course_input_copy(const char *, void *, size_t);
static uint8_t elf[1024 * 1024];
static const char *ids[] = {"graphics.frame.invalid-format",
                            "graphics.frame.short-length",
                            "graphics.frame.long-length",
                            "graphics.frame.zero-width",
                            "graphics.frame.zero-height",
                            "graphics.frame.width-over-max",
                            "graphics.frame.height-over-max",
                            "graphics.frame.unmapped-range",
                            "graphics.frame.solid-copy",
                            "graphics.frame.checkerboard",
                            "graphics.frame.minimum",
                            "graphics.frame.maximum-border",
                            "graphics.input.empty",
                            "graphics.input.keyboard-a-press-release",
                            "graphics.input.overflow-recover",
                            "graphics.dma.alignment-translation-oom",
                            "graphics.dma.device-completion-reuse",
                            "graphics.mgba.rom-load-display-input"};
static const char *names[] = {0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0};
void graphics_step(const char *s) {
  oslab_judge_text("[图形] ");
  oslab_judge_text(s);
  oslab_judge_text("\n");
}
int graphics_check(const char *id, const char *label, int64_t expected,
                   int64_t actual) {
  if (actual == -38)
    unimplemented = 1;
  return oslab_judge_check_i64(id, label, expected, actual);
}
void graphics_begin(unsigned n) {
  unimplemented = 0;
  ack_error = 0;
  const char *group = n < 8    ? "frame-boundaries"
                      : n < 15 ? "graphics-workloads"
                      : n < 17 ? "dma"
                               : "mgba";
  oslab_judge_case_begin(12, group, ids[n], names[n], "default", "main");
}
void graphics_end(void) {
  graphics_check("transport.acks", oslab_judge_label("transport.acks"), oslab_judge_expected("transport.acks"), ack_error);
  if (unimplemented)
    oslab_judge_case_incomplete("UNIMPLEMENTED",
                                "正常图形或任务API返回-ENOSYS");
  else
    oslab_judge_case_end();
}
unsigned graphics_hold(void) {
  unsigned n = 0;
  uint64_t pa = 0;
  while (n <= POOL && oslab_page_alloc(&pa) == 0)
    held[n++] = pa;
  return n;
}
void graphics_restore(unsigned n) {
  while (n)
    (void)oslab_page_free(held[--n]);
}
uint64_t graphics_capacity(void) {
  unsigned n = graphics_hold();
  graphics_restore(n);
  return n;
}
void graphics_ack(uint8_t expected) {
  /* 此RX只确认公共运行刺激完成，不代替U态input_read的真实键盘队列。 */
  int32_t value;
  while ((value = oslab_uart_try_get()) < 0)
    __asm__ volatile("nop");
  graphics_check(expected == 'C' ? "capture.ack" : "input.ack",
                 "公共刺激固定确认字节", expected, value);
}
void graphics_capture(const char *pattern, unsigned w, unsigned h) {
  oslab_judge_capture(pattern, w, h);
  /* 多次截图的确认不重复产生check_id，由最后读取值统一检验。 */
  int32_t value;
  while ((value = oslab_uart_try_get()) < 0)
    __asm__ volatile("nop");
  if (value != 'C')
    ack_error = 1;
}
static void key(unsigned down, unsigned pairs) {
  oslab_judge_input_key(30, down, pairs);
  int32_t value;
  while ((value = oslab_uart_try_get()) < 0)
    __asm__ volatile("nop");
  if (value != 'K')
    ack_error = 1;
}
int graphics_create(struct graphics_task *task, unsigned mode) {
  *task = (struct graphics_task){0};
  int64_t size = oslab_course_input_copy(
      "lab12-graphics/graphics-workloads/inputs/images/direct.elf", elf,
      sizeof(elf));
  if (size <= 0)
    return (int)size;
  char number[3] = {0};
  if (mode >= 10) {
    number[0] = '1';
    number[1] = '0' + mode - 10;
  } else
    number[0] = '0' + mode;
  struct graphics_argument args[] = {
      {(const uint8_t *)"graphics", 8},
      {(const uint8_t *)number, mode >= 10 ? 2 : 1}};
  int rc = oslab_task_create_args(elf, size, 2, args, &task->id);
  if (rc)
    return rc;
  task->result = GRAPHICS_RESULT_DIRECT;
  return oslab_task_address_space(task->id, &task->space);
}
int graphics_read(struct graphics_task *t, struct graphics_result *r) {
  int64_t rc = oslab_space_copy_in(t->space, r, t->result, sizeof(*r));
  return rc == (int64_t)sizeof(*r) ? 0 : (int)rc;
}
int graphics_command(struct graphics_task *t, uint64_t value) {
  int64_t rc = oslab_space_copy_out(
      t->space, t->result + offsetof(struct graphics_result, command), &value,
      8);
  return rc == 8 ? 0 : (int)rc;
}
void graphics_join(struct graphics_task *t) {
  int32_t status = -1;
  uint32_t reason = 0;
  graphics_check("task.join", oslab_judge_label("task.join"), oslab_judge_expected("task.join"), oslab_task_join(t->id, &status, &reason));
  graphics_check("task.status", oslab_judge_label("task.status"), oslab_judge_expected("task.status"), status);
  graphics_check("task.reason", oslab_judge_label("task.reason"), oslab_judge_expected("task.reason"), reason);
}
void graphics_display(unsigned n) {
  graphics_begin(n);
  graphics_step("保存普通页容量，启动真实显示服务；每个测试用例新建用户进程");
  uint64_t capacity = graphics_capacity();
  if (!graphics_check("display.start", oslab_judge_label("display.start"), oslab_judge_expected("display.start"), oslab_display_start())) {
    graphics_end();
    return;
  }
  struct graphics_task task;
  struct graphics_result result = {0};
  unsigned mode = n < 8 ? n + 10 : n - 8;
  if (graphics_check("task.create", oslab_judge_label("task.create"), oslab_judge_expected("task.create"), graphics_create(&task, mode))) {
    graphics_check("task.run", oslab_judge_label("task.run"), oslab_judge_expected("task.run"), oslab_task_run());
    graphics_check("result.copy", oslab_judge_label("result.copy"), 0, graphics_read(&task, &result));
    graphics_check("submit.return", oslab_judge_label("submit.return"), n < 8 ? -1 : 0, result.returned);
    graphics_check("submit.errno", oslab_judge_label("submit.errno"), n < 8 ? (n == 7 ? 14 : 22) : 0, result.error);
    graphics_check("user.complete", oslab_judge_label("user.complete"), oslab_judge_expected("user.complete"), result.phase);
    if (n == 8)
      graphics_check("source.red", oslab_judge_label("source.red"), oslab_judge_expected("source.red"), result.unchanged);
    if (n >= 8) {
      graphics_step("实际显示已提交，公共运行层读取完整屏幕像素");
      static const char *patterns[] = {"solid-blue", "checkerboard-8", "purple",
                                       "edge-border"};
      graphics_capture(patterns[n - 8],
                       n == 10   ? 16
                       : n == 11 ? 1280
                                 : 64,
                       n == 10   ? 16
                       : n == 11 ? 720
                                 : 64);
    }
    graphics_join(&task);
  }
  graphics_check("display.stop", oslab_judge_label("display.stop"), oslab_judge_expected("display.stop"), oslab_display_stop());
  graphics_check("pages.restored", oslab_judge_label("pages.restored"), capacity, graphics_capacity());
  graphics_end();
}
static int read_event(const struct graphics_result *r, unsigned n,
                      unsigned type, unsigned code, int value, unsigned source,
                      unsigned flags) {
  const uint8_t *p = (const uint8_t *)&r->data[2 * n];
  unsigned t = p[0] | p[1] << 8, c = p[2] | p[3] << 8;
  int v = (int)((uint32_t)p[4] | (uint32_t)p[5] << 8 | (uint32_t)p[6] << 16 |
                (uint32_t)p[7] << 24);
  unsigned s = p[8] | p[9] << 8, f = p[10] | p[11] << 8;
  return t == type && c == code && v == value && s == source && f == flags;
}
static uint32_t sequence(const struct graphics_result *r, unsigned n) {
  return (uint32_t)(r->data[2 * n + 1] >> 32);
}
static int pair(const struct graphics_result *r) {
  return r->count == 4 && read_event(r, 0, 1, 30, 1, 1, 0) &&
         read_event(r, 1, 0, 0, 0, 1, 0) && read_event(r, 2, 1, 30, 0, 1, 0) &&
         read_event(r, 3, 0, 0, 0, 1, 0) &&
         (uint32_t)(sequence(r, 1) - sequence(r, 0)) == 1 &&
         (uint32_t)(sequence(r, 2) - sequence(r, 1)) == 1 &&
         (uint32_t)(sequence(r, 3) - sequence(r, 2)) == 1;
}
static int until(struct graphics_task *t, struct graphics_result *r,
                 unsigned phase) {
  while (1) {
    int rc = oslab_task_run_once();
    if (rc)
      return rc;
    rc = graphics_read(t, r);
    if (rc)
      return rc;
    if (r->phase >= phase)
      return 0;
  }
}
static void input_case(unsigned n) {
  graphics_begin(n);
  graphics_step("创建独立用户输入负载，键盘事件只从公共QMP输入设备产生");
  uint64_t capacity = graphics_capacity();
  struct graphics_task task, peer;
  struct graphics_result r = {0}, other = {0};
  unsigned mode = n == 12 ? 4 : n == 13 ? 5 : 6;
  if (!graphics_check("task.create", oslab_judge_label("task.create"), oslab_judge_expected("task.create"), graphics_create(&task, mode))) {
    graphics_end();
    return;
  }
  if (n == 12) {
    if (!graphics_check("peer.create", oslab_judge_label("peer.create"), oslab_judge_expected("peer.create"), graphics_create(&peer, 7))) {
      graphics_end();
      return;
    }
    graphics_step(
        "输入任务持续空读；等待另一个真实任务完成32轮sleep，不注入键盘");
    graphics_check("peer.run", oslab_judge_label("peer.run"), oslab_judge_expected("peer.run"), until(&peer, &other, 2));
    graphics_check("result.copy", oslab_judge_label("result.copy"), 0, graphics_read(&task, &r));
    graphics_check("empty.waiting", oslab_judge_label("empty.waiting"), oslab_judge_expected("empty.waiting"), r.phase);
    graphics_check("empty.polled", oslab_judge_label("empty.polled"), oslab_judge_expected("empty.polled"), r.calls > 0);
    graphics_check("empty.return", oslab_judge_label("empty.return"), oslab_judge_expected("empty.return"), r.returned);
    graphics_check("empty.untouched", oslab_judge_label("empty.untouched"), oslab_judge_expected("empty.untouched"), r.unchanged);
    graphics_check("peer.progress", oslab_judge_label("peer.progress"), oslab_judge_expected("peer.progress"), other.calls);
    graphics_check("input.finish", oslab_judge_label("input.finish"), oslab_judge_expected("input.finish"), graphics_command(&task, 1));
    graphics_check("task.run", oslab_judge_label("task.run"), oslab_judge_expected("task.run"), oslab_task_run());
    int32_t status = -1;
    uint32_t reason = 0;
    graphics_check("peer.join", oslab_judge_label("peer.join"), oslab_judge_expected("peer.join"), oslab_task_join(peer.id, &status, &reason));
    graphics_check("peer.status", oslab_judge_label("peer.status"), oslab_judge_expected("peer.status"), status);
    graphics_check("peer.reason", oslab_judge_label("peer.reason"), oslab_judge_expected("peer.reason"), reason);
  } else if (n == 13) {
    key(1, 1);
    graphics_check("task.run", oslab_judge_label("task.run"), oslab_judge_expected("task.run"), oslab_task_run());
    graphics_check("result.copy", oslab_judge_label("result.copy"), 0, graphics_read(&task, &r));
    graphics_check("key.records", oslab_judge_label("key.records"), oslab_judge_expected("key.records"), r.count);
    graphics_check("key.fields", oslab_judge_label("key.fields"), oslab_judge_expected("key.fields"), pair(&r));
  } else {
    graphics_step("先发送17对真实A按下释放，再由用户逐条读取FIFO溢出标记");
    oslab_judge_input_key(30, 1, 17);
    graphics_check("overflow.run", oslab_judge_label("overflow.run"), oslab_judge_expected("overflow.run"), until(&task, &r, 2));
    /* QMP按键和真实U轮询并行：及时归还设备描述符，但capacity1不能消费
     * 两条组成的完整更新，故68条真实事件会溢出64条软件FIFO。 */
    int32_t ack;
    while ((ack = oslab_uart_try_get()) < 0)
      __asm__ volatile("nop");
    if (ack != 'K')
      ack_error = 1;
    unsigned marker = 0, fields = 0, ordered = 1;
    uint32_t last = 0;
    for (unsigned i = 0; i < r.count; ++i) {
      const uint8_t *p = (const uint8_t *)&r.data[2 * i];
      if (p[0] == 255 && p[1] == 255 && p[2] == 1 && p[3] == 0) {
        ++marker;
        int value = (int)(r.data[2 * i] >> 32);
        fields = read_event(&r, i, 65535, 1, value, 0, 1) && value > 0;
      }
      if (i && (int32_t)(sequence(&r, i) - last) <= 0)
        ordered = 0;
      last = sequence(&r, i);
    }
    graphics_check("overflow.marker", oslab_judge_label("overflow.marker"), oslab_judge_expected("overflow.marker"), marker);
    graphics_check("overflow.fields", oslab_judge_label("overflow.fields"), oslab_judge_expected("overflow.fields"), fields);
    graphics_check("overflow.sequence", oslab_judge_label("overflow.sequence"), oslab_judge_expected("overflow.sequence"), ordered);
    key(1, 1);
    graphics_check("input.finish", oslab_judge_label("input.finish"), oslab_judge_expected("input.finish"), graphics_command(&task, 1));
    graphics_check("task.run", oslab_judge_label("task.run"), oslab_judge_expected("task.run"), oslab_task_run());
    graphics_check("result.copy", oslab_judge_label("result.copy"), 0, graphics_read(&task, &r));
    /* 可能保留旧burst最后一个release+SYN；只允许这一对且不得充作新press。 */
    if (r.count == 6 && read_event(&r, 0, 1, 30, 0, 1, 0) &&
        read_event(&r, 1, 0, 0, 0, 1, 0)) {
      for (unsigned i = 0; i < 8; ++i) {
        r.data[i] = r.data[i + 4];
      }
      r.count = 4;
    }
    graphics_check("recovery.records", oslab_judge_label("recovery.records"), oslab_judge_expected("recovery.records"), r.count);
    graphics_check("recovery.fields", oslab_judge_label("recovery.fields"), oslab_judge_expected("recovery.fields"), pair(&r));
    graphics_check("recovery.after", oslab_judge_label("recovery.after"), oslab_judge_expected("recovery.after"), (int32_t)(sequence(&r, 0) - last) > 0);
  }
  graphics_join(&task);
  graphics_check("pages.restored", oslab_judge_label("pages.restored"), capacity, graphics_capacity());
  graphics_end();
}
extern int32_t oslab_minifs_mount(const uint8_t *, uint64_t);
extern int32_t oslab_minifs_unmount(void);
static uint8_t mgba_filesystem[GRAPHICS_MGBA_FIXTURE_BYTES];
static void mgba_case(void) {
  graphics_begin(17);
  graphics_step(
      "同一mGBA真实ROM进程依次观察蓝、A按下红、A释放蓝，最后正常有限运行退出");
  uint64_t capacity = graphics_capacity();
  if (!graphics_check("display.start", oslab_judge_label("display.start"), oslab_judge_expected("display.start"), oslab_display_start())) {
    graphics_end();
    return;
  }
  int64_t filesystem_bytes = oslab_course_input_copy("lab12-graphics/graphics-workloads/inputs/mgba-course.img", mgba_filesystem, sizeof mgba_filesystem);
  graphics_check("rom.input.bytes", oslab_judge_label("rom.input.bytes"), sizeof mgba_filesystem, filesystem_bytes);
  int mounted = filesystem_bytes == sizeof mgba_filesystem && graphics_check("rom.fs.mount", oslab_judge_label("rom.fs.mount"), oslab_judge_expected("rom.fs.mount"), oslab_minifs_mount(mgba_filesystem, filesystem_bytes));
  if (!mounted) {
    graphics_check("display.stop", oslab_judge_label("display.stop"), oslab_judge_expected("display.stop"), oslab_display_stop());
    oslab_judge_case_incomplete("FAIL", "原创ROM文件系统准备失败");
    return;
  }
  int64_t size = oslab_course_input_copy(
      "lab12-graphics/graphics-workloads/inputs/mgba/mgba.elf", elf,
      sizeof(elf));
  struct graphics_task task = {0};
  struct graphics_result r = {0};
  struct graphics_argument args[] = {{(const uint8_t *)"mgba", 4},
                                     {(const uint8_t *)"course-test.gba", 15},
                                     {(const uint8_t *)"--frames", 8},
                                     {(const uint8_t *)"50", 2}};
  if (graphics_check("task.create", oslab_judge_label("task.create"), oslab_judge_expected("task.create"), oslab_task_create_args(elf, size, 4, args, &task.id))) {
    task.result = GRAPHICS_RESULT_MGBA;
    graphics_check("task.space", oslab_judge_label("task.space"), oslab_judge_expected("task.space"), oslab_task_address_space(task.id, &task.space));
    for (unsigned phase = 0; phase < 3; ++phase) {
      if (phase)
        key(phase == 1, 0);
      unsigned target = phase * 16 + 16;
      while (r.calls < target) {
        if (oslab_task_run_once() != 0)
          break;
        if (graphics_read(&task, &r) != 0)
          break;
      }
      const char *calls[] = {"rom.frames.blue", "rom.frames.red",
                             "rom.frames.released"};
      const char *returns[] = {"submit.blue", "submit.red", "submit.released"};
      graphics_check(calls[phase], "真实mGBA完成当前阶段帧提交", target,
                     r.calls);
      graphics_check(returns[phase], "当前阶段真实display_submit成功", 0,
                     r.returned);
      graphics_capture(phase == 1 ? "solid-red" : "solid-blue", 240, 160);
    }
    graphics_check("task.run", oslab_judge_label("task.run"), oslab_judge_expected("task.run"), oslab_task_run());
    graphics_check("result.copy", oslab_judge_label("result.copy"), 0, graphics_read(&task, &r));
    graphics_check("rom.frames.total", oslab_judge_label("rom.frames.total"), oslab_judge_expected("rom.frames.total"), r.calls);
    graphics_join(&task);
  }
  graphics_check("display.stop", oslab_judge_label("display.stop"), oslab_judge_expected("display.stop"), oslab_display_stop());
  graphics_check("rom.fs.unmount", oslab_judge_label("rom.fs.unmount"), oslab_judge_expected("rom.fs.unmount"), oslab_minifs_unmount());
  graphics_check("pages.restored", oslab_judge_label("pages.restored"), capacity, graphics_capacity());
  graphics_end();
}

void oslab_judge_lab_12_case_graphics_frame_invalid_format_testcase(void) {
  graphics_display(0);
}

void oslab_judge_lab_12_case_graphics_frame_short_length_testcase(void) {
  graphics_display(1);
}

void oslab_judge_lab_12_case_graphics_frame_long_length_testcase(void) {
  graphics_display(2);
}

void oslab_judge_lab_12_case_graphics_frame_zero_width_testcase(void) {
  graphics_display(3);
}

void oslab_judge_lab_12_case_graphics_frame_zero_height_testcase(void) {
  graphics_display(4);
}

void oslab_judge_lab_12_case_graphics_frame_width_over_max_testcase(void) {
  graphics_display(5);
}

void oslab_judge_lab_12_case_graphics_frame_height_over_max_testcase(void) {
  graphics_display(6);
}

void oslab_judge_lab_12_case_graphics_frame_unmapped_range_testcase(void) {
  graphics_display(7);
}

void oslab_judge_lab_12_case_graphics_frame_solid_copy_testcase(void) {
  graphics_display(8);
}

void oslab_judge_lab_12_case_graphics_frame_checkerboard_testcase(void) {
  graphics_display(9);
}

void oslab_judge_lab_12_case_graphics_frame_minimum_testcase(void) {
  graphics_display(10);
}

void oslab_judge_lab_12_case_graphics_frame_maximum_border_testcase(void) {
  graphics_display(11);
}

void oslab_judge_lab_12_case_graphics_input_empty_testcase(void) {
  input_case(12);
}

void oslab_judge_lab_12_case_graphics_input_keyboard_a_press_release_testcase(
    void) {
  input_case(13);
}

void oslab_judge_lab_12_case_graphics_input_overflow_recover_testcase(void) {
  input_case(14);
}

void oslab_judge_lab_12_case_graphics_dma_alignment_translation_oom_testcase(
    void) {
  graphics_dma_alignment();
}

void oslab_judge_lab_12_case_graphics_dma_device_completion_reuse_testcase(
    void) {
  graphics_dma_device();
}

void oslab_judge_lab_12_case_graphics_mgba_rom_load_display_input_testcase(
    void) {
  mgba_case();
}

void oslab_judge_lab_12_group_frame_boundaries_testcase(void) {
  oslab_judge_lab_12_case_graphics_frame_invalid_format_testcase();
  oslab_judge_lab_12_case_graphics_frame_short_length_testcase();
  oslab_judge_lab_12_case_graphics_frame_long_length_testcase();
  oslab_judge_lab_12_case_graphics_frame_zero_width_testcase();
  oslab_judge_lab_12_case_graphics_frame_zero_height_testcase();
  oslab_judge_lab_12_case_graphics_frame_width_over_max_testcase();
  oslab_judge_lab_12_case_graphics_frame_height_over_max_testcase();
  oslab_judge_lab_12_case_graphics_frame_unmapped_range_testcase();
}

void oslab_judge_lab_12_group_graphics_workloads_testcase(void) {
  oslab_judge_lab_12_case_graphics_frame_solid_copy_testcase();
  oslab_judge_lab_12_case_graphics_frame_checkerboard_testcase();
  oslab_judge_lab_12_case_graphics_frame_minimum_testcase();
  oslab_judge_lab_12_case_graphics_frame_maximum_border_testcase();
  oslab_judge_lab_12_case_graphics_input_empty_testcase();
  oslab_judge_lab_12_case_graphics_input_keyboard_a_press_release_testcase();
  oslab_judge_lab_12_case_graphics_input_overflow_recover_testcase();
}

void oslab_judge_lab_12_group_dma_testcase(void) {
  oslab_judge_lab_12_case_graphics_dma_alignment_translation_oom_testcase();
  oslab_judge_lab_12_case_graphics_dma_device_completion_reuse_testcase();
}

void oslab_judge_lab_12_group_mgba_testcase(void) {
  oslab_judge_lab_12_case_graphics_mgba_rom_load_display_input_testcase();
}

void oslab_judge_lab_12_testcase(void) {
  oslab_judge_text("[实验十二课程] 开始18个测试用例：DMA→帧边界→图形负载→mGBA；图形设备须已初始化\n");
  oslab_judge_lab_12_group_dma_testcase();
  oslab_judge_lab_12_group_frame_boundaries_testcase();
  oslab_judge_lab_12_group_graphics_workloads_testcase();
  oslab_judge_lab_12_group_mgba_testcase();
  oslab_judge_text("[实验十二课程] 各组已经返回，后续运行由内核决定\n");
}
