/* 正常物理页功能接口。所有地址为PA；这不是结果/事件回调表。 */
#ifndef OSLAB_PHYSICAL_PAGES_H
#define OSLAB_PHYSICAL_PAGES_H
#include <stdint.h>
/* 成功0；无空闲页-12；未实现-38；非法输出指针/参数-22。
 * alloc成功后调用者独占该页。失败不得改写*physical。
 * free只接受调用者仍持有的普通池整页；重复/非法free返回负errno。 */
int32_t oslab_page_alloc(uint64_t *physical);
int32_t oslab_page_free(uint64_t physical);
#endif
