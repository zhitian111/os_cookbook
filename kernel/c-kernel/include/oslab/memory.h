/** @file
 * @brief 普通页、用户地址空间和用户堆。
 *
 * 先用 oslab_page_alloc() 取到物理页，再用 oslab_space_map() 把它交给地址空间。
 * 只有撤销映射拿回这张页后，调用者才能直接归还它。
 * 这里的接口由内核实现。返回 int32_t 的操作成功时返回 0，失败返回负错误码并保留输出原值。
 */
#ifndef OSLAB_MEMORY_H
#define OSLAB_MEMORY_H

#include <stdint.h>
#include "user-entry.h"

/* 调用接口时使用这四个位。填入 Sv39 页表前，再换成硬件规定的位号。 */
#define OSLAB_MEM_READ  UINT64_C(1)
#define OSLAB_MEM_WRITE UINT64_C(2)
#define OSLAB_MEM_EXEC  UINT64_C(4)
#define OSLAB_MEM_USER  UINT64_C(8)

/** 对应用户虚拟地址的那一个字节在哪里，允许怎样访问？ */
struct oslab_mapping {
    uint64_t physical;    /**< 包含页内偏移的完整物理地址。 */
    uint64_t permissions; /**< R、W、X、U 的组合。 */
    uint64_t page_bytes;  /**< 叶项覆盖的字节数。普通用户页为 4096。 */
};

/** @brief 取一张普通页，写出页首物理地址。页池耗尽时返回 -12。 */
int32_t oslab_page_alloc(uint64_t *physical);

/** @brief 归还一张普通页。地址未对齐、已归还或页不归调用者时返回 -22。 */
int32_t oslab_page_free(uint64_t physical);

/** @brief 创建一个私有用户地址空间，写出它的句柄。 */
int32_t oslab_space_create(void **space);

/** @brief 切到其他页表后再销毁空间。回收私有页，保留共享的内核映射。销毁当前空间返回 -16。 */
int32_t oslab_space_destroy(void *space);

/**
 * @brief 把物理页 pa 映到用户地址 va。两个地址都要按页对齐。
 * @note permissions 必须包含 U，至少允许读、写、执行中的一项，允许写还要允许读。
 * @return 已有映射（包括 RTC、UART 的保留页）返回 -17。失败后页仍归调用者。
 */
int32_t oslab_space_map(void *space, uint64_t va, uint64_t pa, uint64_t permissions);

/** @brief 撤销 va 处的映射，使旧翻译失效，再交还页首物理地址。没有映射返回 -2。 */
int32_t oslab_space_unmap(void *space, uint64_t va, uint64_t *physical);

/** @brief 查询页内任意字节的映射，保留页内偏移。没有映射返回 -2。 */
int32_t oslab_space_lookup(void *space, uint64_t va, struct oslab_mapping *mapping);

/**
 * @brief 从 va 起为连续的 pages 个虚拟页分配清零的物理页。
 * @note 中途失败要撤销本次新添的映射，归还数据页和页表页，保留先前的映射和数据。
 */
int32_t oslab_space_map_zeroed_range(void *space, uint64_t va, uint64_t pages,
                                     uint64_t permissions);

/** @name 在用户空间和内核之间复制
 * 成功返回复制的字节数。长度为 0 时不访问数据指针。
 * 长度或地址计算溢出返回 -75，缺页、权限不足或越界返回 -14。
 * 要先检查整个范围。即使只在最后一页出错，目的区的第一个字节也不能改变。
 * @{ */

/** @brief 从用户地址 user_va 读取 length 字节，写入内核的 destination。 */
int64_t oslab_space_copy_in(void *space, void *destination, uint64_t user_va, uint64_t length);

/** @brief 从内核的 source 读取 length 字节，写入用户地址 user_va。 */
int64_t oslab_space_copy_out(void *space, uint64_t user_va, const void *source, uint64_t length);
/** @} */

/** @brief 切换地址空间。传 NULL 回到启动页表。根没有变化时保留已有地址翻译。 */
int32_t oslab_space_activate(void *space);

/**
 * @brief 从 entry 进入用户态，运行到 exit 或同步异常，恢复原来的内核上下文。
 * @param space 在本次调用期间保持有效的地址空间。
 * @param entry 第一条用户指令的地址，按 2 字节对齐。
 * @param sp 初始用户栈顶，按 16 字节对齐。
 * @param out 内核中可写的 16 字节结果。
 * @return 进入用户态后返回 0，由 out 区分退出和故障。进入前失败则返回负错误码。
 */
int32_t oslab_space_execute(void *space, uint64_t entry, uint64_t sp,
                            struct oslab_user_result *out);

/** @brief 记下按页对齐的用户堆起点，先不分配页。重复初始化返回 -17。 */
int32_t oslab_space_brk_init(void *space, uint64_t initial);

/**
 * @brief 按字节移动堆尾。requested 为 0 时查询当前堆尾。
 * @return 成功返回新堆尾，失败返回原值。空间不存在或还没初始化时返回 0。
 */
uint64_t oslab_space_brk(void *space, uint64_t requested);

#endif
