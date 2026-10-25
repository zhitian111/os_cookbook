/** @file
 * 课程固定堆布局：同一保留物理区域的物理/高位虚拟边界，共 16 MiB。
 * 分配器使用虚拟地址；链接脚本可用边界必须落在这段 reservation 内。 */
#ifndef OSLAB_HEAP_LAYOUT_H
#define OSLAB_HEAP_LAYOUT_H
#include <stdint.h>
/** 启动页表为堆物理区建立的高地址别名，从该虚拟地址开始分配内核对象。 */
#define OSLAB_HEAP_LAYOUT_VIRT_START UINT64_C(0xffffffc002012000)
/** 高地址别名首址加 16 MiB 得到的右开端点；初始化另检验实际映射末尾。 */
#define OSLAB_HEAP_LAYOUT_VIRT_RESERVED_END UINT64_C(0xffffffc003012000)
/** 启动布局指定的堆物理首址，位于为内核映像等保留区之后。 */
#define OSLAB_HEAP_LAYOUT_PHYS_START UINT64_C(0x82012000)
/** 从物理首址向后保留 16 MiB，这个右开端点不属于堆。 */
#define OSLAB_HEAP_LAYOUT_PHYS_RESERVED_END UINT64_C(0x83012000)
/** 固定堆的启动映射按 Sv39 基础页计，一页为 2 的 12 次方字节。 */
#define OSLAB_HEAP_LAYOUT_PAGE_SIZE UINT64_C(4096)
#endif
