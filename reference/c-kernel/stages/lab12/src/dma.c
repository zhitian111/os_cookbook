/** @file
 * @brief 为 VirtIO 驱动提供连续物理缓冲区及并发访问顺序。
 */
/* DMA对象与设备共享同一页库存；设备借用结束前保留租约及映射。 */
#include "dma.h"
#include "memory.h"
/** @brief 记录一次借给设备的连续物理页、CPU 别名及借用状态。 */
struct dma_lease {
    struct dma_lease *next; /**< 活动租约链中的下一项。 */
    uint64_t pa; /**< 连续缓冲区首个物理字节地址。 */
    size_t count, /**< 按页向上取整后实际持有的物理页数。 */
        bytes; /**< 驱动请求的有效字节数，GPA 查询仅允许此范围。 */
    void *cpu; /**< 供内核读写的映射地址，区别于交给设备的物理地址。 */
    bool pinned; /**< 置位期间设备可能访问，必须等 unpin 才能释放。 */
};
/** @brief 内核持有的活动租约单链表表头。 */
static struct dma_lease *leases;
/**
 * @brief 遍历内核持有的 DMA 租约，根据不透明 cookie 查找仍有效的对象。
 * @param cookie 先前由本内核发放的租约标识。
 * @return 现有租约指针，查找失败为 NULL。
 */
static struct dma_lease *find(void *cookie) {
    /* 遍历内核自己的活动链表，避免直接解引用外部传入的 cookie。 */
    /* p：当前操作持有的内核租约对象。 */
    for (struct dma_lease *p = leases; p != NULL; p = p->next)
        /* 仅当地址与一个仍在链上的租约相同时才借用该对象。 */
        if (p == cookie)
            return p;
    return NULL;
}
/**
 * @brief 为设备申请连续物理页和内核映射，任一步失败时归还已取得的资源。
 * @param bytes 有效范围或请求传输的长度，单位为字节。
 * @param alignment 请求的起址对齐，单位为字节。
 * @return 新租约，参数或分配失败返回 NULL。
 */
static struct dma_lease *allocate(size_t bytes, size_t alignment) {
    /* 空请求、页向上取整会溢出的字节数以及不足一页的对齐都不能交给设备。 */
    if (bytes == 0 || bytes > SIZE_MAX - 4095 || alignment < 4096)
        return NULL;
    /* p：当前操作持有的内核租约对象。 */
    struct dma_lease *p = oslab_heap_alloc(sizeof(*p), 0);
    /* 找不到或分配不到有效租约记录时返回失败。 */
    if (p == NULL)
        return NULL;
    /* count：请求长度向上取整到 4096 字节后所需的页数。 */
    size_t count = (bytes + 4095) / 4096;
    /* pa：页库存交付的连续起始物理地址。 */
    uint64_t pa = 0;
    /* UINT32_MAX 是 DMA 专用物理所有者；页分配失败时释放已建的租约记录。 */
    if (physical_alloc(UINT32_MAX, count, alignment, &pa) != 0) {
        oslab_heap_free(p);
        return NULL;
    }
    /* va：建立 DMA 映射后供 CPU 使用的虚拟地址。 */
    uint64_t va = physical_dma_map(pa, count);
    /* 映射失败则返还物理页和租约对象，避免泄漏尚未发布的页。 */
    if (va == 0) {
        (void)physical_free(pa, count, UINT32_MAX);
        oslab_heap_free(p);
        return NULL;
    }
    *p = (struct dma_lease){
        .next = leases, .pa = pa, .count = count, .bytes = bytes, .cpu = (void *)va};
    leases = p;
    return p;
}
/**
 * @brief 在设备接手前发布 CPU 写入，并标记租约正在被设备使用。
 * @param cookie 先前由本内核发放的租约标识。
 * @return 取得借用权时为 true。
 */
static bool pin(void *cookie) {
    /* p：当前操作持有的内核租约对象。 */
    struct dma_lease *p = find(cookie);
    /* 不存在的租约或仍由设备借用的租约不能重复借用或回收。 */
    if (p == NULL || p->pinned)
        return false;
    __asm__ volatile("fence rw, w" ::: "memory");
    p->pinned = true;
    return true;
}
/**
 * @brief 同步设备写入并解除借用，使租约重新可以释放。
 * @param cookie 先前由本内核发放的租约标识。
 */
static void unpin(void *cookie) {
    /* p：当前操作持有的内核租约对象。 */
    struct dma_lease *p = find(cookie);
    /* cookie 对应的对象已不存在时，忽略本次解除借用。 */
    if (p == NULL)
        return;
    __asm__ volatile("fence r, rw" ::: "memory");
    p->pinned = false;
}
/**
 * @brief 在租约原始字节长度内验证连续子区间，并计算设备可用的物理地址。
 * @param cookie 先前由本内核发放的租约标识。
 * @param offset 从物理页或租约起址算起的字节偏移。
 * @param bytes 有效范围或请求传输的长度，单位为字节。
 * @param out 输出请求区间首字节的客户机物理地址。
 * @return 写回有效地址时为 true。
 */
static bool address(void *cookie, size_t offset, size_t bytes, uint64_t *out) {
    /* p：当前操作持有的内核租约对象。 */
    struct dma_lease *p = find(cookie);
    /* 范围必须非空且完全位于最初请求的字节数内，按剩余长度比较以免溢出。 */
    if (p == NULL || out == NULL || bytes == 0 || offset > p->bytes || bytes > p->bytes - offset)
        return false;
    *out = p->pa + offset;
    return true;
}
/**
 * @brief 拒绝回收仍处于借用中的租约，依次撤销映射、归还物理页并摘除记录。
 * @param cookie 先前由本内核发放的租约标识。
 * @return 完成回收时为 true。
 */
static bool release(void *cookie) {
    /* p：当前操作持有的内核租约对象。 */
    struct dma_lease *p = find(cookie);
    /* 不存在的租约或仍由设备借用的租约不能重复借用或回收。 */
    if (p == NULL || p->pinned)
        return false;
    /* 必须先撤掉 CPU 别名再还物理库存，两个动作有错误都停止回收。 */
    if (physical_dma_unmap(p->pa, p->count) != 0 || physical_free(p->pa, p->count, UINT32_MAX) != 0)
        return false;
    /* slot：待摘除节点的前驱链接地址，也可能是链表头的地址。 */
    struct dma_lease **slot = &leases;
    /* slot 始终是指向当前节点的链接位置，找到节点即可统一处理链首与链中删除。 */
    while (*slot != p)
        slot = &(*slot)->next;
    *slot = p->next;
    oslab_heap_free(p);
    return true;
}
/**
 * @brief 按驱动请求取得 DMA 页并填写设备库的租约描述符。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param bytes 有效范围或请求传输的长度，单位为字节。
 * @param alignment 请求的起址对齐，单位为字节。
 * @param out 输出可供设备库使用的租约描述符。
 * @return 输出租约可用时为 true。
 */
static bool gpu_allocate(void *ctx, size_t bytes, size_t alignment, struct oslab_vgpu_lease *out) {
    (void)ctx;
    /* 无输出存储时不创建租约，以免调用者失去释放凭证。 */
    if (out == NULL)
        return false;
    /* p：当前操作持有的内核租约对象。 */
    struct dma_lease *p = allocate(bytes, alignment);
    /* 找不到或分配不到有效租约记录时返回失败。 */
    if (p == NULL)
        return false;
    *out = (struct oslab_vgpu_lease){p, p, p->cpu, bytes, p->pa};
    return true;
}
/**
 * @brief 为即将交付设备的租约建立借用。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 * @return 租约有效且成功进入借用状态时为 true。
 */
static bool gpu_pin(void *ctx, struct oslab_vgpu_lease *p) {
    (void)ctx;
    return p != NULL && p->owner == p->cookie && pin(p->cookie);
}
/**
 * @brief 在设备完成操作后解除租约借用。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 */
static void gpu_unpin(void *ctx, struct oslab_vgpu_lease *p) {
    (void)ctx;
    /* GPU 的 owner 与 cookie 应指向同一有效租约；满足约定才交回设备借用。 */
    if (p != NULL && p->owner == p->cookie)
        unpin(p->cookie);
}
/**
 * @brief 验证租约内的字节范围，将其换算为设备可寻址的客户机物理地址。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 * @param offset 从物理页或租约起址算起的字节偏移。
 * @param bytes 有效范围或请求传输的长度，单位为字节。
 * @param out 输出请求区间首字节的客户机物理地址。
 * @return 成功写入物理地址时为 true。
 */
static bool gpu_gpa(void *ctx, const struct oslab_vgpu_lease *p, size_t offset, size_t bytes,
                    uint64_t *out) {
    (void)ctx;
    return p != NULL && p->owner == p->cookie && address(p->cookie, offset, bytes, out);
}
/**
 * @brief 回收设备租约，成功后清零调用者持有的描述符。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 * @return 租约已归还时为 true。
 */
static bool gpu_release(void *ctx, struct oslab_vgpu_lease *p) {
    (void)ctx;
    /* 核对描述符身份且确保回收成功后才能清零外层句柄。 */
    if (p == NULL || p->owner != p->cookie || !release(p->cookie))
        return false;
    memset(p, 0, sizeof(*p));
    return true;
}
/**
 * @brief 在设备轮询间隙执行一条空指令，本回调立即返回。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 */
static void poll_yield(void *ctx) {
    (void)ctx;
    __asm__ volatile("nop");
}
/** @brief GPU 使用的租约、物理地址和轮询操作集合。 */
static const struct oslab_vgpu_dma_ops gpu_ops = {gpu_allocate, gpu_pin,     gpu_unpin,
                                                  gpu_gpa,      gpu_release, poll_yield};
/* 向设备库提供 GPU 使用的 DMA 回调表。 */
const struct oslab_vgpu_dma_ops *oslab_dma_ops(void **context) {
    /* DMA 框架需能写回其调用上下文；本适配器使用静态状态。 */
    if (context == NULL)
        return NULL;
    *context = NULL;
    return &gpu_ops;
}
/**
 * @brief 按驱动请求取得 DMA 页并填写设备库的租约描述符。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param bytes 有效范围或请求传输的长度，单位为字节。
 * @param alignment 请求的起址对齐，单位为字节。
 * @param out 输出可供设备库使用的租约描述符。
 * @return 输出租约可用时为 true。
 */
static bool input_allocate(void *ctx, size_t bytes, size_t alignment,
                           struct oslab_vinput_lease *out) {
    (void)ctx;
    /* 无输出存储时不创建租约，以免调用者失去释放凭证。 */
    if (out == NULL)
        return false;
    /* p：当前操作持有的内核租约对象。 */
    struct dma_lease *p = allocate(bytes, alignment);
    /* 找不到或分配不到有效租约记录时返回失败。 */
    if (p == NULL)
        return false;
    *out = (struct oslab_vinput_lease){p, p->cpu, bytes, p->pa};
    return true;
}
/**
 * @brief 为即将交付设备的租约建立借用。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 * @return 租约有效且成功进入借用状态时为 true。
 */
static bool input_pin(void *ctx, struct oslab_vinput_lease *p) {
    (void)ctx;
    return p != NULL && pin(p->cookie);
}
/**
 * @brief 在设备完成操作后解除租约借用。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 */
static void input_unpin(void *ctx, struct oslab_vinput_lease *p) {
    (void)ctx;
    /* 空描述符没有可解除借用的对象。 */
    if (p != NULL)
        unpin(p->cookie);
}
/**
 * @brief 验证租约内的字节范围，将其换算为设备可寻址的客户机物理地址。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 * @param offset 从物理页或租约起址算起的字节偏移。
 * @param bytes 有效范围或请求传输的长度，单位为字节。
 * @param out 输出请求区间首字节的客户机物理地址。
 * @return 成功写入物理地址时为 true。
 */
static bool input_gpa(void *ctx, const struct oslab_vinput_lease *p, size_t offset, size_t bytes,
                      uint64_t *out) {
    (void)ctx;
    return p != NULL && address(p->cookie, offset, bytes, out);
}
/**
 * @brief 回收设备租约，成功后清零调用者持有的描述符。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 * @return 租约已归还时为 true。
 */
static bool input_release(void *ctx, struct oslab_vinput_lease *p) {
    (void)ctx;
    /* 只有有效描述符且底层页已回收时才能清空调用者的租约。 */
    if (p == NULL || !release(p->cookie))
        return false;
    memset(p, 0, sizeof(*p));
    return true;
}
/**
 * @brief 在通知设备前执行写屏障，使先前对 DMA 缓冲区的访问先于设备通知。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 * @param offset 从物理页或租约起址算起的字节偏移。
 * @param bytes 有效范围或请求传输的长度，单位为字节。
 */
static void sync_device(void *ctx, const struct oslab_vinput_lease *p, size_t offset,
                        size_t bytes) {
    (void)ctx;
    (void)p;
    (void)offset;
    (void)bytes;
    __asm__ volatile("fence rw, w" ::: "memory");
}
/**
 * @brief 在读取完成的输入描述符前执行读屏障，使后续 CPU 访问位于完成观察之后。
 * @param ctx 设备库透传的上下文，此静态适配器无需额外状态。
 * @param p 设备库持有的租约描述符，cookie 用于查找其内核记录。
 * @param offset 从物理页或租约起址算起的字节偏移。
 * @param bytes 有效范围或请求传输的长度，单位为字节。
 */
static void sync_cpu(void *ctx, const struct oslab_vinput_lease *p, size_t offset, size_t bytes) {
    (void)ctx;
    (void)p;
    (void)offset;
    (void)bytes;
    __asm__ volatile("fence r, rw" ::: "memory");
}
/** @brief 键盘 DMA 适配表，含设备与 CPU 两个方向的同步回调。 */
const struct oslab_vinput_dma_ops input_dma_ops = {input_allocate, input_pin,   input_unpin,
                                                   input_gpa,      sync_device, sync_cpu,
                                                   input_release,  poll_yield};
