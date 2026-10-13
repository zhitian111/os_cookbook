/* 课程shell输入自己的用户态结果，不是内核监控结构。
 * 仅记录本程序实际调用的普通spawn和MQ返回值，供正常空间copy_in读取。 */
#ifndef OSLAB_COURSE_SHELL_RESULT_H
#define OSLAB_COURSE_SHELL_RESULT_H
#include <stdint.h>
#define SHELL_EVENTS 32
struct shell_event {
  uint64_t kind; /* 1=spawn，2=mq_recv。按真实返回顺序追加。 */
  int64_t returned;
  uint64_t queue;
  uint64_t name_length;
  char name[32];
  unsigned char message[96];
};
struct shell_result {
  uint64_t entered, completed, count;
  int64_t status;
  struct shell_event events[SHELL_EVENTS];
};
#endif
