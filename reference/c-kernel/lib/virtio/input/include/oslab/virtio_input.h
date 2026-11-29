/* SPDX-License-Identifier: MIT */
/* 已提供的 Virtio-MMIO v2 输入设备驱动。学生提供真实内核的设备发现、
 * MMIO 映射和 DMA HAL，驱动负责事件队列与原始 type/code/value 获取。
 * 原始事件到按键状态、字符或课程输入接口的转换由内核上层完成。 */
/** @file
 * @brief Virtio 输入端点的初始化、事件读取和 DMA 接入。
 */
#ifndef OSLAB_VIRTIO_INPUT_H
#define OSLAB_VIRTIO_INPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* CPU 映射和设备 GPA 分开记录；cookie 属于内核适配层，bytes 限定
 * DMA 区间。租约在设备访问期间要固定，停止设备后才能解除固定并释放。 */
/** @brief 一块由 CPU 和输入设备共享的内存及其分配凭据。 */
struct oslab_vinput_lease {
    /** @brief 标识此分配的适配层私有记录。 */
    void *cookie;
    /** @brief CPU 可访问的内核虚拟基址。 */
    void *cpu;
    /** @brief 租约允许访问的实际字节长度。 */
    size_t bytes;
    /** @brief 设备使用的 guest 物理基址。 */
    uint64_t gpa;
};

/* 学生接入的 HAL：管理分配/固定/翻译/释放，并在交给设备前和读取
 * 设备写入后执行 sync_for_device/sync_for_cpu。具体映射和缓存处理由
 * 内核按平台实现，驱动不会绕过 HAL 假定虚拟地址就是物理地址。 */
/** @brief 内核提供的设备页分配、借用、同步与等待操作。 */
struct oslab_vinput_dma_ops {
    /** @brief 通过 context 按 alignment 分配 bytes 字节，成功填入 out。 */
    bool (*allocate)(void *context, size_t bytes, size_t alignment,
                     struct oslab_vinput_lease *out);
    /** @brief 固定 lease 并建立一次设备使用期，成功后需配对 unpin。 */
    bool (*pin)(void *context, struct oslab_vinput_lease *lease);
    /** @brief 结束先前成功开始的设备借用。 */
    void (*unpin)(void *context, struct oslab_vinput_lease *lease);
    /** @brief 检查从 offset 开始的 bytes 字节，成功将设备地址写入 out_gpa。 */
    bool (*gpa)(void *context, const struct oslab_vinput_lease *lease,
                size_t offset, size_t bytes, uint64_t *out_gpa);
    /** @brief 在设备读取前同步指定租约子区间，使 CPU 的写入可见。 */
    void (*sync_for_device)(void *context,
                            const struct oslab_vinput_lease *lease,
                            size_t offset, size_t bytes);
    /** @brief 在 CPU 读取前同步指定租约子区间，使设备的写入可见。 */
    void (*sync_for_cpu)(void *context,
                         const struct oslab_vinput_lease *lease,
                         size_t offset, size_t bytes);
    /** @brief 在设备结束访问后归还 lease，返回是否成功。 */
    bool (*release)(void *context, struct oslab_vinput_lease *lease);
    /* 轮询等待提示，可作短暂停顿；安全调度边界由内核安排。 */
    /** @brief 设备轮询等待期间运行一次平台提示。 */
    void (*yield)(void *context);
};

/** @brief 分离环的 CPU 侧指针和游标，布局由驱动私有实现定义。 */
struct oslab_vinput_queue;

/* 每设备状态保存事件与状态队列租约；队列元数据嵌在 event_queue_state
 * 内，failed 标志禁止继续读取已发现非法完成记录的设备会话。 */
/** @brief 一台输入设备的寄存器、两份队列租约和事件消费状态。 */
struct oslab_vinput {
    /** @brief 指向 32 位 MMIO 窗口的 CPU 指针。 */
    volatile uint32_t *registers;
    /** @brief 启动时复制的 HAL 回调表。 */
    struct oslab_vinput_dma_ops dma;
    /** @brief 与回调表一起传回平台的分配器上下文。 */
    void *dma_context;
    /** @brief 包含事件环和可写事件缓冲的分配。 */
    struct oslab_vinput_lease event_queue_lease;
    /** @brief 为状态队列保留的分配，关闭时一并释放。 */
    struct oslab_vinput_lease status_queue_lease;
    /** @brief 指向本设备内部的事件队列元数据。 */
    struct oslab_vinput_queue *event_queue;
    /** @brief 为私有队列的指针和游标保留八个 64 位槽，大小由实现静态断言验证。 */
    uint64_t event_queue_state[8];
    /** @brief 协商后使用的槽数，为不超过设备上限的二次幂。 */
    uint16_t queue_size;
    /** @brief 相对事件页起点的第一个事件缓冲字节偏移。 */
    uint16_t event_data_offset;
    /** @brief 设备队列已成功启用并可读取。 */
    bool initialized;
    /** @brief 收到非法完成记录后停止消费时为真。 */
    bool failed;
    /** 每条队列的 pin 成功后置位，解除借用时清除。 */
    bool pinned[2];
};

/* Virtio 输入的八字节事件布局，含事件类型、键码和按压/释放等值。
 * 本结构是设备事件，不是已翻译的字符输入。 */
/** @brief 一条设备输入事件，顺序对应线格式的 2、2、4 字节字段。 */
struct oslab_vinput_event {
    /** @brief evdev 事件类别，例如按键或同步。 */
    uint16_t type;
    /** @brief 在类别内标识具体键、轴或同步边界。 */
    uint16_t code;
    /** @brief 有符号设备值，解释方式由 type 与 code 决定。 */
    int32_t value;
};

/** @brief 查询一个已经映射的 Virtio 窗口是否支持指定的 EV_KEY 代码。
 * @param registers 已映射、当前由调用者独占配置访问的寄存器窗口。
 * @param code 键码。课程用 30（KEY_A）区分键盘和 tablet。
 * @return 不是输入设备或不支持该键时返回 false。不会启动或复位队列。
 */
bool oslab_vinput_has_key(volatile uint32_t *registers, uint16_t code);

/** @brief 复位输入设备、协商特性、配置两个队列并发布接收缓冲。
 * @param input 与该设备绑定的输入会话状态。
 * @param registers 已正确映射的 32 位 MMIO 设备窗口。
 * @param dma 该平台提供且在本次会话内有效的 DMA 回调表。
 * @param context 传给 DMA 回调的内核上下文。
 * @return 完成协商并向设备发布事件缓冲时为真。
 * 初始化失败后若 registers 已记入实例，调用 oslab_vinput_shutdown 回收部分建好的队列。
 */
bool oslab_vinput_init(struct oslab_vinput *input,
                       volatile uint32_t *registers,
                       const struct oslab_vinput_dma_ops *dma,
                       void *context);
/* 非阻塞读取一个已完成事件；暂无事件或状态/参数无效时返回 false。
 * 成功后对应缓冲重新加入可用队列，供设备填入后续事件。 */
/** @brief 非阻塞读取并重用一个已完成事件的缓冲。
 * @param input 与该设备绑定的输入会话状态。
 * @param out_event 成功时写入解码后的一个原始事件。
 * @return 读到一条完整有效事件时为真。暂无事件或会话无效时为假。
 */
bool oslab_vinput_next(struct oslab_vinput *input,
                       struct oslab_vinput_event *out_event);
/* 请求复位，并确认 Status 及两个队列的 QueueReady 都归零后回收租约。
 * 超时或回收失败返回 false，此时不能假定 DMA 内存已全部释放。 */
/** @brief 确认设备和队列复位后回收设备持有的内存。
 * @param input 与该设备绑定的输入会话状态。
 * @return 确认设备和两个队列停止并回收租约时为真。
 */
bool oslab_vinput_shutdown(struct oslab_vinput *input);

#endif
