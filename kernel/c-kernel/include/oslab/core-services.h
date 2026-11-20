/** @file
 * @brief 创建任务、调度、使用 MiniFS 和消息队列。
 *
 * 这些函数由内核实现。传入的缓冲区和输出指针都在内核里。
 * 例如装入一个没有参数的程序时，先用 oslab_task_create() 取得任务号，
 * 再调用 oslab_task_run()，最后用 oslab_task_join() 回收任务并读取结果。
 */
#ifndef OSLAB_CORE_SERVICES_H
#define OSLAB_CORE_SERVICES_H

#include <stdint.h>
#include <oslab/abi.h>

/** @name 创建和回收任务
 * 两个创建函数都在返回前用完 ELF 和参数。成功返回 0，写出正任务号。
 * 任务槽可以复用，同一次开机内已经用过的任务号不能再分配。
 * 创建失败返回负错误码，归还已分配的资源，有效的任务号输出写成 0。
 * @{ */

/**
 * @brief 装入一份 elf_bytes 字节的 ELF。新程序从 argc = 0 开始。
 * @note 装载段触及 RTC 或 UART 的保留页时返回 -8，和其他 ELF 格式错误相同。
 */
int32_t oslab_task_create(const uint8_t *elf, uint64_t elf_bytes, uint64_t *out_task);

/** 创建带参数的任务时，调用者提供的一段 UTF-8 字节。 */
struct oslab_argument {
    const uint8_t *bytes; /**< 内容不含 NUL。长度为 0 时不读这里。 */
    uint64_t length;      /**< 不含末尾的 NUL，复制到用户栈时由内核补上。 */
};

/** @brief 把 argc 个参数复制到新任务的用户栈。共 1 到 32 项，包括调用者给的 argv[0]。 */
int32_t oslab_task_create_args(const uint8_t *elf, uint64_t elf_bytes, uint64_t argc,
                               const struct oslab_argument *argv, uint64_t *out_task);

/**
 * @brief 在调度回合之间借用任务的地址空间。
 * @note 不要自行销毁。调度回来后重新查一次，尤其是可能已被回收的子任务。
 * @return 成功返回 0。任务不存在或已回收返回 -2，输出指针为空返回 -22。失败保留原值。
 */
int32_t oslab_task_address_space(uint64_t task, void **out_space);

/** @brief 运行一个调度回合。任务让出、等待、被抢占或结束时，回到这里。 */
int32_t oslab_task_run_once(void);

/** @brief 调度到所有任务结束。就绪队列暂时为空时，仍要处理睡眠和输入等待。 */
int32_t oslab_task_run(void);

/**
 * @brief 等指定任务结束，切离它的页表和栈，回收资源后才写出结果。
 * @param task_id 要等待的任务号。等待期间可以调度其他任务。
 * @param out_status 正常退出时取 exit 参数的低 8 位。
 * @param out_reason 1 表示正常退出，2 表示用户异常。
 * @return 成功返回 0。再次等待已回收的任务返回 -2。失败保留两个输出。
 */
int32_t oslab_task_join(uint64_t task_id, int32_t *out_status, uint32_t *out_reason);

/** @brief 把前台输入交给一个存活任务。传 0 撤销指定。 */
int32_t oslab_task_set_stdin_owner(uint64_t task);
/** @} */

/** @name 挂载和查找文件
 * @{ */

/**
 * @brief 借用 image 指向的 image_bytes 字节可写内存，校验整份镜像后换根。
 * @note 保持内存有效，直到换根或卸载。挂载本身不改写镜像。
 * @return 成功返回 0。格式错误返回 -22，原来的根仍可用。
 */
int32_t oslab_minifs_mount(void *image, uint64_t image_bytes);

/** @brief 解除对镜像的借用。内存仍归调用者。 */
int32_t oslab_minifs_unmount(void);

/**
 * @brief 按 name 的前 name_bytes 字节查找，借出文件内容及其长度。
 * @note 文件被修改、换根或卸载后，不能再用原来的指针。
 * @return 成功返回 0。先查名称和参数，无效返回 -22。名称有效但未挂载或找不到文件，返回 -2。
 *         两个输出位置都有效时，查找失败会分别写入 NULL 和 0。
 */
int32_t oslab_minifs_lookup(const uint8_t *name, uint64_t name_bytes,
                          const uint8_t **out_file, uint64_t *out_bytes);
/** @} */

/** @name 消息队列和子任务的完成通知
 * owner 和 source 为 0 时表示内核，非零时必须是存活任务号。
 * queue 使用完整的 64 位队列号，包括槽号和代次。
 * @{ */

/** @brief 为 owner 建队列。成功写出队列号，失败把有效输出清零。 */
int32_t oslab_mq_create(uint64_t owner, uint64_t *out_queue);

/** @brief 以所有者身份删除队列。唤醒在此等待的任务，使旧队列号失效。 */
int32_t oslab_mq_destroy(uint64_t owner, uint64_t queue);

/** @brief 把 source 发出的一条普通消息放到队尾。队列已满时立即报错。 */
int32_t oslab_mq_send(uint64_t source, uint64_t queue, const struct oslab_mq_message *message);

/**
 * @brief 将子任务 child 的完成通知交给 owner 的队列。
 * @note owner 和 child 都是正任务号。提前删除队列会取消通知，子任务继续运行。
 */
int32_t oslab_task_bind_completion(uint64_t owner, uint64_t queue, uint64_t child);
/** @} */

#endif
