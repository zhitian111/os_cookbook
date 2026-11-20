/** @file
 * @brief 实验十二的 GPU 接口。内核提供前两个函数，其余由课程驱动提供。
 *
 * 直接驱动 GPU 和启动显示服务都要独占同一台设备。结束一种用法再换另一种。
 */
#ifndef OSLAB_GRAPHICS_H
#define OSLAB_GRAPHICS_H
#include <stddef.h>
#include <stdint.h>

struct oslab_vgpu_dma_ops;

/** @brief 返回映射到内核的 4096 字节 GPU 寄存器窗口。设备不可用时返回 NULL。 */
volatile uint32_t *oslab_gpu_mmio(void);

/**
 * @brief 借出 DMA 回调表和上下文。设备仍在使用期间，两者都要有效。
 * @return 尚未接入时返回 NULL，保留 out_context 中的原值。
 */
const struct oslab_vgpu_dma_ops *oslab_dma_ops(void **out_context);

/**
 * @brief 独占复位完成的 GPU，写出寄存器窗口的地址。
 * @return 成功返回 0。没有设备返回 -19，设备忙或未复位返回 -16，
 *         输出为空返回 -22，设备准备失败返回 -5。失败保留原输出。
 */
int32_t oslab_gpu_open(volatile uint32_t **out_mmio);

/**
 * @brief 传入打开时借到的同一地址。先复位设备，等设备状态和两个队列的 QueueReady 都回到 0。
 * @return 成功返回 0。地址不对返回 -22，复位未完成返回 -16，原借用仍有效。
 */
int32_t oslab_gpu_close(volatile uint32_t *mmio);

/** @brief 启动显示服务。成功返回 0，重复启动或设备已被占用返回 -16。 */
int32_t oslab_display_start(void);

/**
 * @brief 停止显示，确认设备复位后回收内存。未启动时也返回 0。
 * @return 设备由直接调用者占用时返回 -16。复位失败返回 -5，并保留设备可能还在使用的页。
 */
int32_t oslab_display_stop(void);

/**
 * @brief 提交一帧图像。驱动在返回前用完内核缓冲区。
 * @param pixels 内核中的 BGRA8888 像素，行与行之间没有填充。用户数据先校验再复制到这里。
 * @param bytes 等于 width * height * 4。
 * @param width 逻辑列数，1 到 1280。
 * @param height 逻辑行数，1 到 720。任一维不足 16 时，驱动在设备端复制边缘像素。
 * @return 成功返回 0。尺寸或长度无效返回 -22，内存不足返回 -12，未启动或设备错误返回 -5。
 */
int32_t oslab_display_present(const uint8_t *pixels, size_t bytes,
                              uint32_t width, uint32_t height);
#endif
