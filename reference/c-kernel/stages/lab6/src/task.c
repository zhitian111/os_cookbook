/** @file
 * @brief 组织任务的创建、运行和退出，管理每个任务的用户地址空间。
 */
/* 单任务协作：yield把本任务内核栈留住，run_once从其续点恢复。
 * 下一单元才扩展到多任务就绪队列、时间片与阻塞等待。 */
#include "task.h"
/** @brief 每个任务独占 32 KiB 的内核栈，保存 S 调用链和 U 陷阱帧。 */
#define STACK_SIZE (32 * 1024)
/** @brief 跨内核上下文切换保存的返回地址、栈和 callee-saved 寄存器。 */
struct context {
    uint64_t ra, /**< 内核函数恢复执行时使用的返回地址。 */
    sp, /**< 内核栈指针，跨切换后需要从相同调用深度继续。 */
    s[12]; /**< RV64 ABI 规定的 s0～s11，共十二个。 */
};
/** @brief 记录本阶段唯一用户任务的生命周期及其私有执行现场。 */
static struct {
    bool present, /**< 单任务槽是否已被成功创建的任务占用。 */
        current, /**< 单任务阶段当前是否正处于该任务的执行路径。 */
        exited; /**< 标明该任务已经终止，可通过 join 取得结果。 */
    uint64_t id; /**< 已发布任务的可见 ID。 */
    int32_t status; /**< 已退出任务的状态码。 */
    uint32_t reason; /**< 终止原因编码，区分正常退出与异常。 */
    struct loaded_program program; /**< 已装载程序及其私有空间与 U 初始现场。 */
    struct context context; /**< 单任务让出时保存的 S 现场。 */
    _Alignas(16) uint8_t stack[STACK_SIZE]; /**< 每个任务独占的 S 栈，栈顶满足 16 字节对齐。 */
} task;
/** @brief 将分配的下一个任务 ID，0 预留给内核。 */
static uint64_t next_id = 1;
/** @brief 调度器或阶段调用者自己的 S 态续执行现场。 */
static struct context caller;
/**
 * @brief 保存旧内核现场并恢复目标现场，按 RV64 ABI 切换 ra、sp 和被调用者保存寄存器。
 * @param old 输出切走任务的返回地址、栈指针及 callee-saved 寄存器。
 * @param next 要恢复执行的目标 S 上下文。
 */
extern void oslab_task_switch(struct context *old, const struct context *next);
/**
 * @brief 在 sscratch 中记录本任务内核栈，设置用户 PC 与栈并以 sret 首次进入任务。
 * @param entry 第一条用户指令的虚拟地址。
 * @param sp 进入 U 态后使用的用户虚拟栈顶，满足 16 字节对齐。
 * @param kernel_sp 供 sscratch 使用的 S 栈顶虚拟地址。
 */
extern _Noreturn void oslab_task_enter(uint64_t entry, uint64_t sp, uint64_t kernel_sp);
/* 只有正在执行用户任务时才借出其地址空间。 */
/* 取得当前用户任务的地址空间。 */
Space *task_current_space(void) { return task.current ? task.program.space : NULL; }
/* 单任务正在运行时返回它的 ID，在 S 调用者侧返回零。 */
/* 读取当前正在运行的任务 ID。 */
uint64_t task_current_id(void) { return task.current ? task.id : 0; }
/** @brief 在新任务内核栈上准备首次进入 U 态所需的寄存器和返回栈。 */
static _Noreturn void enter(void) {
    /* sp：当前实际 S 栈指针，供安全回收或首次陷阱返回。 */
    uint64_t sp;
    __asm__ volatile("mv %0,sp" : "=r"(sp));
    oslab_task_enter(task.program.entry, task.program.sp, sp);
}
/* 根据给定 ELF 创建无参数任务。建立成功后由 run 入口启动。 */
int32_t oslab_task_create(const uint8_t *elf, uint64_t bytes, uint64_t *out) {
    /* 创建或查询必须有输出位置，避免分配了任务却无法交付 ID 或句柄。 */
    if (!out) return -OSLAB_EINVAL;
    *out = 0;
    /* 无 ELF 数据或长度超过可表示的接口上限时拒绝创建。 */
    if (!elf || bytes > INT64_MAX) return -OSLAB_EINVAL;
    /* 单任务槽已有任务时不能覆盖，调用者应先运行并回收。 */
    if (task.present) return -OSLAB_EAGAIN;
    /* 用户空间的所有者 ID 最多使用 32 位，不能截断。 */
    if (next_id > UINT32_MAX) return -OSLAB_EOVERFLOW;
    /* program：私有空间及启动现场，全部装载完成才交给任务。 */
    struct loaded_program program;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = elf_load(elf, bytes, (uint32_t)next_id, &program);
    /* 当前准备步骤失败时，保留真实错误并停止推进后续状态。 */
    if (rc) return rc;
    memset(&task, 0, sizeof task);
    task.present = true;
    task.id = next_id++;
    task.program = program;
    task.context = (struct context){.ra=(uintptr_t)enter, .sp=(uintptr_t)task.stack+STACK_SIZE};
    *out = task.id;
    return 0;
}
/* 查找指定任务的空间并返回借用句柄，回收仍由任务管理。 */
int32_t oslab_task_address_space(uint64_t id, void **out) {
    /* 创建或查询必须有输出位置，避免分配了任务却无法交付 ID 或句柄。 */
    if (!out) return -OSLAB_EINVAL;
    /* 单槽须处于已占用状态且 ID 一致才能查询或回收。 */
    if (!task.present || task.id != id) return -OSLAB_ENOENT;
    *out = task.program.space;
    return 0;
}
/* 执行一次调度，任务让出或退出后回到调用者。 */
int32_t oslab_task_run_once(void) {
    /* 只从已创建且尚未退出的任务恢复一个运行片段。 */
    if (!task.present || task.current || task.exited) return -OSLAB_EBUSY;
    task.current = true;
    oslab_space_activate(task.program.space);
    oslab_task_switch(&caller, &task.context);
    return 0;
}
/* 启动当前阶段的任务执行循环，直到可运行工作结束或返回错误。 */
int32_t oslab_task_run(void) {
    /* 只从已创建且尚未退出的任务恢复一个运行片段。 */
    if (!task.present || task.current || task.exited) return -OSLAB_EBUSY;
    /* 每次运行继续上次让出的位置，直到任务报告退出。 */
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    /* 当前准备步骤失败时，保留真实错误并停止推进后续状态。 */
    while (!task.exited) { int rc=oslab_task_run_once(); if (rc) return rc; }
    return 0;
}
/** @brief 从当前任务内核栈切换回原调度上下文。 */
static void return_to_caller(void) {
    task.current = false;
    oslab_space_activate(NULL);
    oslab_task_switch(&task.context, &caller);
}
/* 保存当前任务现场并返回 S 调用者，下次 run_once 从同一内核栈继续。 */
void task_yield_current(void) { return_to_caller(); }
/* 记录单任务的退出结果并切回调用者；退出路径不再恢复。 */
_Noreturn void task_exit_current(int32_t status, uint32_t reason) {
    task.status=status;
    task.reason=reason;
    task.exited=true;
    return_to_caller();
    kernel_fail("退出的任务再次进入");
}
/* 等待指定任务终结并回收其资源，将状态及退出原因写回。 */
int32_t oslab_task_join(uint64_t id, int32_t *status, uint32_t *reason) {
    /* 必须能同时写回退出状态与原因。 */
    if (!status || !reason) return -OSLAB_EINVAL;
    /* 单槽须处于已占用状态且 ID 一致才能查询或回收。 */
    if (!task.present || task.id != id) return -OSLAB_ENOENT;
    /* 若任务尚未退出，join 需要先驱动其运行至终态。 */
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    /* 当前准备步骤失败时，保留真实错误并停止推进后续状态。 */
    if (!task.exited) { int rc=oslab_task_run(); if (rc) return rc; }
    task.program.space->task_owned=false;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc=space_destroy(task.program.space);
    /* 当前准备步骤失败时，保留真实错误并停止推进后续状态。 */
    if (rc) return rc;
    *status=task.status; *reason=task.reason;
    memset(&task,0,sizeof task);
    return 0;
}
