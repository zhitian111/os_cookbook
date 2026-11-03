/** @file
 * @brief 组织任务的创建、运行和退出，管理每个任务的用户地址空间。
 */
/* 实验五：创建只装载，run才进入U；join在切回S根后回收。 */
#include "task.h"
/** @brief 记录本阶段唯一用户任务的生命周期及其私有执行现场。 */
static struct {
    bool present, /**< 单任务槽是否已被成功创建的任务占用。 */
        running, /**< 单任务阶段当前是否正处于该任务的执行路径。 */
        exited; /**< 标明该任务已经终止，可通过 join 取得结果。 */
    uint64_t id; /**< 已发布任务的可见 ID。 */
    struct loaded_program program; /**< 已装载程序及其私有空间与 U 初始现场。 */
    struct oslab_user_result result; /**< 用户执行器交回的退出状态和原因。 */
} task;
/** @brief 将分配的下一个任务 ID，0 预留给内核。 */
static uint64_t next_id = 1;
/* 单任务阶段只在用户任务实际运行期间暴露其空间。 */
/* 取得当前用户任务的地址空间。 */
Space *task_current_space(void) { return task.running ? task.program.space : NULL; }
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
    task.present = true;
    task.running = task.exited = false;
    task.id = next_id++;
    task.program = program;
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
/* 启动当前阶段的任务执行循环，直到可运行工作结束或返回错误。 */
int32_t oslab_task_run(void) {
    /* 只可启动已创建、尚未运行且尚未退出的任务。 */
    if (!task.present || task.running || task.exited) return -OSLAB_EBUSY;
    task.running = true;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_execute_task_root(task.program.space->root, task.program.entry, task.program.sp, &task.result);
    task.running = false;
    /* 执行器正常返回后才登记终态，故障原因另存于结果结构。 */
    if (!rc) task.exited = true;
    return rc;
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
    if (!task.exited) { int rc = oslab_task_run(); if (rc) return rc; }
    task.program.space->task_owned = false;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = space_destroy(task.program.space);
    /* 当前准备步骤失败时，保留真实错误并停止推进后续状态。 */
    if (rc) return rc;
    *status = (int32_t)task.result.status;
    *reason = (uint32_t)task.result.reason;
    memset(&task, 0, sizeof task);
    return 0;
}
/**
 * @brief 先验证完整用户源区间，再按内核暂存区容量分块输出，避免无效尾页造成部分输出。
 * @param fd 用户文件描述符，按读写方向检查是否为标准流。
 * @param address 用户缓冲区的首字节虚拟地址。
 * @param count 用户缓冲区请求的字节数。
 * @return 成功时返回写出的字节数，否则为负错误码。
 */
static int64_t write_output(uint64_t fd, uint64_t address, size_t count) {
    /* 标准输出和标准错误的 fd 分别为 1、2，都发往 UART。 */
    if (fd != 1 && fd != 2)
        return -OSLAB_EBADF;
    /* space：当前任务所属的用户地址空间。 */
    Space *space = task_current_space();
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_validate(space, address, count, false);
    /* 当前准备步骤失败时，保留真实错误并停止推进后续状态。 */
    if (rc)
        return rc;
    /* bytes：内核栈上逐块转发输出使用的暂存区。 */
    uint8_t bytes[128];
    /* done 记录已完整输出的字节数。 */
    /* done：已经送到 UART 的用户字节数。 */
    for (size_t done = 0; done < count;) {
        /* n：即将暂存并发送的字节数。 */
        size_t n = count - done;
        /* 一次只复制栈缓冲区能够容纳的字节。 */
        if (n > sizeof(bytes))
            n = sizeof(bytes);
        /* 预检后用户映射本应稳定，复制失败不能继续串口输出。 */
        if (user_copy_in(space, bytes, address + done, n))
            kernel_fail("已验证的输出映射变化");
        uart_write(bytes, n);
        done += n;
    }
    return (int64_t)count;
}
/* 为本阶段用户程序解释 a7 指定的系统调用。 */
int64_t user_syscall(struct trap_frame *frame) {
    /* 本阶段只实现 write，其他调用应返回 ENOSYS。 */
    if (frame->x[17] == OSLAB_SYS_WRITE)
        return write_output(frame->x[10], frame->x[11], frame->x[12]);
    return -OSLAB_ENOSYS;
}
