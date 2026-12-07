/** @file
 * @brief 先在内核里算出指针表。用户栈就绪后，按表中每项的地址填入相应字符串。
 */
#ifndef REFERENCE_ARGV_STACK_H
#define REFERENCE_ARGV_STACK_H
#include "memory.h"

struct initial_stack {
    uint64_t sp;
    uint64_t words[OSLAB_USER_ARGC_MAX + 3];  /**< argc、各个指针、argv 和 envp 的两个结束标志。 */
};

bool valid_argument(const uint8_t *s, size_t n);
bool stack_layout(struct initial_stack *frame, size_t argc, const struct oslab_argument *args);
int stack_write(Space *space, const struct initial_stack *frame, const struct oslab_argument *args);
#endif
