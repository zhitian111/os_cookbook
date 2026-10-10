/* 正常内核功能接口；不含评分事件、私有状态或测试观察结构。 */
#ifndef OSLAB_CORE_SERVICES_H
#define OSLAB_CORE_SERVICES_H
#include <stdint.h>
#include <oslab/abi.h>
int32_t oslab_minifs_mount(void *image,uint64_t image_bytes);
int32_t oslab_minifs_unmount(void);
int32_t oslab_minifs_lookup(const uint8_t *name,uint64_t name_bytes,
                          const uint8_t **out_file,uint64_t *out_bytes);
int32_t oslab_task_create(const uint8_t *elf,uint64_t elf_bytes,uint64_t *out_task);
/* 参数视图只借用至create_args返回，内容已复制进真实用户argv栈。
 * argc为1..32；每项非NUL字节串，长度按课程Arg ABI限制，创建失败out_task=0。 */
struct oslab_argument { const uint8_t *bytes; uint64_t length; };
int32_t oslab_task_create_args(const uint8_t *elf,uint64_t elf_bytes,uint64_t argc,
                              const struct oslab_argument *argv,uint64_t *out_task);
/* 借用任务实际地址空间至join回收；失败out不变，借用空间不得destroy。 */
int32_t oslab_task_address_space(uint64_t task,void **out_space);
/* 真实执行一个调度回合，在yield/阻塞/抢占/exit后返回S；不返回测试状态。 */
int32_t oslab_task_run_once(void);
/* S态前台输入所有者：0解除，非0须为存活任务；退出时正常解除/移交。 */
int32_t oslab_task_set_stdin_owner(uint64_t task);

int32_t oslab_task_run(void);
int32_t oslab_task_join(uint64_t task,int32_t *out_status,uint32_t *out_reason);
int32_t oslab_task_bind_completion(uint64_t owner,uint64_t queue,uint64_t child);
int32_t oslab_mq_create(uint64_t owner,uint64_t *out_queue);
/* source/owner=0仅表示S态内核IPC；真实U任务ID始终为正数。 */
int32_t oslab_mq_send(uint64_t source,uint64_t queue,const struct oslab_mq_message *message);
int32_t oslab_mq_destroy(uint64_t owner,uint64_t queue);
#endif
