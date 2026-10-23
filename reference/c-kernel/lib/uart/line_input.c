/** @file */
// SPDX-License-Identifier: MIT
/* 已提供的非阻塞行输入状态机，依赖学生实现的 oslab_uart_try_get。
 * 每次只处理已到达字节：保留未完成行、合并 CRLF、处理退格，并在溢出
 * 后持续排空到行末，防止过长输入被错误拆成下一条命令。 */
#include <stddef.h>
#include <stdint.h>

#include <oslab/framework.h>

/** 检查读者及缓冲是否可用，并确认当前行仍给终止 NUL 留有一个字节。 */
static bool reader_is_valid(const struct oslab_line_reader *reader) {
    return reader != NULL && reader->buffer != NULL && reader->capacity != 0U
        && reader->length < reader->capacity;
}

/* 上一次结果交给调用者后，下次 poll 重用同一缓冲区开始新行。
 * 不清 skip_lf，因为 CR 后的 LF 可能在这次调用才到达。 */
/** 清空上一行的可见前缀；保留 skip_lf，以便跨轮询吞掉上一行 CR 后的 LF。 */
static void begin_next_line(struct oslab_line_reader *reader) {
    reader->length = 0U;
    reader->discarding = false;
    reader->ready = false;
    reader->buffer[0] = '\0';
}

/**
 * @brief 为借用的可写缓冲建立空行状态，容量必须包含末尾 NUL。
 * @param reader 跨轮询保存当前行的状态对象。
 * @param buffer 调用者保存至本行读取结束的可写字节缓冲。
 * @param capacity 缓冲区可容纳的总字节数。
 * @return 可继续轮询时返回 PENDING，参数无效时返回 BAD_ARGUMENT。
 */
enum oslab_line_result oslab_line_reader_init(
    struct oslab_line_reader *reader,
    char *buffer,
    size_t capacity
) {
    /* 即使是空字符串也需要一个 NUL 的存储位置。 */
    if (reader == NULL || buffer == NULL || capacity == 0U) {
        return OSLAB_LINE_BAD_ARGUMENT;
    }
    reader->buffer = buffer;
    reader->capacity = capacity;
    reader->length = 0U;
    reader->discarding = false;
    reader->ready = false;
    reader->skip_lf = false;
    buffer[0] = '\0';
    return OSLAB_LINE_PENDING;
}

/**
 * @brief 消费当前可读字节，保留未结束的行供下次轮询。
 * @param reader 跨轮询保存当前行的状态对象。
 * @param out_length 写回当前保留前缀的有效字节数，末尾 NUL 另计。
 * @return 报告等待、行结束、超容量行、内嵌 NUL 或参数无效。
 */
enum oslab_line_result oslab_line_reader_poll(
    struct oslab_line_reader *reader,
    size_t *out_length
) {
    /* 输出长度和读取器都必须有效，失败时不消费 UART 字节。 */
    if (!reader_is_valid(reader) || out_length == NULL) {
        return OSLAB_LINE_BAD_ARGUMENT;
    }
    /* 上次已经交付一整行，调用者此时才让出旧内容。 */
    if (reader->ready) {
        begin_next_line(reader);
    }

    /* 只要还有现成字节就继续处理，读不到字节时立即退出本次调用。 */
    for (;;) {
        /* 用有符号 input 同时容纳 0～255 和无输入哨兵 -1。 */
        int32_t input = oslab_uart_try_get();

        /* 尚未收到行尾，保留已收前缀，在下次 poll 继续。 */
        if (input == -1) {
            *out_length = reader->length;
            return OSLAB_LINE_PENDING;
        }
        /* 原始字节 ABI 保证成功结果为 0..255，-1 已在上方作为无输入处理。 */
        /* 排除 -1 后可无损缩成单字节，值 0 仍是收到的真实数据。 */
        uint8_t byte = (uint8_t)input;

        /* 上次以 CR 结尾，仅紧随它的一个 LF 可作为同一行尾吞掉。 */
        if (reader->skip_lf) {
            /* 上一行由 CR 结束，只吞紧随的一个 LF；其他字节继续正常处理。 */
            reader->skip_lf = false;
            if (byte == (uint8_t)'\n') {
                continue;
            }
        }

        /* CR 和 LF 都可以单独结束一行。 */
        if (byte == (uint8_t)'\r' || byte == (uint8_t)'\n') {
            /* result 在清除 discarding 之前记录这一行是否截断。 */
            enum oslab_line_result result = reader->discarding
                ? OSLAB_LINE_OVERFLOW
                : OSLAB_LINE_READY;

            /* 记录 CR，以便下一次调用也能正确识别跨调用的 CRLF。 */
            if (byte == (uint8_t)'\r') {
                reader->skip_lf = true;
            }
            reader->discarding = false;
            reader->ready = true;
            *out_length = reader->length;
            return result;
        }

        /* 已经溢出则持续丢弃后缀，直到下一处行结束符。 */
        if (reader->discarding) {
            /* 溢出后保持有界前缀，仍消费输入直到行终止符，恢复下一行边界。 */
            continue;
        }
        /* 内嵌 NUL 单独上报，避免向 C 字符串中插入不可见的截断点。 */
        if (byte == 0U) {
            *out_length = reader->length;
            return OSLAB_LINE_NUL;
        }
        /* ASCII BS=0x08、DEL=0x7f，两种退格键都撤销一个缓冲字节。 */
        if (byte == 0x08U || byte == 0x7fU) {
            /* 空前缀上退格没有效果，长度不能减到零以下。 */
            if (reader->length != 0U) {
                --reader->length;
                reader->buffer[reader->length] = '\0';
            }
            continue;
        }
        /* 容量最后一个位置留给行尾 NUL，满时保留原有前缀。 */
        if (reader->length >= reader->capacity - 1U) {
            reader->discarding = true;
            continue;
        }

        reader->buffer[reader->length] = (char)byte;
        ++reader->length;
        reader->buffer[reader->length] = '\0';
    }
}
