/* 正常图形/DMA接入。HAL沿用已提供C驱动，不包含监控台账或事件hook。 */
#ifndef OSLAB_GRAPHICS_API_H
#define OSLAB_GRAPHICS_API_H
#include "oslab/virtio_gpu.h"
const struct oslab_vgpu_dma_ops *oslab_dma_ops(void **out_context);
/* open只取得独占、已发现并映射的端点；驱动初始化由调用者完成。
 * 已有系统display或raw会话返回-EBUSY；失败不改out。close只接受同一端点，
 * 且设备Status=0、两个QueueReady=0；未完成复位时保留会话。 */
int32_t oslab_gpu_open(volatile uint32_t **out_mmio);
int32_t oslab_gpu_close(volatile uint32_t *mmio);
int32_t oslab_display_start(void);
int32_t oslab_display_stop(void);
#endif
