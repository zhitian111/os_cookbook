/** @file
 * @brief 内核和一个用户程序轮流使用处理器。把两处 oslab_task_switch 的参数排在一起看，一边保存的恰好是另一边要恢复的。
 */

#include "task.h"

#define STACK_SIZE (32 * 1024)

struct context {
    uint64_t ra, sp, s[12];
};

/* task_switch.S 先存 ra 和 sp，再从偏移 16 起保存 s0 到 s11。 */
_Static_assert(offsetof(struct context, ra) == 0, "ra 的偏移须与汇编一致");
_Static_assert(offsetof(struct context, sp) == 8, "sp 的偏移须与汇编一致");
_Static_assert(offsetof(struct context, s) == 16, "s 的偏移须与汇编一致");
_Static_assert(sizeof(struct context) == 112, "内核现场须与汇编一致");

static struct {
    bool present, current, exited;
    uint64_t id;
    int32_t status;
    uint32_t reason;
    struct loaded_program program;
    struct context context;
    _Alignas(16) uint8_t stack[STACK_SIZE];
} task;

static uint64_t next_id = 1;
static struct context caller;

extern void oslab_task_switch(struct context *old, const struct context *next);

extern _Noreturn void oslab_task_enter(uint64_t entry, uint64_t sp, uint64_t kernel_sp,
                                       uint64_t argc);

Space *task_current_space(void) {
    return task.current ? task.program.space : NULL;
}

uint64_t task_current_id(void) {
    return task.current ? task.id : 0;
}

/** @brief 这条任务第一次得到处理器时，ret 会跳到这里。内核栈顶留给下一次陷入。 */
static _Noreturn void enter(void) {
    uint64_t sp;
    __asm__ volatile("mv %0,sp" : "=r"(sp));
    oslab_task_enter(task.program.entry, task.program.sp, sp, 0);
}

/** @brief 传入 ELF 的实际长度，失败时不留下任务号。 */
int32_t oslab_task_create(const uint8_t *elf, uint64_t bytes, uint64_t *out) {
    if (!out)
        return -OSLAB_EINVAL;
    *out = 0;
    if (!elf || bytes > INT64_MAX)
        return -OSLAB_EINVAL;
    if (task.present)
        return -OSLAB_EAGAIN;
    if (next_id > INT64_MAX)
        return -OSLAB_EOVERFLOW;
    struct loaded_program program;
    int rc = elf_load(elf, bytes, &program);
    if (rc)
        return rc;
    memset(&task, 0, sizeof task);
    task.present = true;
    task.id = next_id++;
    task.program = program;
    task.context =
        (struct context){.ra = (uintptr_t)enter, .sp = (uintptr_t)task.stack + STACK_SIZE};
    *out = task.id;
    return 0;
}

/** @brief 借用任务正在用的地址空间。任务回收以后，这个句柄就不能再用了。 */
int32_t oslab_task_address_space(uint64_t id, void **out) {
    if (!out)
        return -OSLAB_EINVAL;
    if (!task.present || task.id != id)
        return -OSLAB_ENOENT;
    *out = task.program.space;
    return 0;
}

/** @brief 让程序运行到下一次让出或退出。第一次从 enter 开始，以后接在上次的换栈处。 */
int32_t oslab_task_run_once(void) {
    if (!task.present || task.current || task.exited)
        return -OSLAB_EBUSY;
    task.current = true;
    oslab_space_activate(task.program.space);
    oslab_task_switch(&caller, &task.context);
    return 0;
}

/** @brief 任务每次 yield 都回到这个循环，直到它退出。 */
int32_t oslab_task_run(void) {
    if (!task.present || task.current || task.exited)
        return -OSLAB_EBUSY;
    while (!task.exited) {
        int rc = oslab_task_run_once();
        if (rc)
            return rc;
    }
    return 0;
}

/** @brief 先切回启动页表，再从任务栈切回调用者的栈。下次被选中时，这个函数才真正返回。 */
static void return_to_caller(void) {
    task.current = false;
    oslab_space_activate(NULL);
    oslab_task_switch(&task.context, &caller);
}

/** @brief 只有一个任务也可以让出，下一次 run_once 再继续。 */
void task_yield_current(void) {
    return_to_caller();
}

_Noreturn void task_exit_current(int32_t status, uint32_t reason) {
    task.status = status;
    task.reason = reason;
    task.exited = true;
    return_to_caller();
    kernel_fail("退出的任务再次进入");
}

/** @brief 任务可能还没运行。等它结束并交还用户页以后，再写出退出结果。 */
int32_t oslab_task_join(uint64_t task_id, int32_t *out_status, uint32_t *out_reason) {
    if (!out_status || !out_reason)
        return -OSLAB_EINVAL;
    if (!task.present || task.id != task_id)
        return -OSLAB_ENOENT;
    if (!task.exited) {
        int rc = oslab_task_run();
        if (rc)
            return rc;
    }
    task.program.space->task_owned = false;
    int rc = space_destroy(task.program.space);
    if (rc)
        return rc;
    *out_status = task.status;
    *out_reason = task.reason;
    memset(&task, 0, sizeof task);
    return 0;
}
