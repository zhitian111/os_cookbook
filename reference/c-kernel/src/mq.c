/** @file
 * @brief 一条队列里有两种先后顺序。records 保存发来的消息，waiters 记下等消息的任务号。
 * 发送唤醒一个人，删除则要唤醒所有人。
 */

#include "services.h"

#define SLOTS OSLAB_MQ_QUEUE_SLOTS

#define RECORDS OSLAB_MQ_RECORDS_PER_QUEUE

struct queue {
    uint32_t generation;
    bool active, bound, completed; /**< 槽已占用、已预约、通知已入队。 */
    uint64_t owner, child;
    struct oslab_mq_record records[RECORDS];
    size_t head, count, waiting; /**< 队首下标、记录数、等待人数。 */
    uint64_t waiters[TASK_CAPACITY];
};

static struct queue queues[SLOTS];

static uint64_t queue_id(size_t i) {
    return (uint64_t)queues[i].generation << 32 | i;
}

/** @brief 先看编码，再看这个槽是不是还属于原来的队列。槽号越界和代次过期的返回值不同。 */
static int live(uint64_t id, size_t *slot) {
    uint32_t i = (uint32_t)id, generation = (uint32_t)(id >> 32);
    if (i >= SLOTS || !generation || generation > OSLAB_MQ_QUEUE_GENERATION_MAX)
        return -OSLAB_EINVAL;
    if (!queues[i].active || queues[i].generation != generation)
        return -OSLAB_EIDRM;
    *slot = i;
    return 0;
}

/** @brief 从 0 号槽找起。代次用完以后跳过这个槽，避免旧 ID 再次生效。 */
static int create(uint64_t owner, uint64_t *out) {
    for (size_t i = 0; i < SLOTS; i++) {
        struct queue *q = &queues[i];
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

/** @brief 先让旧 ID 失效，再唤醒所有等待者。他们重查队列时会得到 -EIDRM。 */
static int destroy(uint64_t owner, uint64_t id) {
    size_t i;
    int rc = live(id, &i);
    if (rc)
        return rc;
    struct queue *q = &queues[i];
    if (q->owner != owner)
        return -OSLAB_EPERM;
    uint64_t waiters[TASK_CAPACITY];
    size_t n = q->waiting;
    /* 要清空槽内的等待表，先复制还要唤醒的人。 */
    memcpy(waiters, q->waiters, n * sizeof(*waiters));
    bool bound = q->bound;
    uint64_t child = q->child;
    q->active = false;
    q->count = q->head = q->waiting = 0;
    q->bound = q->completed = false;
    for (size_t j = 0; j < n; j++)
        task_wake(waiters[j]);
    if (bound)
        services_completion_cancelled(owner, child);
    return 0;
}

/** @brief 退出者可能是甲队列的主人，又在等乙队列。删掉甲，在乙中只撤去自己的等待。 */
void mq_task_exit(uint64_t owner) {
    for (size_t i = 0; i < SLOTS; i++) {
        struct queue *q = &queues[i];
        for (size_t j = 0; j < q->waiting;) {
            if (q->waiters[j] != owner) {
                j++;
                continue;
            }
            memmove(q->waiters + j, q->waiters + j + 1, (--q->waiting - j) * sizeof(uint64_t));
        }
        /* 只有主人退出才删除队列。 */
        if (q->active && q->owner == owner)
            (void)destroy(owner, queue_id(i));
    }
}

/** @brief 只有自己名下的空队列才能留给子任务。同一父任务上次的通知也必须已经领走。 */
int mq_validate_completion(uint64_t owner, uint64_t id) {
    size_t i;
    int rc = live(id, &i);
    if (rc)
        return rc;
    struct queue *q = &queues[i];
    if (q->owner != owner)
        return -OSLAB_EPERM;
    if (q->count || q->bound)
        return -OSLAB_EBUSY;
    for (size_t j = 0; j < SLOTS; j++)
        if (queues[j].bound && queues[j].owner == owner)
            return -OSLAB_EBUSY;
    return 0;
}

/** @brief 内核可以直接关联一个已建的孩子。spawn 则在装好程序以后、孩子入队以前走到这里。 */
int mq_reserve_completion(uint64_t owner, uint64_t id, uint64_t child) {
    int rc = mq_validate_completion(owner, id);
    if (rc)
        return rc;
    for (size_t j = 0; j < SLOTS; j++)
        /* 同一个孩子只向一个队列报告退出。 */
        if (queues[j].bound && queues[j].child == child)
            return -OSLAB_EBUSY;
    size_t i;
    if (live(id, &i))
        kernel_fail("完成队列在事务内失效");
    queues[i].bound = true;
    queues[i].completed = false;
    queues[i].child = child;
    return 0;
}

/** @brief 子任务交回前台时，父任务可能已经退出或取消了通知，这时返回 0。 */
uint64_t mq_foreground_parent(uint64_t child) {
    for (size_t i = 0; i < SLOTS; i++)
        if (queues[i].bound && queues[i].child == child)
            return queues[i].owner;
    return 0;
}

/** @brief 把完整记录放到队尾，再请调度器唤醒一名接收者。队满时两件事都不做。 */
static int publish(size_t i, const struct oslab_mq_record *record) {
    struct queue *q = &queues[i];
    if (q->count == RECORDS)
        return -OSLAB_EAGAIN;
    q->records[(q->head + q->count) % RECORDS] = *record;
    q->count++;
    /* 这里只取走等待者的编号。记录还在，等真正收取成功才出队。 */
    if (q->waiting) {
        uint64_t waiter = q->waiters[0];
        memmove(q->waiters, q->waiters + 1, --q->waiting * sizeof(uint64_t));
        task_wake(waiter);
    }
    return 0;
}

/** @brief 把退出结果抄进队列。父任务来收的时候，孩子的任务槽可能早已另有用途。 */
void mq_complete_task(uint64_t child, int32_t status, uint32_t reason) {
    for (size_t i = 0; i < SLOTS; i++) {
        struct queue *q = &queues[i];
        if (!q->bound || q->child != child || q->completed)
            continue;
        if (q->count)
            kernel_fail("完成事件预留队列非空");
        struct oslab_mq_record record = {.kind = OSLAB_MQ_RECORD_KIND_TASK_COMPLETION,
                                         .source_task_id = child,
                                         .completion_status = status,
                                         .completion_reason = reason};
        q->completed = true;
        if (publish(i, &record))
            kernel_fail("完成事件预留容量损坏");
        return;
    }
}

/** @brief 内核提供发送者的任务号。用户只能填写载荷和长度，未用的字节都应为零。 */
static int send(uint64_t source, uint64_t id, const struct oslab_mq_message *message) {
    size_t i;
    int rc = live(id, &i);
    if (rc)
        return rc;
    if (queues[i].bound)
        return -OSLAB_EBUSY;
    if (message->requested_kind || message->payload_length > OSLAB_MQ_PAYLOAD_BYTES)
        return -OSLAB_EINVAL;
    for (size_t j = message->payload_length; j < OSLAB_MQ_PAYLOAD_BYTES; j++)
        if (message->payload[j])
            return -OSLAB_EINVAL;
    struct oslab_mq_record record = {.kind = OSLAB_MQ_RECORD_KIND_ORDINARY,
                                     .payload_length = message->payload_length,
                                     .source_task_id = source};
    memcpy(record.payload, message->payload, sizeof(record.payload));
    return publish(i, &record);
}

/** @brief 空队列上也先检查用户缓冲区。地址有误的请求应当立即返回。 */
static int receive(uint64_t receiver, uint64_t id, uint64_t pointer) {
    size_t i;
    int rc = live(id, &i);
    if (rc)
        return rc;
    rc = user_validate(task_current_space(), pointer, sizeof(struct oslab_mq_record), true);
    if (rc)
        return rc;

    /* 醒来时，可能有人已经取走了消息，也可能队列已被删掉。两种情况都要从头查起。 */
    for (;;) {
        rc = live(id, &i);
        if (rc)
            return rc;
        struct queue *q = &queues[i];
        if (q->count) {
            struct oslab_mq_record *record = &q->records[q->head];
            /* 如果拷贝失败，队首照旧，下一次还可以重试。 */
            rc = user_copy_out(task_current_space(), pointer, record, sizeof(*record));
            if (rc)
                return rc;
            /* 成功交付以后，普通消息才能再次占用这条队列。 */
            if (record->kind == OSLAB_MQ_RECORD_KIND_TASK_COMPLETION)
                q->bound = q->completed = false;
            q->head = (q->head + 1) % RECORDS;
            q->count--;
            return 0;
        }

        /* 单核，陷阱处理期间 SIE 关闭。从登记到阻塞之间没有其他任务能进来发送消息。 */
        bool registered = false;
        for (size_t j = 0; j < q->waiting; j++)
            if (q->waiters[j] == receiver)
                registered = true;
        if (!registered) {
            if (q->waiting == TASK_CAPACITY)
                kernel_fail("队列等待人数超过任务容量");
            q->waiters[q->waiting++] = receiver;
        }
        task_block_queue(id);
    }
}

/** @brief 内核用 0 表示自己。创建失败时把有效输出清零。 */
int32_t oslab_mq_create(uint64_t owner, uint64_t *out) {
    if (!out)
        return -OSLAB_EINVAL;
    *out = 0;
    if (owner && !task_live(owner))
        return -OSLAB_EINVAL;
    return create(owner, out);
}

int32_t oslab_mq_destroy(uint64_t owner, uint64_t id) {
    if (owner && !task_live(owner))
        return -OSLAB_EINVAL;
    return destroy(owner, id);
}

int32_t oslab_mq_send(uint64_t source, uint64_t id, const struct oslab_mq_message *message) {
    if (!message || (source && !task_live(source)))
        return -OSLAB_EINVAL;
    return send(source, id, message);
}

/** @brief 用户程序只能用自己的身份收发消息。a7 是调用号，a0、a1 给出队列和用户地址。 */
int64_t mq_syscall(struct trap_frame *f) {
    uint64_t owner = task_current_id(), id = f->x[10], pointer = f->x[11];
    if (!owner)
        return -OSLAB_ENOSYS;
    int rc;
    size_t slot;
    switch (f->x[17]) {
    case OSLAB_SYS_MQ_CREATE:
        rc = create(owner, &id);
        return rc ? rc : (int64_t)id;
    case OSLAB_SYS_MQ_DESTROY:
        return destroy(owner, id);
    case OSLAB_SYS_MQ_RECV:
        return receive(owner, id, pointer);
    case OSLAB_SYS_MQ_SEND: {
        rc = live(id, &slot);
        if (rc)
            return rc;
        /* 已经留给孩子的队列要先报 -EBUSY，即使用户请求所在的页也有问题。 */
        if (queues[slot].bound)
            return -OSLAB_EBUSY;
        struct oslab_mq_message message;
        rc = user_copy_in(task_current_space(), &message, pointer, sizeof(message));
        return rc ? rc : send(owner, id, &message);
    }
    default:
        return -OSLAB_ENOSYS;
    }
}
