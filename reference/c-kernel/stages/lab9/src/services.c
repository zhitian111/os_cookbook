/** @file
 * @brief 将本阶段接入的用户服务连接到任务及其地址空间。
 */
/* 消息完成关联同时记录前台父子关系；子任务退出先归还输入，再发布完成。 */
#include "services.h"
/** @brief 当前允许消费标准输入的任务 ID。 */
static uint64_t stdin_owner;
/* 0表示无字节，byte+1容纳包括NUL在内的全部串口输入。 */
/** @brief 等待读取的字节编码，0 为空、1～256 对应全部八位字节。 */
static unsigned input_byte;
/* 变更前台输入的任务归属，ID 为零时解除指定。 */
int32_t oslab_task_set_stdin_owner(uint64_t id) {
    /* 零表示解除前台所有者，其他 ID 必须指向存活任务。 */
    if (id && !task_live(id))
        return -OSLAB_ENOENT;
    stdin_owner = id;
    return 0;
}
/* 检查父子任务状态，并为子任务退出预留完成队列。 */
int32_t oslab_task_bind_completion(uint64_t owner, uint64_t queue, uint64_t child) {
    /* 父任务 ID 必须在任务表中有记录，零号不能充当父任务；子任务须处于就绪状态。 */
    if (!task_exists(owner) || !task_runnable(child))
        return -OSLAB_EINVAL;
    return mq_reserve_completion(owner, queue, child);
}
/* 完成绑定被取消时，将仍由子任务持有的前台输入交还给存活的父任务。 */
void services_completion_cancelled(uint64_t owner, uint64_t child) {
    /* 仅当前台仍属被解绑的子任务且父任务尚存活时才交还前台。 */
    if (stdin_owner == child && task_live(owner))
        stdin_owner = owner;
}
/* 处理任务退出时与用户服务关联的状态，包括本阶段已接入的输入与队列资源。 */
void services_task_exit(uint64_t id, int32_t status, uint32_t reason) {
    /* 退出者持有前台输入时先恢复父任务的所有权。 */
    if (stdin_owner == id)
        stdin_owner = mq_foreground_parent(id);
    /* 异常退出用约定状态 -1 发完成通知；正常退出保留用户状态。 */
    mq_complete_task(id, reason == OSLAB_MQ_COMPLETION_REASON_TASK_TRAP ? -1 : status, reason);
    mq_task_exit(id);
}
/* 有等待者且缓存为空时尝试接收 UART 字节，并唤醒一个输入等待者。 */
bool services_poll_stdin(void) {
    /* 无等待者时无需取键；有缓存时要保留现有字节供等待者读取。 */
    if (!task_has_input_waiters() || input_byte)
        return false;
    /* byte：有符号接收结果，使负的无输入哨兵区别于 NUL。 */
    int32_t byte = oslab_uart_try_get();
    /* 负值表示本次轮询没有接收到字节，0 则是有效的 NUL。 */
    if (byte < 0)
        return false;
    input_byte = (unsigned)byte + 1;
    task_wake_input(0);
    return true;
}
/**
 * @brief 先验证完整用户源区间，再按内核暂存区容量分块输出，避免无效尾页造成部分输出。
 * @param fd 用户文件描述符，按读写方向检查是否为标准流。
 * @param address 用户缓冲区的首字节虚拟地址。
 * @param count 用户缓冲区请求的字节数。
 * @return 成功时返回写出的字节数，否则为负错误码。
 */
static int64_t write_output(uint64_t fd, uint64_t address, size_t count) {
    /* UART 写服务只接受标准输出 1 和标准错误 2。 */
    if (fd != 1 && fd != 2)
        return -OSLAB_EBADF;
    /* space：用户缓冲区所在的任务空间。 */
    Space *space = task_current_space();
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_validate(space, address, count, false);
    /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
    if (rc)
        return rc;
    /* bytes：UART 输出前的 128 字节内核暂存区。 */
    uint8_t bytes[128];
    /* done 是已发送的字节数，下一段源地址为用户首址加 done。 */
    /* done：已成功送出的字节数。 */
    for (size_t done = 0; done < count;) {
        /* n：当前这批要暂存和发送的字节数。 */
        size_t n = count - done;
        /* 栈上暂存区只有一个固定块，每次复制长度取请求余量和容量的较小者。 */
        if (n > sizeof(bytes))
            n = sizeof(bytes);
        /* 整区已验证，复制再失败属于内核状态失配，无法继续保证输出边界。 */
        if (user_copy_in(space, bytes, address + done, n))
            kernel_fail("已验证的输出映射变化");
        uart_write(bytes, n);
        done += n;
    }
    return (int64_t)count;
}
/**
 * @brief 为有输入权的任务读取一个字节。空读请求立即完成，无输入时阻塞，坏地址不消费字节。
 * @param fd 用户文件描述符，按读写方向检查是否为标准流。
 * @param address 用户缓冲区的首字节虚拟地址。
 * @param count 用户缓冲区请求的字节数。
 * @return 返回实际字节数或负错误码。
 */
static int64_t read_input(uint64_t fd, uint64_t address, size_t count) {
    /* 输入描述符只有 stdin=0，其余直接返回 EBADF。 */
    if (fd)
        return -OSLAB_EBADF;
    /* id：当前尝试读取标准输入的任务 ID。 */
    uint64_t id = task_current_id();
    /* 读取输入或启动子进程需要有效的用户任务身份。 */
    if (!id)
        return -OSLAB_EPERM;
    /* 后台任务不能消费前台字节。 */
    if (stdin_owner != id)
        return -OSLAB_EBADF;
    /* 零长度读可直接成功，保留输入供下次读取。 */
    if (!count)
        return 0;
    /* 短读一个字节仍先验证请求的整个目标范围，错误不消费输入。 */
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_validate(task_current_space(), address, count, true);
    /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
    if (rc)
        return rc;
    /* 尝试消费已有字节；缓存与硬件都为空时阻塞，恢复后重新检查。 */
    for (;;) {
        /* byte：有符号接收结果，使负的无输入哨兵区别于 NUL。 */
        int32_t byte;
        /* 缓存按 byte+1 编码，取出后减一再清零，因此可以存储 NUL。 */
        if (input_byte) {
            byte = (int32_t)(input_byte - 1);
            input_byte = 0;
        /* 保留字节为空，改为检查硬件接收寄存器。 */
        } else
            byte = oslab_uart_try_get();
        /* 有效字节为 0～255；写回成功才结束这次短读。 */
        if (byte >= 0) {
            /* b：已识别为有效输入的单字节，用于写回用户区。 */
            uint8_t b = (uint8_t)byte;
            /* 写回前已检查整个目标区，失败表示预检与实际映射失配。 */
            if (user_copy_out(task_current_space(), address, &b, 1))
                kernel_fail("已验证的输入映射变化");
            return 1;
        }
        task_block_input();
    }
}
/* 从陷阱帧提取服务号和参数，转交本阶段已实现的用户服务。 */
int64_t services_syscall(struct trap_frame *f) {
    /* 依据 a7 选择输入输出、队列、文件或 spawn 服务。 */
    switch (f->x[17]) {
    /* 课程系统调用：从前台标准输入读取。 */
    case OSLAB_SYS_READ:
        return read_input(f->x[10], f->x[11], f->x[12]);
    /* 课程系统调用：写入标准输出或标准错误。 */
    case OSLAB_SYS_WRITE:
        return write_output(f->x[10], f->x[11], f->x[12]);
    /* 课程系统调用：创建消息队列。 */
    case OSLAB_SYS_MQ_CREATE:
    /* 课程系统调用：发送普通消息。 */
    case OSLAB_SYS_MQ_SEND:
    /* 课程系统调用：接收一条消息。 */
    case OSLAB_SYS_MQ_RECV:
    /* 课程系统调用：删除指定队列。 */
    case OSLAB_SYS_MQ_DESTROY:
        return mq_syscall(f);
    /* 课程系统调用：新建普通文件。 */
    case OSLAB_SYS_FILE_CREATE:
    /* 课程系统调用：删除文件。 */
    case OSLAB_SYS_FILE_DELETE:
    /* 课程系统调用：按名读取完整文件。 */
    case OSLAB_SYS_FILE_READ:
    /* 课程系统调用：用给定内容改写文件。 */
    case OSLAB_SYS_FILE_WRITE:
        return minifs_syscall(f);
    /* 未实现的服务号向用户返回 ENOSYS。 */
    default:
        return -OSLAB_ENOSYS;
    }
}
