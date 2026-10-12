#include "../../common/result.h"
#include "oslab/app.h"
#include <stdint.h>
/* 每次只运行argv指定的一个测试用例。选择是课程普通函数的参数，不读宿主过滤条件。 */
volatile uint64_t spawn_data_anchor = 1;
static void log_step(const char *text) {
  (void)oslab_sys_write(1, text, oslab_strlen(text));
}
static int64_t launch(uint64_t queue) {
  static const char a[] = "alpha", b[] = "two words", c[] = "";
  struct oslab_spawn_arg args[3] = {{(uint64_t)(uintptr_t)a, 5, 0},
                                    {(uint64_t)(uintptr_t)b, 9, 0},
                                    {(uint64_t)(uintptr_t)c, 0, 0}};
  return oslab_sys_spawn("spawn-c-child", sizeof("spawn-c-child") - 1, args, 4,
                         queue);
}
static void decimal(uint64_t n, char out[21]) {
  char tmp[20];
  unsigned used = 0;
  do {
    tmp[used++] = (char)('0' + n % 10);
    n /= 10;
  } while (n);
  for (unsigned i = 0; i < used; i++)
    out[i] = tmp[used - i - 1];
  out[used] = 0;
}
static int ordinary(uint64_t q, struct oslab_mq_message *message) {
  struct oslab_mq_record rec;
  oslab_memset(&rec, 0, sizeof(rec));
  int64_t sent = oslab_sys_mq_send(q, message);
  app_fact(sent);
  /* 发送失败时队列可能仍为空；立即返回，让S态驱动读取这次实际错误。 */
  if (sent != 0) {
    log_step("[实验十/C] 普通哨兵发送失败，结束用户步骤并返回实际检查结果。\n");
    return 0;
  }
  app_fact(oslab_sys_mq_recv(q, &rec));
  app_fact(rec.kind == 1 && rec.payload_length == 1 && rec.payload[0] == 'n');
  return 1;
}
static void completion(uint64_t q, uint64_t child) {
  struct oslab_mq_record rec;
  oslab_memset(&rec, 0, sizeof(rec));
  app_fact(oslab_sys_mq_recv(q, &rec));
  app_fact(rec.kind);
  app_fact(rec.source_task_id == child);
  app_fact(rec.completion_status);
  app_fact(rec.completion_reason);
  app_fact(rec.payload_length);
  app_fact(rec.reserved_zero);
  int zero = 1;
  for (unsigned i = 0; i < 64; i++)
    if (rec.payload[i])
      zero = 0;
  app_fact(zero);
}
int main(int argc, char **argv) {
  app_begin();
  app_fact(argc);
  app_fact(spawn_data_anchor == 1 && argv && argv[0] && argv[1] && !argv[2]);
  if (argc != 2 || !argv || !argv[1])
    return 1;
  unsigned which = (unsigned)(argv[1][0] - '0');
  if (which >= 6)
    return 2;
  log_step("[实验十/C] 创建两条普通队列，开始当前测试用例的前台启动操作。\n");
  int64_t q = oslab_sys_mq_create(), spare = oslab_sys_mq_create();
  app_fact(q);
  app_fact(spare);
  app_fact(q != spare);
  if (q <= 0 || spare <= 0)
    return 3;
  struct oslab_mq_message msg;
  oslab_memset(&msg, 0, sizeof(msg));
  msg.payload_length = 1;
  msg.payload[0] = 'n';
  if (which == 2) {
    log_step("[实验十/C] 非空队列应拒绝启动，并保留原来的普通消息。\n");
    app_fact(oslab_sys_mq_send(q, &msg));
    app_fact(launch(q));
    struct oslab_mq_record rec;
    oslab_memset(&rec, 0, sizeof(rec));
    app_fact(oslab_sys_mq_recv(q, &rec));
    app_fact(rec.kind == 1 && rec.payload_length == 1 && rec.payload[0] == 'n');
  }
  int64_t child;
  if (which == 1) {
    log_step("[实验十/C] 子任务尝试使用父任务拥有的备用队列，应返回EPERM。\n");
    char text[21];
    decimal(spare, text);
    struct oslab_spawn_arg arg = {(uint64_t)(uintptr_t)text, oslab_strlen(text),
                                  0};
    child = oslab_sys_spawn("spawn-c-owner", sizeof("spawn-c-owner") - 1, &arg,
                            2, q);
  } else
    child = launch(q);
  app_fact(child);
  if (child <= 0)
    return 4;
  if (which == 3 || which == 5) {
    log_step(
        "[实验十/C] 前台关联存在时，同队列和另一空队列都不能再启动子任务。\n");
    app_fact(launch(q));
    app_fact(launch(spare));
  }
  if (which == 4 || which == 5) {
    log_step("[实验十/C] 完成槽已预约，普通发送必须返回EBUSY。\n");
    app_fact(oslab_sys_mq_send(q, &msg));
  }
  log_step(
      "[实验十/C] "
      "等待子任务退出，逐字段检查96字节完成记录，再发送哨兵确认恰好一次。\n");
  completion(q, child);
  if (!ordinary(q, &msg))
    return 6;
  if (which == 1 && !ordinary(spare, &msg))
    return 6;
  if (which == 5) {
    log_step(
        "[实验十/C] 复用同一队列再启动，必须得到另一任务ID及新的完成记录。\n");
    int64_t next = launch(q);
    app_fact(next);
    app_fact(next != child);
    if (next <= 0)
      return 5;
    completion(q, next);
    if (!ordinary(q, &msg))
      return 6;
  }
  app_fact(oslab_sys_mq_destroy(spare));
  app_fact(oslab_sys_mq_destroy(q));
  log_step("[实验十/C] 本测试用例的用户步骤结束；返回S后核对实测值与资源回收。\n");
  app_complete();
  return 0;
}
