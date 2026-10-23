/** @file
 * 已提供堆的内部固定地址布局；与启动映射和链接脚本共同维护。
 * PHYS 是物理保留区，VIRT 是内核高位别名；两端之差均为 16 MiB。
 * 实际可用末尾由 __kernel_heap_usable_end 指定，必须在保留区内且按页对齐。
 * 普通堆调用者使用 framework.h 的 API，无需依赖这些内部边界。 */
#ifndef OSLAB_HEAP_LAYOUT_H
#define OSLAB_HEAP_LAYOUT_H

#include <stdint.h>

/** 启动页表为堆物理区建立的高地址别名，从该虚拟地址开始分配内核对象。 */
#define OSLAB_HEAP_LAYOUT_VIRT_START UINT64_C(18446743798865272832)
/** 高地址别名首址加 16 MiB 得到的右开端点；初始化另检验实际映射末尾。 */
#define OSLAB_HEAP_LAYOUT_VIRT_RESERVED_END UINT64_C(18446743798882050048)
/** 启动布局指定的堆物理首址，位于为内核映像等保留区之后。 */
#define OSLAB_HEAP_LAYOUT_PHYS_START UINT64_C(2181111808)
/** 从物理首址向后保留 16 MiB，这个右开端点不属于堆。 */
#define OSLAB_HEAP_LAYOUT_PHYS_RESERVED_END UINT64_C(2197889024)
/** 固定堆的启动映射按 Sv39 基础页计，一页为 2 的 12 次方字节。 */
#define OSLAB_HEAP_LAYOUT_PAGE_SIZE UINT64_C(4096)
#endif
