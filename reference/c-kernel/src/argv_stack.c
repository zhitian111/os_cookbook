/** @file
 * @brief 假定要执行 cat notes。表中第二个指针必须指向新程序栈上的 notes。
 */
#include "argv_stack.h"

/* 一个参数可以为空串。非空时检查 UTF-8，不允许字符串中间再有一个 NUL。 */
bool valid_argument(const uint8_t *s, size_t n) {
    if (n > OSLAB_USER_ARG_BYTES_MAX || (n && !s))
        return false;
    for (size_t i = 0; i < n;) {
        uint32_t c = s[i++], minimum = 0;
        unsigned more = 0;
        if (!c)
            return false;
        if (c < 128)
            continue;
        if (c >= 0xc2 && c <= 0xdf) {
            more = 1;
            c &= 31;
            minimum = 0x80;
        } else if (c >= 0xe0 && c <= 0xef) {
            more = 2;
            c &= 15;
            minimum = 0x800;
        } else if (c >= 0xf0 && c <= 0xf4) {
            more = 3;
            c &= 7;
            minimum = 0x10000;
        } else
            return false;
        if (n - i < more)
            return false;
        while (more--) {
            uint32_t b = s[i++];
            if ((b & 0xc0) != 0x80)
                return false;
            c = (c << 6) | (b & 63);
        }
        /* 排除过长编码、超出 Unicode 的值和代理码点。 */
        if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
            return false;
    }
    return true;
}

/** @brief 只暂存指针表，最长 35 个八字节。字符串留在调用者手里，等栈页准备好再复制。 */
bool stack_layout(struct initial_stack *frame, size_t argc, const struct oslab_argument *args) {
    if (argc > OSLAB_USER_ARGC_MAX || (argc && !args))
        return false;

    memset(frame, 0, sizeof(*frame));
    frame->words[0] = argc;
    uint64_t cursor = USER_STACK_TOP;
    for (size_t i = argc; i--;) {
        if (!valid_argument(args[i].bytes, args[i].length))
            return false;
        cursor -= args[i].length + 1;
        frame->words[i + 1] = cursor;
    }
    if (USER_STACK_TOP - cursor > OSLAB_USER_ARG_TOTAL_BYTES_MAX)
        return false;

    /* 最后两个空指针已清零。再把 sp 向下对齐，可能在指针表和字符串之间留出空隙。 */
    frame->sp = (cursor - (argc + 3) * sizeof(uint64_t)) & ~UINT64_C(15);
    return USER_STACK_TOP - frame->sp <= OSLAB_SPAWN_MAXIMUM_INITIAL_FRAME_BYTES;
}

/** @brief 栈刚按零页建立。每个字符串留出的最后一个字节已经是 NUL。 */
int stack_write(Space *space, const struct initial_stack *frame, const struct oslab_argument *args) {
    size_t argc = frame->words[0];
    int rc = user_copy_out(space, frame->sp, frame->words, (argc + 3) * sizeof(uint64_t));
    for (size_t i = 0; i < argc && !rc; ++i)
        rc = user_copy_out(space, frame->words[i + 1], args[i].bytes, args[i].length);
    return rc;
}
