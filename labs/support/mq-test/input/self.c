#include "oslab/mq.h"
#include "oslab/syscall.h"

/* Zero initialization leaves all reserved bytes and unused payload bytes clear. */
static struct oslab_mq_message message;
static struct oslab_mq_record record;

/*
 * Self-contained ownership path (no argv): create an empty queue, enqueue the
 * ordinary one-byte payload 's', receive and validate that same record, then
 * destroy the queue as its owner. Every failed syscall or field check exits
 * nonzero. The build gate requires this role's syscall set not to include
 * write, so progress is reported by the exit verdict rather than UART markers.
 */
__attribute__((noreturn)) void oslab_user_main(uint64_t argc, char **argv) {
  (void)argc;
  (void)argv;
  int64_t created = oslab_sys_mq_create();
  if (created < 0)
    oslab_sys_exit(1);
  uint64_t id = (uint64_t)created;
  message.payload_length = 1;
  message.payload[0] = 's';
  if (oslab_sys_mq_send(id, &message) != 0 ||
      oslab_sys_mq_recv(id, &record) != 0 ||
      record.kind != OSLAB_MQ_RECORD_KIND_ORDINARY ||
      record.payload_length != 1 || record.payload[0] != 's' ||
      record.source_task_id == 0 || record.completion_status != 0 ||
      record.completion_reason != 0 || record.reserved_zero != 0 ||
      oslab_sys_mq_destroy(id) != 0)
    oslab_sys_exit(2);
  oslab_sys_exit(0);
}
