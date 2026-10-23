/** @file
 * @brief 用户空间、物理页台账和数据复制的内部接口。
 */
#ifndef REFERENCE_MEMORY_H
#define REFERENCE_MEMORY_H
#include "kernel.h"
/* 每个Space唯一拥有低位页表和用户backing；高位框架映射仅共享。 */
/** @brief 地址空间对象，保存私有根和用户物理页所有者信息。 */
typedef struct space {
    uint64_t root; /**< Sv39 根页表的物理字节地址，写 satp 时换算为 PPN。 */
    uint32_t user; /**< 本空间的用户标识，数据页以 user + 3 标记归属。 */
    bool task_owned, /**< 为真时回收责任属于任务，公开销毁接口须拒绝独立销毁。 */
        heap_ready; /**< 已经设置初始堆边界才允许调用 brk 改变它。 */
    uint64_t heap_min, /**< 用户堆最小 break，对应装载段之后的起始地址。 */
        heap_break; /**< 当前堆的字节末界；映射范围向上取整到整页。 */
} Space;
/**
 * @brief 创建私有根页表并接入内核共享映射，全部建立成功后才交付空间对象。
 * @param user 地址空间的数据页所有者编号。
 * @param task_owned 为真时由任务承担空间的销毁责任。
 * @param out 完整创建成功后写入新空间的句柄。
 * @return 成功返回 0；失败返回负错误码。
 */
int space_new(uint32_t user, bool task_owned, Space **out);
/**
 * @brief 释放非活动空间的私有用户页及页表，释放前先断开共享高位根项。
 * @param space 操作所属的内核地址空间描述符。
 * @return 成功返回 0；失败返回负错误码。
 */
int space_destroy(Space *space);
/**
 * @brief 分配清零页、可选复制初始字节并负责失败回收，成功后将页映射给用户。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param flags 课程 ABI 的 R、W、X、U 语义权限。
 * @param source 要复制的内核内存起点。
 * @param length 可使用或请求处理的字节数。
 * @return 成功返回 0；失败返回负错误码。
 */
int space_new_page(Space *space, uint64_t va, uint64_t flags, const void *source, size_t length);
/**
 * @brief 查询一字节所在的用户地址映射，给出含页内偏移的物理地址、权限和页大小。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param out 输出此地址的物理地址、权限和叶子页大小。
 * @return 成功返回 0；失败返回负错误码。
 */
int space_lookup(Space *space, uint64_t va, struct oslab_mapping *out);
/**
 * @brief 检查请求覆盖的各用户页均具有正确权限和归属，包括首尾不完整页。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param length 可使用或请求处理的字节数。
 * @param to_user 为真时验证用户写权限或写向用户，否则验证读权限或从用户读取。
 * @return 成功返回 0；失败返回负错误码。
 */
int user_validate(Space *space, uint64_t va, uint64_t length, bool to_user);
/**
 * @brief 预检用户源区间后，将完整内容复制到内核缓冲区。
 * @param space 操作所属的内核地址空间描述符。
 * @param dst 内核可写目标区，至少容纳 length 字节。
 * @param va 操作对应的用户虚拟字节地址。
 * @param length 可使用或请求处理的字节数。
 * @return 成功返回 0；失败返回负错误码。
 */
int user_copy_in(Space *space, void *dst, uint64_t va, size_t length);
/**
 * @brief 预检用户目标区间后，将内核字节复制到对应用户页。
 * @param space 操作所属的内核地址空间描述符。
 * @param va 操作对应的用户虚拟字节地址。
 * @param src 内核可读源区，包含至少 length 字节。
 * @param length 可使用或请求处理的字节数。
 * @return 成功返回 0；失败返回负错误码。
 */
int user_copy_out(Space *space, uint64_t va, const void *src, size_t length);
/**
 * @brief 按对齐和所有者查找连续空闲页，逐页清零成功后才交付物理起址。
 * @param owner 物理页台账中的非零所有权标记。
 * @param count 处理的连续基本页数，每页 4096 字节。
 * @param alignment 请求的起址对齐，单位为字节。
 * @param out 输出新分配区间的物理页起址。
 * @return 成功返回 0；失败返回负错误码。
 */
int physical_alloc(uint32_t owner, size_t count, size_t alignment, uint64_t *out);
/**
 * @brief 验证整段的所有权后统一归还，避免遇到错误时只释放前缀。
 * @param pa 页对齐的物理字节地址。
 * @param count 处理的连续基本页数，每页 4096 字节。
 * @param owner 物理页台账中的非零所有权标记。
 * @return 成功返回 0；失败返回负错误码。
 */
int physical_free(uint64_t pa, size_t count, uint32_t owner);
/**
 * @brief 核对旧所有者并转移一页的所有权，物理地址与页内容保留。
 * @param pa 页对齐的物理字节地址。
 * @param old_owner 转移前必须匹配的台账标记。
 * @param new_owner 取得此页的非零台账标记。
 * @return 成功返回 0；失败返回负错误码。
 */
int physical_transfer(uint64_t pa, uint32_t old_owner, uint32_t new_owner);
/**
 * @brief 通过临时窗口传输指定物理页内的字节，访问区间不能跨页。
 * @param pa 页对齐的物理字节地址。
 * @param offset 从物理页或租约起址算起的字节偏移。
 * @param out 用于接收已复制字节的内核缓冲区。
 * @param length 可使用或请求处理的字节数。
 * @return 成功返回 0；失败返回负错误码。
 */
int physical_read(uint64_t pa, size_t offset, void *out, size_t length);
/**
 * @brief 通过临时窗口传输指定物理页内的字节，访问区间不能跨页。
 * @param pa 页对齐的物理字节地址。
 * @param offset 从物理页或租约起址算起的字节偏移。
 * @param source 要复制的内核内存起点。
 * @param length 可使用或请求处理的字节数。
 * @return 成功返回 0；失败返回负错误码。
 */
int physical_write(uint64_t pa, size_t offset, const void *source, size_t length);
/**
 * @brief 将连续物理页映入内核 DMA 窗口，使 CPU 可与设备共享数据。
 * @param pa 页对齐的物理字节地址。
 * @param count 处理的连续基本页数，每页 4096 字节。
 * @return 内核映射虚拟起址，无法映射时为 0。
 */
uint64_t physical_dma_map(uint64_t pa, size_t count);
/**
 * @brief 先核对全部 DMA 叶子，再撤销相应映射并同步本地 TLB。
 * @param pa 页对齐的物理字节地址。
 * @param count 处理的连续基本页数，每页 4096 字节。
 * @return 成功返回 0；失败返回负错误码。
 */
int physical_dma_unmap(uint64_t pa, size_t count);
/**
 * @brief 在启动根表安装 DMA 子树，供需要共享该窗口的地址空间引用。
 * @return DMA 窗口的根项值，安装冲突时为 0。
 */
uint64_t physical_dma_root_pte(void);
/**
 * @brief 仅在根配置改变时安装 satp 并执行全地址转换同步。
 * @param next 完整的下一 satp 值，含模式和根 PPN。
 */
void space_activate_satp(uint64_t next);
#endif
