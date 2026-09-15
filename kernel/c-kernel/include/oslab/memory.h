/** @file
 * 正常地址空间与用户复制接口：opaque句柄不暴露PTE、私有资源账本或TrapFrame。 */
#ifndef OSLAB_MEMORY_H
#define OSLAB_MEMORY_H
#include <stdint.h>
#include "user-entry.h"
/** 课程权限字的第 0 位表示读。将 1 左移 0 位得到此掩码，内核再换成硬件 PTE 位。 */
#define OSLAB_MEM_READ UINT64_C(1)
/** 课程权限字的第 1 位表示写。将 1 左移 1 位得到此掩码，内核再换成硬件 PTE 位。 */
#define OSLAB_MEM_WRITE UINT64_C(2)
/** 课程权限字的第 2 位表示执行。将 1 左移 2 位得到此掩码，内核再换成硬件 PTE 位。 */
#define OSLAB_MEM_EXEC UINT64_C(4)
/** 课程权限字的第 3 位表示用户态访问。将 1 左移 3 位得到此掩码，内核再换成硬件 PTE 位。 */
#define OSLAB_MEM_USER UINT64_C(8)
/** 一次成功地址翻译的结果；把物理地址、页权限和映射粒度一并交还调用者。 */
struct oslab_mapping {
    uint64_t physical;    /**< 查找结果保留查询VA的页内偏移。 */
    uint64_t permissions; /**< 上述语义标志，不是PTE的编码。 */
    uint64_t page_bytes;  /**< 基础映射为4096。 */
};
/**
 * @brief 从普通物理页池取出一个基础页，成功后所有权交给调用者。
 * @param physical 接收物理页首地址的可写位置。
 * @return 成功返回 0，失败返回负 errno 并保持输出。
 */
int32_t oslab_page_alloc(uint64_t *physical);
/**
 * @brief 归还当前由调用者持有的一整页。
 * @param physical 普通物理页的页首地址，单位为字节。
 * @return 成功返回 0，错误返回负 errno。
 */
int32_t oslab_page_free(uint64_t physical);
/* 成功0，耗尽-12，非法参数-22，未实现-38。失败不修改输出句柄。 */
/**
 * @brief 创建含必要内核映射的新用户地址空间。
 * @param space 接收新建空间句柄的可写输出位置。
 * @return 成功返回 0 并交付句柄，失败返回负 errno，保留原输出。
 */
int32_t oslab_space_create(void **space);
/* 仅销毁已切离的空间；归还其自有backing和页表，保留共享S-only映射。 */
/**
 * @brief 销毁已切离的地址空间，回收私有页表及仍归该空间的页。
 * @param space 由内核管理的地址空间句柄。
 * @return 成功为 0，失败返回负 errno。
 */
int32_t oslab_space_destroy(void *space);
/* 成功后backing所有权从调用者移至space；失败仍由调用者持有。
 * VA/PA整页对齐，VA在公开用户可用区，权限不得W且无R；重复映射拒绝。 */
/**
 * @brief 将整页物理内存映射到指定用户虚拟页；成功后 backing 归空间。
 * @param space 由内核管理的地址空间句柄。
 * @param va 请求位置的用户虚拟地址，映射与撤销时须页对齐。
 * @param pa 基础页的物理首地址，按页对齐。
 * @param permissions 课程 R、W、X、U 语义位的组合，映射时转换为页表编码。
 * @return 成功为 0，地址已占用或参数无效等失败返回负 errno，所有权留在调用方。
 */
int32_t oslab_space_map(void *space,uint64_t va,uint64_t pa,uint64_t permissions);
/* 成功后backing交还调用者；销毁不能再次释放。失败不修改*physical。 */
/**
 * @brief 撤销一页映射并把物理页交还给调用者。
 * @param space 由内核管理的地址空间句柄。
 * @param va 请求位置的用户虚拟地址，映射与撤销时须页对齐。
 * @param physical 接收物理页首地址的可写位置。
 * @return 成功为 0，失败为负 errno 且保留原输出。
 */
int32_t oslab_space_unmap(void *space,uint64_t va,uint64_t *physical);
/* 0表示已映射，-2表示无映射；其他负errno区分非法地址/功能未实现。 */
/**
 * @brief 在指定空间中查询含页内偏移的地址翻译与访问权限。
 * @param space 由内核管理的地址空间句柄。
 * @param va 请求位置的用户虚拟地址，映射与撤销时须页对齐。
 * @param mapping 接收含页内偏移的物理地址、语义权限和页长的输出对象。
 * @return 成功为 0，无映射为 -ENOENT，其他错误返回相应负 errno。
 */
int32_t oslab_space_lookup(void *space,uint64_t va,struct oslab_mapping *mapping);
/* 真实分配零页并原子提交整个范围；失败不新增leaf或泄漏backing/页表。 */
/**
 * @brief 为整段连续虚拟页分配清零 backing，失败时撤销这次新增的页和页表。
 * @param space 由内核管理的地址空间句柄。
 * @param va 请求位置的用户虚拟地址，映射与撤销时须页对齐。
 * @param pages 连续基础页的个数，每页 4096 字节。
 * @param permissions 课程 R、W、X、U 语义位的组合，映射时转换为页表编码。
 * @return 整个范围可用时返回 0，失败返回负 errno。
 */
int32_t oslab_space_map_zeroed_range(void *space,uint64_t va,uint64_t pages,uint64_t permissions);
/* 完整预检在副作用前；成功返回length；非法范围-14，溢出-75。 */
/**
 * @brief 先验证整个用户源区间可读，再将内容复制到内核缓冲。
 * @param space 由内核管理的地址空间句柄。
 * @param destination 容纳完整结果的可写目的区间。
 * @param user_va 用户缓冲区起始虚拟地址，在指定地址空间校验。
 * @param length 要处理的字节数。
 * @return 成功返回复制字节数，失败返回负 errno，保留目的区原有内容。
 */
int64_t oslab_space_copy_in(void *space,void *destination,uint64_t user_va,uint64_t length);
/**
 * @brief 先验证整个用户目的区间可写，再从内核缓冲复制。
 * @param space 由内核管理的地址空间句柄。
 * @param user_va 用户缓冲区起始虚拟地址，在指定地址空间校验。
 * @param source 提供要复制字节的只读源区间。
 * @param length 要处理的字节数。
 * @return 成功返回复制字节数，失败返回负 errno，避免写入部分前缀。
 */
int64_t oslab_space_copy_out(void *space,uint64_t user_va,const void *source,uint64_t length);
/* NULL恢复启动S空间，非NULL激活该地址空间；真正切换需同步TLB。 */
/**
 * @brief 切换当前页表根，需要时使旧地址翻译失效；空句柄恢复启动根。
 * @param space 由内核管理的地址空间句柄。
 * @return 成功返回 0，错误返回负 errno。
 */
int32_t oslab_space_activate(void *space);
/* 在space中运行entry/sp至正常exit或终止异常，恢复调用前的S态页表根。
 * 调用前已activate同一space时，进入和返回不得额外刷新TLB；映射操作自己负责失效。
 * exit合法状态为0..INT32_MAX，返回该非负值；异常以负errno返回。
 * 这不是测试采样接口，不返回CSR/私有任务记录，也不接受评分callback。 */
/**
 * @brief 同步运行指定空间内的入口，终止后恢复调用前的内核页表。
 * @param space 由内核管理的地址空间句柄。
 * @param entry 用户入口的虚拟字节地址，须满足指令对齐。
 * @param sp 用户初始栈顶虚拟地址，按 16 字节对齐。
 * @return 正常退出为非负状态，异常为负 errno。
 */
int64_t oslab_space_run(void *space,uint64_t entry,uint64_t sp);
/* 同步运行结果：rc<0未执行且out不变；rc0返回实际退出或错误原因。 */
/**
 * @brief 同步执行并返回可区分退出和异常的结果。
 * @param space 由内核管理的地址空间句柄。
 * @param entry 用户入口的虚拟字节地址，须满足指令对齐。
 * @param sp 用户初始栈顶虚拟地址，按 16 字节对齐。
 * @param out 接收实际 U 态终止状态和原因的 S 态可写对象。
 * @return 未进入时为负 errno 且 out 不变，执行并回到调用者后为 0。
 */
int32_t oslab_space_execute(void *space,uint64_t entry,uint64_t sp,struct oslab_user_result *out);
/* 正常用户堆：初始化页对齐break；raw brk查询0，失败保留旧break。
 * 主课程按基础brk约定立即分配所需零页。 */
/**
 * @brief 为指定用户空间设定初始页对齐的 break。
 * @param space 由内核管理的地址空间句柄。
 * @param initial 初始用户堆的页对齐虚拟地址。
 * @return 成功为 0，错误返回负 errno。
 */
int32_t oslab_space_brk_init(void *space,uint64_t initial);
/**
 * @brief 调整用户堆的字节边界，增长涉及新页时按基础页分配并清零。
 * @param space 由内核管理的地址空间句柄。
 * @param requested 期望的用户堆右开字节边界，传 0 表示查询。
 * @return 请求为零时查询当前边界，成功返回新边界，失败返回旧值。
 */
uint64_t oslab_space_brk(void *space,uint64_t requested);
#endif
