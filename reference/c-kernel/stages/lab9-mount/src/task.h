/** @file
 * @brief 任务从 ELF 得到自己的地址空间、第一条指令和用户栈。
 */

#ifndef REFERENCE_TASK_H
#define REFERENCE_TASK_H

#include "memory.h"

struct loaded_program {
    Space *space;
    uint64_t entry, sp;
};

/** @brief 成功后由任务接管装好的程序。装载到一半失败，装载器要把页还回去。 */
int elf_load(const uint8_t *elf, size_t bytes, struct loaded_program *out);

/** @brief 当前任务的空间。处理器在调度器里时返回 NULL。 */
Space *task_current_space(void);
int64_t user_syscall(struct trap_frame *frame);

/** @brief 这一步借用实验三的进入和返回路径，一次让一个程序跑到结束。 */
int user_execute_task_root(uint64_t root, uint64_t entry, uint64_t sp,
                           struct oslab_user_result *out);
#endif
