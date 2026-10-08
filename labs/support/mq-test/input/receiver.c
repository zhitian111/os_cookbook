#include "common.h"
#include "oslab/mq.h"
#include "oslab/syscall.h"

/* Static zero fill makes the record's unused bytes deterministic for checks. */
static struct oslab_mq_record record;

/*
 * Receiver role: argv is <decimal queue ID>. MR-WAIT is emitted immediately
 * before the potentially blocking receive; an adapter must observe the task
 * blocked before it sends if this is a wait/wakeup case (the queue starts empty
 * for that scenario). One successful return must be one ordinary A or B record
 * with a real sender ID and clean completion fields. MR:<tag> is emitted only
 * after validation. For two receivers, require each record to be returned once,
 * without assigning a particular waiter first.
 */
__attribute__((noreturn)) void oslab_user_main(uint64_t argc, char **argv) {
  uint64_t id;
  if (argc != 2 || !mq_test_decimal(argv[1], &id))
    mq_test_fail();
  mq_test_mark("MR-WAIT\n");
  if (oslab_sys_mq_recv(id, &record) != 0 ||
      record.kind != OSLAB_MQ_RECORD_KIND_ORDINARY ||
      record.payload_length != 1 || record.source_task_id == 0 ||
      (record.payload[0] != 'A' && record.payload[0] != 'B') ||
      record.completion_status != 0 || record.completion_reason != 0 ||
      record.reserved_zero != 0)
    mq_test_fail();
  char mark[] = "MR:?\n";
  mark[3] = (char)record.payload[0];
  mq_test_mark(mark);
  oslab_sys_exit(0);
}
