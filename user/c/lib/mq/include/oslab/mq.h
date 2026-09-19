/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_MQ_H
#define OSLAB_MQ_H

/* The local wire-record ABI interface is the sole source of queue IDs, errno values,
 * record constants, and C structure layout assertions. Add its directory to
 * the include path when compiling user programs. */
#include "oslab_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Raw the message queue ABI returns: nonnegative ID/zero on success, negative OSLAB_E* on
 * failure. No process-global errno or POSIX queue semantics are introduced. */
int64_t oslab_sys_mq_create(void);
int64_t oslab_sys_mq_send(uint64_t queue_id,
                          const struct oslab_mq_message *message);
int64_t oslab_sys_mq_recv(uint64_t queue_id, struct oslab_mq_record *record);
int64_t oslab_sys_mq_destroy(uint64_t queue_id);

/* Call oslab_sys_mq_recv on a dedicated completion queue, then inspect the
 * returned record. This predicate does not consume another record. */
static inline int oslab_mq_is_completion(const struct oslab_mq_record *record) {
  return record != 0 &&
         record->kind == OSLAB_MQ_RECORD_KIND_TASK_COMPLETION;
}

#ifdef __cplusplus
}
#endif

#endif
