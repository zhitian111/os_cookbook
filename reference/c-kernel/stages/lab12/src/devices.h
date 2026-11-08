/** @file
 * @brief 固定机器设备窗口的枚举接口。
 */
#ifndef REFERENCE_DEVICES_H
#define REFERENCE_DEVICES_H
#include "kernel.h"
/**
 * @brief 从游标指定的 MMIO 槽开始探测，匹配现代传输版本及设备 ID。
 * @param id VirtIO 设备类型编号，由设备标识寄存器报告。
 * @param cursor 输入下一个待探测的窗口序号；每检查一个窗口就向后推进。
 * @return 匹配设备的寄存器基址，遍历结束返回 NULL。
 */
volatile uint32_t *device_find(uint32_t id, size_t *cursor);
#endif
