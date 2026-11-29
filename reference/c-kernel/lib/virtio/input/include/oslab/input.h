/* SPDX-License-Identifier: MIT */
/** @file
 * @brief 把 Virtio 键盘接到已有的 DMA 回调，按完整更新交付事件。
 */
#ifndef OSLAB_INPUT_H
#define OSLAB_INPUT_H

#include <oslab/virtio_gpu.h>
#include <oslab/virtio_input.h>

/** 用户看到的一条小端记录。仅供 RV64 内核复制到用户缓冲区。 */
struct oslab_input_record {
    uint16_t type, code;
    int32_t value;
    uint16_t source, flags;
    uint32_t sequence;
};

_Static_assert(sizeof(struct oslab_input_record) == 16, "input record size");

/** 用零初始化。pending 中的更新收到 SYN_REPORT 后才进 records。 */
struct oslab_input_events {
    struct oslab_input_record records[64], pending[16];
    size_t head, count, used;
    uint32_t sequence;
    int32_t dropping;
};

/** 设备持有两条队列。初始化后一直保留在原地址，直到成功调用 stop。 */
struct oslab_input {
    struct oslab_vinput device;
    const struct oslab_vgpu_dma_ops *ops;
    void *context;
    struct oslab_vgpu_lease queues[2];
    uint16_t source;
};

/** input 初值全零。键盘取 source=1，启动前会检查对 KEY_A 的支持。
 * 从 oslab_dma_ops 取得与显示驱动相同的 DMA 服务。失败时返回 false。 */
bool oslab_input_start(struct oslab_input *input, volatile uint32_t *registers, uint16_t source);

/** 确认设备停止后归还两条队列。失败时仍须保留实例和占用的页。 */
bool oslab_input_stop(struct oslab_input *input);

/** 最多收取 32 条原始事件。没有输入就返回，不等待下一次按键。 */
size_t oslab_input_poll(struct oslab_input *input, struct oslab_input_events *events);

/** 向队尾送一条原始设备事件。同一次更新的事件须按原顺序连续送入。 */
void oslab_input_push(struct oslab_input_events *events,
                      struct oslab_vinput_event raw, uint16_t source);

/** 复制能装进 out 的完整更新，保留原队列。容量为 1 至 16，按记录数计。 */
size_t oslab_input_peek(const struct oslab_input_events *events,
                        struct oslab_input_record *out, size_t capacity);

/** 成功写入用户空间后，移除上次 peek 返回的记录。期间不能再次轮询或修改队列。
 * 超出队列或试图拆开更新时返回 false，保留原队列。 */
bool oslab_input_commit(struct oslab_input_events *events, size_t count);

#endif
