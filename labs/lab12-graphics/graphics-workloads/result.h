#ifndef OSLAB_GRAPHICS_RESULT_H
#define OSLAB_GRAPHICS_RESULT_H
#include <stdint.h>
/* 课程用户程序自己的普通数据，不是内核监控结构。command由其S调用者写入，
 * 仅决定课程负载何时结束轮询；events来自真实input_read返回缓冲。 */
struct graphics_result {
  int64_t returned, error;
  uint64_t phase, command, calls, unchanged, count, completed;
  uint64_t data[320];
};
#endif
