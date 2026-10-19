/* 每个进程只执行argv指定的课程负载，所有设备操作走正式用户ABI。
 * 一个case独立创建进程与结果页，不继承此前测试用例返回值或输入记录。 */
#define OSLAB_ENABLE_GRAPHICS_V1 1
#include "result.h"
#include <oslab/graphics.h>
#include <oslab/syscall.h>
volatile struct graphics_result oslab_graphics_result;
static uint8_t frame[1280u * 720u * 4u];
static const char signature[] __attribute__((used)) = "OSLab普通图形用户负载";
static void fill(unsigned kind, unsigned w, unsigned h) {
  for (unsigned y = 0; y < h; ++y)
    for (unsigned x = 0; x < w; ++x) {
      unsigned r = 0, g = 0, b = 255;
      if (kind == 1)
        r = g = b = ((x / 8 + y / 8) & 1) ? 255 : 0;
      if (kind == 2) {
        r = b = 128;
        g = 0;
      }
      if (kind == 3) {
        if (!y) {
          r = 255;
          g = b = 0;
        } else if (y == h - 1) {
          r = g = 0;
          b = 255;
        } else if (!x) {
          r = b = 0;
          g = 255;
        } else if (x == w - 1)
          r = g = b = 255;
        else {
          r = 16;
          g = 32;
          b = 48;
        }
      }
      unsigned at = (y * w + x) * 4;
      frame[at] = b;
      frame[at + 1] = g;
      frame[at + 2] = r;
      frame[at + 3] = 255;
    }
}
static int display(unsigned mode) {
  unsigned w = mode == 2 ? 1 : mode == 3 ? 1280 : 64;
  unsigned h = mode == 2 ? 1 : mode == 3 ? 720 : 64;
  fill(mode, w, h);
  const uint8_t *pointer = frame;
  uint64_t length = (uint64_t)w * h * 4;
  unsigned format = 1;
  if (mode >= 10) {
    w = h = 64;
    length = 16384;
    switch (mode - 10) {
    case 0:
      format = 2;
      break;
    case 1:
      --length;
      break;
    case 2:
      ++length;
      break;
    case 3:
      w = 0;
      h = 1;
      length = 0;
      break;
    case 4:
      w = 1;
      h = 0;
      length = 0;
      break;
    case 5:
      w = 1281;
      h = 1;
      length = 5124;
      break;
    case 6:
      w = 1;
      h = 721;
      length = 2884;
      break;
    case 7:
      w = h = 1;
      length = 4;
      pointer = (void *)0x3fffff0000ULL;
      break;
    }
  }
  oslab_graphics_result.returned =
      oslab_graphics_display_submit(pointer, length, w, h, format);
  oslab_graphics_result.error = oslab_graphics_errno;
  if (mode == 8) {
    oslab_graphics_result.phase = 1;
    while (!oslab_graphics_result.command)
      oslab_sys_yield();
    oslab_graphics_result.returned =
        oslab_graphics_display_submit(pointer, length, w, h, format);
    oslab_graphics_result.error = oslab_graphics_errno;
    mode = 0;
  }
  if (mode == 0) {
    /* 返回后立即改写同一原始缓冲；真实scanout必须继续保持蓝色。 */
    for (unsigned i = 0; i < 16384; i += 4) {
      frame[i] = 0;
      frame[i + 1] = 0;
      frame[i + 2] = 255;
      frame[i + 3] = 255;
    }
    oslab_graphics_result.unchanged = 1;
    for (unsigned i = 0; i < 16384; i += 4)
      if (frame[i] || frame[i + 1] || frame[i + 2] != 255 ||
          frame[i + 3] != 255)
        oslab_graphics_result.unchanged = 0;
  }
  oslab_graphics_result.phase = 2;
  return 0;
}
static int input(unsigned mode) {
  struct oslab_graphics_event events[16];
  for (unsigned i = 0; i < sizeof(events); ++i)
    ((uint8_t *)events)[i] = 0xa5;
  oslab_graphics_result.unchanged = 1;
  oslab_graphics_result.phase = 1;
  if (mode == 7) {
    /* 同启动另一个真实任务。进度来自32次正常sleep返回，不能由S代填。 */
    struct oslab_sys_timespec delay = {0, 1000000};
    for (unsigned i = 0; i < 32; ++i) {
      int64_t rc = oslab_sys_sleep(&delay, 0);
      if (rc) {
        oslab_graphics_result.returned = rc;
        return 1;
      }
      ++oslab_graphics_result.calls;
    }
    oslab_graphics_result.phase = 2;
    return 0;
  }
  for (;;) {
    int64_t n = oslab_graphics_input_read(events, mode == 6 ? 1 : 16, 0);
    oslab_graphics_result.returned = n;
    ++oslab_graphics_result.calls;
    if (n < 0 || n > 16)
      return 2;
    if (mode == 4) {
      if (n)
        oslab_graphics_result.unchanged = 0;
      for (unsigned i = 0; i < sizeof(events); ++i)
        if (((uint8_t *)events)[i] != 0xa5)
          oslab_graphics_result.unchanged = 0;
      if (oslab_graphics_result.command)
        break;
      continue;
    }
    for (int64_t i = 0; i < n; ++i) {
      uint64_t at = oslab_graphics_result.count;
      if (at >= 128)
        return 3;
      /* 完整保留16字节 ABI记录，宿主S通过普通copy读取课程自有结果。 */
      const uint64_t *p = (const uint64_t *)&events[i];
      oslab_graphics_result.data[2 * at] = p[0];
      oslab_graphics_result.data[2 * at + 1] = p[1];
      oslab_graphics_result.count = at + 1;
      if (events[i].type == 0 && events[i].code == 0 && events[i].value == 0)
        ++oslab_graphics_result.completed;
      if (mode == 6 && events[i].type == 65535 && events[i].code == 1) {
        oslab_graphics_result.phase = 2;
        /* 等S读走这一批真实记录，再接收一个新按下/释放，不把旧尾巴充作新输入。
         */
        while (!oslab_graphics_result.command)
          oslab_sys_yield();
        oslab_graphics_result.count = 0;
        oslab_graphics_result.completed = 0;
        mode = 5;
      }
    }
    if (mode == 5 && oslab_graphics_result.completed >= 2 && n == 0)
      break;
  }
  oslab_graphics_result.phase = 3;
  return 0;
}
int main(int argc, char **argv) {
  if (argc != 2)
    return 9;
  unsigned mode = 0;
  for (const char *p = argv[1]; *p; ++p)
    mode = mode * 10 + (unsigned)(*p - '0');
  return mode >= 4 && mode <= 7 ? input(mode) : display(mode);
}
