/** @file
 * @brief 对接 VirtIO 设备库的 DMA 接口。
 */
#ifndef REFERENCE_DMA_H
#define REFERENCE_DMA_H
#include "kernel.h"
#include <oslab/virtio_gpu.h>
#include <oslab/virtio_input.h>
/** @brief 键盘设备库借用页、同步访问和归还页的回调表。 */
extern const struct oslab_vinput_dma_ops input_dma_ops;
#endif
