#include "common.h"
#include "oslab/mq.h"
#include "oslab/syscall.h"

/* Static zero fill supplies zero reserved and unused payload bytes. */
static struct oslab_mq_message message;

/*
 * Sender role: argv is <decimal queue ID> <A|B>. The adapter owns and creates
 * the empty queue before launching senders. Each instance enqueues one ordinary
 * one-byte record; MS-SENT means send returned success. In a two-sender run,
 * compare FIFO receive order with observed successful enqueue commit order,
 * not process launch order. Bad input or send failure exits 1 without the mark.
 */
__attribute__((noreturn)) void oslab_user_main(uint64_t argc, char **argv) {
  uint64_t id;
  if (argc != 3 || !mq_test_decimal(argv[1], &id) ||
      !argv[2] || (argv[2][0] != 'A' && argv[2][0] != 'B') || argv[2][1])
    mq_test_fail();
  message.payload_length = 1;
  message.payload[0] = (uint8_t)argv[2][0];
  if (oslab_sys_mq_send(id, &message) != 0)
    mq_test_fail();
  mq_test_mark("MS-SENT\n");
  oslab_sys_exit(0);
}
