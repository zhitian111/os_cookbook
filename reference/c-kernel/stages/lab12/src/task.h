/** @file
 * @brief 用户程序有自己的栈。陷入内核以后，还有另一份栈要随任务一起保留。
 */

#ifndef REFERENCE_TASK_H
#define REFERENCE_TASK_H

#include "kernel.h"
#include "memory.h"

#define TASK_CAPACITY 4

struct loaded_program {
    Space *space;
    uint64_t entry, sp, argc;
};

/** @brief 成功后由任务接管装好的程序。装载到一半失败，装载器要把页还回去。 */
int elf_load(const uint8_t *elf, size_t length, size_t argc, const struct oslab_argument *args,
             struct loaded_program *out);

/** @brief 程序准备好以后，若还需移交前台就调用 commit。成功后才把任务放进就绪队列。 */
int task_create_program(const uint8_t *elf, size_t length, size_t argc,
                        const struct oslab_argument *args, bool joinable,
                        int (*commit)(uint64_t, void *), void *ctx, uint64_t *out);

/** @brief 任务号从 1 开始。返回 0 表示没有任务正在运行。 */
uint64_t task_current_id(void);

/** @brief 当前任务的空间。处理器在调度器里时返回 NULL。 */
Space *task_current_space(void);
bool task_live(uint64_t id);
bool task_runnable(uint64_t id);
void task_block_queue(uint64_t queue);
void task_block_input(void);
void task_wake(uint64_t id);
bool task_has_input_waiters(void);

/** @brief 指定原读者的编号可以把它叫醒，让它发现自己已经不再拥有输入权。 */
void task_wake_input(uint64_t id);

/** @brief 把处理器交回调度器。这个调用返回时，任务已经又轮到了。 */
void task_yield_current(void);

/** @brief 保存状态和原因，切走后才能释放它自己的栈。 */
_Noreturn void task_exit_current(int32_t status, uint32_t reason);

/** @brief 给所有到期的任务排队，必要时标记本轮时间片已用完。 */
void task_timer(void);
int64_t task_sleep(struct trap_frame *frame);

/** @brief 汇编恢复寄存器以前检查帧里的 SPP，看是否该换一个任务。 */
void task_before_user_return(struct trap_frame *frame);
bool user_running(void);
bool user_handle_trap(struct trap_frame *frame);
int user_execute_root(uint64_t root, uint64_t entry, uint64_t sp,
                      struct oslab_user_result *out);
#endif
