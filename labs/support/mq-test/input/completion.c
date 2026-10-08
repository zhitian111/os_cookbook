#include "common.h"
#include "oslab/mq.h"
#include "oslab/syscall.h"

/* Static receive storage is zero-filled before the controlled event arrives. */
static struct oslab_mq_record record;

/*
 * Completion receiver: argv is <queue ID> <expected task ID> <exit status>.
 * A controlled task/reservation hook publishes the event; ordinary user code
 * cannot forge a completion record. The reserved queue has no ordinary
 * user-supplied record; the kernel publishes the controlled event. CE-WAIT marks
 * intent before recv, not proof of blocking. Whether recv blocks or the event is
 * already ready, validate the source, normal-exit reason, status, empty payload,
 * and all reserved/payload bytes. CE-GOT therefore confirms delivery of the
 * expected completion record, not merely a successful return from recv.
 */
__attribute__((noreturn)) void oslab_user_main(uint64_t argc, char **argv) {
  uint64_t id, task, status;
  if (argc != 4 || !mq_test_decimal(argv[1], &id) ||
      !mq_test_decimal(argv[2], &task) || task == 0 ||
      !mq_test_decimal(argv[3], &status) || status > 255)
    mq_test_fail();
  mq_test_mark("CE-WAIT\n");
  if (oslab_sys_mq_recv(id, &record) != 0 ||
      !oslab_mq_is_completion(&record) ||
      record.source_task_id != task ||
      record.completion_status != (int32_t)status ||
      record.completion_reason != OSLAB_MQ_COMPLETION_REASON_NORMAL_EXIT ||
      record.payload_length != 0 || record.reserved_zero != 0)
    mq_test_fail();
  for (unsigned i = 0; i < OSLAB_MQ_PAYLOAD_BYTES; ++i)
    if (record.payload[i] != 0)
      mq_test_fail();
  mq_test_mark("CE-GOT\n");
  oslab_sys_exit(0);
}
