/** @file
 * 已提供的GPU会话管理；内核只接入设备映射、DMA和用户边界。 */
#ifndef OSLAB_GRAPHICS_H
#define OSLAB_GRAPHICS_H
#include <stddef.h>
#include <stdint.h>
struct oslab_vgpu_dma_ops;
/* 内核实现：返回已发现并映射的GPU端点；没有可用设备时返回NULL。
 * 映射须覆盖4096字节，且在会话结束前持续有效。 */
/**
 * @brief 查找并借出已映射的 GPU 寄存器窗口，使用期间必须保持映射。
 * @return 返回端点基址，无可用设备时返回空指针。
 */
volatile uint32_t *oslab_gpu_mmio(void);
/* 内核实现：返回稳定的HAL回调表及借用上下文；没有实现时返回NULL，不改out_context。 */
const struct oslab_vgpu_dma_ops *oslab_dma_ops(void **out_context);
/* 以下函数由框架提供，共享同一份raw/display会话状态。
 * open独占已复位端点；失败不改输出。close须等待调用者的原始驱动完成复位。 */
/**
 * @brief 独占借出已经复位的 GPU 端点，供原始驱动使用。
 * @param out_mmio 接收独占的 GPU MMIO 映射基址。
 * @return 成功为 0；端点缺失、状态冲突或参数无效返回负 errno。
 */
int32_t oslab_gpu_open(volatile uint32_t **out_mmio);
/**
 * @brief 确认原始驱动复位设备及两个队列后归还相同端点。
 * @param mmio 打开时取得的同一 GPU MMIO 端点。
 * @return 成功为 0，失败为负 errno 并保留借用。
 */
int32_t oslab_gpu_close(volatile uint32_t *mmio);
/* 重复或冲突start返回-EBUSY；空闲stop返回0，raw占用时stop返回-EBUSY。
 * stop失败保留设备可能仍使用的DMA资源，不能继续打开新会话。 */
/**
 * @brief 独占端点并初始化显示会话。
 * @return 成功为 0，占用冲突为 -EBUSY。
 */
int32_t oslab_display_start(void);
/**
 * @brief 停止显示，确认复位成功后回收设备借用的资源。
 * @return 空闲或正常停止为 0，原始会话占用为 -EBUSY，设备停止失败为 -EIO。
 */
int32_t oslab_display_stop(void);
/* 提交已完成用户边界检查与复制的S态BGRA快照；不接受用户指针。
 * 长度必须等于width*height*4，宽高为设备快照尺寸，上界1280、720；
 * 较小的用户帧先在接入层扩展到至少16x16，用户ABI仍保留逻辑尺寸。
 * 成功0，参数错误-EINVAL，
 * 未启用或设备错误-EIO，帧资源不足-ENOMEM。返回后不再借用pixels。 */
/**
 * @brief 提交已复制到 S 态的 BGRA8888 完整帧并等待设备完成。
 * @param pixels 内核可读的 BGRA8888 像素快照。
 * @param bytes 此次操作的字节数。
 * @param width 每行像素数。
 * @param height 像素行数。
 * @return 成功为 0，尺寸无效为 -EINVAL，设备错误为 -EIO，内存不足为 -ENOMEM。
 */
int32_t oslab_display_present(const uint8_t *pixels, size_t bytes,
                              uint32_t width, uint32_t height);
#endif
