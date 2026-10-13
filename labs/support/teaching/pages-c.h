/* SPDX-License-Identifier: MIT */
/** @file
 * @brief 用两份独立物理页观察分配、管理映射及单页归还。
 */
/* 实验四的串口小试验。两张页都通过本章已经建立的常驻管理映射访问。 */
#ifndef OSLAB_TEACHING_PAGES_H
#define OSLAB_TEACHING_PAGES_H
#include <stdbool.h>
#include <oslab/framework.h>
#include <oslab/memory.h>

/**
 * @brief 分配两页写入不同字节，归还第一页后验证第二页仍可读取，再归还第二页。
 * @param kernel_ptr 把分配到的物理页地址转换为可访问的内核别名的回调。
 */
static inline void teaching_try_pages(void *(*kernel_ptr)(uintptr_t)) {
    /* a：两次独立申请所交付的物理页起址。 */
    /* b：两次独立申请所交付的物理页起址。 */
    uint64_t a, b;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int32_t rc = oslab_page_alloc(&a);
    /* 页操作通过 rc 报告成败，失败时输出对应页的诊断。 */
    if (rc != 0) {
        oslab_printf("第一页分配失败 rc=%d\n", rc);
        return;
    }
    rc = oslab_page_alloc(&b);
    /* 第二次申请失败或意外得到同一页时只归还第一次已取得的页。 */
    if (rc != 0 || a == b) {
        /* 页操作通过 rc 报告成败，失败时输出对应页的诊断。 */
        if (rc != 0) oslab_printf("第二页分配失败 rc=%d\n", rc);
        /* 第二次调用报告成功却给出相同物理页，说明库存发生重复分配。 */
        else oslab_printf("两次分配得到了同一张页\n");
        (void)oslab_page_free(a);
        return;
    }

    /* first：将两张物理页转换得到的内核管理映射指针。 */
    /* second：将两张物理页转换得到的内核管理映射指针。 */
    volatile uint8_t *first = kernel_ptr(a), *second = kernel_ptr(b);
    /* mapped：只有两页映射都存在才执行写入和读回。 */
    bool mapped = first && second;
    /* 两个管理映射都存在才可解引用，分别写入不同字节验证隔离。 */
    if (mapped) {
        *first = 'A';
        *second = 'B';
        oslab_printf("两页各自读回 %c %c\n", *first, *second);
    /* 缺少任一页的可访问别名时报告原因，避免直接解引用物理地址。 */
    } else {
        oslab_printf("有一张页找不到管理映射\n");
    }
    rc = oslab_page_free(a);
    // 此后只读仍归我们所有的第二张页。
    /* 第一页确已归还且第二页仍有映射时，只验证仍拥有的第二页内容。 */
    if (rc == 0 && mapped)
        oslab_printf("归还第一页后，第二页读回 %c\n", *second);
    /* 页操作通过 rc 报告成败，失败时输出对应页的诊断。 */
    if (rc != 0) oslab_printf("第一页归还失败 rc=%d\n", rc);
    rc = oslab_page_free(b);
    /* 页操作通过 rc 报告成败，失败时输出对应页的诊断。 */
    if (rc != 0) oslab_printf("第二页归还失败 rc=%d\n", rc);
}
#endif
