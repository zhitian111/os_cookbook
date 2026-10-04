/* 正常地址空间与用户复制接口：opaque句柄不暴露PTE、私有资源账本或TrapFrame。 */
#ifndef OSLAB_MEMORY_H
#define OSLAB_MEMORY_H
#include "../../lab3-traps/include/user-entry.h"
#include <stdint.h>
#define OSLAB_MEM_READ UINT64_C(1)
#define OSLAB_MEM_WRITE UINT64_C(2)
#define OSLAB_MEM_EXEC UINT64_C(4)
#define OSLAB_MEM_USER UINT64_C(8)
struct oslab_mapping {
    uint64_t physical;    /* 查找结果保留查询VA的页内偏移。 */
    uint64_t permissions; /* 上述语义标志，不是PTE的编码。 */
    uint64_t page_bytes;  /* 基础映射为4096。 */
};
int32_t oslab_page_alloc(uint64_t *physical);
int32_t oslab_page_free(uint64_t physical);
/* 成功0，耗尽-12，非法参数-22，未实现-38。失败不修改输出句柄。 */
int32_t oslab_space_create(void **space);
/* 仅销毁已切离的空间；归还其自有backing和页表，保留共享S-only映射。 */
int32_t oslab_space_destroy(void *space);
/* 成功后backing所有权从调用者移至space；失败仍由调用者持有。
 * VA/PA整页对齐，VA在公开用户可用区，权限不得W且无R；重复映射拒绝。 */
int32_t oslab_space_map(void *space,uint64_t va,uint64_t pa,uint64_t permissions);
/* 成功后backing交还调用者；销毁不能再次释放。失败不修改*physical。 */
int32_t oslab_space_unmap(void *space,uint64_t va,uint64_t *physical);
/* 0表示已映射，-2表示无映射；其他负errno区分非法地址/功能未实现。 */
int32_t oslab_space_lookup(void *space,uint64_t va,struct oslab_mapping *mapping);
/* 真实分配零页并原子提交整个范围；失败不新增leaf或泄漏backing/页表。 */
int32_t oslab_space_map_zeroed_range(void *space,uint64_t va,uint64_t pages,uint64_t permissions);
/* 完整预检在副作用前；成功返回length；非法范围-14，溢出-75。 */
int64_t oslab_space_copy_in(void *space,void *destination,uint64_t user_va,uint64_t length);
int64_t oslab_space_copy_out(void *space,uint64_t user_va,const void *source,uint64_t length);
/* NULL恢复启动S空间，非NULL激活该地址空间；真正切换需同步TLB。 */
int32_t oslab_space_activate(void *space);
/* 在space中运行entry/sp至正常exit或终止异常，恢复调用前S root后返回；事前已activate同一space时，同root返回且不额外刷新。
 * exit合法状态为0..INT32_MAX，返回该非负值；异常以负errno返回。
 * 这不是测试采样接口，不返回CSR/私有任务记录，也不接受评分callback。 */
int64_t oslab_space_run(void *space,uint64_t entry,uint64_t sp);
/* 正常同步执行并给出16字节功能终态，语义与oslab_user_run一致。
 * space必须是仍有效的正常空间；真正切根才同步，同root不替unmap失效。
 * rc<0尚未执行/out不变；rc0恢复原S上下文后给出exit/error，不返回监控现场。 */
int32_t oslab_space_execute(void *space, uint64_t entry, uint64_t sp,
                            struct oslab_user_result *out);
#endif
