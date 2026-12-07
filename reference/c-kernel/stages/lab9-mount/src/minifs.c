/** @file
 * @brief 先校验整张镜像。换根时还要保证失败后能从旧镜像读到原文件。
 */

#include "kernel.h"

#define HEADER OSLAB_MINIFS_HEADER_SIZE
#define TABLE OSLAB_MINIFS_ENTRY_TABLE_OFFSET
#define ENTRY OSLAB_MINIFS_ENTRY_SIZE
#define NAME OSLAB_MINIFS_NAME_BYTES
#define ALIGN OSLAB_MINIFS_DATA_ALIGNMENT

/* 以下偏移都从一个 64 字节文件项的第 0 字节起算。 */
enum {
    FILE_LENGTH = 4,
    FILE_NAME = 8,
    SLOT_OFFSET = 56,
    SLOT_CAPACITY = 60,
};

struct filesystem {
    uint8_t *image;
    size_t count, ordinary;
};

static struct filesystem root;

/* 镜像起点可能没有对齐。按字节取数，最低地址放最低的八位。 */
static uint16_t le16(const uint8_t *p) {
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t le64(const uint8_t *p) {
    return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32;
}

static bool zero(const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (p[i])
            return false;
    return true;
}

static bool alnum(uint8_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

/** @brief 文件名按长度比较。首字节必须是字母或数字，后面还可以出现点、下划线和短横线。 */
static bool valid_name(const uint8_t *name, size_t n) {
    if (!n || n > NAME || !alnum(name[0]))
        return false;
    for (size_t i = 1; i < n; i++)
        if (!alnum(name[i]) && name[i] != '.' && name[i] != '_' && name[i] != '-')
            return false;
    return true;
}

/** @brief 第 i 项在项表里的位置。只能用于已经挂载的镜像。 */
static uint8_t *entry(size_t i) {
    return root.image + TABLE + i * ENTRY;
}

/** @brief 检查传入的整份镜像。到最后一个槽也通过检查才换根，途中出错时旧根仍然可用。 */
int32_t oslab_minifs_mount(void *image, uint64_t bytes) {
    uint8_t *p = image;
    static const uint8_t magic[8] = OSLAB_MINIFS_MAGIC_INITIALIZER;
    if (!p || bytes < HEADER || bytes > INT64_MAX || bytes > UINT64_MAX - (uintptr_t)p)
        return -OSLAB_EINVAL;
    if (memcmp(p, magic, 8) || le16(p + 8) != OSLAB_MINIFS_VERSION || le16(p + 10) != HEADER ||
        le16(p + 12) != ENTRY || le16(p + 14) != NAME || le64(p + 24) != TABLE ||
        !zero(p + 48, 16))
        return -OSLAB_EINVAL;

    /* 镜像头只告诉我们表里有多少项。表末尾到数据区之间的填充也要算进边界检查。 */
    size_t count = le32(p + 16), ordinary = le32(p + 20);
    if (!count || ordinary < ALIGN || ordinary % ALIGN ||
        count > (SIZE_MAX - TABLE - (ALIGN - 1)) / ENTRY)
        return -OSLAB_EINVAL;
    size_t table_end = TABLE + count * ENTRY,
           data = (table_end + ALIGN - 1) & ~(size_t)(ALIGN - 1);
    if (data > bytes || le64(p + 32) != data || le64(p + 40) != bytes ||
        !zero(p + table_end, data - table_end))
        return -OSLAB_EINVAL;

    /* next 是下一槽必须从哪里开始。这样从头走到尾，重叠、空洞和尾部多出的字节都能发现。 */
    uint64_t next = data;
    for (size_t i = 0; i < count; i++) {
        uint8_t *e = p + TABLE + i * ENTRY;
        uint64_t start = le32(e + SLOT_OFFSET), capacity = le32(e + SLOT_CAPACITY);
        if (start != next || capacity < ALIGN || capacity % ALIGN || capacity > bytes - start)
            return -OSLAB_EINVAL;
        next = start + capacity;
        if (e[0] == OSLAB_MINIFS_ENTRY_STATE_FREE) {
            if (!zero(e, SLOT_OFFSET))
                return -OSLAB_EINVAL;
            continue;
        }
        size_t n = e[1];
        if (e[0] != OSLAB_MINIFS_ENTRY_STATE_USED || !zero(e + 2, 2) ||
            le32(e + FILE_LENGTH) > capacity || !valid_name(e + FILE_NAME, n) ||
            !zero(e + FILE_NAME + n, NAME - n))
            return -OSLAB_EINVAL;
        /* 前面的名字都查过长度了，逐项比较就能发现重名。 */
        for (size_t j = 0; j < i; j++) {
            uint8_t *prior = p + TABLE + j * ENTRY;
            if (prior[0] == OSLAB_MINIFS_ENTRY_STATE_USED && prior[1] == n &&
                !memcmp(prior + FILE_NAME, e + FILE_NAME, n))
                return -OSLAB_EINVAL;
        }
    }
    if (next != bytes)
        return -OSLAB_EINVAL;

    /* 从这一行开始，lookup 才会看到新镜像。 */
    root = (struct filesystem){p, count, ordinary};
    return 0;
}

/** @brief 把根清空。镜像本身归调用者，不能在这里释放。 */
int32_t oslab_minifs_unmount(void) {
    root = (struct filesystem){0};
    return 0;
}

static int find(const uint8_t *name, size_t n, size_t *out) {
    if (!valid_name(name, n))
        return -OSLAB_EINVAL;
    if (!root.image)
        return -OSLAB_ENOENT;
    for (size_t i = 0; i < root.count; i++) {
        uint8_t *e = entry(i);
        if (e[0] == OSLAB_MINIFS_ENTRY_STATE_USED && e[1] == n &&
            !memcmp(e + FILE_NAME, name, n)) {
            *out = i;
            return 0;
        }
    }
    return -OSLAB_ENOENT;
}

/** @brief 返回镜像里的文件起点和实际长度。文件被修改、换根或卸载后就不能再用原指针。 */
int32_t oslab_minifs_lookup(const uint8_t *name, uint64_t n, const uint8_t **out,
                            uint64_t *bytes) {
    if (!out || !bytes)
        return -OSLAB_EINVAL;
    *out = NULL;
    *bytes = 0;
    if (!name || !n || n > NAME)
        return -OSLAB_EINVAL;
    size_t i;
    int rc = find(name, n, &i);
    if (rc)
        return rc;
    uint8_t *e = entry(i);
    *out = root.image + le32(e + SLOT_OFFSET);
    *bytes = le32(e + FILE_LENGTH);
    return 0;
}
