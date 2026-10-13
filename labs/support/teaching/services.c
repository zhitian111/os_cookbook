/* SPDX-License-Identifier: MIT */
/* 用户堆、调度与消息队列的体验程序：只调用公开用户库，不输出判题协议。 */
#include <stddef.h>
#include <stdint.h>
#include "oslab/brk.h"
#include "oslab/mq.h"
#include "oslab/syscall.h"
#include "oslab/string.h"

static uint64_t length(const char *text) {
    uint64_t n = 0;
    while (text[n] != '\0') ++n;
    return n;
}

static int text(const char *value) {
    uint64_t bytes = length(value), offset = 0;
    while (offset < bytes) {
        int64_t n = oslab_sys_write(1, value + offset, bytes - offset);
        if (n <= 0 || (uint64_t)n > bytes - offset) return 1;
        offset += (uint64_t)n;
    }
    return 0;
}

static int number(uint64_t value) {
    char digits[21];
    unsigned end = 20;
    digits[end] = '\0';
    do { digits[--end] = (char)('0' + value % 10); value /= 10; } while (value);
    return text(digits + end);
}

static int equal(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static int decimal(const char *value, uint64_t *out) {
    uint64_t n = 0;
    if (*value == '\0') return 1;
    for (; *value; ++value) {
        if (*value < '0' || *value > '9') return 1;
        unsigned digit = (unsigned)(*value - '0');
        if (n > (UINT64_MAX - digit) / 10) return 1;
        n = n * 10 + digit;
    }
    *out = n;
    return 0;
}

static int heap(void) {
    uintptr_t before = oslab_sys_brk(0);
    if (text("[用户堆] 初始break=") || number(before) || text("\n")) return 1;
    volatile uint8_t *bytes = oslab_sbrk(8192);
    if ((uintptr_t)bytes == UINTPTR_MAX) {
        (void)text("[用户堆] 增长失败，旧break仍应保留。\n");
        return 1;
    }
    uint64_t zero = 0;
    for (unsigned i = 0; i < 8192; ++i) if (bytes[i] == 0) ++zero;
    bytes[0] = 0x5a;
    bytes[8191] = 0xa5;
    int failed = text("[用户堆] 增长后break=") || number(oslab_sys_brk(0)) ||
        text("，零字节数=") || number(zero) || text("，首尾读回=") ||
        number(bytes[0]) || text(",") || number(bytes[8191]) || text("\n");
    if (zero != 8192 || bytes[0] != 0x5a || bytes[8191] != 0xa5) failed = 1;
    if ((uintptr_t)oslab_sbrk(-8192) == UINTPTR_MAX) failed = 1;
    if (oslab_sys_brk(0) != before) failed = 1;
    if (!failed) {
        bytes = oslab_sbrk(8192);
        if ((uintptr_t)bytes == UINTPTR_MAX) failed = 1;
        else {
            zero = 0;
            for (unsigned i = 0; i < 8192; ++i) if (bytes[i] == 0) ++zero;
            failed = text("[用户堆] 重新增长的零字节数=") || number(zero) || text("\n");
            if (zero != 8192) failed = 1;
        }
    }
    uintptr_t restored = oslab_sys_brk(before);
    if (text("[用户堆] 恢复break=") || number(restored) || text("\n")) failed = 1;
    return failed || restored != before;
}

static char *append(char *out, const char *value) {
    while (*value) *out++ = *value++;
    return out;
}

static char *append_number(char *out, uint64_t value) {
    char reverse[20];
    unsigned n = 0;
    do { reverse[n++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (n) *out++ = reverse[--n];
    return out;
}

static int progress(const char *mode, const char *role) {
    volatile uint64_t counter = 0;
    for (unsigned step = 0; step < 6; ++step) {
        /* 每段纯计算没有系统调用；timer模式省去下面的主动yield。 */
        for (uint64_t i = 0; i < UINT64_C(4000000); ++i) ++counter;
        char line[128];
        char *out = append(line, "[任务 ");
        *out++ = role[0];
        out = append(out, "] ");
        out = append(out, mode);
        out = append(out, " step=");
        out = append_number(out, step);
        out = append(out, " counter=");
        out = append_number(out, counter);
        *out++ = '\n';
        *out = '\0';
        if (text(line)) return 1;
        if (equal(mode, "yield") && oslab_sys_yield() != 0) return 1;
    }
    return 0;
}

static uint64_t ticks(void) {
    uint64_t result;
    __asm__ volatile("rdtime %0" : "=r"(result));
    return result;
}

static int sleeper(const char *role) {
    struct oslab_sys_timespec request = {0, 200000000};
    if (text("[任务 ") || text(role) || text("] sleep开始：200ms\n")) return 1;
    uint64_t before = ticks();
    int64_t rc = oslab_sys_sleep(&request, NULL);
    uint64_t elapsed = ticks() - before;
    if (text("[任务 ") || text(role) || text("] sleep返回，经过tick=") ||
        number(elapsed) || text("\n")) return 1;
    return rc != 0 || elapsed < UINT64_C(2000000);
}

/* 一个任务先发两条再收两条。打印的是接收缓冲区中的字节，能看出 FIFO 顺序。 */
static int fifo(void) {
    int64_t queue = oslab_sys_mq_create();
    if (queue < 0) {
        (void)text("[MQ FIFO] 创建队列失败\n");
        return 1;
    }
    const char payload[] = "AB";
    struct oslab_mq_message outgoing;
    oslab_memset(&outgoing, 0, sizeof(outgoing));
    outgoing.payload_length = 1;
    int failed = 0;
    for (unsigned i = 0; i < sizeof(payload) - 1; ++i) {
        outgoing.payload[0] = (uint8_t)payload[i];
        if (oslab_sys_mq_send((uint64_t)queue, &outgoing) != 0) {
            (void)text("[MQ FIFO] 发送失败\n");
            failed = 1;
            break;
        }
    }
    for (unsigned i = 0; !failed && i < sizeof(payload) - 1; ++i) {
        struct oslab_mq_record incoming;
        oslab_memset(&incoming, 0, sizeof(incoming));
        if (oslab_sys_mq_recv((uint64_t)queue, &incoming) != 0) {
            (void)text("[MQ FIFO] 接收失败\n");
            failed = 1;
        } else if (incoming.kind != OSLAB_MQ_RECORD_KIND_ORDINARY || incoming.payload_length != 1) {
            (void)text("[MQ FIFO] 收到的记录种类或长度有误\n");
            failed = 1;
        } else {
            failed = text("[MQ FIFO] 读回 ") ||
                oslab_sys_write(1, incoming.payload, 1) != 1 || text("\n");
            if (incoming.payload[0] != (uint8_t)payload[i]) {
                (void)text("[MQ FIFO] 字节或到达顺序有误\n");
                failed = 1;
            }
        }
    }
    if (oslab_sys_mq_destroy((uint64_t)queue) != 0) {
        (void)text("[MQ FIFO] 删除队列失败\n");
        return 1;
    }
    return failed;
}

static int message(const char *mode, uint64_t request, uint64_t reply) {
    struct oslab_mq_message outgoing;
    struct oslab_mq_record incoming;
    oslab_memset(&outgoing, 0, sizeof(outgoing));
    oslab_memset(&incoming, 0, sizeof(incoming));
    outgoing.payload_length = 4;
    const char *word = equal(mode, "mq-recv") ? "pong" : "ping";
    for (unsigned i = 0; i < 4; ++i) outgoing.payload[i] = (uint8_t)word[i];
    if (equal(mode, "mq-recv")) {
        if (text("[MQ 接收者] 等待request队列\n")) return 1;
        if (oslab_sys_mq_recv(request, &incoming) != 0) return 1;
    } else {
        if (text("[MQ 发送者] 发送ping，随后等待reply队列\n")) return 1;
        if (oslab_sys_mq_send(request, &outgoing) != 0) return 1;
        if (oslab_sys_mq_recv(reply, &incoming) != 0) return 1;
    }
    if (incoming.kind != OSLAB_MQ_RECORD_KIND_ORDINARY || incoming.payload_length != 4)
        return 1;
    if (text("[MQ ") || text(mode) || text("] 来源task=") ||
        number(incoming.source_task_id) || text("，实际载荷=")) return 1;
    for (unsigned i = 0; i < 4; ++i) {
        char byte[2] = {(char)incoming.payload[i], '\0'};
        if (text(byte)) return 1;
    }
    if (text("\n")) return 1;
    if (equal(mode, "mq-recv") && oslab_sys_mq_send(reply, &outgoing) != 0) return 1;
    return 0;
}

int main(int argc, char **argv) {
    /* 最早的用户堆体验不需要先实现argv：无参任务直接选择heap。 */
    if (argc == 0) return heap();
    if (argc == 2 && equal(argv[1], "heap")) return heap();
    if (argc == 2 && equal(argv[1], "mq-fifo")) return fifo();
    if (argc == 3 && length(argv[2]) == 1 &&
        (equal(argv[1], "yield") || equal(argv[1], "timer")))
        return progress(argv[1], argv[2]);
    if (argc == 3 && equal(argv[1], "sleep")) return sleeper(argv[2]);
    if (argc == 4 && (equal(argv[1], "mq-recv") || equal(argv[1], "mq-send"))) {
        uint64_t request, reply;
        if (decimal(argv[2], &request) || decimal(argv[3], &reply)) return 2;
        return message(argv[1], request, reply);
    }
    (void)text("用法：services heap | yield A | timer A | sleep A | mq-fifo | mq-recv REQUEST REPLY | mq-send REQUEST REPLY\n");
    return 2;
}
