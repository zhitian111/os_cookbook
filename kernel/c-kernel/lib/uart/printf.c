/** @file */
// SPDX-License-Identifier: MIT
/* 已提供的简化格式化输出，把字符逐个交给学生实现的 oslab_uart_put。
 * 本文件只解析格式字符串，不访问 MMIO，也不自动转换换行符。 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <oslab/framework.h>

/** RV64 LP64 的 int 为 32 位；返回字节数最多为 2 的 31 次方减一。 */
enum { OSLAB_PRINTF_INT_MAX = 0x7fffffff };

_Static_assert(sizeof(int) == 4U, "OSLab printf requires a 32-bit int");
_Static_assert(sizeof(unsigned int) == 4U, "OSLab printf requires a 32-bit unsigned int");

/** 经原始 UART 发出一个字节并累加实际发送数。超过 int 上限时返回 false，保留已发前缀。 */
static bool emit_byte(uint8_t byte, int *count) {
    if (*count == OSLAB_PRINTF_INT_MAX) {
        return false;
    }
    oslab_uart_put(byte);
    ++*count;
    return true;
}

/** 输出 NUL 结尾字节串；空指针显示为字面文本 (null)。 */
static bool emit_string(const char *text, int *count) {
    /* cursor 从字符串起点向后移动，终止 NUL 不发到串口。 */
    const char *cursor = text == NULL ? "(null)" : text;

    while (*cursor != '\0') {
        /* 中途无法计数时停止，已经交给设备的字节无法撤回。 */
        if (!emit_byte((uint8_t)(unsigned char)*cursor, count)) {
            return false;
        }
        ++cursor;
    }
    return true;
}

/* 连续取余得到低位到高位的数字，再逆序输出，避免依赖 libc。 */
/** 以 base 进制输出无符号整数，支持此格式库使用的十进制和十六进制。 */
static bool emit_unsigned(unsigned int value, unsigned int base, int *count) {
    /* 余数用作字符表下标，10 到 15 对应小写 a 到 f。 */
    static const char digits[] = "0123456789abcdef";
    /* 每个二进制位最多需要一个数字字符；used 是暂存的有效位数。 */
    char reversed[sizeof(value) * 8U];
    size_t used = 0;

    /* 取余先得到最低位；do 保证数值零也会产生一个数字。 */
    do {
        reversed[used] = digits[value % base];
        ++used;
        value /= base;
    } while (value != 0U);

    /* 从末尾反向取出字符，将最高位最先交给 UART。 */
    while (used != 0U) {
        --used;
        if (!emit_byte((uint8_t)(unsigned char)reversed[used], count)) {
            return false;
        }
    }
    return true;
}

/** 输出带符号十进制数，使用无符号幅值以容纳 INT_MIN 的绝对值。 */
static bool emit_signed(int value, int *count) {
    unsigned int magnitude = (unsigned int)value;

    /* 负数需要先发送负号，然后在无符号域内用 0 减出幅值。 */
    if (value < 0) {
        if (!emit_byte((uint8_t)'-', count)) {
            return false;
        }
        /* 先转无符号再取模意义下的相反数，避免对 INT_MIN 取负产生有符号溢出。 */
        magnitude = 0U - magnitude;
    }
    return emit_unsigned(magnitude, 10U, count);
}

/* 可变参数受 C 默认提升规则影响：%c/%d 读取 int，%u/%x 读取 unsigned int。
 * 调用者应传入匹配类型；不支持的转换返回 -1，此前已输出内容仍可见。 */
/**
 * @brief 在 UART 上依次发送格式化的字节。
 * @param format 以 NUL 终止的格式串，转换说明决定后续可变实参类型。
 * @param ... 与转换说明类型一致的可变实参。
 * @return 返回已发送字节数，计数溢出或格式无效时返回 -1，已发送部分仍然可见。
 */
int oslab_printf(const char *format, ...) {
    /* arguments 遍历可变实参，count 只累计已经发给 UART 的字节。 */
    va_list arguments;
    int count = 0;

    /* 没有格式串也无法确定实参类型。 */
    if (format == NULL) {
        return -1;
    }

    va_start(arguments, format);
    /* 遇 NUL 才结束扫描；conversion 保存百分号后的一个转换字符。 */
    while (*format != '\0') {
        char conversion;

        /* 普通字节直接发送，不消耗可变实参。 */
        if (*format != '%') {
            if (!emit_byte((uint8_t)(unsigned char)*format, &count)) {
                va_end(arguments);
                return -1;
            }
            ++format;
            continue;
        }

        ++format;
        conversion = *format;
        /* 末尾孤立的百分号缺少转换类型，按格式错误返回。 */
        if (conversion == '\0') {
            va_end(arguments);
            return -1;
        }
        ++format;

        /* 每种转换精确读取对应提升后的 C 实参类型，发送失败均先结束 va_list。 */
        switch (conversion) {
            /* 两个百分号只发一个字面百分号，不取参数。 */
            case '%':
                if (!emit_byte((uint8_t)'%', &count)) {
                    va_end(arguments);
                    return -1;
                }
                break;
            /* char 经默认提升后以 int 传递，再取低八位。 */
            case 'c':
                if (!emit_byte((uint8_t)va_arg(arguments, int), &count)) {
                    va_end(arguments);
                    return -1;
                }
                break;
            /* 字符串参数按 NUL 定界。 */
            case 's':
                if (!emit_string(va_arg(arguments, const char *), &count)) {
                    va_end(arguments);
                    return -1;
                }
                break;
            /* 有符号十进制需要单独处理负号。 */
            case 'd':
                if (!emit_signed(va_arg(arguments, int), &count)) {
                    va_end(arguments);
                    return -1;
                }
                break;
            /* 无符号十进制，基数取 10。 */
            case 'u':
                if (!emit_unsigned(va_arg(arguments, unsigned int), 10U, &count)) {
                    va_end(arguments);
                    return -1;
                }
                break;
            /* 十六进制每位表示四个位，基数取 16。 */
            case 'x':
                if (!emit_unsigned(va_arg(arguments, unsigned int), 16U, &count)) {
                    va_end(arguments);
                    return -1;
                }
                break;
            /* 未知转换可能对应任意类型，停止以免错误读取后续实参。 */
            default:
                va_end(arguments);
                return -1;
        }
    }
    va_end(arguments);
    return count;
}
