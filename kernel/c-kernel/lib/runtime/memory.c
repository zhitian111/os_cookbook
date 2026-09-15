/** @file
 * freestanding 内核的基础 memset，编译器和预编译测试也可引用这个符号。
 * 逐字节写入 value 的低 8 位并返回原指针，不分配内存；调用者保证整个
 * 目标区间已映射可写。它不是物理页管理、页表或驱动实现。 */
#include <oslab/framework.h>
/** 将 destination 的前 bytes 字节填为 value 的低八位，返回原首地址。 */
void *memset(void *destination, int value, size_t bytes)
{
    /* cursor 按字节寻址，byte 只做一次截断；index 从 0 遍历到 bytes 的前一个字节。 */
    unsigned char *cursor = destination;
    const unsigned char byte = (unsigned char)value;
    for (size_t index = 0; index < bytes; ++index) cursor[index] = byte;
    return destination;
}

/* 只复制调用者已验证的内核区间；用户地址检查仍由内核负责。 */
/** 将 source 的前 bytes 字节复制到 destination，返回目的首地址。公开 memcpy 接口要求区间不重叠。 */
void *memcpy(void *destination, const void *source, size_t bytes)
{
    /* out 可写、in 只读；下标 i 在两个区间中表示同一字节偏移。 */
    unsigned char *out = destination;
    const unsigned char *in = source;
    for (size_t i = 0; i < bytes; ++i) out[i] = in[i];
    return destination;
}
/** 在允许重叠的两个区间之间搬移 bytes 字节，返回目的首地址。 */
void *memmove(void *destination, const void *source, size_t bytes)
{
    unsigned char *out = destination;
    const unsigned char *in = source;
    /* 目的区在低地址时，从前向后读写不会覆盖尚未读取的源字节。 */
    if ((uintptr_t)out < (uintptr_t)in) return memcpy(destination, source, bytes);
    /* 目的区在高地址时倒序搬移；i 从右开边界开始，先减一再取下标。 */
    for (size_t i = bytes; i != 0; --i) out[i - 1] = in[i - 1];
    return destination;
}
/** 按无符号字节比较两个区间，由第一处差异决定返回值的正负，相等返回零。 */
int memcmp(const void *left, const void *right, size_t bytes)
{
    /* a 和 b 指向两个只读区间，i 是首个尚未比较的字节下标。 */
    const unsigned char *a = left, *b = right;
    for (size_t i = 0; i < bytes; ++i)
        if (a[i] != b[i]) return (int)a[i] - (int)b[i];
    return 0;
}
