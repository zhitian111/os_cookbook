/** @file
 * @brief 就绪队列里只放任务槽号。队首的任务得到处理器，交出处理器时再决定是回队尾、等待，还是就此退出。
 */

#include "task.h"

#define STACK_SIZE (32 * 1024)
#define INFINITE UINT64_MAX
#define QUANTUM UINT64_C(10000)
#define INPUT_PERIOD UINT64_C(10000)

enum state {
    FREE,
    RUNNABLE,
    RUNNING,
    BLOCKED,
    EXITED,
};

enum wait { WAIT_NONE, WAIT_TIMER, WAIT_QUEUE, WAIT_INPUT };

struct context {
    uint64_t ra, sp, s[12];
};

/* task_switch.S 先存 ra 和 sp，再从偏移 16 起保存 s0 到 s11。 */
_Static_assert(offsetof(struct context, ra) == 0, "ra 的偏移须与汇编一致");
_Static_assert(offsetof(struct context, sp) == 8, "sp 的偏移须与汇编一致");
_Static_assert(offsetof(struct context, s) == 16, "s 的偏移须与汇编一致");
_Static_assert(sizeof(struct context) == 112, "内核现场须与汇编一致");

struct task {
    uint64_t id, deadline;
    enum state state;
    enum wait wait;
    bool retain_until_join;
    int32_t status;
    uint32_t reason;
    struct context context;
    struct loaded_program program;
    _Alignas(16) uint8_t stack[STACK_SIZE];
};

static struct task tasks[TASK_CAPACITY];
static int current = -1;
static uint64_t next_id = 1;
static unsigned ready[TASK_CAPACITY], ready_head, ready_length;
static struct context boot_context;
static bool started;
static uint64_t quantum = INFINITE;
static uint64_t next_input = INFINITE;
static bool expired;

extern void oslab_task_switch(struct context *old, const struct context *next);

extern void oslab_task_enter(uint64_t entry, uint64_t sp, uint64_t kernel_sp, uint64_t argc)
    __attribute__((noreturn));

/** @brief 任务号在本次开机内不重复。先查任务号，不能把旧任务的槽号交给新的调用者。 */
static struct task *find(uint64_t id) {
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        if (tasks[i].state != FREE && tasks[i].id == id)
            return &tasks[i];
    return NULL;
}

uint64_t task_current_id(void) {
    return current < 0 ? 0 : tasks[current].id;
}

Space *task_current_space(void) {
    return current < 0 ? NULL : tasks[current].program.space;
}

/** @brief 已经退出、还没人 join 的任务仍占着槽，但不能再用它的身份收发消息。 */
bool task_live(uint64_t id) {
    struct task *t = find(id);
    return t && t->state != EXITED;
}

bool task_runnable(uint64_t id) {
    struct task *t = find(id);
    return t && t->state == RUNNABLE;
}

/** @brief 队尾的下一个位置是队首下标加长度，走到数组末尾就绕回来。 */
static void enqueue(unsigned slot) {
    if (ready_length == TASK_CAPACITY)
        kernel_fail("就绪队列溢出");
    ready[(ready_head + ready_length++) % TASK_CAPACITY] = slot;
}

/** @brief 只比较相差不到半个计数周期的时刻。还差一拍时，无符号减法得到 UINT64_MAX。 */
static bool reached(uint64_t now, uint64_t deadline) {
    return now - deadline < (UINT64_C(1) << 63);
}

bool task_has_input_waiters(void) {
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        if (tasks[i].state == BLOCKED && tasks[i].wait == WAIT_INPUT)
            return true;
    return false;
}

/** @brief a 是已经选出的最近期限。再看 b，已经到期的就让它现在触发。 */
static uint64_t earlier(uint64_t now, uint64_t a, uint64_t b) {
    if (b == INFINITE)
        return a;
    if (reached(now, b))
        return now;
    if (a == INFINITE || b - now < a - now)
        return b;
    return a;
}

/** @brief 时间片、睡眠和串口共用一次时钟中断。每次只把最早的时刻交给固件。 */
static void arm_event(void) {
    uint64_t now = ticks_now();
    uint64_t next = earlier(now, INFINITE, quantum);
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        if (tasks[i].state == BLOCKED && tasks[i].wait == WAIT_TIMER)
            next = earlier(now, next, tasks[i].deadline);

    /* 有人在等串口时，记住第一次约好的检查时刻。另一任务反复 yield 也不能把检查一路往后推。 */
    if (!task_has_input_waiters())
        next_input = INFINITE;
    else if (next_input == INFINITE)
        next_input = now + INPUT_PERIOD;
    next = earlier(now, next, next_input);
    if (oslab_sbi_time_set_timer(next).error)
        kernel_fail("无法设置下一次时钟中断");
}

/** @brief 轮到一个任务时才给它一整片。唤醒别人时不能给它续期。 */
static void new_quantum(void) {
    quantum = ticks_now() + QUANTUM;
    arm_event();
}

/** @brief 在 S 态关着全局中断准备时钟，并单独允许 S 态时钟中断。进入 U 态后就可以抢占。 */
void timer_start(void) {
    irq_off();
    new_quantum();
    __asm__ volatile("csrs sie,%0" ::"r"(UINT64_C(32)) : "memory");
}

/** @brief 在调度器的栈上回收。只清理已经退出、也没有人要等它的任务。 */
static void reap(void) {
    for (unsigned i = 0; i < TASK_CAPACITY; i++) {
        struct task *t = &tasks[i];
        if ((int)i == current || t->state != EXITED || t->retain_until_join)
            continue;
        uint64_t sp;
        __asm__ volatile("mv %0,sp" : "=r"(sp));
        /* 清零一整个任务槽会连同栈一起擦掉。也不能拆掉 satp 仍指向的页表。 */
        if (sp >= (uintptr_t)t->stack && sp < (uintptr_t)t->stack + STACK_SIZE)
            kernel_fail("不能回收当前栈");
        if ((satp_read() & ((UINT64_C(1) << 44) - 1)) == t->program.space->root >> 12)
            kernel_fail("不能回收当前页表");
        t->program.space->task_owned = false;
        if (space_destroy(t->program.space))
            kernel_fail("任务空间回收失败");
        memset(t, 0, sizeof *t);
    }
}

/** @brief 第一次切入时的 ra 指向这里。把内核栈顶交给 sscratch，汇编用入口和用户栈完成 sret。 */
static _Noreturn void task_entry(void) {
    struct task *t = &tasks[current];
    uint64_t sp;
    __asm__ volatile("mv %0,sp" : "=r"(sp));
    oslab_task_enter(t->program.entry, t->program.sp, sp, t->program.argc);
}

/** @brief 先找到空槽、装好程序。确定它可以运行，才让别的任务在就绪队列中看到它。 */
int task_create_program(const uint8_t *elf, size_t length, size_t argc,
                        const struct oslab_argument *args, bool joinable,
                        int (*commit)(uint64_t, void *), void *ctx, uint64_t *out) {
    if (!out)
        return -OSLAB_EINVAL;
    *out = 0;
    int slot = -1;
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        if (tasks[i].state == FREE) {
            slot = (int)i;
            break;
        }
    if (slot < 0)
        return -OSLAB_EAGAIN;
    if (!next_id || next_id > INT64_MAX)
        return -OSLAB_EOVERFLOW;
    struct loaded_program program;
    int rc = elf_load(elf, length, argc, args, &program);
    if (rc)
        return rc;

    /* spawn 在这里预约完成通知并移交前台。失败时，用户页和页表还没交给任务槽。 */
    if (commit && (rc = commit(next_id, ctx))) {
        program.space->task_owned = false;
        if (space_destroy(program.space))
            kernel_fail("创建任务失败后，未能收回新地址空间");
        return rc;
    }
    struct task *t = &tasks[slot];
    memset(t, 0, sizeof *t);
    t->id = next_id++;
    t->state = RUNNABLE;
    t->retain_until_join = joinable;
    t->program = program;
    /* 新任务从未调用过切换函数。先替它写好第一次 ret 要读的地址和栈顶。 */
    t->context =
        (struct context){.ra = (uintptr_t)task_entry, .sp = (uintptr_t)t->stack + STACK_SIZE};
    enqueue((unsigned)slot);
    *out = t->id;
    return 0;
}

/** @brief 不带参数的程序走同一条装载路径。 */
int32_t oslab_task_create(const uint8_t *elf, uint64_t bytes, uint64_t *out) {
    if (!out)
        return -OSLAB_EINVAL;
    *out = 0;
    if (!elf || bytes > INT64_MAX)
        return -OSLAB_EINVAL;
    return task_create_program(elf, bytes, 0, NULL, true, NULL, NULL, out);
}

int32_t oslab_task_create_args(const uint8_t *elf, uint64_t bytes, uint64_t argc,
                               const struct oslab_argument *args, uint64_t *out) {
    if (!out)
        return -OSLAB_EINVAL;
    *out = 0;
    if (!elf || bytes > INT64_MAX || argc < 1 || argc > OSLAB_USER_ARGC_MAX || !args)
        return -OSLAB_EINVAL;
    return task_create_program(elf, bytes, argc, args, true, NULL, NULL, out);
}

/** @brief 借用任务正在用的地址空间。任务回收以后，这个句柄就不能再用了。 */
int32_t oslab_task_address_space(uint64_t id, void **out) {
    if (!out)
        return -OSLAB_EINVAL;
    struct task *t = find(id);
    if (!t || !t->program.space)
        return -OSLAB_ENOENT;
    *out = t->program.space;
    return 0;
}

static bool has_blocked(void) {
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        if (tasks[i].state == BLOCKED)
            return true;
    return false;
}

/** @brief 从队首取一次，或者一直运行到所有任务都结束。换栈之前 SIE 保持关闭。 */
static int run(bool once) {
    if (started)
        return -OSLAB_EBUSY;
    if (!ready_length && !has_blocked())
        return -OSLAB_EBUSY;
    started = true;
    for (;;) {
        if (!ready_length) {
            oslab_space_activate(NULL);
            if (!has_blocked())
                break;

            /* 先在 SIE 关闭时等。若打开中断后才等，唯一的唤醒可能早在 wfi 之前就处理完了。 */
            __asm__ volatile("wfi\ncsrsi sstatus,2\ncsrci sstatus,2" ::: "memory");
            continue;
        }
        unsigned slot = ready[ready_head];
        ready_head = (ready_head + 1) % TASK_CAPACITY;
        ready_length--;
        current = (int)slot;
        struct task *t = &tasks[slot];
        t->state = RUNNING;
        oslab_space_activate(t->program.space);
        uint64_t sie;
        __asm__ volatile("csrr %0,sie" : "=r"(sie));
        if (sie & 32)
            new_quantum();
        /* 从这一行出去，CPU 改用任务栈。等它让出、阻塞或结束，才会执行下一行。 */
        oslab_task_switch(&boot_context, &t->context);
        reap();
        if (once)
            break;
    }
    started = false;
    return 0;
}

int32_t oslab_task_run(void) {
    return run(false);
}

int32_t oslab_task_run_once(void) {
    return run(true);
}

/** @brief 每次只运行一轮。目标退出就能取得结果，即使另一个任务还没结束。 */
int32_t oslab_task_join(uint64_t task_id, int32_t *out_status, uint32_t *out_reason) {
    if (!out_status || !out_reason)
        return -OSLAB_EINVAL;
    struct task *t = find(task_id);
    if (!t)
        return -OSLAB_ENOENT;
    /* spawn 的孩子通常自动回收。现在先留住它，等待失败再恢复原来的决定。 */
    bool previous = t->retain_until_join;
    t->retain_until_join = true;
    while (t->state != EXITED) {
        int rc = run(true);
        if (rc) {
            t->retain_until_join = previous;
            return rc;
        }
    }
    int32_t code = t->status;
    uint32_t cause = t->reason;
    t->retain_until_join = false;
    reap();
    *out_status = code;
    *out_reason = cause;
    return 0;
}

/** @brief 从任务栈回到调度器。下一次又轮到这个任务，才会从这里返回。 */
static void switch_current(void) {
    int slot = current;
    current = -1;
    /* 任务已经交出处理器。留下过期的时间片，空闲时就可能被同一时钟反复叫醒。 */
    quantum = INFINITE;
    expired = false;
    arm_event();
    /* 和只有一个任务时一样，run_once 返回后，调用者仍然用启动页表。 */
    oslab_space_activate(NULL);
    oslab_task_switch(&tasks[slot].context, &boot_context);
}

/** @brief 当前任务愿意继续运行，先排到队尾。 */
void task_yield_current(void) {
    tasks[current].state = RUNNABLE;
    enqueue((unsigned)current);
    switch_current();
}

/** @brief 先登记等待原因，再切回调度器。重新设时钟时就能看见刚刚睡下的任务。 */
static void block(enum wait wait, uint64_t deadline) {
    struct task *t = &tasks[current];
    t->state = BLOCKED;
    t->wait = wait;
    t->deadline = deadline;
    switch_current();
}

/** @brief 哪条队列上有哪些接收者，记在 mq.c 里。任务表只需记住它在等消息。 */
void task_block_queue(uint64_t queue) {
    (void)queue;
    block(WAIT_QUEUE, 0);
}

void task_block_input(void) {
    block(WAIT_INPUT, 0);
}

/** @brief 唤醒一次只入队一次，先清除等待原因。 */
static void wake_slot(unsigned slot) {
    tasks[slot].wait = WAIT_NONE;
    tasks[slot].state = RUNNABLE;
    enqueue(slot);
}

void task_wake(uint64_t id) {
    for (unsigned i = 0; i < TASK_CAPACITY; i++)
        if (tasks[i].id == id && tasks[i].state == BLOCKED && tasks[i].wait == WAIT_QUEUE) {
            wake_slot(i);
            return;
        }
}

void task_wake_input(uint64_t id) {
    for (unsigned i = 0; i < TASK_CAPACITY; i++) {
        if (tasks[i].id == id && tasks[i].state == BLOCKED && tasks[i].wait == WAIT_INPUT) {
            wake_slot(i);
            return;
        }
    }
}

_Noreturn void task_exit_current(int32_t status, uint32_t reason) {
    struct task *t = &tasks[current];
    t->status = status;
    t->reason = reason;
    t->state = EXITED;
    t->wait = WAIT_NONE;
    services_task_exit(t->id, status, reason);
    switch_current();
    kernel_fail("退出的任务不应再被调度");
}

/** @brief 处理这次已经到期的所有事件。时钟打断内核时，只记下轮换请求。 */
void task_timer(void) {
    uint64_t now = ticks_now();
    unsigned woke = 0;
    for (;;) {
        /* 最早到期的人先入队。期限相同，就选任务号小的。 */
        int best = -1;
        for (unsigned i = 0; i < TASK_CAPACITY; i++)
            if (tasks[i].state == BLOCKED && tasks[i].wait == WAIT_TIMER &&
                reached(now, tasks[i].deadline)) {
                if (best < 0 || now - tasks[i].deadline > now - tasks[best].deadline ||
                    (tasks[i].deadline == tasks[best].deadline && tasks[i].id < tasks[best].id))
                    best = (int)i;
            }
        if (best < 0)
            break;
        wake_slot((unsigned)best);
        woke++;
    }
    if (next_input != INFINITE && reached(now, next_input)) {
        next_input = INFINITE;
        woke += services_poll_stdin();
    }
    if (current >= 0 && quantum != INFINITE && reached(now, quantum)) {
        expired = true;
        quantum = INFINITE;
    }
    if (current < 0 && woke) {
        if (oslab_sbi_time_set_timer(INFINITE).error)
            kernel_fail("停止空闲计时失败");
    } else
        arm_event();
}

/** @brief 检查 SPP。马上要回到用户态，才是兑现抢占请求的时候。 */
void task_before_user_return(struct trap_frame *frame) {
    if (!(frame->sstatus & 0x100) && expired) {
        task_yield_current();
    }
}

/** @brief 先检查请求和剩余时间的两个用户地址。睡醒回来时仍在原来的内核栈上。 */
int64_t task_sleep(struct trap_frame *frame) {
    Space *space = task_current_space();
    struct oslab_timespec request;
    int rc = user_validate(space, frame->x[10], 16, false);
    if (rc)
        return rc;
    if (frame->x[11] && (rc = user_validate(space, frame->x[11], 16, true)))
        return rc;
    if ((rc = user_copy_in(space, &request, frame->x[10], 16)))
        return rc;
    if (request.seconds < 0 || request.nanoseconds < 0 || request.nanoseconds >= 1000000000)
        return -OSLAB_EINVAL;
    if (!request.seconds && !request.nanoseconds)
        return 0;
    uint64_t seconds = (uint64_t)request.seconds, nanos = (uint64_t)request.nanoseconds;

    /* 本机一拍是 100 纳秒。哪怕只多一纳秒，也要再等一拍。 */
    uint64_t fraction = (nanos + 99) / 100, now = ticks_now();
    if (seconds > (UINT64_MAX - fraction) / 10000000)
        return -OSLAB_EOVERFLOW;
    uint64_t duration = seconds * 10000000 + fraction;
    if (duration >= (UINT64_C(1) << 63) || now > UINT64_MAX - duration)
        return -OSLAB_EOVERFLOW;
    block(WAIT_TIMER, now + duration);
    if (frame->x[11]) {
        const uint64_t zero[2] = {0, 0};
        if (user_copy_out(task_current_space(), frame->x[11], zero, 16))
            kernel_fail("睡眠剩余时间写回失败");
    }
    return 0;
}
