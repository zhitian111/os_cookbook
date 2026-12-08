/** @file
 * @brief 用普通物理页为 GPU 和键盘提供 DMA 缓冲区。
 */
#include <oslab/virtio_gpu.h>
#include "memory.h"

/* 这里只在单核的 S 态调用。驱动等待期间不切换任务，也不重入分配器。 */
struct dma_lease {
    struct dma_lease *next;
    void *cookie;
    uint64_t pa;
    size_t count;  /* 归还时用页数 */
    size_t bytes;  /* 检查子区间时只认申请的字节数 */
    bool pinned;
};

static struct dma_lease *leases;
static uintptr_t next_id = 1;

/* 即使刚归还的页和记录都被再次分配，旧编号也不能再次生效。 */
static struct dma_lease *allocate(size_t bytes, size_t alignment) {
    if (!next_id || !bytes || bytes > SIZE_MAX - (PAGE_BYTES - 1) || alignment < PAGE_BYTES)
        return NULL;
    struct dma_lease *p = oslab_heap_alloc(sizeof(*p), 0);
    if (p == NULL)
        return NULL;
    size_t count = (bytes + PAGE_BYTES - 1) / PAGE_BYTES;
    uint64_t pa;
    if (physical_alloc_run(PAGE_DMA, count, alignment, &pa) != 0) {
        oslab_heap_free(p);
        return NULL;
    }
    *p = (struct dma_lease){
        .next = leases, .cookie = (void *)next_id++, .pa = pa,
        .count = count, .bytes = bytes
    };
    leases = p;
    return p;
}

/* cookie 里存的是编号。只沿内核的链表走，不解引用驱动交回的指针。 */
static struct dma_lease *find_lease(void *cookie) {
    for (struct dma_lease *p = leases; p; p = p->next)
        if (p->cookie == cookie)
            return p;
    return NULL;
}

/** @brief 先写好描述符和数据，再通知设备。已经借出的页不能再借一次。 */
static bool pin(struct dma_lease *p) {
    if (p == NULL || p->pinned)
        return false;
    __asm__ volatile("fence rw, w" ::: "memory");
    p->pinned = true;
    return true;
}

/** @brief 驱动已读到完成通知或确认设备复位。接下来 CPU 才能读设备写回的字节。 */
static void unpin(struct dma_lease *p) {
    if (p == NULL || !p->pinned)
        return;
    __asm__ volatile("fence r, rw" ::: "memory");
    p->pinned = false;
}

/** @brief 按 4097 字节申请，偏移 4096 处还可用一个字节。先查偏移再做减法。 */
static bool address(const struct dma_lease *p, size_t offset, size_t bytes, uint64_t *out) {
    if (p == NULL || out == NULL || bytes == 0 || offset > p->bytes || bytes > p->bytes - offset)
        return false;
    *out = p->pa + offset;
    return true;
}

static bool release(struct dma_lease *p) {
    if (p == NULL || p->pinned)
        return false;
    if (physical_free_run(p->pa, p->count, PAGE_DMA) != 0)
        return false;
    /* slot 指向前一个节点的 next。删除第一个节点时它指向表头。 */
    struct dma_lease **slot = &leases;
    while (*slot != p)
        slot = &(*slot)->next;
    *slot = p->next;
    oslab_heap_free(p);
    return true;
}

static bool gpu_allocate(void *ctx, size_t bytes, size_t alignment, struct oslab_vgpu_lease *out) {
    if (ctx != &leases || out == NULL)
        return false;
    struct dma_lease *p = allocate(bytes, alignment);
    if (p == NULL)
        return false;
    /* 同一段连续页。CPU 沿用实验四的高地址映射，设备用物理地址。 */
    *out = (struct oslab_vgpu_lease){ctx, p->cookie, kernel_ptr(p->pa), bytes, p->pa};
    return true;
}

static struct dma_lease *gpu_lease(void *ctx, const struct oslab_vgpu_lease *view) {
    if (ctx != &leases || view == NULL || view->owner != ctx)
        return NULL;
    struct dma_lease *p = find_lease(view->cookie);
    if (!p || kernel_ptr(p->pa) != view->cpu || p->bytes != view->bytes || p->pa != view->gpa)
        return NULL;
    return p;
}

static bool gpu_pin(void *ctx, struct oslab_vgpu_lease *p) {
    return pin(gpu_lease(ctx, p));
}

static void gpu_unpin(void *ctx, struct oslab_vgpu_lease *p) {
    unpin(gpu_lease(ctx, p));
}

static bool gpu_gpa(void *ctx, const struct oslab_vgpu_lease *p, size_t offset, size_t bytes,
                    uint64_t *out) {
    return address(gpu_lease(ctx, p), offset, bytes, out);
}

static bool gpu_release(void *ctx, struct oslab_vgpu_lease *p) {
    if (!release(gpu_lease(ctx, p)))
        return false;
    memset(p, 0, sizeof(*p));
    return true;
}

static void poll_yield(void *ctx) {
    (void)ctx;
    __asm__ volatile("nop");
}

static const struct oslab_vgpu_dma_ops gpu_ops = {
    gpu_allocate, gpu_pin, gpu_unpin, gpu_gpa, gpu_release, poll_yield
};

/** @brief GPU 和键盘使用同一组回调，传回的上下文指向同一张租约表。 */
const struct oslab_vgpu_dma_ops *oslab_dma_ops(void **context) {
    if (context == NULL)
        return NULL;
    *context = &leases;
    return &gpu_ops;
}
