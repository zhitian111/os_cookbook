/** @file
 * @brief 先让一个无参数程序跑到结束。程序退出时留下结果，等 join 来取走并回收。
 */

#include "services.h"

static struct {
    bool present, running, exited;
    uint64_t id;
    struct loaded_program program;
    struct oslab_user_result result;
} task;

static uint64_t next_id = 1;

Space *task_current_space(void) {
    return task.running ? task.program.space : NULL;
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
    task.present = true;
    task.running = task.exited = false;
    task.id = next_id++;
    task.program = program;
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

/** @brief 只跑这一个程序。运行期间的系统调用要靠 running 找到它的地址空间。 */
int32_t oslab_task_run(void) {
    if (!task.present || task.running || task.exited)
        return -OSLAB_EBUSY;
    task.running = true;
    int rc = user_execute_task_root(task.program.space->root, task.program.entry,
                                    task.program.sp, &task.result);
    task.running = false;
    if (!rc)
        task.exited = true;
    return rc;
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
    *out_status = (int32_t)task.result.status;
    *out_reason = (uint32_t)task.result.reason;
    memset(&task, 0, sizeof task);
    return 0;
}

/** @brief 分批发串口以前先检查所有源页。后一页读不到时，前一页的内容也不能先发出去。 */
static int64_t write_output(uint64_t fd, uint64_t address, size_t count) {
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
            kernel_fail("已验证的输出映射变化");
        uart_write(bytes, n);
        done += n;
    }
    return (int64_t)count;
}

int64_t user_syscall(struct trap_frame *frame) {
    if (frame->x[17] >= OSLAB_SYS_FILE_CREATE && frame->x[17] <= OSLAB_SYS_FILE_WRITE)
        return minifs_syscall(frame);
    if (frame->x[17] == OSLAB_SYS_WRITE)
        return write_output(frame->x[10], frame->x[11], frame->x[12]);
    return -OSLAB_ENOSYS;
}
