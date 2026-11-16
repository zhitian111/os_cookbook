/* SPDX-License-Identifier: MIT */
#ifndef OSLAB_MQ_H
#define OSLAB_MQ_H

#include "oslab_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 创建成功返回正的队列号，其他三个操作成功都返回 0。
 * 发送时队列已满就报错，接收时队列为空就等待。失败时直接返回负错误码。 */
int64_t oslab_sys_mq_create(void);
int64_t oslab_sys_mq_send(uint64_t queue_id,
                          const struct oslab_mq_message *message);
int64_t oslab_sys_mq_recv(uint64_t queue_id, struct oslab_mq_record *record);
int64_t oslab_sys_mq_destroy(uint64_t queue_id);

/* 只检查手中记录的种类，不会再从队列取一条。还要核对来源、退出原因和状态。 */
static inline int oslab_mq_is_completion(const struct oslab_mq_record *record) {
  return record != 0 &&
         record->kind == OSLAB_MQ_RECORD_KIND_TASK_COMPLETION;
}

#ifdef __cplusplus
}
#endif

#endif
