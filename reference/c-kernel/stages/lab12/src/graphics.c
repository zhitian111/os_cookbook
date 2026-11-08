/** @file
 * @brief 在内核内暂存用户像素与输入更新，连接 VirtIO 设备和用户系统调用。
 */
/* 用户帧与输入通过正常复制接口跨越边界；内核只把自己的DMA页交给设备。 */
#include "kernel.h"
#include "memory.h"
#include "task.h"
#include "dma.h"
#include "devices.h"
/** @brief 键盘驱动会话，含输入环及其 DMA 租约。 */
static struct oslab_vinput keyboard;
/** @brief 事件队列初始化成功后才允许轮询和用户读取。 */
static bool keyboard_ready;
/* GPU会话状态由框架持有；这里只交付自己发现、映射的端点。 */
/* 扫描总线寻找 VirtIO GPU 设备（设备 ID 16）。 */
volatile uint32_t *oslab_gpu_mmio(void) {
    /* cursor：下一个待枚举的固定 MMIO 槽号。 */
    size_t cursor = 0;
    return device_find(16, &cursor);
}
/**
 * @brief 校验用户帧的格式和尺寸，复制到私有缓冲区并为最小 scanout 尺寸补边。
 * @param f 由汇编保存的陷阱现场，a0～a5 提供参数，a7 为调用号。
 * @return 提交显示的结果或负错误码。
 */
static int64_t display(struct trap_frame *f) {
    /* pointer：用户图像首字节虚拟地址。 */
    /* length：用户给出的帧总字节数。 */
    /* width：用户提交的图像宽和高，单位为像素。 */
    /* height：用户提交的图像宽和高，单位为像素。 */
    uint64_t pointer = f->x[10], length = f->x[11], width = f->x[12], height = f->x[13],
             /* format：用户像素布局的 ABI 枚举值。 */
             format = f->x[14];
    /* 格式 1 使用四字节像素；正尺寸不得超过 1280×720，输入长度须与像素数完全相符。 */
    if (format != 1 || width == 0 || height == 0 || width > 1280 || height > 720 ||
        length != width * height * 4)
        return -22;
    /* space：发起系统调用的当前任务空间。 */
    Space *space = task_current_space();
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_validate(space, pointer, length, false);
    /* 用户内存检查或复制失败时停止，以免发布部分帧或消费未交付事件。 */
    if (rc != 0)
        return rc;
    /* QEMU最小scanout为16x16，只扩展私有backing；用户ABI长度仍精确。 */
    /* w：私有输出帧补足最小 scanout 后的宽、高。 */
    /* 真实宽小于 16 时扩展设备私有行宽到最小值，用户缓冲区仍按原宽读取。 */
    /* h：私有输出帧补足最小 scanout 后的宽、高。 */
    /* 真实高小于 16 时扩展设备图像高度，重复最后一行。 */
    size_t w = (size_t)(width < 16 ? 16 : width), h = (size_t)(height < 16 ? 16 : height);
    /* bytes：设备实际帧的总字节数，每像素四字节。 */
    size_t bytes = w * h * 4;
    /* frame：内核拥有的完整帧副本，设备提交结束后释放。 */
    uint8_t *frame = oslab_heap_alloc(bytes, 0);
    /* 内核暂存帧分配失败时返回 ENOMEM。 */
    if (frame == NULL)
        return -12;
    /* y 枚举设备输出行，源行依据用户图像的最后一行截断。 */
    /* y：当前目标帧行号。 */
    for (size_t y = 0; y < h; y++) {
        /* source_y：选取的源行号；填充行借用最后一个有效行。 */
        /* 超出用户高度的填充行重复最后一行，防止越过用户缓冲区。 */
        size_t source_y = y < (size_t)height ? y : (size_t)height - 1;
        rc = user_copy_in(space, frame + y * w * 4, pointer + source_y * width * 4,
                          (size_t)width * 4);
        /* 用户内存检查或复制失败时停止，以免发布部分帧或消费未交付事件。 */
        if (rc != 0)
            break;
        /* x 只覆盖右侧填充区，每个位置复制上一有效末列的四字节像素。 */
        /* x：当前右侧填充像素的列号。 */
        for (size_t x = (size_t)width; x < w; x++)
            memcpy(frame + (y * w + x) * 4, frame + (y * w + (size_t)width - 1) * 4, 4);
    }
    /* result：显示提交或用户复制返回的状态。 */
    int64_t result = rc;
    /* 全帧复制成功后才能通知显示设备。 */
    if (rc == 0) {
        result = oslab_display_present(frame, bytes, (uint32_t)w, (uint32_t)h);
    }
    oslab_heap_free(frame);
    return result;
}
/* 已提交事件只按完整SYN_REPORT更新公开；坏用户指针时不消费快照。 */
/** @brief 可交付给用户的一条 16 字节输入事件。 */
struct event_record {
    uint16_t type, /**< 设备事件类型与该类型内的代码，SYN_REPORT 的二者均为零。 */
        code; /**< 设备事件类型与该类型内的代码，SYN_REPORT 的二者均为零。 */
    int32_t value; /**< 按键状态或溢出记录中的丢弃计数。 */
    uint16_t source, /**< 事件来源标识，普通键盘输入设为 1。 */
        flags; /**< 标记合成的溢出等特殊事件。 */
    uint32_t sequence; /**< 事件序号，用于识别输入的发布顺序。 */
};
_Static_assert(sizeof(struct event_record) == 16, "输入ABI记录大小");
static struct event_record records[64], /**< 已完整提交、可供用户读取的 64 项环形队列。 */
    update[16]; /**< 尚未遇到 SYN_REPORT 的 16 项更新暂存区。 */
static size_t head, /**< 环形队列首个未读记录下标。 */
    count, /**< 已对用户可见的队列记录数。 */
    update_count; /**< 本批暂存的事件条数。 */
/** @brief 事件序号，用于识别输入的发布顺序。 */
static uint32_t sequence;
/** @brief 该批已经溢出，持续丢弃直到 SYN_REPORT。 */
static bool dropping;
/** @brief 当前被合并成溢出通知的记录总数。 */
static int32_t dropped;
/**
 * @brief 把一条已提交事件追加到环形输入队列尾部，调用者已确认仍有容量。
 * @param r 待追加到已提交环的事件记录。
 */
static void append(struct event_record r) {
    records[(head + count++) % 64] = r;
}
/** @brief 用一条溢出记录汇总已丢弃的事件并清除本批暂存状态。 */
static void overflow_finish(void) {
    head = 0;
    count = 0;
    append((struct event_record){UINT16_MAX, 1, dropped, 0, 1, sequence++});
    update_count = 0;
    dropping = false;
    dropped = 0;
}
/**
 * @brief 按 SYN_REPORT 边界把设备事件聚合成完整更新；发生溢出时统计丢弃量。
 * @param raw 从 VirtIO 输入队列读出的原始设备事件。
 */
static void push(struct oslab_vinput_event raw) {
    /* r：由原始设备事件组装的用户 ABI 记录。 */
    struct event_record r = {raw.type, raw.code, raw.value, 1, 0, sequence++};
    /* 正在丢弃更新时，统计后续原始事件直到同一批的 SYN_REPORT。 */
    if (dropping) {
        /* 丢弃计数至多为 INT32_MAX，以免公开的有符号计数回绕。 */
        if (dropped < INT32_MAX)
            dropped++;
        /* EV_SYN=0、SYN_REPORT=0 共同标记本次设备更新结束。 */
        if (raw.type == 0 && raw.code == 0)
            overflow_finish();
        return;
    }
    /* 当前更新已满 16 项，将无法提交整个更新，进入丢弃状态。 */
    if (update_count == 16) {
        dropping = true;
        dropped = (int32_t)(count + update_count + 1);
        update_count = 0;
        /* EV_SYN=0、SYN_REPORT=0 共同标记本次设备更新结束。 */
        if (raw.type == 0 && raw.code == 0)
            overflow_finish();
        return;
    }
    update[update_count++] = r;
    /* 未到 SYN_REPORT 时，仅暂存事件，调用者不会读到半个更新。 */
    if (raw.type != 0 || raw.code != 0)
        return;
    /* 环形队列只有 64 项，整批放不下时连同之前待交付记录合并为溢出通知。 */
    if (count + update_count > 64) {
        dropped = (int32_t)(count + update_count);
        overflow_finish();
        return;
    }
    /* i 枚举本批要提交或复制的事件，维持设备提供的顺序。 */
    /* i：当前轮询或复制的事件序号。 */
    for (size_t i = 0; i < update_count; i++)
        append(update[i]);
    update_count = 0;
}
/* 非阻塞地收取一批键盘完成事件，未收完的描述符留给下次轮询。 */
void graphics_poll(void) {
    /* 键盘未建队列时没有可轮询的完成项。 */
    if (!keyboard_ready)
        return;
    /* 不阻塞，有限批量取走已完成描述符；下一调用继续收集。 */
    /* event：从键盘取出的单个原始事件。 */
    struct oslab_vinput_event event;
    /* 单次最多收取 32 项已完成事件，将后续工作留给下一次轮询。 */
    /* i：当前轮询或复制的事件序号。 */
    for (size_t i = 0; i < 32 && oslab_vinput_next(&keyboard, &event); i++)
        push(event);
}
/* 扫描输入设备的按键能力，找到支持 KEY_A 的键盘后建立描述符队列。 */
int input_init(void) {
    /* 现有键盘会话可继续使用，重复初始化直接成功。 */
    if (keyboard_ready)
        return 0;
    /* cursor：下一个待枚举的固定 MMIO 槽号。 */
    size_t cursor = 0;
    /* r：当前输入设备的 32 位 MMIO 寄存器基址。 */
    volatile uint32_t *r;
    /* ID 18 只表示 VirtIO 输入设备，继续按键盘能力筛选。 */
    while ((r = device_find(18, &cursor)) != NULL) {
        /* DeviceID=18也可能是tablet，按KEY_A能力选择键盘。 */
        /* config：设备私有配置空间，基址是 MMIO 窗口加 0x100。 */
        volatile uint8_t *config = (volatile uint8_t *)r + 0x100;
        /* 配置选择值 0x11 请求 EV_BITS；子选择 1 表示检查 EV_KEY 事件能力。 */
        config[0] = 0x11;
        config[1] = 1;
        __asm__ volatile("fence rw, rw" ::: "memory");
        /* KEY_A 编码 30；先检查位图覆盖的字节数，再检测第 30 位。 */
        if (config[2] <= 30 / 8 || (config[8 + 30 / 8] & (1u << (30 % 8))) == 0)
            continue;
        /* 成功建立事件队列后才发布 keyboard_ready，失败则继续枚举设备。 */
        if (oslab_vinput_init(&keyboard, r, &input_dma_ops, NULL)) {
            keyboard_ready = true;
            oslab_printf("OSLAB_VIRTIO_INPUT_READY device_id=18 transport_version=2 "
                         "source=keyboard queue=64\n");
            return 0;
        }
        memset(&keyboard, 0, sizeof(keyboard));
    }
    return -19;
}
/**
 * @brief 从逻辑队列位置起查找 SYN_REPORT，确定下一个完整更新的长度。
 * @param start 相对当前队首的逻辑起始位置。
 * @return 包含结束标记的记录数，更新不完整时为 0。
 */
static size_t update_length(size_t start) {
    /* 从逻辑位置 start 向队尾查找本次更新的第一条结束记录。 */
    /* i：相对环形队首的逻辑位置。 */
    for (size_t i = start; i < count; i++) {
        /* r：当前检查的事件记录。 */
        const struct event_record *r = &records[(head + i) % 64];
        /* 长度包含 SYN_REPORT 本身，因此取索引之差再加一。 */
        if (r->type == 0 && r->code == 0)
            return i - start + 1;
    }
    return 0;
}
/**
 * @brief 按完整更新截取队列快照；复制到用户缓冲区成功后再推进队首。
 * @param f 由汇编保存的陷阱现场，a0～a5 提供参数，a7 为调用号。
 * @return 返回交付的记录数，失败返回负错误码。
 */
static int64_t input_read(struct trap_frame *f) {
    /* address：接收事件记录的用户虚拟起址。 */
    /* capacity：用户缓冲区能容纳的记录数，每条 16 字节。 */
    /* U 调用通过 a0（x10）传目标地址，a1（x11）传记录容量。 */
    uint64_t address = f->x[10], capacity = f->x[11];
    /* 每条 ABI 记录 16 字节，先排除容量乘 16 的无符号溢出。 */
    if (capacity > UINT64_MAX / 16)
        return -75;
    /* 一次接收 1～16 条记录，保留参数必须传零。 */
    if (capacity < 1 || capacity > 16 || f->x[12] != 0)
        return -22;
    /* 键盘未建队列时没有可轮询的完成项。 */
    if (!keyboard_ready)
        return -19;
    graphics_poll();
    /* snapshot：已选完整更新的内核暂存区，最大 16 条。 */
    struct event_record snapshot[16];
    /* n：本次能向用户完整交付的记录数。 */
    size_t n = 0;
    /* 有尚未快照的事件且用户仍有容量时，才能尝试加入下一组完整更新。 */
    while (n < count && n < (size_t)capacity) {
        /* amount：下一组完整更新的记录数。 */
        /* 溢出通知自身构成一组；普通更新以末尾 SYN_REPORT 划界。 */
        size_t amount = records[(head + n) % 64].type == UINT16_MAX ? 1 : update_length(n);
        /* 整组缺失或超出剩余容量即停止，留下给下一次读取。 */
        if (amount == 0 || amount > (size_t)capacity - n)
            break;
        /* i 枚举本批要提交或复制的事件，维持设备提供的顺序。 */
        /* i：当前轮询或复制的事件序号。 */
        for (size_t i = 0; i < amount; i++)
            snapshot[n + i] = records[(head + n + i) % 64];
        n += amount;
    }
    /* 没有可完整交付的更新时返回零，不推进队首。 */
    if (n == 0)
        return 0;
    /* space：发起系统调用的当前任务空间。 */
    Space *space = task_current_space();
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_validate(space, address, capacity * 16, true);
    /* 用户内存检查或复制失败时停止，以免发布部分帧或消费未交付事件。 */
    if (rc != 0)
        return rc;
    rc = user_copy_out(space, address, snapshot, n * 16);
    /* 用户内存检查或复制失败时停止，以免发布部分帧或消费未交付事件。 */
    if (rc != 0)
        return rc;
    head = (head + n) % 64;
    count -= n;
    return (int64_t)n;
}
/* 依据 a7 将用户请求分派到帧显示或键盘输入处理。 */
int64_t graphics_syscall(struct trap_frame *frame) {
    /* 图形系统调用需要当前用户任务及其地址空间。 */
    if (task_current_id() == 0)
        return -38;
    /* 1033 是显示提交，另一条已分派至这里的 1034 读取输入。 */
    return frame->x[17] == 1033 ? display(frame) : input_read(frame);
}
