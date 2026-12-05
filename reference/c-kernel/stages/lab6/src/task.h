/** @file
 * @brief 用户程序有自己的栈。陷入内核以后，还有另一份栈要随任务一起保留。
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

/** @brief 任务号从 1 开始。返回 0 表示没有任务正在运行。 */
uint64_t task_current_id(void);

/** @brief 把处理器交回调度器。这个调用返回时，任务已经又轮到了。 */
void task_yield_current(void);

/** @brief 保存状态和原因，切走后才能释放它自己的栈。 */
_Noreturn void task_exit_current(int32_t status, uint32_t reason);
#endif
