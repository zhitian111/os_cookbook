/* SPDX-License-Identifier: MIT */
/* 普通图形体验：正常显示/输入/睡眠/输出ABI，不输出判题协议。 */
#ifndef OSLAB_ENABLE_GRAPHICS_V1
#define OSLAB_ENABLE_GRAPHICS_V1
#endif
#include <stddef.h>
#include <stdint.h>
#include "oslab/graphics.h"
#include "oslab/syscall.h"

static uint8_t pixels[64 * 64 * 4];
static struct oslab_graphics_event events[16];

static int text(const char *s) {
    uint64_t n = 0, sent = 0;
    while (s[n]) ++n;
    while (sent < n) {
        int64_t rc = oslab_sys_write(1, s + sent, n - sent);
        if (rc <= 0 || (uint64_t)rc > n - sent) return 1;
        sent += (uint64_t)rc;
    }
    return 0;
}
static int number(uint64_t value) {
    char out[21];
    unsigned p = 20;
    out[p] = '\0';
    do { out[--p] = (char)('0' + value % 10); value /= 10; } while (value);
    return text(out + p);
}
static int print_event(const struct oslab_graphics_event *e) {
    int failed = text("event type=") || number(e->type) ||
        text(" code=") || number(e->code) || text(" value=");
    int64_t value = e->value;
    if (value < 0) { failed |= text("-"); value = -value; }
    return failed || number((uint64_t)value) || text(" source=") ||
        number(e->source) || text(" flags=") || number(e->flags) ||
        text(" sequence=") || number(e->sequence) || text("\n");
}
static int input_error(void) {
    (void)text("[图形体验] input_read失败 errno=");
    (void)number((uint64_t)oslab_graphics_errno);
    (void)text("\n");
    return 1;
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    for (size_t i = 0; i < sizeof pixels; i += 4) {
        pixels[i] = 255; pixels[i + 1] = 0;
        pixels[i + 2] = 0; pixels[i + 3] = 255;
    }
    if (oslab_graphics_display_submit(pixels, sizeof pixels, 64, 64, 1) != 0) {
        (void)text("[图形体验] 蓝帧提交失败 errno=");
        (void)number((uint64_t)oslab_graphics_errno);
        (void)text("\n");
        return 1;
    }
    for (size_t i = 0; i < sizeof pixels; i += 4) {
        pixels[i] = 0;
        pixels[i + 2] = 255;
    }
    if (text("[图形体验] 已提交64x64蓝帧；原数组已改红，没有再次提交。\n")) return 1;
    if (text("[图形体验] 请观察蓝色窗口；在图形窗口按下并释放A，Esc退出。\n")) return 1;

    uint8_t *sentinel = (uint8_t *)events;
    for (size_t i = 0; i < sizeof events; ++i) sentinel[i] = 0xa5;
    int64_t count = oslab_graphics_input_read(events, 16, 0);
    if (count < 0) return input_error();
    if (count > 16) { (void)text("[图形体验] 返回记录数超出容量。\n"); return 1; }
    if (text("[图形体验] 首次读取记录数=") || number((uint64_t)count)) return 1;
    if (count == 0) {
        unsigned unchanged = 1;
        for (size_t i = 0; i < sizeof events; ++i)
            if (sentinel[i] != 0xa5) unchanged = 0;
        if (text("，空读缓冲保持=") || number(unchanged)) return 1;
        if (!unchanged) { (void)text("\n"); return 1; }
    }
    if (text("\n")) return 1;
    unsigned pressed = 0, released = 0;
    for (unsigned round = 0; round < 3000; ++round) {
        for (int64_t i = 0; i < count; ++i) {
            const struct oslab_graphics_event *e = &events[i];
            if (print_event(e)) return 1;
            if (e->type == 1 && e->source == 1 && e->code == 1 && e->value == 1) {
                (void)text("[图形体验] 收到Esc，返回内核。\n");
                return 0;
            }
            if (e->type == 1 && e->source == 1 && e->code == 30) {
                if (e->value == 1) pressed = 1;
                if (e->value == 0 && pressed) released = 1;
            }
            if (e->type == 0 && e->code == 0 && released) {
                (void)text("[图形体验] 已收到A按下与释放的完整更新，返回内核。\n");
                return 0;
            }
        }
        const struct oslab_sys_timespec pause = {0, 10000000};
        if (oslab_sys_sleep(&pause, NULL) != 0) {
            (void)text("[图形体验] sleep失败，停止本次体验。\n");
            return 1;
        }
        count = oslab_graphics_input_read(events, 16, 0);
        if (count < 0) return input_error();
        if (count > 16) { (void)text("[图形体验] 返回记录数超出容量。\n"); return 1; }
    }
    (void)text("[图形体验] 3000轮轮询结束，尚未收到完整A周期；可重新运行。\n");
    return 2;
}
