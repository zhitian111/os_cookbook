#ifndef OSLAB_MQ_WORKLOADS_COMMON_H
#define OSLAB_MQ_WORKLOADS_COMMON_H

#include <stdint.h>

/*
 * Shared helpers for the role ELFs. Queue IDs arrive as decimal argv text;
 * the parser accepts digits only and rejects overflow without changing the
 * output on failure. The marker helper writes one short UART-visible line and
 * exits with failure if that write is incomplete. Markers show role progress,
 * not scheduler state: WAIT markers do not prove that recv has blocked.
 */
int mq_test_decimal(const char *text, uint64_t *value);
void mq_test_mark(const char *text);
/* Stop a role with status 1 when an input or queue-record invariant fails. */
void mq_test_fail(void) __attribute__((noreturn));

#endif
