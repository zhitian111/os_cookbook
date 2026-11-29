/** @file
 * @brief 前台输入从 shell 交给它启动的程序。子任务退出或通知撤销后，再还给 shell。
 */
#include "services.h"
#include <kernel-c.h>
#include "argv_stack.h"

static uint64_t stdin_owner;
static uint64_t stdin_generation;
static int32_t input_byte = -1; /* 和 oslab_uart_try_get 一样，-1 表示空，0 也是字节。 */

/** @brief 归属从 A 转给 B 又转回 A，A 的旧请求也得结束。只有真正换人时才换编号。 */
static void change_stdin_owner(uint64_t id) {
    uint64_t previous = stdin_owner;
    if (previous == id)
        return;
    stdin_owner = id;
    stdin_generation++;
    if (previous)
        task_wake_input(previous);
}

/** @brief 传入 0 撤销指定。新读者必须是一个还活着的任务。 */
int32_t oslab_task_set_stdin_owner(uint64_t id) {
    if (id && !task_live(id))
        return -OSLAB_ENOENT;
    change_stdin_owner(id);
    return 0;
}

/** @brief S 态可以给已就绪的孩子预约一条完成记录。这一步还没有指定前台。 */
int32_t oslab_task_bind_completion(uint64_t owner, uint64_t queue, uint64_t child) {
    if (!task_live(owner) || !task_runnable(child))
        return -OSLAB_EINVAL;
    return mq_reserve_completion(owner, queue, child);
}

/** @brief 取消通知时，如果孩子还在前台，就把标准输入交还给仍存活的父任务。 */
void services_completion_cancelled(uint64_t owner, uint64_t child) {
    if (stdin_owner == child && task_live(owner))
        change_stdin_owner(owner);
}

/** @brief 先归还输入，父任务收到通知时就能读下一个命令。最后清理退出者的队列。 */
void services_task_exit(uint64_t id, int32_t status, uint32_t reason) {
    if (stdin_owner == id)
        change_stdin_owner(mq_foreground_parent(id));
    mq_complete_task(id, reason == OSLAB_MQ_COMPLETION_REASON_TASK_TRAP ? -1 : status, reason);
    mq_task_exit(id);
}

/** @brief 时钟中断替读者暂存一个字节。等任务重新运行，再把它交给用户。 */
bool services_poll_stdin(void) {
    if (!task_has_input_waiters())
        return false;
    if (input_byte < 0)
        input_byte = oslab_uart_try_get();
    if (input_byte < 0)
        return false;
    task_wake_input(stdin_owner);
    return true;
}

/** @brief 写串口前先检查整个区间。若第二页不可读，第一页的字节也不能已经发出去。 */
int64_t write_output(uint64_t fd, uint64_t address, size_t count) {
    if (fd != 1 && fd != 2)
        return -OSLAB_EBADF;
    Space *space = task_current_space();
    int rc = user_validate(space, address, count, false);
    if (rc)
        return rc;
    uint8_t bytes[128];
    for (size_t done = 0; done < count;) {
        size_t n = count - done;
        if (n > sizeof(bytes))
            n = sizeof(bytes);
        if (user_copy_in(space, bytes, address + done, n))
            kernel_fail("刚检查过的输出地址应当可读");
        uart_write(bytes, n);
        done += n;
    }
    return (int64_t)count;
}

/** @brief 前台任务一次读到一个字节就能返回。不够 count 字节时不用等到缓冲区填满。 */
int64_t read_input(uint64_t fd, uint64_t address, size_t count) {
    if (fd != 0)
        return -OSLAB_EBADF;
    uint64_t id = task_current_id();
    if (!id)
        return -OSLAB_EPERM;
    if (stdin_owner != id)
        return -OSLAB_EBADF;
    if (!count)
        return 0;

    uint64_t generation = stdin_generation;
    for (;;) {
        /* 先查整个目的区，哪怕只有最后一页不可写也不能取走按键。 */
        int rc = user_validate(task_current_space(), address, count, true);
        if (rc)
            return rc;
        if (input_byte < 0)
            input_byte = oslab_uart_try_get();
        if (input_byte >= 0) {
            uint8_t byte = (uint8_t)input_byte;
            if (user_copy_out(task_current_space(), address, &byte, 1))
                kernel_fail("刚检查过的输入地址应当可写");
            input_byte = -1;
            return 1;
        }
        /* 中断仍关着。从查看串口到登记等待之间，时钟不会抢先把字节取走。 */
        task_block_input();
        if (generation != stdin_generation)
            return -OSLAB_EBADF;
    }
}

struct spawn_commit {
    uint64_t owner, queue;
};

/** @brief ELF 已经装好。如果预约队列失败，内核收回用户页，输入仍在原来的任务手里。 */
static int commit_foreground(uint64_t child, void *context) {
    struct spawn_commit *c = context;
    int rc = mq_reserve_completion(c->owner, c->queue, child);
    if (rc)
        return rc;
    change_stdin_owner(child);
    return 0;
}

/** @brief 以 cat notes 为例。a0 和 a1 描述 cat，a2 指向 notes 的描述符，a3 是 2。
 * 孩子运行以前，还要在 a4 指定的队列里给它留一条完成记录的位置。
 */
int64_t spawn(struct trap_frame *f) {
    uint64_t owner = task_current_id(), argc = f->x[13], name_length = f->x[11];
    if (!owner)
        return -OSLAB_EPERM;
    if (argc > OSLAB_USER_ARGC_MAX)
        return -OSLAB_E2BIG;
    if (!argc || (argc == 1 && f->x[12]) || !name_length)
        return -OSLAB_EINVAL;
    if (name_length > OSLAB_MINIFS_NAME_BYTES)
        return -OSLAB_ENAMETOOLONG;

    /* 先从父任务的空间取出文件名和额外参数。args 里的每个指针都要落在 bytes 内。 */
    uint8_t bytes[OSLAB_USER_ARG_TOTAL_BYTES_MAX];
    struct oslab_argument args[OSLAB_USER_ARGC_MAX];
    Space *space = task_current_space();
    int rc = user_copy_in(space, bytes, f->x[10], name_length);
    if (rc)
        return rc;
    for (size_t i = 0; i < name_length; i++)
        if (bytes[i] >= 0x80)
            return -OSLAB_EINVAL;
    args[0] = (struct oslab_argument){bytes, name_length};

    /* 写栈时才补 NUL，这里检查 4096 字节上限时要把每一个 NUL 都算上。 */
    size_t total = name_length + 1;
    for (size_t i = 1; i < argc; i++) {
        size_t offset = (i - 1) * sizeof(struct oslab_spawn_arg);
        if (f->x[12] > UINT64_MAX - offset)
            return -OSLAB_EOVERFLOW;
        struct oslab_spawn_arg arg;
        rc = user_copy_in(space, &arg, f->x[12] + offset, sizeof(arg));
        if (rc)
            return rc;
        if (arg.reserved_zero)
            return -OSLAB_EINVAL;
        if (arg.length > OSLAB_USER_ARG_BYTES_MAX)
            return -OSLAB_ENAMETOOLONG;
        if (arg.length + 1 > sizeof(bytes) - total)
            return -OSLAB_E2BIG;
        uint8_t *start = bytes + total;
        rc = user_copy_in(space, start, arg.bytes, arg.length);
        if (rc)
            return rc;
        if (!valid_argument(start, arg.length))
            return -OSLAB_EINVAL;
        args[i] = (struct oslab_argument){start, arg.length};
        total += arg.length + 1;
    }

    /* 先检查队列，但暂时不预约。等成功装入程序后，才有可以绑定的任务号。 */
    uint64_t queue = f->x[14];
    rc = mq_validate_completion(owner, queue);
    if (rc)
        return rc;
    if (stdin_owner != owner)
        return -OSLAB_EBUSY;
    const uint8_t *elf;
    uint64_t length;
    rc = oslab_minifs_lookup(bytes, name_length, &elf, &length);
    if (rc)
        return rc;
    struct spawn_commit context = {owner, queue};
    uint64_t child = 0;
    rc = task_create_program(elf, length, argc, args, false, commit_foreground, &context,
                             &child);
    /* 内核直接创建时用 EAGAIN 表示槽满。用户的 spawn 把它计作 ENOMEM。 */
    if (rc == -OSLAB_EAGAIN)
        rc = -OSLAB_ENOMEM;
    return rc ? rc : (int64_t)child;
}

/** @brief 第一个前台程序由内核直接创建。等到用户输入命令，shell 才需要调用 spawn。 */
_Noreturn void services_run_shell(void) {
    services_mount_course();
    /* 测试已经结束。用普通的文件调用把 play 放进本次开机的镜像。 */
    if (teaching_run("install-play"))
        oslab_printf("没能装入 play，仍可以使用 shell 的其他命令。\n");
    const uint8_t *elf;
    uint64_t length, id;
    static const uint8_t shell[] = "shell";
    if (oslab_minifs_lookup(shell, sizeof(shell) - 1, &elf, &length))
        kernel_fail("课程镜像里缺少 shell");
    struct oslab_argument arg = {shell, sizeof(shell) - 1};
    if (task_create_program(elf, length, 1, &arg, true, NULL, NULL, &id))
        kernel_fail("装载 shell 失败");
    if (oslab_task_set_stdin_owner(id))
        kernel_fail("无法把标准输入交给 shell");
    timer_start();
    oslab_printf("OSLAB_INITIAL_TASK_READY\n");
    if (oslab_task_run())
        kernel_fail("运行 shell 失败");
    int32_t status;
    uint32_t reason;
    if (oslab_task_join(id, &status, &reason))
        kernel_fail("回收 shell 失败");
    irq_off();
    (void)oslab_sbi_time_set_timer(UINT64_MAX);
    oslab_printf("OSLAB_REFERENCE_EXIT status=%d\n", status);
    kernel_shutdown();
}
