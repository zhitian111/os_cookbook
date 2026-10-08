/* MQ公开课程driver：真实bootstrap队列/输入ELF/无参task创建/完成绑定。
 * 所有角色通过真实U四调用自断言；没有宿主控制；精确CPU边界只作维护覆盖审查。 */
#include "../course-resources/course-resources.h"
#include "../judge/protocol.h"
#include "actor-layout.h"
#include <oslab/core_services.h>
#include <oslab/framework.h>
extern const char *oslab_judge_core_services_block_reason(void);
extern void oslab_judge_core_services_stop(const char *reason);
static const char *const ids[] = {"mq.fifo",
                                  "mq.capacity",
                                  "mq.competing-receivers",
                                  "mq.bad-pointer",
                                  "mq.delete-waiters",
                                  "mq.owner-exit",
                                  "mq.completion-reservation",
                                  "mq.completion-cancel"};
static const char *const names[] = {0,
                                    0,
                                    0,
                                    0,
                                    0,
                                    0,
                                    0,
                                    0};
static void put64(uint8_t *p, uint64_t value) {
  for (unsigned j = 0; j < 8; ++j)
    p[j] = (uint8_t)(value >> (8 * j));
}
static int32_t create_actor(unsigned index, unsigned role, uint64_t bootstrap,
                            int rust, uint8_t *elf, uint64_t *out) {
  const char *path = rust ? MQ_INPUT_PREFIX "/rust/actor-rust.elf"
                          : MQ_INPUT_PREFIX "/c/actor-c.elf";
  int64_t n = oslab_course_input_copy(path, elf, 1048576);
  uint64_t offset = rust ? RUST_ACTOR_INPUT_OFFSET : C_ACTOR_INPUT_OFFSET;
  if (n <= 0 || offset + 64 > (uint64_t)n) {
    oslab_judge_text("[OSLAB JUDGE] 课程ELF输入或公开数据区范围不符\n");
    return -1;
  }
  put64(elf + offset + 8, index);
  put64(elf + offset + 16, role);
  put64(elf + offset + 24, bootstrap);
  int32_t result = oslab_task_create(elf, (uint64_t)n, out);
  oslab_judge_fact("created_role", role);
  oslab_judge_fact("created_id", *out);
  oslab_judge_fact("create_return", (uint64_t)(int64_t)result);
  return result;
}
/* 同一个case实现被普通组入口和语言变体入口复用，宿主过滤不改变选择。
 * 用户角色自断言完整消息、错误原子性和生命周期，S端验证真实join结果。
 * 精确CPU pending-recv等架构事实属于维护验证，不由WAIT日志冒充证明。 */
static void run_queue(unsigned index, int rust) {
  oslab_judge_case_begin(MQ_LAB, MQ_GROUP, ids[index - 1], names[index - 1],
                         rust ? "Rust" : "C", "main");
  const char *blocked = oslab_judge_core_services_block_reason();
  if (blocked) {
    oslab_judge_case_incomplete("PREREQUISITE", blocked);
    return;
  }
  oslab_judge_text(
      "[MQ课程] 创建真实bootstrap、owner、放行与回执队列，均占公开16槽\n");
  uint64_t bootstrap = 0, gate = 0, ack = 0, q = 0, tasks[4] = {0};
  unsigned peers = (index == 1 || index == 3 || index == 5) ? 3
                   : (index == 4 || index == 6)             ? 2
                                                            : 1;
  unsigned queue_count = 0, created = 0, sent = 0, joined = 0, exit_matches = 0,
           normal_exits = 0;
  uint8_t *elf = oslab_heap_alloc(1048576, 16);
  const char *incomplete = 0, *detail = 0;
  int32_t result = 0;
  if (!elf) {
    incomplete = "INVALID";
    detail = "课程提供堆无法复制角色ELF";
    goto cleanup;
  }
  result = oslab_mq_create(0, &bootstrap);
  if (result == -38) {
    incomplete = "UNIMPLEMENTED";
    detail = "正常mq_create实际返回 -38";
    goto cleanup;
  }
  if (result != 0 || !bootstrap)
    goto preparation_failed;
  ++queue_count;
  result = create_actor(index, 0, bootstrap, rust, elf, &tasks[0]);
  if (result != 0 || !tasks[0])
    goto preparation_failed;
  ++created;
  result = oslab_mq_create(tasks[0], &q);
  if (result != 0 || !q)
    goto preparation_failed;
  ++queue_count;
  result = oslab_mq_create(0, &gate);
  if (result != 0 || !gate)
    goto preparation_failed;
  ++queue_count;
  result = oslab_mq_create(0, &ack);
  if (result != 0 || !ack)
    goto preparation_failed;
  ++queue_count;
  for (unsigned role = 1; role <= peers; ++role) {
    result = create_actor(index, role, bootstrap, rust, elf, &tasks[role]);
    if (result != 0 || !tasks[role])
      goto preparation_failed;
    ++created;
  }
  if (index == 7 || index == 8) {
    result = oslab_task_bind_completion(tasks[0], q, tasks[1]);
    oslab_judge_signed_fact("completion_bind_return", result);
    if (result != 0)
      goto preparation_failed;
  }
  {
    /* 完整真实qid和任务ID经正常S send提交，全部角色无参数启动。
     * 发送者0只是正常内核IPC，不能改变U来源为当前任务的规定。 */
    struct oslab_mq_message message = {0};
    message.payload_length = 64;
    const uint64_t values[8] = {q,        gate,     ack,      tasks[0],
                                tasks[1], tasks[2], tasks[3], 0};
    for (unsigned i = 0; i < 8; ++i)
      put64(message.payload + i * 8, values[i]);
    for (unsigned role = 0; role <= peers; ++role) {
      result = oslab_mq_send(0, bootstrap, &message);
      if (result != 0)
        goto preparation_failed;
      ++sent;
    }
  }
  oslab_judge_text("[MQ课程] 运行真实U并发角色；等待全部正常终止与安全回收\n");
  for (unsigned role = 0; role <= peers; ++role) {
    int32_t status = -999;
    uint32_t reason = 99;
    result = oslab_task_join(tasks[role], &status, &reason);
    int32_t expected = role == 1 && (index == 7 || index == 8) ? 23 : 0;
    oslab_judge_fact("joined_role", role);
    oslab_judge_fact("joined_task", tasks[role]);
    oslab_judge_signed_fact("join_return", result);
    oslab_judge_signed_fact("actual_exit_status", status);
    oslab_judge_signed_fact("expected_exit_status", expected);
    oslab_judge_fact("actual_exit_reason", reason);
    if (result == 0)
      ++joined;
    if (result == 0 && status == expected)
      ++exit_matches;
    if (result == 0 && reason == 1)
      ++normal_exits;
  }
  goto cleanup;
preparation_failed:
  oslab_judge_signed_fact("preparation_error", result);
  if (result == -38) {
    incomplete = "UNIMPLEMENTED";
    detail = "MQ正常准备接口实际返回 -38";
  }
  /* 已创建任务没有完成bootstrap时不能用join冒险阻塞，更不能伪造回收。
   * 当前正常API只保证终止后的join；准备失败残留如实输出FAIL。 */
cleanup:
  oslab_judge_check_u64("prepare.queues", oslab_judge_label("prepare.queues"), oslab_judge_expected("prepare.queues"), queue_count);
  oslab_judge_check_u64("prepare.tasks", oslab_judge_label("prepare.tasks"), peers + 1, created);
  oslab_judge_check_u64("bootstrap.sent", oslab_judge_label("bootstrap.sent"), peers + 1, sent);
  oslab_judge_check_u64("tasks.joined", oslab_judge_label("tasks.joined"), peers + 1, joined);
  oslab_judge_check_u64("tasks.exit_matches", oslab_judge_label("tasks.exit_matches"), peers + 1, exit_matches);
  oslab_judge_check_u64("tasks.normal_exits", oslab_judge_label("tasks.normal_exits"), peers + 1, normal_exits);
  unsigned cleaned = 0;
  if (bootstrap && oslab_mq_destroy(0, bootstrap) == 0)
    ++cleaned;
  if (gate && oslab_mq_destroy(0, gate) == 0)
    ++cleaned;
  if (ack && oslab_mq_destroy(0, ack) == 0)
    ++cleaned;
  /* 部分准备失败时用已有正常owner API取消自己的队列；不会释放任务私有页。 */
  int32_t owner_cleanup = q ? oslab_mq_destroy(tasks[0], q) : -1;
  oslab_judge_check_i64("cleanup.owner_queue", oslab_judge_label("cleanup.owner_queue"), oslab_judge_expected("cleanup.owner_queue"), owner_cleanup);
  oslab_judge_check_u64("cleanup.queues", oslab_judge_label("cleanup.queues"), oslab_judge_expected("cleanup.queues"), cleaned);
  oslab_judge_check_u64("cleanup.tasks", oslab_judge_label("cleanup.tasks"), oslab_judge_expected("cleanup.tasks"), created - joined);
  if (created != joined)
    oslab_judge_text(
        "[MQ课程] 准备或join失败，仍有未回收程序；不伪造普通清理完成\n");
  unsigned owned_aux = (bootstrap != 0) + (gate != 0) + (ack != 0);
  if (created != joined || cleaned != owned_aux ||
      (q && owner_cleanup != 0 && owner_cleanup != -OSLAB_EIDRM))
    oslab_judge_core_services_stop(
        "上一个测试用例仍持有未回收任务或队列，后续测试用例缺少干净前置");
  oslab_heap_free(elf);
  if (incomplete)
    oslab_judge_case_incomplete(incomplete, detail);
  else
    oslab_judge_case_end();
}
