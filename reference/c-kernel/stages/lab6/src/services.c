/** @file
 * @brief 将本阶段接入的用户服务连接到任务及其地址空间。
 */
#include "task.h"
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
/* 从陷阱帧提取服务号和参数，转交本阶段已实现的用户服务。 */
int64_t services_syscall(struct trap_frame *f) {
    /* 本阶段只接入写服务，其余服务号报告未实现。 */
    if (f->x[17] == OSLAB_SYS_WRITE) return write_output(f->x[10], f->x[11], f->x[12]);
    return -OSLAB_ENOSYS;
}
