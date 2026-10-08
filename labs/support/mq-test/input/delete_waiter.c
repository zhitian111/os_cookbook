#include "common.h"
#include "oslab/mq.h"
#include "oslab/syscall.h"

/* Static receive storage remains available while recv sleeps in the kernel. */
static struct oslab_mq_record record;

/*
 * Delete-waiter role: argv is <decimal queue ID> for the owner's empty queue.
 * DW-WAIT marks intent immediately before recv; only the adapter can observe
 * that the task really blocked. The owner must then delete the queue. Returning
 * -EIDRM proves deletion woke this receiver and delivered the required recovery
 * result; any normal record or other error is a failure. DW-DELETED follows
 * only that exact outcome, so the marker is a useful UART-visible verdict.
 */
__attribute__((noreturn)) void oslab_user_main(uint64_t argc, char **argv) {
  uint64_t id;
  if (argc != 2 || !mq_test_decimal(argv[1], &id))
    mq_test_fail();
  mq_test_mark("DW-WAIT\n");
  if (oslab_sys_mq_recv(id, &record) != -OSLAB_EIDRM)
    mq_test_fail();
  mq_test_mark("DW-DELETED\n");
  oslab_sys_exit(0);
}
