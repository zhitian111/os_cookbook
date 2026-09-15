/** @file
 * 已提供的固定字节堆：在链接脚本预留区间上维护按地址排序的空闲链表。
 * 分配采用首次适配，返回满足对齐的载荷；载荷前保存分配头以便回收。
 * 临界区保存并关闭本 hart 的 SIE，避免中断重入；这不是多 hart 锁。
 * 它服务于内核小块对象，不替代实验中学生实现的物理页分配器。 */
#include <oslab/framework.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "heap_port.h"
#include "layout.h"

/** RV64 上一个空闲节点由 8 字节长度和 8 字节指针组成；按 16 字节切块，剩余空间才能直接存放链表节点。 */
#define OSLAB_HEAP_BLOCK_ALIGNMENT ((size_t)16)
/** 分配头的识别标记。该数值从高字节到低字节拼出 ASCII 的 OSLABHEA，释放时用来识别本堆写入的头。 */
#define OSLAB_HEAP_HEADER_MAGIC UINT64_C(0x4f534c4142484541)
/** 启动映射按 4 KiB 基础页建立，取布局声明中的同一页长。 */
#define OSLAB_HEAP_PAGE_SIZE ((uintptr_t)OSLAB_HEAP_LAYOUT_PAGE_SIZE)
/** 初始化至少需要一页已映射空间，保留区的末尾可能还不能访问。 */
#define OSLAB_HEAP_MINIMUM_BYTES OSLAB_HEAP_PAGE_SIZE

/** 空闲时链表节点直接写在该空闲区块起点，不另行申请节点内存。 */
struct oslab_free_block {
    /** 从节点起点到空闲块末尾的字节数，包含节点本身。 */
    size_t size;
    /** 地址顺序中的下一个空闲块；空指针标志链尾。 */
    struct oslab_free_block *next;
};

/** 分配头放在返回指针之前，记录包含对齐填充在内的原块跨度。 */
struct oslab_allocation_header {
    /** 整块原来的首地址；载荷按调用者的要求对齐后，向前减一个头未必能得到它。 */
    uintptr_t block_start;
    /** 从原块起点到分配末尾的总字节数，计入头、填充和无法再分割的短尾。 */
    size_t span;
    /** 仅活跃分配保留识别标记；释放时先清零，再把块首改作空闲节点。 */
    uint64_t magic;
};

_Static_assert(sizeof(size_t) == 8U, "the kernel-heap ABI requires RV64 size_t");
_Static_assert(sizeof(struct oslab_free_block) == OSLAB_HEAP_BLOCK_ALIGNMENT,
               "free-list nodes must preserve the minimum block alignment");

/** 已映射堆区间的首地址，回收时用于核对分配头。 */
static uintptr_t heap_start;
/** 可用区间的右开端点。紧随它的保留空间不能交给调用者。 */
static uintptr_t heap_end;
/** 按地址递增的空闲链表首节点。首次适配从此开始查找。 */
static struct oslab_free_block *free_list;
/** 首个空闲节点已就绪才能分配；重复初始化会破坏活跃分配。 */
static bool heap_initialized;

/** 链接脚本定义的堆首符号；这里取符号地址。 */
extern unsigned char __kernel_heap_start[];
/** 链接脚本给出的已映射末端，可以等于保留区末端。 */
extern unsigned char __kernel_heap_usable_end[];
/** 整段固定堆保留区的右开端点，与平台布局核对。 */
extern unsigned char __kernel_heap_reserved_end[];

/** 判断 value 是否只有一个置位；仅这种非零对齐值能使用低位掩码向上取整。 */
static bool is_power_of_two(size_t value)
{
    /* 减一会把最低置位右侧的各位置一并清掉该置位；相与为零说明原数没有第二个置位。 */
    return value != 0U && (value & (value - 1U)) == 0U;
}

/* 对齐前先检查加法溢出，防止大 size/alignment 绕回较小地址。 */
/** 将 value 向上舍入到 alignment 的整数倍。调用者提供非零二次幂；溢出返回 false 并保留原输出。 */
static bool align_up(uintptr_t value, size_t alignment, uintptr_t *result)
{
    /* alignment 是二次幂，减一正好覆盖所有需要清除的地址低位。 */
    uintptr_t mask = (uintptr_t)alignment - 1U;

    /* 先从最大可表示地址减去掩码，避免加法回绕到堆首之前。 */
    if (value > UINTPTR_MAX - mask) {
        return false;
    }
    *result = (value + mask) & ~mask;
    return true;
}

/** 从半开区间建立唯一的初始空闲块，检查通过后才发布堆状态。 */
static bool initialize_region(uintptr_t start, uintptr_t end)
{
    /* initial 借用区间最前面的字节作为链表节点，无需在初始化时调用分配器。 */
    struct oslab_free_block *initial;

    /* 两端须能容纳对齐节点；先验证地址顺序再相减，避免无符号下溢。 */
    if ((start & (OSLAB_HEAP_BLOCK_ALIGNMENT - 1U)) != 0U ||
        (end & (OSLAB_HEAP_BLOCK_ALIGNMENT - 1U)) != 0U ||
        end <= start || end - start < sizeof(*initial)) {
        return false;
    }

    heap_start = start;
    heap_end = end;
    initial = (struct oslab_free_block *)start;
    initial->size = (size_t)(end - start);
    initial->next = NULL;
    free_list = initial;
    heap_initialized = true;
    return true;
}

/* 启动页表就绪后核对链接符号与固定布局，把实际可用区间建成单个空闲块。
 * usable_end 可小于 reserved_end；保留边界不等于全部已映射可用。 */
/**
 * @brief 在高位映射生效后核对链接边界并建立初始空闲链表。
 * @return 首次建立成功为 true，重复调用或布局无效为 false。
 */
bool oslab_heap_initialize(void)
{
    /* saved_sie 只保存进入临界区前的中断使能位，每条返回路径都要恢复它。 */
    uintptr_t saved_sie = oslab_heap_irq_save_disable();
    /* initialized 记录本次调用是否成功新建堆，重复调用也返回 false。 */
    bool initialized = false;

    /* 已有分配时必须保留链表和分配头。 */
    if (!heap_initialized) {
        /* start、usable_end 和 reserved_end 分别界定堆首、已映射末尾和物理预留对应的虚拟末尾。 */
        uintptr_t start = (uintptr_t)__kernel_heap_start;
        uintptr_t usable_end = (uintptr_t)__kernel_heap_usable_end;
        uintptr_t reserved_end = (uintptr_t)__kernel_heap_reserved_end;
        if (start == (uintptr_t)OSLAB_HEAP_LAYOUT_VIRT_START &&
            reserved_end == (uintptr_t)OSLAB_HEAP_LAYOUT_VIRT_RESERVED_END &&
            usable_end >= start + OSLAB_HEAP_MINIMUM_BYTES &&
            usable_end <= reserved_end &&
            (usable_end & (OSLAB_HEAP_PAGE_SIZE - 1U)) == 0U) {
            initialized = initialize_region(start, usable_end);
        }
    }

    oslab_heap_irq_restore(saved_sie);
    return initialized;
}

/* 扫描第一个足够大的块；块头、对齐填充、载荷一并计入本次 consumed。
 * 尾部剩余足够容纳空闲节点时才拆分，否则把短尾一起分给本次分配。 */
/**
 * @brief 从固定堆取出一块满足对齐要求的独占区域。
 * @param size 请求的可用载荷字节数，不包含分配头和对齐填充。
 * @param alignment 请求的字节对齐；0 取默认 16，显式值须为 16～4096 的二次幂。
 * @return 大小为零、对齐无效或空间不足返回 NULL，成功返回载荷首址。
 */
void *oslab_heap_alloc(size_t size, size_t alignment)
{
    /* saved_sie 保护下方链表遍历以及分割操作，以免本 hart 中断重入。 */
    uintptr_t saved_sie = oslab_heap_irq_save_disable();
    /* previous 记录前驱，block 指向当前候选；前驱为空表示正在处理表头。 */
    struct oslab_free_block *previous = NULL;
    struct oslab_free_block *block = free_list;
    /* answer 在命中前保持空指针，所有失败路径共用同一个中断恢复出口。 */
    void *answer = NULL;

    /* 对齐参数 0 是接口约定的默认值，先展开才能进行范围检查。 */
    if (alignment == 0U) {
        alignment = OSLAB_KERNEL_HEAP_DEFAULT_ALIGNMENT;
    }
    /* 空请求、尚未初始化、非二次幂或超范围对齐都不能消费空闲空间。 */
    if (!heap_initialized || size == 0U ||
        alignment < OSLAB_KERNEL_HEAP_DEFAULT_ALIGNMENT ||
        alignment > OSLAB_KERNEL_HEAP_MAX_ALIGNMENT ||
        !is_power_of_two(alignment)) {
        goto out;
    }

    /* 首次适配按地址顺序遍历，找到第一个容得下头、填充与载荷的块即结束。 */
    while (block != NULL) {
        /* block_start 和 block_end 是候选空闲块的半开地址边界。 */
        uintptr_t block_start = (uintptr_t)block;
        uintptr_t block_end;
        /* header_base 为预留分配头后的最早载荷地址，payload 是进一步对齐的结果。 */
        uintptr_t header_base;
        uintptr_t payload;
        /* payload_end 只计用户字节；used_end 还向上对齐，确保短尾可作为空闲节点。 */
        uintptr_t payload_end;
        uintptr_t used_end;
        /* consumed 计入隐式填充，suffix 是留给链表的尾部字节数。 */
        size_t consumed;
        size_t suffix;

        /* 块末地址若无法表示，该节点不能安全参与后续减法。 */
        if (block->size > UINTPTR_MAX - block_start) {
            goto next;
        }
        block_end = block_start + block->size;
        /* 即使块末合法，还需保证加上分配头不会绕回低地址。 */
        if (block_start > UINTPTR_MAX - sizeof(struct oslab_allocation_header)) {
            goto next;
        }
        header_base = block_start + sizeof(struct oslab_allocation_header);
        /* 载荷起点的向上舍入和载荷末端的加法都必须可表示。 */
        if (!align_up(header_base, alignment, &payload) ||
            size > UINTPTR_MAX - payload) {
            goto next;
        }
        payload_end = payload + size;
        /* 校验最终占用末端；失败只换候选块，原链表保持原样。 */
        if (!align_up(payload_end, OSLAB_HEAP_BLOCK_ALIGNMENT, &used_end) ||
            used_end > block_end) {
            goto next;
        }

        suffix = (size_t)(block_end - used_end);
        /* 尾部不足一个节点时一并归入分配，以后会随 span 完整归还。 */
        if (suffix < sizeof(struct oslab_free_block)) {
            used_end = block_end;
            suffix = 0U;
        }
        consumed = (size_t)(used_end - block_start);

        /* 有可用尾块时，在 used_end 原地写入替换节点，再接回原链。 */
        if (suffix != 0U) {
            struct oslab_free_block *replacement =
                (struct oslab_free_block *)used_end;
            replacement->size = suffix;
            replacement->next = block->next;
            /* 当前候选原来就是表头，替换节点成为新的首块。 */
            if (previous == NULL) {
                free_list = replacement;
            } else {
                /* 有前驱时只改前驱链接，首块地址保持不变。 */
                previous->next = replacement;
            }
        } else if (previous == NULL) {
            /* 整块被取走，原表头的后继成为新的表头。 */
            free_list = block->next;
        } else {
            /* 中间块被整块取走，令前驱跳过该节点。 */
            previous->next = block->next;
        }

        {
            /* 分配头紧贴载荷之前，使 free 可从返回指针找到完整的块界限。 */
            struct oslab_allocation_header *header =
                (struct oslab_allocation_header *)(payload - sizeof(*header));
            header->block_start = block_start;
            header->span = consumed;
            header->magic = OSLAB_HEAP_HEADER_MAGIC;
        }
        answer = (void *)payload;
        goto out;

next:
        previous = block;
        block = block->next;
    }

out:
    oslab_heap_irq_restore(saved_sie);
    return answer;
}

/** 按地址插回链表，先合并紧随的空闲块，再合并紧邻的前块，减少外部碎片。 */
static void insert_and_coalesce(struct oslab_free_block *released)
{
    struct oslab_free_block *previous = NULL;
    struct oslab_free_block *current = free_list;

    /* 沿地址顺序找到 released 的前后邻居；只需检查这两个节点能否合并。 */
    while (current != NULL && (uintptr_t)current < (uintptr_t)released) {
        previous = current;
        current = current->next;
    }

    released->next = current;
    /* 插入位置之前没有空闲块，released 成为表头。 */
    if (previous == NULL) {
        free_list = released;
    } else {
        /* 一般位置通过前驱接入 released。 */
        previous->next = released;
    }

    /* 右邻必须与本块字节相连；地址顺序相邻本身不足以合并。 */
    if (current != NULL &&
        (uintptr_t)released + released->size == (uintptr_t)current) {
        released->size += current->size;
        released->next = current->next;
    }
    /* 再检查左邻，两侧都连续时，最终得到一块覆盖三个区间的空闲块。 */
    if (previous != NULL &&
        (uintptr_t)previous + previous->size == (uintptr_t)released) {
        previous->size += released->size;
        previous->next = released->next;
    }
}

/* 读取返回指针前的分配头，检查 magic/区间/跨度后回收，先清 magic。
 * 调用者只能释放本堆仍有效的返回指针；这些检查不使任意非法指针变安全。 */
/**
 * @brief 归还一整块此前成功取得的载荷，与地址连续的空闲邻块合并。
 * @param pointer 本堆交付且仍然活跃的原始载荷指针；空指针可以直接传入。
 */
void oslab_heap_free(void *pointer)
{
    uintptr_t saved_sie = oslab_heap_irq_save_disable();

    /* 空指针允许交还；堆未建立时也没有可回收的活动对象。 */
    if (heap_initialized && pointer != NULL) {
        uintptr_t payload = (uintptr_t)pointer;

        /* payload 至少要给前置头留出空间，右端点不属于堆。 */
        if (payload >= heap_start + sizeof(struct oslab_allocation_header) &&
            payload < heap_end) {
            struct oslab_allocation_header *header =
                (struct oslab_allocation_header *)(payload - sizeof(*header));

            /* 先核对标记和原始跨度，按原块回收才能归还对齐填充。 */
            if (header->magic == OSLAB_HEAP_HEADER_MAGIC &&
                header->block_start >= heap_start &&
                header->block_start <= heap_end &&
                header->span >= sizeof(struct oslab_free_block) &&
                header->span <= heap_end - header->block_start) {
                /* 在将节点写回原地址之前保存头中的边界，避免写入覆盖仍要读取的元数据。 */
                struct oslab_free_block *released;
                uintptr_t block_start = header->block_start;
                size_t span = header->span;

                header->magic = 0U;
                released = (struct oslab_free_block *)block_start;
                released->size = span;
                insert_and_coalesce(released);
            }
        }
    }

    oslab_heap_irq_restore(saved_sie);
}

/* 返回初始化区间总容量，不遍历空闲链表，因此并非剩余空间查询。 */
/**
 * @brief 查询已经初始化的整个堆区间容量。
 * @return 返回总字节数，尚未初始化时为零。
 */
size_t oslab_heap_usable_bytes(void)
{
    uintptr_t saved_sie = oslab_heap_irq_save_disable();
    /* bytes 是整个已初始化区间的容量，空闲链表的变化不会改变它。 */
    size_t bytes = heap_initialized ? (size_t)(heap_end - heap_start) : 0U;

    oslab_heap_irq_restore(saved_sie);
    return bytes;
}
