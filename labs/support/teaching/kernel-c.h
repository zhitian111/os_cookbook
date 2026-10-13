/* SPDX-License-Identifier: MIT */
/** @file
 * @brief 教学体验的 ELF 装载、参数准备与资源清理入口。
 */
/* 由工程 src/teaching.h 引入，组织普通教学程序的装载与回收。 */
#ifndef OSLAB_TEACHING_KERNEL_C_H
#define OSLAB_TEACHING_KERNEL_C_H
#include <oslab/framework.h>
#include <oslab/lab_api.h>

/**
 * @brief 扫描以 NUL 结尾的字符串，供构造参数的长度字段。
 * @param text 待计算字节长度的 NUL 结尾字符串。
 * @return 终止符之前的字节数。
 */
static inline size_t teaching_length(const char *text) {
    /* n：当前累计的字符串字节数。 */
    size_t n = 0;
    /* 从头数到首个 NUL，终止字节本身不计入 argv 长度。 */
    while (text[n]) ++n;
    return n;
}

/**
 * @brief 同步比较两个 NUL 结尾的模式名。
 * @param a 待逐字节比较的 NUL 结尾字符串。
 * @param b 待逐字节比较的 NUL 结尾字符串。
 * @return 两个名字完全相等为 1，否则为 0。
 */
static inline int teaching_equal(const char *a, const char *b) {
    /* 两个游标只在左侧未到 NUL 且字符相等时一起前进。 */
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

/* 只复制原始输入并调用学生已实现的正常任务API。
 * ELF临时副本只借用至create返回，参数同样在create_args返回前复制。 */
/**
 * @brief 按课程输入名取出完整 ELF，构造最多四项参数并创建教学任务；创建返回后释放 ELF 临时副本。
 * @param name 课程输入目录中 NUL 结尾的 ELF 名称。
 * @param argc 参数数组中的元素数。
 * @param argv NUL 结尾字符串的指针数组，至少含 argc 项。
 * @param task 输出成功创建的教学任务 ID。
 * @return 成功返回 0；失败返回负错误码。
 */
static inline int32_t teaching_create(const char *name, uint64_t argc,
                                     const char *const *argv, uint64_t *task) {
    /* bytes：课程输入目录给出的 ELF 字节数。 */
    size_t bytes = 0;
    /* i 是课程输入目录或当前结果数组的序号。 */
    /* i：当前匹配的目录序号或需要转换的参数序号。 */
    for (size_t i = 0; i < oslab_course_input_count(); ++i) {
        /* 按完整名字匹配实际课程输入，读取其真实 ELF 长度。 */
        if (teaching_equal(oslab_course_input_name(i), name)) {
            bytes = oslab_course_input_size(i);
            break;
        }
    }
    /* 空文件不能装载；本教学入口的栈上描述符只能容纳四项参数。 */
    if (bytes == 0 || argc > 4) return -22;
    /* elf：从固定堆取得的临时可写 ELF 副本。 */
    uint8_t *elf = oslab_heap_alloc(bytes, 16);
    /* 固定内核堆无法容纳临时副本时返回 ENOMEM。 */
    if (elf == NULL) return -12;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int32_t rc = -22;
    /* 只有完整复制了全部 ELF 字节，才允许把副本交给创建接口。 */
    if (oslab_course_input_copy(name, elf, bytes) == (int64_t)bytes) {
        /* 零参数使用无参数入口；非零参数先构造长度明确的描述符。 */
        if (argc == 0) rc = oslab_task_create(elf, bytes, task);
        /* 非零参数需要显式构造每项的地址与字节长度。 */
        else {
            /* args：指向 argv 字符串的固定四槽参数描述符。 */
            struct oslab_argument args[4];
            /* 为每个 argv 字符串记录原始字节起点与不含终止符的长度。 */
            /* i：当前匹配的目录序号或需要转换的参数序号。 */
            for (uint64_t i = 0; i < argc; ++i) {
                args[i].bytes = (const uint8_t *)argv[i];
                args[i].length = teaching_length(argv[i]);
            }
            rc = oslab_task_create_args(elf, bytes, argc, args, task);
        }
    }
    oslab_heap_free(elf);
    return rc;
}

/* 十进制字符串最多20位和一个NUL；不预测、截断或手写队列ID。 */
/**
 * @brief 将无符号队列 ID 转成可作为 argv 的十进制字符串，保留终止 NUL。
 * @param value 待转成十进制的完整无符号 ID。
 * @param out 至少 21 字节的输出区，容纳最多 20 位十进制数加 NUL。
 */
static inline void teaching_decimal(uint64_t value, char out[21]) {
    /* reverse：暂存低位在前的十进制数字，uint64 最多 20 位。 */
    char reverse[20];
    /* n：已经暂存的十进制数位个数。 */
    size_t n = 0;
    /* 用 do/while 至少取一次余数，因此零也会转换成一个十进制数字。 */
    do { reverse[n++] = (char)('0' + value % 10); value /= 10; } while (value);
    /* i 按输出位次前进，从 reverse 末端向前复制，恢复十进制正常次序。 */
    /* i：写回正序十进制字符的下标。 */
    for (size_t i = 0; i < n; ++i) out[i] = reverse[n - i - 1];
    out[n] = '\0';
}
/**
 * @brief 在没有其他活动任务时，用内核的任务、调度和队列接口运行一次教学程序并回收资源。
 * @param mode 以 NUL 结尾的模式名，可选 hello、heap、files、files-rw、install-play、
 *             yield、timer、sleep、mq-fifo 或 mq。
 * @return 完成运行和收尾返回 0。创建、调度、任务终止或队列清理失败时返回错误码。
 */
static inline int32_t teaching_run(const char *mode) {
    /* tasks：已建立的至多两项任务或队列 ID，供运行与收尾。 */
    /* queues：已建立的至多两项任务或队列 ID，供运行与收尾。 */
    uint64_t tasks[2] = {0, 0}, queues[2] = {0, 0};
    /* task_count：已成功取得的相应资源数量。 */
    /* queue_count：已成功取得的相应资源数量。 */
    unsigned task_count = 0, queue_count = 0;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int32_t rc = 0;
    /* hello 记录此次是否只运行无参问候程序；回收阶段也用它选择对应的结果输出。 */
    const int hello = teaching_equal(mode, "hello");
    if (hello) {
        /* 公开输入中读取 C 版 ELF；argc=0 时无须提供 argv 数组。 */
        rc = teaching_create("teaching/hello-c.elf", 0, NULL, &tasks[0]);
        /* 创建成功才登记一个待回收 ID；失败时跳过调度和 join。 */
        if (rc == 0) {
            task_count = 1;
            rc = oslab_task_run();
        }
    } else if (teaching_equal(mode, "heap") || teaching_equal(mode, "files") ||
        teaching_equal(mode, "install-play")) {
        /* name：课程输入目录中的 ELF 名称。 */
        const char *name = "teaching/services.elf";
        /* 文件查看体验使用 files 程序。 */
        if (teaching_equal(mode, "files")) name = "teaching/files.elf";
        /* 安装体验使用专门的安装程序并更新可写 MiniFS。 */
        if (teaching_equal(mode, "install-play")) name = "teaching/install-play.elf";
        rc = teaching_create(name, 0, NULL, &tasks[0]);
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) task_count = 1;
    /* 读写体验为 files 程序提供 readback 参数。 */
    } else if (teaching_equal(mode, "files-rw")) {
        /* args：提供给当前体验程序的参数序列。 */
        const char *args[] = {"files", "readback"};
        rc = teaching_create("teaching/files.elf", 2, args, &tasks[0]);
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) task_count = 1;
    /* 单任务 FIFO 体验通过 mq-fifo 参数选择服务程序的路径。 */
    } else if (teaching_equal(mode, "mq-fifo")) {
        /* args：提供给当前体验程序的参数序列。 */
        const char *args[] = {"services", "mq-fifo"};
        rc = teaching_create("teaching/services.elf", 2, args, &tasks[0]);
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) task_count = 1;
    /* 双任务收发体验需要请求、响应两条队列并安排接收者先执行。 */
    } else if (teaching_equal(mode, "mq")) {
        /* i 遍历本模式需要建立或收尾的资源，失败后只处理已取得的对象。 */
        /* i：当前创建或回收的资源下标。 */
        for (unsigned i = 0; i < 2 && rc == 0; ++i) {
            rc = oslab_mq_create(0, &queues[i]);
            /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
            if (rc == 0) ++queue_count;
        }
        /* request：能容纳 20 位十进制 ID 加结尾 NUL 的请求/回复队列名字缓冲区。 */
        /* reply：能容纳 20 位十进制 ID 加结尾 NUL 的请求/回复队列名字缓冲区。 */
        char request[21], reply[21];
        teaching_decimal(queues[0], request);
        teaching_decimal(queues[1], reply);
        /* args：提供给当前体验程序的参数序列。 */
        const char *args[] = {"services", "mq-recv", request, reply};
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) rc = teaching_create("teaching/services.elf", 4, args, &tasks[0]);
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        /* 创建成功才登记一个待回收 ID；失败时跳过调度和 join。 */
        if (rc == 0) {
            task_count = 1;
            /* 发送者尚未创建：接收者先运行，空队列recv会阻塞。 */
            rc = oslab_task_run_once();
        }
        args[1] = "mq-send";
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) rc = teaching_create("teaching/services.elf", 4, args, &tasks[1]);
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) task_count = 2;
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) rc = oslab_task_run();
    /* 调度体验使用 A、B 两个可区分的任务观察主动让出、时间片和睡眠。 */
    } else if (teaching_equal(mode, "yield") || teaching_equal(mode, "timer") ||
               teaching_equal(mode, "sleep")) {
        /* a：两个参与调度体验的用户程序参数，最后一项标出 A 或 B。 */
        const char *a[] = {"services", mode, "A"};
        /* b：两个参与调度体验的用户程序参数，最后一项标出 A 或 B。 */
        /* 睡眠体验让 B 选择计时路径，使 A 阻塞期间仍有可运行工作。 */
        const char *b[] = {"services", teaching_equal(mode, "sleep") ? "timer" : mode, "B"};
        rc = teaching_create("teaching/services.elf", 3, a, &tasks[0]);
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        /* 创建成功才登记一个待回收 ID；失败时跳过调度和 join。 */
        if (rc == 0) {
            task_count = 1;
            rc = teaching_create("teaching/services.elf", 3, b, &tasks[1]);
        }
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) task_count = 2;
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) rc = oslab_task_run_once();
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) rc = oslab_task_run();
    /* 未识别的体验模式报告 EINVAL。 */
    } else rc = -22;
    /* 设置失败时先删已创建的S队列，让可能等待的接收者返回EIDRM。 */
    /* 操作失败时保存错误，后续按已创建数量清理。 */
    if (rc != 0) {
        /* i 遍历本模式需要建立或收尾的资源，失败后只处理已取得的对象。 */
        /* i：当前创建或回收的资源下标。 */
        for (unsigned i = 0; i < queue_count; ++i) (void)oslab_mq_destroy(0, queues[i]);
        queue_count = 0;
    }
    /* i 遍历本模式需要建立或收尾的资源，失败后只处理已取得的对象。 */
    /* i：当前创建或回收的资源下标。 */
    for (unsigned i = 0; i < task_count; ++i) {
        /* status：从 join 读取的用户退出状态和原因。 */
        int32_t status = 0;
        /* reason：从 join 读取的用户退出状态和原因。 */
        uint32_t reason = 0;
        /* joined：回收任务或删除队列的实际结果，保留更早发生的首个错误。 */
        int32_t joined = oslab_task_join(tasks[i], &status, &reason);
        /* Hello 展示 join、终止原因和退出状态，其他体验沿用通用的收尾输出。 */
        if (hello) oslab_printf("教学Hello：join=%d reason=%u status=%d\n", joined, reason, status);
        else oslab_printf("[普通体验] join rc=%d status=%d reason=%u\n", joined, status, reason);
        /* 1 表示正常 exit。仅当前面步骤成功，才用回收或用户退出错误作最终结果。 */
        if (rc == 0 && (joined != 0 || status != 0 || reason != 1)) rc = -1;
    }
    /* i 遍历本模式需要建立或收尾的资源，失败后只处理已取得的对象。 */
    /* i：当前创建或回收的资源下标。 */
    for (unsigned i = 0; i < queue_count; ++i) {
        /* removed：回收任务或删除队列的实际结果，保留更早发生的首个错误。 */
        int32_t removed = oslab_mq_destroy(0, queues[i]);
        /* 前一步成功才继续；任务数、队列数仅在对应资源确实取得时增加。 */
        if (rc == 0) rc = removed;
    }
    return rc;
}
#endif
