/** @file
 * @brief 在用户地址空间和两种 Virtio 设备之间传送一帧像素或一批按键。
 */
#include "devices.h"
#include "memory.h"
#include "task.h"
#include <oslab/input.h>

static struct oslab_input keyboard;
static struct oslab_input_events events;

volatile uint32_t *oslab_gpu_mmio(void) {
    size_t cursor = 0;
    return device_find(16, &cursor);
}

/** @brief a0 到 a4 依次是用户地址、字节数、宽、高和格式。格式 1 为 BGRA8888。 */
static int64_t display(struct trap_frame *f) {
    uint64_t pointer = f->x[10], length = f->x[11], width = f->x[12], height = f->x[13];
    /* 先限制原始参数再相乘，这里的积最多是 3686400。 */
    if (f->x[14] != 1 || width == 0 || height == 0 || width > 1280 || height > 720 ||
        length != width * height * 4)
        return -OSLAB_EINVAL;
    Space *space = task_current_space();
    int rc = user_validate(space, pointer, length, false);
    if (rc != 0)
        return rc;

    /* 交 1 × 1 的图像时，这里只取四个字节。设备最小尺寸由驱动在自己的帧里补齐。 */
    uint8_t *frame = oslab_heap_alloc(length, 0);
    if (frame == NULL)
        return -OSLAB_ENOMEM;
    rc = user_copy_in(space, frame, pointer, length);
    if (rc == 0)
        rc = oslab_display_present(frame, length, (uint32_t)width, (uint32_t)height);
    oslab_heap_free(frame);
    return rc;
}

/** @brief 键盘和 tablet 都是 18 号设备，查询 KEY_A 位才能选出键盘。 */
int input_init(void) {
    if (keyboard.device.initialized)
        return 0;
    size_t cursor = 0;
    volatile uint32_t *r;
    while ((r = device_find(18, &cursor)) != NULL) {
        if (!oslab_vinput_has_key(r, 30))
            continue;
        if (!oslab_input_start(&keyboard, r, 1))
            return -OSLAB_EIO;
        oslab_printf("OSLAB_VIRTIO_INPUT_READY device_id=18 transport_version=2 "
                     "source=keyboard queue=64\n");
        return 0;
    }
    return -OSLAB_ENODEV;
}

/** @brief 等串口字节的间隙也可以收取键盘事件。 */
void graphics_poll(void) {
    if (keyboard.device.initialized)
        (void)oslab_input_poll(&keyboard, &events);
}

/** @brief peek 只取完整的更新。容量放不下队首一组时，返回 0，留待下次读取。 */
static int64_t input_read(struct trap_frame *f) {
    uint64_t address = f->x[10], capacity = f->x[11];
    if (capacity > UINT64_MAX / 16)
        return -OSLAB_EOVERFLOW;
    if (capacity < 1 || capacity > 16 || f->x[12] != 0)
        return -OSLAB_EINVAL;
    if (!keyboard.device.initialized)
        return -OSLAB_ENODEV;

    graphics_poll();
    struct oslab_input_record batch[16];
    size_t n = oslab_input_peek(&events, batch, capacity);
    if (!n)
        return 0;
    /* 检查用户声明的完整容量，只复制实际返回的记录。失败时队首不动。 */
    Space *space = task_current_space();
    int rc = user_validate(space, address, capacity * sizeof(batch[0]), true);
    if (rc != 0)
        return rc;
    rc = user_copy_out(space, address, batch, n * sizeof(batch[0]));
    if (rc != 0)
        return rc;
    return oslab_input_commit(&events, n) ? (int64_t)n : -OSLAB_EIO;
}

int64_t graphics_syscall(struct trap_frame *frame) {
    if (task_current_id() == 0)
        return -OSLAB_ENOSYS;
    return frame->x[17] == OSLAB_SYS_DISPLAY_SUBMIT ? display(frame) : input_read(frame);
}
