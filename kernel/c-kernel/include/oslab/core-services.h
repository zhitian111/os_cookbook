/** @file
 * 正常内核功能接口；不含评分事件、私有状态或测试观察结构。 */
#ifndef OSLAB_CORE_SERVICES_H
#define OSLAB_CORE_SERVICES_H
#include <stdint.h>
#include <oslab/abi.h>
/* mount借用镜像至卸载，完整验证后才换根；失败保持旧根和输入字节。 */
/**
 * @brief 验证可写内存镜像的完整布局后，将其借为当前文件系统。
 * @param image 调用者持有的可写镜像首地址，借用持续到卸载或换根。
 * @param image_bytes 真实镜像的字节长度。
 * @return 成功为 0，失败返回负 errno 并保留先前根。
 */
int32_t oslab_minifs_mount(void *image,uint64_t image_bytes);
/* 无活动文件操作时调用；只解除借用，不释放调用者镜像。 */
/**
 * @brief 在无活动文件操作时解除对当前镜像的借用。
 * @return 成功为 0，错误为负 errno。
 */
int32_t oslab_minifs_unmount(void);
/**
 * @brief 按精确的名称字节查找文件并借出内容视图，内容变更、换根或卸载后视图失效。
 * @param name 要查找的名称字节。
 * @param name_bytes 名称中参与匹配的字节数。
 * @param out_file 有效的 S 态输出位置，接收指向文件内容的只读指针。
 * @param out_bytes 有效的 S 态输出位置，接收文件的实际字节数。
 * @return 成功为 0；两个输出位置均有效时，查找失败返回负 errno 并写回 NULL 和零。
 */
int32_t oslab_minifs_lookup(const uint8_t *name,uint64_t name_bytes,
                          const uint8_t **out_file,uint64_t *out_bytes);
/* 直接从精确ELF字节创建无参任务，argc=0；成功返回0，通过out_task发布正ID。
 * 失败返回负errno，将有效out_task置0并回滚本次资源。 */
/**
 * @brief 从给定的 ELF 字节创建无参数任务，在全部准备就绪后才发布任务 ID。
 * @param elf 可读 ELF 文件内容的首地址。
 * @param elf_bytes ELF 输入的精确字节数。
 * @param out_task 接收新发布的正任务 ID。
 * @return 成功为 0，失败为负 errno 并将有效任务输出置零。
 */
int32_t oslab_task_create(const uint8_t *elf,uint64_t elf_bytes,uint64_t *out_task);
/* 参数视图只借用至create_args返回，内容已复制进真实用户argv栈。
 * argc为1..32；每项非NUL字节串，长度按课程Arg ABI限制，创建失败out_task=0。 */
/** 一个启动参数的只读字节视图，由调用者借给任务创建接口。 */
struct oslab_argument {
    const uint8_t *bytes; /**< 调用期间借用的内核只读缓冲，参数内容可不以 NUL 结尾。 */
    uint64_t length;      /**< 参数正文的字节数，内核复制到用户栈时补上终止符。 */
};
/**
 * @brief 创建任务并将 argv 内容复制到新用户栈，返回后不再借用参数视图。
 * @param elf 可读 ELF 文件内容的首地址。
 * @param elf_bytes ELF 输入的精确字节数。
 * @param argc 初始参数个数，包含 argv[0]。
 * @param argv 含 argc 项的内核参数视图数组，每项单独给出首址和长度。
 * @param out_task 接收新发布的正任务 ID。
 * @return 成功为 0，失败为负 errno 并将有效任务输出置零。
 */
int32_t oslab_task_create_args(const uint8_t *elf,uint64_t elf_bytes,uint64_t argc,
                              const struct oslab_argument *argv,uint64_t *out_task);
/* 借用任务实际地址空间至join回收；失败out不变，借用空间不得destroy。 */
/**
 * @brief 借用任务的真实地址空间，调用者不可自行销毁它，join 回收后借用失效。
 * @param task 操作目标的任务 ID。
 * @param out_space 接收借用的地址空间句柄。
 * @return 成功为 0，失败为负 errno 且保留原输出。
 */
int32_t oslab_task_address_space(uint64_t task,void **out_space);
/* 真实执行一个调度回合，在yield/阻塞/抢占/exit后返回S；不返回测试状态。 */
/** @brief 执行一个调度回合，在让出、阻塞、抢占或退出后回到 S 态调用处。 */
int32_t oslab_task_run_once(void);
/* S态前台输入所有者：0解除，非0须为存活任务；退出时正常解除/移交。 */
/**
 * @brief 将前台输入交给存活任务，传入 0 时解除所有者。
 * @param task 操作目标的任务 ID。
 */
int32_t oslab_task_set_stdin_owner(uint64_t task);

/* 正常运行到真实终态，仍有阻塞任务不能假装完成；joinable任务的页保留至join。 */
/** @brief 驱动调度直到实际终态，阻塞任务仍等待自己的唤醒条件。 */
int32_t oslab_task_run(void);
/* 终止且安全切离栈/root、回收后返回；reason为1正常、2用户异常。 */
/**
 * @brief 等目标任务终止并切离它的地址空间和栈，回收后报告终止信息。
 * @param task 操作目标的任务 ID。
 * @param out_status 接收任务结束的状态值。
 * @param out_reason 接收结束原因，1 为正常退出，2 为异常终止。
 * @return 成功为 0，错误返回负 errno。
 */
int32_t oslab_task_join(uint64_t task,int32_t *out_status,uint32_t *out_reason);
/* 关联真实owner/child与普通完成队列；删除取消通知但不终止child。 */
/**
 * @brief 为子任务绑定拥有者的完成队列；子任务终止时投递完成记录。
 * @param owner 持有完成队列的存活任务 ID，必须大于零。
 * @param queue 携带槽号和代数的队列句柄。
 * @param child 处于可运行状态的子任务 ID。
 * @return 成功为 0，失败为负 errno。
 */
int32_t oslab_task_bind_completion(uint64_t owner,uint64_t queue,uint64_t child);
/**
 * @brief 为指定所有者分配有代数的队列句柄。
 * @param owner 队列所有者的任务 ID，0 表示 S 态内核自身。
 * @param out_queue 接收新分配的队列句柄。
 * @return 成功为 0，失败返回负 errno。
 */
int32_t oslab_mq_create(uint64_t owner,uint64_t *out_queue);
/* source/owner=0仅表示S态内核IPC；真实U任务ID始终为正数。 */
/**
 * @brief 将普通字节消息送到现有队列，可唤醒等待该队列的接收者。
 * @param source 发送者的任务 ID，0 表示 S 态内核。
 * @param queue 携带槽号和代数的队列句柄。
 * @param message 由发送方提供的消息头、有效长度及普通负载。
 * @return 成功为 0；非法消息、失效队列或容量不足等以负 errno 报告。
 */
int32_t oslab_mq_send(uint64_t source,uint64_t queue,const struct oslab_mq_message *message);
/**
 * @brief 由所有者销毁队列并唤醒等待者，使本代句柄失效。
 * @param owner 队列所有者的任务 ID，0 表示 S 态内核自身。
 * @param queue 携带槽号和代数的队列句柄。
 * @return 成功为 0，错误返回负 errno。
 */
int32_t oslab_mq_destroy(uint64_t owner,uint64_t queue);
#endif
