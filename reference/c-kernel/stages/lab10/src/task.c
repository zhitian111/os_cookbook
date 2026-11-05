/** @file
 * @brief 组织任务的创建、运行和退出，管理每个任务的用户地址空间。
 */
/* 单hart等时间片RR；暂停保留任务内核栈，退出后先切离再归还Space。 */
#include "task.h"
/** @brief 每个任务独占 32 KiB 的内核栈，保存 S 调用链和 U 陷阱帧。 */
#define STACK_SIZE (32 * 1024)
/** @brief 用最大的 64 位 tick 表示没有待到期的时间片或计时事件。 */
#define INFINITE UINT64_MAX
/** @brief 平台时基为 10 MHz，10000 tick 对应约 1 ms 的轮转时间片。 */
#define QUANTUM UINT64_C(10000)
/** @brief 任务槽的生命周期状态，供调度和回收判断。 */
enum state {
    FREE, /**< 从未占用的槽。 */
    RUNNABLE, /**< 在就绪队等待运行。 */
    RUNNING, /**< 正在 CPU 上执行。 */
    BLOCKED, /**< 正等待计时、队列或输入。 */
    EXITED, /**< 已退出，资源尚待安全回收。 */
    REAPED  /**< 资源已经回收，槽可以复用。 */
};
/** @brief 阻塞原因，决定哪些事件有权唤醒任务。 */
enum wait {
    WAIT_NONE, /**< 当前无等待条件。 */
    WAIT_TIMER, /**< 等待硬件 time 达到指定 tick。 */
    WAIT_QUEUE, /**< 等待消息队列出现记录或被删除。 */
    WAIT_INPUT  /**< 等待标准输入字节。 */
};
/** @brief 跨内核上下文切换保存的返回地址、栈和 callee-saved 寄存器。 */
struct context {
    uint64_t ra, /**< 内核函数恢复执行时使用的返回地址。 */
        sp, /**< 内核栈指针，跨切换后需要从相同调用深度继续。 */
        s[12]; /**< RV64 ABI 规定的 s0～s11，共十二个。 */
};
/** @brief 一个任务槽的身份、运行状态、程序空间及内核执行现场。 */
struct task {
    uint64_t id, /**< 已发布任务的可见 ID。 */
        deadline; /**< 等待计时器到期的绝对 tick。 */
    enum state state; /**< 任务槽的生命周期状态，供调度和回收判断。 */
    enum wait wait; /**< 阻塞原因，决定哪些事件有权唤醒任务。 */
    bool joinable; /**< 是否保留到 join 接手结果时才回收。 */
    int32_t status; /**< 已退出任务的状态码。 */
    uint32_t reason; /**< 终止原因编码，区分正常退出与异常。 */
    struct context context; /**< 跨内核上下文切换保存的返回地址、栈和 callee-saved 寄存器。 */
    struct loaded_program program; /**< 已装载程序及其私有空间与 U 初始现场。 */
    _Alignas(16) uint8_t stack[STACK_SIZE]; /**< 每个任务独占的 S 栈，栈顶满足 16 字节对齐。 */
};
/** @brief 容量固定的任务控制块数组，槽号可复用、ID 独立变化。 */
static struct task tasks[TASK_CAPACITY];
/** @brief 当前执行的任务槽号；-1 表示运行在调度器。 */
static int current = -1;
/** @brief 将分配的下一个任务 ID，0 预留给内核。 */
static uint64_t next_id = 1;
static unsigned ready[TASK_CAPACITY], /**< 就绪任务槽号的环形 FIFO。 */
    ready_head, /**< 队首在 ready 数组中的物理索引。 */
    ready_length; /**< 当前排队的槽数，区别于环形数组容量。 */
/** @brief 调度器或阶段调用者自己的 S 态续执行现场。 */
static struct context boot_context;
/** @brief 调度循环是否已运行，防止重入覆盖现场。 */
static bool started;
/** @brief 运行任务当前时间片的绝对终止 tick。 */
static uint64_t quantum = INFINITE;
/** @brief 已观察到时间片到期，返回 U 前处理。 */
static bool expired;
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
 * @param argc 参数数组中的元素数。
 */
extern void oslab_task_enter(uint64_t entry, uint64_t sp, uint64_t kernel_sp, uint64_t argc)
    __attribute__((noreturn));
/**
 * @brief 按任务 ID 查找占用中的任务槽。
 * @param id 目标任务的公开 ID。
 * @return 任务控制块指针，找不到时为 NULL。
 */
static struct task *find(uint64_t id) {
    /* i 遍历固定任务槽，ID 与数组下标分开，以便槽在回收后复用。 */
    /* i：本轮扫描的任务槽下标。 */
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        /* FREE 槽没有有效 ID；只有已分配且 ID 相等才命中。 */
        if (tasks[i].state != FREE && tasks[i].id == id)
            return &tasks[i];
    return NULL;
}
/* 读取当前正在运行的任务 ID。 */
uint64_t task_current_id(void) {
    /* 调度器使用负的 current 作为无当前任务哨兵。 */
    return current < 0 ? 0 : tasks[current].id;
}
/* 取得当前用户任务的地址空间。 */
Space *task_current_space(void) {
    /* 调度器使用负的 current 作为无当前任务哨兵。 */
    return current < 0 ? NULL : tasks[current].program.space;
}
/* 查询任务表里是否保留了指定 ID 的记录。 */
bool task_exists(uint64_t id) {
    return find(id) != NULL;
}
/* 判断任务是否仍可执行或等待事件。 */
bool task_live(uint64_t id) {
    /* t：当前检查或调度的任务控制块。 */
    struct task *t = find(id);
    return t && t->state != EXITED && t->state != REAPED;
}
/* 检查任务是否排在就绪队列中。 */
bool task_runnable(uint64_t id) {
    /* t：当前检查或调度的任务控制块。 */
    struct task *t = find(id);
    return t && t->state == RUNNABLE;
}
/**
 * @brief 把任务槽号写入环形就绪队尾，满队列表示调度器内部状态失配。
 * @param slot 表或队列中要处理的槽位。
 */
static void enqueue(unsigned slot) {
    /* 环形就绪队列最多容纳所有任务槽，满时再入队说明有重复或记账错误。 */
    if (ready_length == TASK_CAPACITY)
        kernel_fail("就绪队列溢出");
    ready[(ready_head + ready_length++) % TASK_CAPACITY] = slot;
}
/**
 * @brief 用半范围规则比较模 2^64 的 tick 时间，正确识别短期限的回绕。
 * @param now 作为比较基点的当前硬件 tick。
 * @param deadline 绝对硬件 tick 期限。
 * @return now 已到达或越过 deadline 时为 true。
 */
static bool reached(uint64_t now, uint64_t deadline) {
    /* 无符号差小于 2^63 时视为已到期；调用方限制期限间距也在半范围内。 */
    return now - deadline < (UINT64_C(1) << 63);
}
/* 扫描任务表检查是否有因标准输入阻塞的任务。 */
bool task_has_input_waiters(void) {
    /* i 遍历固定任务槽，ID 与数组下标分开，以便槽在回收后复用。 */
    /* i：本轮扫描的任务槽下标。 */
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        /* 同时检查 BLOCKED 与等待种类，避免把睡眠或队列等待者误唤醒为输入任务。 */
        if (tasks[i].state == BLOCKED && tasks[i].wait == WAIT_INPUT)
            return true;
    return false;
}
/** @brief 合并时间片、睡眠和输入轮询期限，将最近的下一事件报告给 SBI。 */
static void arm_event(void) {
    /* now：当前硬件 time 采样值，单位为 tick。 */
    /* next：当前选出的最近事件期限。 */
    uint64_t now = ticks_now(), next = quantum;
    /* i 遍历固定任务槽，ID 与数组下标分开，以便槽在回收后复用。 */
    /* i：本轮扫描的任务槽下标。 */
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        /* 只有因计时阻塞的任务有要比较的睡眠期限。 */
        if (tasks[i].state == BLOCKED && tasks[i].wait == WAIT_TIMER) {
            /* d：被检查睡眠任务的截止 tick。 */
            uint64_t d = tasks[i].deadline;
            /* 已过期的期限按当前时刻处理，避免无符号差值看似遥远。 */
            if (reached(now, d))
                d = now;
            /* 选择从 now 开始等待最短的期限，INFINITE 表示尚无候选。 */
            if (next == INFINITE || d - now < next - now)
                next = d;
        }
    /* 有输入等待者时安排下一次轮询，至多一个时间片后再次检查。 */
    if (task_has_input_waiters() && (next == INFINITE || QUANTUM < next - now))
        next = now + QUANTUM;
    /* SBI TIME 设置失败就无法保证后续唤醒和轮转，停止调度。 */
    if (oslab_sbi_time_set_timer(next).error)
        kernel_fail("SBI TIME设置失败");
}
/** @brief 按当前时间开始一个时间片，并重新计算最近的计时事件。 */
static void new_quantum(void) {
    quantum = ticks_now() + QUANTUM;
    arm_event();
}
/* 安装下一次 SBI 计时期限并开启 sie.STIE，允许进入用户态后递交时钟中断。 */
void timer_start(void) {
    /* S代码不被抢占；进入U后STIE仍可递交中断。避免过期期限打断S启动。 */
    irq_off();
    new_quantum();
    __asm__ volatile("csrs sie,%0" ::"r"(UINT64_C(32)) : "memory");
}
/** @brief 在安全栈和页表上释放已退出且允许回收的任务资源，保留其结果供读取。 */
static void reap(void) {
    /* i 遍历固定任务槽，ID 与数组下标分开，以便槽在回收后复用。 */
    /* i：本轮扫描的任务槽下标。 */
    for (unsigned i = 0; i < TASK_CAPACITY; i++) {
        /* t：当前检查或调度的任务控制块。 */
        struct task *t = &tasks[i];
        /* 当前栈、仍在运行的任务和等待 join 的资源均不能由此处提前释放。 */
        if ((int)i == current || t->state != EXITED || t->joinable)
            continue;
        /* sp：当前实际 S 栈指针，供安全回收或首次陷阱返回。 */
        uint64_t sp;
        __asm__ volatile("mv %0,sp" : "=r"(sp));
        /* 当前 sp 仍落在待释放栈内时，清零该栈会破坏本次返回现场。 */
        if (sp >= (uintptr_t)t->stack && sp < (uintptr_t)t->stack + STACK_SIZE)
            kernel_fail("不能回收当前栈");
        /* satp 的低 44 位是根物理页号；正在使用的根不能回收。 */
        if ((satp_read() & ((UINT64_C(1) << 44) - 1)) == t->program.space->root >> 12)
            kernel_fail("不能回收当前页表");
        t->program.space->task_owned = false;
        /* 私有空间必须成功销毁后才能把任务记为已回收。 */
        if (space_destroy(t->program.space))
            kernel_fail("任务空间回收失败");
        t->program.space = NULL;
        memset(t->stack, 0, STACK_SIZE);
        t->state = REAPED;
    }
}
/** @brief 在新任务内核栈上准备首次进入 U 态所需的寄存器和返回栈。 */
static _Noreturn void task_entry(void) {
    reap();
    /* t：当前检查或调度的任务控制块。 */
    struct task *t = &tasks[current];
    /* sp：当前实际 S 栈指针，供安全回收或首次陷阱返回。 */
    uint64_t sp;
    __asm__ volatile("mv %0,sp" : "=r"(sp));
    oslab_task_enter(t->program.entry, t->program.sp, sp, t->program.argc);
}
/* 从 ELF 构造任务空间和初始现场，在全部准备成功后发布任务 ID。 */
int task_create_program(const uint8_t *elf, size_t length, size_t argc,
                        const struct oslab_argument *args, bool joinable,
                        int (*commit)(uint64_t, void *), void *ctx, uint64_t *out) {
    /* 创建或查询必须有输出位置，避免分配了任务却无法交付 ID 或句柄。 */
    if (!out)
        return -OSLAB_EINVAL;
    *out = 0;
    /* slot：将要创建、调度或切出的任务槽下标。 */
    int slot = -1;
    /* i 遍历固定任务槽，ID 与数组下标分开，以便槽在回收后复用。 */
    /* i：本轮扫描的任务槽下标。 */
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        /* 从未占用或已经完成回收的槽可以接纳新任务。 */
        if (tasks[i].state == FREE || tasks[i].state == REAPED) {
            slot = (int)i;
            break;
        }
    /* 没有空闲槽时返回可重试的 EAGAIN。 */
    if (slot < 0)
        return -OSLAB_EAGAIN;
    /* ID 0 留给内核，用户所有者须能用 32 位表示。 */
    if (!next_id || next_id > UINT32_MAX)
        return -OSLAB_EOVERFLOW;
    /* program：私有空间及启动现场，全部装载完成才交给任务。 */
    struct loaded_program program;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = elf_load(elf, length, argc, args, (uint32_t)next_id, &program);
    /* 当前准备步骤失败时，保留真实错误并停止推进后续状态。 */
    if (rc)
        return rc;
    /* 队列预留是最后一个可失败步骤；失败不消耗ID，也不发布半个任务。 */
    /* 有提交回调时先执行它；失败后销毁未公开的空间，ID 还未使用。 */
    if (commit && (rc = commit(next_id, ctx))) {
        program.space->task_owned = false;
        /* 本次 ELF 空间尚未发布，应能回收其全部用户页及页表。 */
        if (space_destroy(program.space))
            kernel_fail("创建事务回滚失败");
        return rc;
    }
    /* t：当前检查或调度的任务控制块。 */
    struct task *t = &tasks[slot];
    memset(t, 0, sizeof *t);
    t->id = next_id++;
    t->state = RUNNABLE;
    t->joinable = joinable;
    t->program = program;
    t->context =
        (struct context){.ra = (uintptr_t)task_entry, .sp = (uintptr_t)t->stack + STACK_SIZE};
    enqueue((unsigned)slot);
    *out = t->id;
    return 0;
}
/* 根据给定 ELF 创建无参数任务。建立成功后由 run 入口启动。 */
int32_t oslab_task_create(const uint8_t *elf, uint64_t bytes, uint64_t *out) {
    /* 创建或查询必须有输出位置，避免分配了任务却无法交付 ID 或句柄。 */
    if (!out)
        return -OSLAB_EINVAL;
    *out = 0;
    /* 无 ELF 数据或长度超过可表示的接口上限时拒绝创建。 */
    if (!elf || bytes > INT64_MAX)
        return -OSLAB_EINVAL;
    return task_create_program(elf, bytes, 0, NULL, true, NULL, NULL, out);
}
/* 装载带参数的 ELF 任务，先核对参数个数和数组再提交。 */
int32_t oslab_task_create_args(const uint8_t *elf, uint64_t bytes, uint64_t argc,
                               const struct oslab_argument *args, uint64_t *out) {
    /* 创建或查询必须有输出位置，避免分配了任务却无法交付 ID 或句柄。 */
    if (!out)
        return -OSLAB_EINVAL;
    *out = 0;
    /* 参数版创建须有 ELF 和 1～32 项有效参数，长度可由有符号结果表示。 */
    if (!elf || bytes > INT64_MAX || argc < 1 || argc > 32 || !args)
        return -OSLAB_EINVAL;
    return task_create_program(elf, bytes, argc, args, true, NULL, NULL, out);
}
/* 查找指定任务的空间并返回借用句柄，回收仍由任务管理。 */
int32_t oslab_task_address_space(uint64_t id, void **out) {
    /* 创建或查询必须有输出位置，避免分配了任务却无法交付 ID 或句柄。 */
    if (!out)
        return -OSLAB_EINVAL;
    /* t：当前检查或调度的任务控制块。 */
    struct task *t = find(id);
    /* 找不到任务或空间已回收时都不能交付有效句柄。 */
    if (!t || !t->program.space)
        return -OSLAB_ENOENT;
    *out = t->program.space;
    return 0;
}
/**
 * @brief 检查是否仍存在等待外部事件的任务。
 * @return 有阻塞任务时为 true。
 */
static bool has_blocked(void) {
    /* i 遍历固定任务槽，ID 与数组下标分开，以便槽在回收后复用。 */
    /* i：本轮扫描的任务槽下标。 */
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        /* 仍有 BLOCKED 任务表示未来事件可能产生新的可运行工作。 */
        if (tasks[i].state == BLOCKED)
            return true;
    return false;
}
/**
 * @brief 从环形队首调度就绪任务；无就绪项但仍有等待者时等待中断。
 * @param once 为真时一次任务切换返回后结束本轮运行。
 * @return 成功返回 0；失败返回负错误码。
 */
static int run(bool once) {
    /* 调度循环不能重入，否则同一份调度器上下文会被覆盖。 */
    if (started)
        return -OSLAB_EBUSY;
    /* 没有就绪项也没有等待项时，没有工作可交给调度器。 */
    if (!ready_length && !has_blocked())
        return -OSLAB_EBUSY;
    started = true;
    /* 每轮取队首执行，或在尚有等待者时等待唤醒。 */
    for (;;) {
        /* 队列空时回到启动根，避免在一个任意用户空间内空闲。 */
        if (!ready_length) {
            oslab_space_activate(NULL);
            /* 当所有阻塞任务也已消失时，调度循环即可返回。 */
            if (!has_blocked())
                break;
            /* 先wfi再短暂打开SIE，让已pending的timer递交后立即回到关中断S路径。 */
            __asm__ volatile("wfi\ncsrsi sstatus,2\ncsrci sstatus,2" ::: "memory");
            continue;
        }
        /* slot：将要创建、调度或切出的任务槽下标。 */
        unsigned slot = ready[ready_head];
        ready_head = (ready_head + 1) % TASK_CAPACITY;
        ready_length--;
        current = (int)slot;
        /* t：当前检查或调度的任务控制块。 */
        struct task *t = &tasks[slot];
        t->state = RUNNING;
        oslab_space_activate(t->program.space);
        /* sie：当前 sie 位模式，检查 STIE 确认计时可用。 */
        uint64_t sie;
        __asm__ volatile("csrr %0,sie" : "=r"(sie));
        /* sie 位 5 是 STIE，计时服务已开启时才设置新时间片。 */
        if (sie & 32)
            new_quantum();
        oslab_task_switch(&boot_context, &t->context);
        reap();
        /* 单步运行只完成这一轮切换，普通运行继续派发。 */
        if (once)
            break;
    }
    started = false;
    return 0;
}
/* 启动当前阶段的任务执行循环，直到可运行工作结束或返回错误。 */
int32_t oslab_task_run(void) {
    return run(false);
}
/* 执行一次调度，任务让出或退出后回到调用者。 */
int32_t oslab_task_run_once(void) {
    return run(true);
}
/* 等待指定任务终结并回收其资源，将状态及退出原因写回。 */
int32_t oslab_task_join(uint64_t id, int32_t *status, uint32_t *reason) {
    /* 必须能同时写回退出状态与原因。 */
    if (!status || !reason)
        return -OSLAB_EINVAL;
    /* t：当前检查或调度的任务控制块。 */
    struct task *t = find(id);
    /* 未找到此 ID 对应槽时返回 ENOENT。 */
    if (!t)
        return -OSLAB_ENOENT;
    t->joinable = false;
    reap();
    /* 任务还未完成回收时，继续运行调度器直到可以读回终态。 */
    while (t->state != REAPED) {
        /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
        int rc = run(true);
        /* 当前准备步骤失败时，保留真实错误并停止推进后续状态。 */
        if (rc)
            return rc;
    }
    *status = t->status;
    *reason = t->reason;
    return 0;
}
/**
 * @brief 从当前任务内核栈切换回原调度上下文。
 * @param exiting 为真时当前任务已终止，切出前应换回启动根。
 */
static void switch_current(bool exiting) {
    /* slot：将要创建、调度或切出的任务槽下标。 */
    int slot = current;
    current = -1;
    /* 退出任务不可再次运行，切离其私有根后才能回收。 */
    if (exiting)
        oslab_space_activate(NULL);
    oslab_task_switch(&tasks[slot].context, &boot_context);
}
/* 使当前任务重新就绪并交出 CPU，其系统调用在下次调度后继续。 */
void task_yield_current(void) {
    tasks[current].state = RUNNABLE;
    enqueue((unsigned)current);
    switch_current(false);
}
/**
 * @brief 设置当前任务的等待原因和截止时间，退出就绪集合并切回调度器。
 * @param wait 阻塞原因，用于匹配允许将任务唤醒的事件。
 * @param deadline 绝对硬件 tick 期限。
 */
static void block(enum wait wait, uint64_t deadline) {
    /* t：当前检查或调度的任务控制块。 */
    struct task *t = &tasks[current];
    t->state = BLOCKED;
    t->wait = wait;
    t->deadline = deadline;
    arm_event();
    switch_current(false);
}
/* 在队列接收路径阻塞当前任务；等待者与队列的关系由队列模块记录。 */
void task_block_queue(uint64_t queue) {
    (void)queue;
    block(WAIT_QUEUE, 0);
}
/* 挂起读取标准输入的任务，后续由输入事件唤醒。 */
void task_block_input(void) {
    block(WAIT_INPUT, 0);
}
/**
 * @brief 清除等待原因，标记槽为可运行并加入就绪队尾。
 * @param slot 表或队列中要处理的槽位。
 */
static void wake_slot(unsigned slot) {
    tasks[slot].wait = WAIT_NONE;
    tasks[slot].state = RUNNABLE;
    enqueue(slot);
}
/* 按 ID 唤醒正在等待队列的任务。 */
void task_wake(uint64_t id) {
    /* i 遍历固定任务槽，ID 与数组下标分开，以便槽在回收后复用。 */
    /* i：本轮扫描的任务槽下标。 */
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        /* 仅唤醒 ID 匹配的队列等待者，避免提前结束其他阻塞条件。 */
        if (tasks[i].id == id && tasks[i].state == BLOCKED && tasks[i].wait == WAIT_QUEUE) {
            wake_slot(i);
            return;
        }
}
/* 从符合筛选条件的输入等待任务中唤醒 ID 最小的一项。 */
void task_wake_input(uint64_t id) {
    /* selected：输入等待者中的候选槽，负值表示尚无候选。 */
    int selected = -1;
    /* i 遍历固定任务槽，ID 与数组下标分开，以便槽在回收后复用。 */
    /* i：本轮扫描的任务槽下标。 */
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        /* 按指定 ID 筛选输入等待者；ID 0 表示任选，此时取最小 ID。 */
        if (tasks[i].state == BLOCKED && tasks[i].wait == WAIT_INPUT &&
            (!id || tasks[i].id == id) && (selected < 0 || tasks[i].id < tasks[selected].id))
            selected = (int)i;
    /* 找到实际候选后才将对应槽入就绪队。 */
    if (selected >= 0)
        wake_slot((unsigned)selected);
}
/* 记录退出状态、通知服务层并离开当前栈，后续由回收路径释放资源。 */
_Noreturn void task_exit_current(int32_t status, uint32_t reason) {
    /* t：当前检查或调度的任务控制块。 */
    struct task *t = &tasks[current];
    t->status = status;
    t->reason = reason;
    t->state = EXITED;
    t->wait = WAIT_NONE;
    services_task_exit(t->id, status, reason);
    switch_current(true);
    kernel_fail("退出任务再次运行");
}
/* 处理到期睡眠、标准输入和时间片事件，更新下一次 SBI 计时期限。 */
void task_timer(void) {
    /* now：当前硬件 time 采样值，单位为 tick。 */
    uint64_t now = ticks_now();
    /* woke：本轮唤醒的任务数或输入事件数量。 */
    unsigned woke = 0;
    /* 每轮找一个到期者并唤醒，直到没有到期任务。 */
    for (;;) {
        /* best：到期睡眠者中最应优先唤醒的槽，负值为空。 */
        int best = -1;
        /* i 遍历固定任务槽，ID 与数组下标分开，以便槽在回收后复用。 */
        /* i：本轮扫描的任务槽下标。 */
        for (unsigned i = 0; i < TASK_CAPACITY; i++)
            /* 唤醒仅限计时阻塞且其绝对期限已到的任务。 */
            if (tasks[i].state == BLOCKED && tasks[i].wait == WAIT_TIMER &&
                reached(now, tasks[i].deadline)) {
                /* 优先唤醒等待最久者，期限相同时按 ID 排序以保持确定顺序。 */
                if (best < 0 || now - tasks[i].deadline > now - tasks[best].deadline ||
                    (tasks[i].deadline == tasks[best].deadline && tasks[i].id < tasks[best].id))
                    best = (int)i;
            }
        /* 负下标表示这一轮没有到期者，停止查找。 */
        if (best < 0)
            break;
        wake_slot((unsigned)best);
        woke++;
    }
    woke += services_poll_stdin();
    /* 只对当前正在运行且有有效期限的任务记录时间片到期。 */
    if (current >= 0 && quantum != INFINITE && reached(now, quantum)) {
        expired = true;
        quantum = INFINITE;
    }
    /* 空闲期间唤醒了任务时暂停计时，调度下一任务会安装新期限。 */
    if (current < 0 && woke) {
        /* 最大 tick 用于推远下一次中断，SBI 拒绝时不能保证空闲状态。 */
        if (oslab_sbi_time_set_timer(INFINITE).error)
            kernel_fail("停止空闲计时失败");
    /* 仍有计时工作时按最新状态重新安排下一次中断。 */
    } else
        arm_event();
}
/* 在返回 U 态的安全边界兑现已到期时间片，避免抢占 S 态服务代码。 */
void task_before_user_return(struct trap_frame *frame) {
    /* SPP 位 8 为零表示返回 U 态；只在这个边界兑现时间片抢占。 */
    if (!(frame->sstatus & 0x100) && expired) {
        /* 消化一次到期标志再让出，避免同一时钟事件触发两次轮转。 */
        expired = false;
        new_quantum();
        task_yield_current();
    }
}
/* 检查用户 timespec 并向上换算为 tick，阻塞到期限，恢复后按需写回剩余时间。 */
int64_t task_sleep(struct trap_frame *frame) {
    /* space：当前任务所属的用户地址空间。 */
    Space *space = task_current_space();
    /* request：从用户地址复制的秒、纳秒二元组。 */
    struct oslab_timespec request;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_validate(space, frame->x[10], 16, false);
    /* 当前准备步骤失败时，保留真实错误并停止推进后续状态。 */
    if (rc)
        return rc;
    /* a1 为可选剩余时间输出，非空时要求整份 16 字节可写。 */
    if (frame->x[11] && (rc = user_validate(space, frame->x[11], 16, true)))
        return rc;
    /* 从 a0 指定的用户地址复制完整的一对 64 位时间字段。 */
    if ((rc = user_copy_in(space, &request, frame->x[10], 16)))
        return rc;
    /* 秒和纳秒非负，纳秒字段应小于每秒的十亿纳秒。 */
    if (request.seconds < 0 || request.nanoseconds < 0 || request.nanoseconds >= 1000000000)
        return -OSLAB_EINVAL;
    /* 零时长无需阻塞，可直接成功返回。 */
    if (!request.seconds && !request.nanoseconds)
        return 0;
    /* seconds：正时长的整秒部分。 */
    /* nanos：不足一秒的纳秒部分。 */
    uint64_t seconds = (uint64_t)request.seconds, nanos = (uint64_t)request.nanoseconds;
    /* fraction：余下纳秒向上取整所得 tick，每 tick 100 ns。 */
    /* now：当前硬件 time 采样值，单位为 tick。 */
    /* 每 tick 为 100 ns，加 99 后整除 100 相当于向上取整，可防止短睡眠提前结束。 */
    uint64_t fraction = (nanos + 99) / 100, now = ticks_now();
    /* 平台时基为 10 MHz，换算整秒时检查乘法与分数相加不会溢出。 */
    if (seconds > (UINT64_MAX - fraction) / 10000000)
        return -OSLAB_EOVERFLOW;
    /* duration：从请求换算出的总等待 tick 数。 */
    uint64_t duration = seconds * 10000000 + fraction;
    /* 期限比较依赖半范围规则，duration 须小于 2^63 且绝对期限不能回绕。 */
    if (duration >= (UINT64_C(1) << 63) || now > UINT64_MAX - duration)
        return -OSLAB_EOVERFLOW;
    /* 有就绪任务才需要保留时间片期限，否则由最近睡眠或输入事件决定。 */
    quantum = ready_length ? now + QUANTUM : INFINITE;
    block(WAIT_TIMER, now + duration);
    /* 仅在调用者提供输出地址时填写零剩余时间。 */
    if (frame->x[11]) {
        /* zero：到期正常恢复后写给用户的零剩余时间，两个字段均为 0。 */
        const uint64_t zero[2] = {0, 0};
        /* 目标已预检，若仍无法写回则内核内部映射已发生不一致。 */
        if (user_copy_out(task_current_space(), frame->x[11], zero, 16))
            kernel_fail("睡眠剩余时间写回失败");
    }
    return 0;
}
