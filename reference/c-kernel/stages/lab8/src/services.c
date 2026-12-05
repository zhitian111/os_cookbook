/** @file
 * @brief write 用一小块内核数组中转。read 可能要等时钟中断看到新字节，再回到原来的栈。
 */
#include "services.h"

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

void services_task_exit(uint64_t id, int32_t status, uint32_t reason) {
    (void)status;
    (void)reason;
    if (stdin_owner == id)
        change_stdin_owner(0);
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
