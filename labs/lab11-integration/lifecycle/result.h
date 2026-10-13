/* 课程用户程序自己的普通数据；S端仅通过正常copy API读写，学生不填此结构。 */
#ifndef OSLAB_LIFECYCLE_RESULT_H
#define OSLAB_LIFECYCLE_RESULT_H
#include <stdint.h>
struct lifecycle_record {
  uint32_t kind, length;
  uint64_t source;
  int32_t status;
  uint32_t reason;
  uint64_t reserved;
  uint8_t payload[64];
};
struct lifecycle_result {
  uint64_t phase, command, cycle;
  int64_t queue, child, operation;
  uint64_t replacement, continued;
  struct lifecycle_record records[2];
  /* 取消观察独立保存read结果，不覆盖旧队列错误或替代队列ID。 */
  int64_t input_return;
  uint64_t input_byte;
};
_Static_assert(sizeof(struct lifecycle_result) == 272, "课程数据布局");
#endif
