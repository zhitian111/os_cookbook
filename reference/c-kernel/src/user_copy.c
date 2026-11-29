/** @file
 * @brief 把用户虚拟地址翻成物理地址，再用内核的常驻映射复制。无需临时切换 satp。
 */
#include "memory.h"

/** @brief 从用户读需要 U、R，向用户写需要 U、W。两种方向都要逐页核对归属。 */
int user_validate(Space *space, uint64_t va, uint64_t length, bool to_user) {
    if (length == 0)
        return 0;
    uint64_t end;
    if (__builtin_add_overflow(va, length, &end))
        return -75;
    if (space == NULL || va < USER_LOW || end > USER_HIGH)
        return -14;
    uint64_t required = to_user ? OSLAB_MEM_WRITE : OSLAB_MEM_READ;
    for (uint64_t address = va & ~UINT64_C(4095); address < end; address += PAGE_BYTES) {
        struct oslab_mapping mapping;
        if (space_lookup(space, address, &mapping) != 0 ||
            !(mapping.permissions & OSLAB_MEM_USER) || !(mapping.permissions & required) ||
            !physical_owned(mapping.physical, user_owner(space)))
            return -14;
    }
    return 0;
}

/* 整段查完，才可以写第一页。这里一直在同一次内核调用里，中间不让出处理器。
 * 这台机器只有一个 hart，时钟处理函数也不会改变当前空间的映射。 */
static int user_copy(Space *space, uint64_t va, void *buffer, size_t length, bool to_user) {
    int rc = user_validate(space, va, length, to_user);
    if (rc != 0)
        return rc;

    size_t done = 0;
    while (done < length) {
        struct oslab_mapping mapping;
        if (space_lookup(space, va + done, &mapping) != 0)
            return -5;

        /* 从 0x20ffe 开始复制四字节，第一轮只能复制两个。下一个虚拟页要重新查表。 */
        size_t offset = mapping.physical % PAGE_BYTES;
        size_t n = PAGE_BYTES - offset;
        if (n > length - done)
            n = length - done;
        uint8_t *page = kernel_ptr(mapping.physical - offset);
        uint8_t *other = (uint8_t *)buffer + done;
        if (to_user)
            memcpy(page + offset, other, n);
        else
            memcpy(other, page + offset, n);
        done += n;
    }
    return 0;
}

int user_copy_in(Space *space, void *dst, uint64_t va, size_t length) {
    return user_copy(space, va, dst, length, false);
}

int user_copy_out(Space *space, uint64_t va, const void *src, size_t length) {
    return user_copy(space, va, (void *)src, length, true);
}

/* 对外返回复制的字节数，所以还要检查长度能否放进 int64_t。 */
static int64_t public_copy(void *handle, void *buffer, uint64_t va, uint64_t length,
                           bool to_user) {
    if (handle == NULL)
        return -22;
    if (length == 0)
        return 0;
    if (length > INT64_MAX)
        return -75;
    if (buffer == NULL)
        return -22;
    int rc = user_copy(handle, va, buffer, (size_t)length, to_user);
    return rc == 0 ? (int64_t)length : rc;
}

int64_t oslab_space_copy_in(void *handle, void *out, uint64_t va, uint64_t length) {
    return public_copy(handle, out, va, length, false);
}

int64_t oslab_space_copy_out(void *handle, uint64_t va, const void *source, uint64_t length) {
    return public_copy(handle, (void *)source, va, length, true);
}
