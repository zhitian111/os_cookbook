#include "../../common/result.h"
#include "oslab/app.h"
#include <stdint.h>
extern void app_abi_anchor(void);
/* 真正的应用ABI：错误返回、参数复制、子任务exit和完整MQ记录均来自系统调用。 */
int main(int argc, char **argv) {
  app_abi_anchor();
  app_begin();
  app_fact(argc);
  app_fact(argv && argv[0] && !argv[1]);
  int64_t queue = oslab_sys_mq_create();
  app_fact(queue);
  if (queue <= 0)
    return 1;
  app_fact(oslab_sys_write(3, "x", 1));
  app_fact(oslab_sys_spawn("app-abi-not-installed",
                           sizeof("app-abi-not-installed") - 1, 0, 1, queue));
  struct oslab_spawn_arg args[2] = {{(uint64_t)(uintptr_t)"alpha", 5, 0},
                                    {(uint64_t)(uintptr_t)"two words", 9, 0}};
  app_fact(oslab_sys_spawn("app-abi-c-child", sizeof("app-abi-c-child") - 1,
                           args, 0, queue));
  uint8_t unused = 0;
  app_fact(oslab_sys_file_read("app-abi-not-installed",
                               sizeof("app-abi-not-installed") - 1, &unused,
                               1));
  static const char wait[] = "[实验十/C] 父任务准备启动子任务并等待完成。\n";
  app_fact(oslab_sys_write(1, wait, sizeof(wait) - 1) == sizeof(wait) - 1);
  int64_t child = oslab_sys_spawn(
      "app-abi-c-child", sizeof("app-abi-c-child") - 1, args, 3, queue);
  app_fact(child);
  if (child <= 0)
    return 2;
  struct oslab_mq_record rec;
  oslab_memset(&rec, 0, sizeof(rec));
  app_fact(oslab_sys_mq_recv(queue, &rec));
  app_fact(rec.kind);
  app_fact(rec.source_task_id == (uint64_t)child);
  app_fact(rec.completion_status);
  app_fact(rec.completion_reason);
  app_fact(rec.payload_length);
  app_fact(rec.reserved_zero);
  int zero = 1;
  for (unsigned i = 0; i < 64; i++)
    if (rec.payload[i])
      zero = 0;
  app_fact(zero);
  app_fact(oslab_sys_mq_destroy(queue));
  static const char done[] = "[实验十/C] 父任务收到完成记录，正常退出。\n";
  app_fact(oslab_sys_write(1, done, sizeof(done) - 1) == sizeof(done) - 1);
  app_complete();
  return 0;
}
