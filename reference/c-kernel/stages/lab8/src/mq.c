/** @file
 * @brief 管理带代次的消息队列、接收等待和专用退出通知。
 */
/* 代次ID、有限FIFO和完成事件共用队列对象，删除后旧ID不会指向新对象。 */
#include "services.h"
/** @brief 同时存在的队列槽数，取自课程公开消息队列 ABI。 */
#define SLOTS OSLAB_MQ_QUEUE_SLOTS
/** @brief 每个队列可保存的完整记录数，取自公开 ABI 而与消息长度无关。 */
#define RECORDS OSLAB_MQ_RECORDS_PER_QUEUE
/** @brief 固定消息槽，含代次、FIFO、等待者和可选的任务完成绑定。 */
struct queue {
    uint32_t generation; /**< 槽复用的代次，合入 ID 高 32 位以识别失效句柄。 */
    bool active, /**< 槽是否正在持有一个队列。 */
        bound, /**< 此队列是否已专门预留给一次子任务完成事件。 */
        completed; /**< 已经发出过本次绑定的退出记录。 */
    uint64_t owner, /**< 创建队列的任务 ID，0 可表示内核。 */
        child; /**< 完成队列绑定的子任务 ID。 */
    struct oslab_mq_record records[RECORDS]; /**< 固定容量的消息环，保留按提交次序排列的记录。 */
    size_t head, /**< 队首记录的数组下标，按容量回绕。 */
        count, /**< 队列中尚未被接收的记录数。 */
        waiting; /**< 当前登记了多少个等待者。 */
    uint64_t waiters[TASK_CAPACITY]; /**< 依等待先后排列的接收任务 ID。 */
};
/** @brief 内核静态持有的全部队列槽。 */
static struct queue queues[SLOTS];
/**
 * @brief 将队列当前代次放入高 32 位，槽号放入低 32 位。
 * @param i 固定表中目标槽的零基索引。
 * @return 用于检测槽位复用的队列 ID。
 */
static uint64_t queue_id(size_t i) {
    /* 高半字保留代次，低半字直接存槽号；旧代句柄不会误命中新对象。 */
    return (uint64_t)queues[i].generation << 32 | i;
}
/**
 * @brief 检查队列 ID 的格式、代次与当前槽的占用状态，成功后给出槽号。
 * @param id 队列公开 ID，含代次和槽号。
 * @param slot 输出由队列 ID 验证得到的队列槽号。
 * @return 成功返回 0；失败返回负错误码。
 */
static int live(uint64_t id, size_t *slot) {
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    /* generation：槽复用的代次，合入 ID 高 32 位以识别失效句柄。 */
    uint32_t i = (uint32_t)id, generation = (uint32_t)(id >> 32);
    /* 低 32 位须为合法槽号，高 32 位须是可用的非零代次。 */
    if (i >= SLOTS || !generation || generation > OSLAB_MQ_QUEUE_GENERATION_MAX)
        return -OSLAB_EINVAL;
    /* 槽已删除或已经复用，原 ID 即便格式正确也只能返回 EIDRM。 */
    if (!queues[i].active || queues[i].generation != generation)
        return -OSLAB_EIDRM;
    *slot = i;
    return 0;
}
/**
 * @brief 为指定所有者占用一个空槽，推进其代次并返回新队列 ID。
 * @param owner 任务或队列的所有者 ID。
 * @param out 输出包含槽号与代次的公开队列 ID。
 * @return 成功返回 0；失败返回负错误码。
 */
static int create(uint64_t owner, uint64_t *out) {
    /* i 按槽顺序检查队列表；只有一项可以与同一活动队列 ID 匹配。 */
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    for (size_t i = 0; i < SLOTS; i++) {
        /* q：已由槽号取得的内核队列对象。 */
        struct queue *q = &queues[i];
        /* 已占用的槽不能覆盖，代次耗尽的槽不能回绕重用。 */
        if (q->active || q->generation == OSLAB_MQ_QUEUE_GENERATION_MAX)
            continue;
        q->generation++;
        q->active = true;
        q->owner = owner;
        *out = queue_id(i);
        return 0;
    }
    return -OSLAB_ENOSPC;
}
/**
 * @brief 验证删除权限，解除队列绑定并唤醒等待该代队列的任务。
 * @param owner 任务或队列的所有者 ID。
 * @param id 队列公开 ID，含代次和槽号。
 * @return 成功返回 0；失败返回负错误码。
 */
static int destroy(uint64_t owner, uint64_t id) {
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    size_t i;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = live(id, &i);
    /* 上一步未能取得有效对象或完成复制时，返回其错误码并保留队列内容。 */
    if (rc)
        return rc;
    /* q：已由槽号取得的内核队列对象。 */
    struct queue *q = &queues[i];
    /* 删除或预留完成通知需要队列所属任务的身份。 */
    if (q->owner != owner)
        return -OSLAB_EPERM;
    /* 先清对象、移除等待引用，再唤醒；恢复的recv重新检查旧generation。 */
    /* waiters：依等待先后排列的接收任务 ID。 */
    uint64_t waiters[TASK_CAPACITY];
    /* n：删除前保存的等待人数，决定要唤醒哪些任务。 */
    size_t n = q->waiting;
    memcpy(waiters, q->waiters, n * sizeof(*waiters));
    /* bound：删除前保存的完成绑定状态。 */
    bool bound = q->bound;
    /* child：完成队列绑定的子任务 ID。 */
    uint64_t child = q->child;
    q->active = false;
    q->count = q->head = q->waiting = 0;
    q->bound = q->completed = false;
    /* j 遍历当前名单或候选槽；移动等待项时保持其余任务顺序。 */
    /* j：当前等待者、候选队列或消息载荷字节的索引。 */
    for (size_t j = 0; j < n; j++)
        task_wake(waiters[j]);
    /* 已绑定的父子关系被撤销时还须通知前台输入服务。 */
    if (bound)
        services_completion_cancelled(owner, child);
    return 0;
}
/* 从等待者名单中移除退出任务，销毁归其所有的活动队列。 */
void mq_task_exit(uint64_t owner) {
    /* i 按槽顺序检查队列表；只有一项可以与同一活动队列 ID 匹配。 */
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    for (size_t i = 0; i < SLOTS; i++) {
        /* q：已由槽号取得的内核队列对象。 */
        struct queue *q = &queues[i];
        /* j 遍历当前名单或候选槽；移动等待项时保持其余任务顺序。 */
        /* j：当前等待者、候选队列或消息载荷字节的索引。 */
        for (size_t j = 0; j < q->waiting;) {
            /* 等待者并非退出任务时跳过；删除命中项后重查移入当前位置的新项。 */
            if (q->waiters[j] != owner) {
                j++;
                continue;
            }
            memmove(q->waiters + j, q->waiters + j + 1, (--q->waiting - j) * sizeof(uint64_t));
        }
        /* 只销毁退出者持有且仍活动的队列。 */
        if (q->active && q->owner == owner)
            (void)destroy(owner, queue_id(i));
    }
}
/* 检查完成队列是否为空、归指定父任务所有，且没有冲突的已有绑定。 */
int mq_validate_completion(uint64_t owner, uint64_t id) {
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    size_t i;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = live(id, &i);
    /* 上一步未能取得有效对象或完成复制时，返回其错误码并保留队列内容。 */
    if (rc)
        return rc;
    /* q：已由槽号取得的内核队列对象。 */
    struct queue *q = &queues[i];
    /* 删除或预留完成通知需要队列所属任务的身份。 */
    if (q->owner != owner)
        return -OSLAB_EPERM;
    /* 完成通知需要一整个空闲专用队列，不可挤占普通消息。 */
    if (q->count || q->bound)
        return -OSLAB_EBUSY;
    /* j 遍历当前名单或候选槽；移动等待项时保持其余任务顺序。 */
    /* j：当前等待者、候选队列或消息载荷字节的索引。 */
    for (size_t j = 0; j < SLOTS; j++)
        /* 同一个父任务不能同时占用另一条完成绑定。 */
        if (queues[j].bound && queues[j].owner == owner)
            return -OSLAB_EBUSY;
    return 0;
}
/* 绑定父、子任务和专用队列，为一次退出通知预留位置。 */
int mq_reserve_completion(uint64_t owner, uint64_t id, uint64_t child) {
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = mq_validate_completion(owner, id);
    /* 上一步未能取得有效对象或完成复制时，返回其错误码并保留队列内容。 */
    if (rc)
        return rc;
    /* j 遍历当前名单或候选槽；移动等待项时保持其余任务顺序。 */
    /* j：当前等待者、候选队列或消息载荷字节的索引。 */
    for (size_t j = 0; j < SLOTS; j++)
        /* 同一个子任务也不能向多个队列重复发布退出事件。 */
        if (queues[j].bound && queues[j].child == child)
            return -OSLAB_EBUSY;
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    size_t i;
    /* 预留事务内队列不应失效，此时查找失败表示内核内部状态损坏。 */
    if (live(id, &i))
        kernel_fail("完成队列在事务内失效");
    queues[i].bound = true;
    queues[i].completed = false;
    queues[i].child = child;
    return 0;
}
/* 按子任务 ID 查找完成绑定的父任务。 */
uint64_t mq_foreground_parent(uint64_t child) {
    /* i 按槽顺序检查队列表；只有一项可以与同一活动队列 ID 匹配。 */
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    for (size_t i = 0; i < SLOTS; i++)
        /* 找到以该子任务为目标的绑定即可取得前台归属要交还的父任务。 */
        if (queues[i].bound && queues[i].child == child)
            return queues[i].owner;
    return 0;
}
/**
 * @brief 将记录写到环形队尾，唤醒最先登记的等待者。
 * @param i 固定表中目标槽的零基索引。
 * @param record 要追加至 FIFO 的完整内核消息记录。
 * @return 成功为 0，队列满时返回 -EAGAIN。
 */
static int publish(size_t i, const struct oslab_mq_record *record) {
    /* q：已由槽号取得的内核队列对象。 */
    struct queue *q = &queues[i];
    /* 队列满时返回 EAGAIN，保留所有未读记录。 */
    if (q->count == RECORDS)
        return -OSLAB_EAGAIN;
    q->records[(q->head + q->count) % RECORDS] = *record;
    q->count++;
    /* 有等待接收者时，唤醒最早登记的一位来重新检查队首。 */
    if (q->waiting) {
        /* waiter：先登记且将被本次发布唤醒的任务 ID。 */
        uint64_t waiter = q->waiters[0];
        memmove(q->waiters, q->waiters + 1, --q->waiting * sizeof(uint64_t));
        task_wake(waiter);
    }
    return 0;
}
/* 查找子任务专用的完成队列，将退出状态与原因作为一条完成记录发布。 */
void mq_complete_task(uint64_t child, int32_t status, uint32_t reason) {
    /* i 按槽顺序检查队列表；只有一项可以与同一活动队列 ID 匹配。 */
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    for (size_t i = 0; i < SLOTS; i++) {
        /* q：已由槽号取得的内核队列对象。 */
        struct queue *q = &queues[i];
        /* 仅命中仍绑定的子任务且尚未发出过的完成事件才可写入。 */
        if (!q->bound || q->child != child || q->completed)
            continue;
        /* 预留队列此时只能为空，已有记录说明绑定协议被破坏。 */
        if (q->count)
            kernel_fail("完成事件预留队列非空");
        /* record：待投递的子任务完成记录，携带来源、退出状态和原因。 */
        struct oslab_mq_record record = {.kind = OSLAB_MQ_RECORD_KIND_TASK_COMPLETION,
                                         .source_task_id = child,
                                         .completion_status = status,
                                         .completion_reason = reason};
        q->completed = true;
        /* 已提前预留事件容量，发布失败表示队列内部记账错误。 */
        if (publish(i, &record))
            kernel_fail("完成事件预留容量损坏");
        return;
    }
}
/**
 * @brief 检查普通消息格式与目标队列状态，记录真实发送者并按 FIFO 发布。
 * @param source 提供普通消息的任务 ID。
 * @param id 队列公开 ID，含代次和槽号。
 * @param message 待发送的完整消息结构。
 * @return 成功返回 0；失败返回负错误码。
 */
static int send(uint64_t source, uint64_t id, const struct oslab_mq_message *message) {
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    size_t i;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = live(id, &i);
    /* 上一步未能取得有效对象或完成复制时，返回其错误码并保留队列内容。 */
    if (rc)
        return rc;
    /* 专用完成队列不能混入普通消息。 */
    if (queues[i].bound)
        return -OSLAB_EBUSY;
    /* 用户仅可发送普通消息，且有效载荷不得超出 ABI 固定字段。 */
    if (message->requested_kind || message->payload_length > OSLAB_MQ_PAYLOAD_BYTES)
        return -OSLAB_EINVAL;
    /* 从有效载荷末尾起检查填充区，阻止用户在保留字节传输额外数据。 */
    /* j：当前等待者、候选队列或消息载荷字节的索引。 */
    for (size_t j = message->payload_length; j < OSLAB_MQ_PAYLOAD_BYTES; j++)
        /* 有效长度以外必须填零。 */
        if (message->payload[j])
            return -OSLAB_EINVAL;
    /* record：已填写真实来源与有效载荷的普通记录。 */
    struct oslab_mq_record record = {.kind = OSLAB_MQ_RECORD_KIND_ORDINARY,
                                     .payload_length = message->payload_length,
                                     .source_task_id = source};
    memcpy(record.payload, message->payload, sizeof(record.payload));
    return publish(i, &record);
}
/**
 * @brief 先验证用户输出区，再等待队首完整记录；用户复制成功后才消费记录。
 * @param receiver 当前接收任务 ID，用于登记等待与重新唤醒。
 * @param id 队列公开 ID，含代次和槽号。
 * @param pointer 用户态接收完整消息记录的虚拟地址。
 * @return 成功返回 0；失败返回负错误码。
 */
static int receive(uint64_t receiver, uint64_t id, uint64_t pointer) {
    /* i：对应队列的槽号或当前扫描的队列槽。 */
    size_t i;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = live(id, &i);
    /* 上一步未能取得有效对象或完成复制时，返回其错误码并保留队列内容。 */
    if (rc)
        return rc;
    rc = user_validate(task_current_space(), pointer, sizeof(struct oslab_mq_record), true);
    /* 上一步未能取得有效对象或完成复制时，返回其错误码并保留队列内容。 */
    if (rc)
        return rc;
    /* 空队列时登记并阻塞，醒来后按原 ID 重新检查代次和队首。 */
    for (;;) {
        rc = live(id, &i);
        /* 上一步未能取得有效对象或完成复制时，返回其错误码并保留队列内容。 */
        if (rc)
            return rc;
        /* q：已由槽号取得的内核队列对象。 */
        struct queue *q = &queues[i];
        /* 有未读消息时先复制完整队首记录，写回成功后再推进队首。 */
        if (q->count) {
            /* record：队首记录，用户复制成功前仍归队列。 */
            struct oslab_mq_record *record = &q->records[q->head];
            rc = user_copy_out(task_current_space(), pointer, record, sizeof(*record));
            /* 上一步未能取得有效对象或完成复制时，返回其错误码并保留队列内容。 */
            if (rc)
                return rc;
            /* 完整复制成功才消费，坏输出指针不会丢消息或完成关联。 */
            /* 成功交付完成记录时解除专用绑定，恢复队列普通用途。 */
            if (record->kind == OSLAB_MQ_RECORD_KIND_TASK_COMPLETION)
                q->bound = q->completed = false;
            q->head = (q->head + 1) % RECORDS;
            q->count--;
            return 0;
        }
        /* registered：当前接收任务是否已经登记在本队列。 */
        bool registered = false;
        /* j 遍历当前名单或候选槽；移动等待项时保持其余任务顺序。 */
        /* j：当前等待者、候选队列或消息载荷字节的索引。 */
        for (size_t j = 0; j < q->waiting; j++)
            /* 已登记的接收者不应因唤醒重试重复入列。 */
            if (q->waiters[j] == receiver)
                registered = true;
        /* 只为尚未登记的等待者追加一条唤醒记录。 */
        if (!registered) {
            /* 等待者数量应受任务槽数限制，超过容量表示重复登记或状态错误。 */
            if (q->waiting == TASK_CAPACITY)
                kernel_fail("队列等待人数超过任务容量");
            q->waiters[q->waiting++] = receiver;
        }
        /* 单hart且SIE关闭：观察为空、登记等待、切走之间没有发送者插入。 */
        task_block_queue(id);
    }
}
/* 为指定所有者占用一个空槽，推进其代次并返回新队列 ID。 */
int32_t oslab_mq_create(uint64_t owner, uint64_t *out) {
    /* 输出位置有效时才可发布新队列 ID。 */
    if (!out)
        return -OSLAB_EINVAL;
    *out = 0;
    /* 所有者 0 表示内核，其他 ID 必须存在。 */
    if (owner && !task_exists(owner))
        return -OSLAB_EINVAL;
    return create(owner, out);
}
/* 验证删除权限，解除队列绑定并唤醒等待该代队列的任务。 */
int32_t oslab_mq_destroy(uint64_t owner, uint64_t id) {
    return destroy(owner, id);
}
/* 检查普通消息格式与目标队列状态，记录真实发送者并按 FIFO 发布。 */
int32_t oslab_mq_send(uint64_t source, uint64_t id, const struct oslab_mq_message *message) {
    /* 需要完整消息，非零发送者必须是内核已登记的任务。 */
    if (!message || (source && !task_exists(source)))
        return -OSLAB_EINVAL;
    return send(source, id, message);
}
/* 按 a7 处理队列创建、删除、发送与阻塞接收。 */
int64_t mq_syscall(struct trap_frame *f) {
    /* owner：发起此系统调用的任务 ID。 */
    /* id：来自 a0 的队列 ID 或创建成功后返回的新 ID。 */
    /* pointer：a1 提供的用户消息地址或接收缓冲区地址。 */
    uint64_t owner = task_current_id(), id = f->x[10], pointer = f->x[11];
    /* 没有当前用户任务就无法建立本次调用的所有权身份。 */
    if (!owner)
        return -OSLAB_ENOSYS;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc;
    /* slot：对应队列的槽号或当前扫描的队列槽。 */
    size_t slot;
    /* a7 选择具体操作，a0 和 a1 按操作解释为队列 ID 与用户指针。 */
    switch (f->x[17]) {
    /* 课程系统调用：创建消息队列。 */
    case OSLAB_SYS_MQ_CREATE:
        rc = create(owner, &id);
        /* 创建成功返回新队列 ID，发送路径成功才进入消息校验，失败保留错误码。 */
        return rc ? rc : (int64_t)id;
    /* 课程系统调用：删除指定队列。 */
    case OSLAB_SYS_MQ_DESTROY:
        return destroy(owner, id);
    /* 课程系统调用：接收一条消息。 */
    case OSLAB_SYS_MQ_RECV:
        return receive(owner, id, pointer);
    /* 课程系统调用：发送普通消息。 */
    case OSLAB_SYS_MQ_SEND: {
        rc = live(id, &slot);
        /* 上一步未能取得有效对象或完成复制时，返回其错误码并保留队列内容。 */
        if (rc)
            return rc;
        /* 用户数据复制前先拒绝向专用完成队列发送，保留其预留容量。 */
        if (queues[slot].bound)
            return -OSLAB_EBUSY;
        /* message：供内核校验和发布的完整用户消息快照。 */
        struct oslab_mq_message message;
        rc = user_copy_in(task_current_space(), &message, pointer, sizeof(message));
        /* 创建成功返回新队列 ID，发送路径成功才进入消息校验，失败保留错误码。 */
        return rc ? rc : send(owner, id, &message);
    }
    /* 当前操作号不属于此服务，报告 ENOSYS。 */
    default:
        return -OSLAB_ENOSYS;
    }
}
