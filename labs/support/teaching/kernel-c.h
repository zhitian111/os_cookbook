/* SPDX-License-Identifier: MIT */
/** @file
 * @brief 在内核里装载并试跑随课程提供的用户程序。
 */
#ifndef OSLAB_TEACHING_KERNEL_C_H
#define OSLAB_TEACHING_KERNEL_C_H
#include <oslab/framework.h>
#include <oslab/lab_api.h>

/* argv 传实际字节数，末尾的 NUL 不算。 */
static inline size_t teaching_length(const char *text) {
    size_t n = 0;
    while (text[n]) ++n;
    return n;
}

static inline int teaching_equal(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

/** @brief 按课程输入名取出一份 ELF。试跑程序最多用四个参数，无参数时走 task_create。 */
static inline int32_t teaching_create(const char *name, uint64_t argc,
                                     const char *const *argv, uint64_t *task) {
    size_t bytes = 0;
    for (size_t i = 0; i < oslab_course_input_count(); ++i) {
        if (teaching_equal(oslab_course_input_name(i), name)) {
            bytes = oslab_course_input_size(i);
            break;
        }
    }
    if (bytes == 0 || argc > 4) return -22;
    uint8_t *elf = oslab_heap_alloc(bytes, 16);
    if (elf == NULL) return -12;
    int32_t rc = -22;
    if (oslab_course_input_copy(name, elf, bytes) == (int64_t)bytes) {
        if (argc == 0) rc = oslab_task_create(elf, bytes, task);
        else {
            struct oslab_argument args[4];
            for (uint64_t i = 0; i < argc; ++i) {
                args[i].bytes = (const uint8_t *)argv[i];
                args[i].length = teaching_length(argv[i]);
            }
            rc = oslab_task_create_args(elf, bytes, argc, args, task);
        }
    }
    /* create 返回时，内核必须已经复制完所需的字节。 */
    oslab_heap_free(elf);
    return rc;
}

/* 把内核实际分配的队列号交给用户。uint64_t 的十进制写法最多 20 位，再留一字节给 NUL。 */
static inline void teaching_decimal(uint64_t value, char out[21]) {
    char reverse[20];
    size_t n = 0;
    do { reverse[n++] = (char)('0' + value % 10); value /= 10; } while (value);
    for (size_t i = 0; i < n; ++i) out[i] = reverse[n - i - 1];
    out[n] = '\0';
}

/**
 * @brief 在空闲的内核里试跑用户程序。每个成功创建的任务只 join 一次。
 * @param mode hello、cat、cat-notes、files、files-rw、heap、yield、timer、
 *             sleep、read、mq-fifo、mq、install-play、frame 或 graphics。
 * @return 各次调用成功且程序按预期退出时返回 0。其余情况保留第一个错误。
 */
static inline int32_t teaching_run(const char *mode) {
    uint64_t tasks[2] = {0}, queues[2] = {0};
    unsigned task_count = 0, queue_count = 0;
    int32_t rc = 0;
    /* 同一个 cat，无参数时打印用法并 exit(2)，有文件名时正常读完 exit(0)。 */
    const char *cat = "lab11-integration/assets/cat.elf";
    const int32_t expected = teaching_equal(mode, "cat") ? 2 : 0;

    if (teaching_equal(mode, "hello") || teaching_equal(mode, "cat") ||
        teaching_equal(mode, "heap") || teaching_equal(mode, "files") ||
        teaching_equal(mode, "install-play") || teaching_equal(mode, "graphics")) {
        const char *name = "teaching/services.elf";
        if (teaching_equal(mode, "hello")) name = "teaching/hello-c.elf";
        if (teaching_equal(mode, "cat")) name = cat;
        if (teaching_equal(mode, "files")) name = "teaching/files.elf";
        if (teaching_equal(mode, "graphics")) name = "teaching/graphics.elf";
        if (teaching_equal(mode, "install-play")) name = "teaching/install-play.elf";
        rc = teaching_create(name, 0, NULL, &tasks[0]);
        if (rc == 0) task_count = 1;
    } else if (teaching_equal(mode, "frame")) {
        const char *args[] = {"graphics", "frame"};
        rc = teaching_create("teaching/graphics.elf", 2, args, &tasks[0]);
        if (rc == 0) task_count = 1;
    } else if (teaching_equal(mode, "cat-notes")) {
        const char *args[] = {"cat", "notes"};
        rc = teaching_create(cat, 2, args, &tasks[0]);
        if (rc == 0) task_count = 1;
    } else if (teaching_equal(mode, "files-rw")) {
        const char *args[] = {"files", "readback"};
        rc = teaching_create("teaching/files.elf", 2, args, &tasks[0]);
        if (rc == 0) task_count = 1;
    } else if (teaching_equal(mode, "mq-fifo")) {
        const char *args[] = {"services", "mq-fifo"};
        rc = teaching_create("teaching/services.elf", 2, args, &tasks[0]);
        if (rc == 0) task_count = 1;
    } else if (teaching_equal(mode, "mq")) {
        for (unsigned i = 0; i < 2 && rc == 0; ++i) {
            rc = oslab_mq_create(0, &queues[i]);
            if (rc == 0) ++queue_count;
        }
        char request[21], reply[21];
        teaching_decimal(queues[0], request);
        teaching_decimal(queues[1], reply);
        const char *args[] = {"services", "mq-recv", request, reply};
        if (rc == 0) rc = teaching_create("teaching/services.elf", 4, args, &tasks[0]);
        if (rc == 0) {
            task_count = 1;
            /* 让接收者先有机会运行，此时还没有发送者。 */
            rc = oslab_task_run_once();
        }
        args[1] = "mq-send";
        if (rc == 0) rc = teaching_create("teaching/services.elf", 4, args, &tasks[1]);
        if (rc == 0) task_count = 2;
    } else if (teaching_equal(mode, "yield") || teaching_equal(mode, "timer") ||
               teaching_equal(mode, "sleep") || teaching_equal(mode, "read")) {
        /* A 睡眠时让 B 继续计算。 */
        const char *a[] = {"services", mode, "A"};
        const char *b[] = {"services", teaching_equal(mode, "sleep") ? "timer" : mode, "B"};
        rc = teaching_create("teaching/services.elf", 3, a, &tasks[0]);
        if (rc == 0) {
            task_count = 1;
            rc = teaching_create("teaching/services.elf", 3, b, &tasks[1]);
        }
        if (rc == 0) {
            task_count = 2;
            /* 两个任务都创建好以后才把输入交给 A。 */
            if (teaching_equal(mode, "read")) rc = oslab_task_set_stdin_owner(tasks[0]);
            if (rc == 0) rc = oslab_task_run_once();
        }
    } else {
        return -22;
    }

    if (rc == 0) rc = oslab_task_run();
    if (rc != 0) {
        /* 若 A 已在等输入，让这次等待结束，随后才能回收。 */
        if (teaching_equal(mode, "read") && task_count == 2) (void)oslab_task_set_stdin_owner(0);
        /* 准备发送者失败时，先删队列，接收者才能结束等待。 */
        for (unsigned i = 0; i < queue_count; ++i) (void)oslab_mq_destroy(0, queues[i]);
        queue_count = 0;
    }
    for (unsigned i = 0; i < task_count; ++i) {
        int32_t status = 0;
        uint32_t reason = 0;
        int32_t joined = oslab_task_join(tasks[i], &status, &reason);
        oslab_printf("[%s] join=%d reason=%u status=%d\n", mode, joined, reason, status);
        if (rc == 0) rc = joined;
        if (rc == 0 && (status != expected || reason != 1)) rc = -1;
    }
    for (unsigned i = 0; i < queue_count; ++i) {
        int32_t removed = oslab_mq_destroy(0, queues[i]);
        if (rc == 0) rc = removed;
    }
    return rc;
}
#endif
