/** @file
 * @brief 程序说要写 count 个字节。用户缓冲区可以很大，内核中转用的数组只要 128 字节。
 */
#include "services.h"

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
