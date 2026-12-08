/** @file
 * @brief MiniFS 的每个文件都占一个固定的数据槽。删除 notes 只清空目录项的前 56 字节。
 * 别人再来创建文件，仍然要靠最后 8 字节找到这块空间。
 */

#include "services.h"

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

static void put32(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; i++)
        p[i] = (uint8_t)(n >> (8 * i));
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

/** @brief 先把文件名读进内核，再按 a7 决定如何使用 a2 和 a3。 */
int64_t minifs_syscall(struct trap_frame *f) {
    Space *space = task_current_space();
    if (!space)
        return -OSLAB_EFAULT;
    if (!root.image)
        return -OSLAB_ENOENT;
    size_t n = f->x[11];
    if (!n)
        return -OSLAB_EINVAL;
    if (n > NAME)
        return -OSLAB_ENAMETOOLONG;
    uint8_t name[NAME];
    int rc = user_copy_in(space, name, f->x[10], n);
    if (rc)
        return rc;
    size_t i = 0;
    rc = find(name, n, &i);
    if (f->x[17] == OSLAB_SYS_FILE_CREATE) {
        if (!rc)
            return -OSLAB_EEXIST;
        if (rc != -OSLAB_ENOENT)
            return rc;
        /* 大文件也有自己的槽。即使空着，也只能挑容量与头中 slot_size 相同的槽。 */
        for (i = 0; i < root.count; i++)
            if (entry(i)[0] == OSLAB_MINIFS_ENTRY_STATE_FREE &&
                le32(entry(i) + SLOT_CAPACITY) == root.ordinary)
                break;
        if (i == root.count)
            return -OSLAB_ENOSPC;
        uint8_t *e = entry(i);
        e[0] = OSLAB_MINIFS_ENTRY_STATE_USED;
        e[1] = (uint8_t)n;
        memcpy(e + FILE_NAME, name, n);
        return 0;
    }
    if (rc)
        return rc;
    uint8_t *e = entry(i);
    uint8_t *contents = root.image + le32(e + SLOT_OFFSET);
    size_t length = le32(e + FILE_LENGTH), extent = f->x[13];
    switch (f->x[17]) {
    case OSLAB_SYS_FILE_DELETE:
        /* 保留槽的位置和容量。重新创建同名文件时，初始长度是 0。 */
        memset(e, 0, SLOT_OFFSET);
        return 0;
    case OSLAB_SYS_FILE_READ:
        if (extent < length)
            return -OSLAB_EMSGSIZE;
        rc = user_copy_out(space, f->x[12], contents, length);
        return rc ? rc : (int64_t)length;
    case OSLAB_SYS_FILE_WRITE:
        if (extent > le32(e + SLOT_CAPACITY))
            return -OSLAB_EFBIG;
        /* 如果后一页不能读，文件的前半段也要保持原样。先检查全部源页，再动手复制。 */
        rc = user_validate(space, f->x[12], extent, false);
        if (rc)
            return rc;
        if (user_copy_in(space, contents, f->x[12], extent))
            kernel_fail("写文件时源页面的映射发生了变化");
        /* 复制完毕才改长度。短文件覆盖长文件时，从此只能读到新的末尾。 */
        put32(e + FILE_LENGTH, (uint32_t)extent);
        return 0;
    default:
        return -OSLAB_ENOSYS;
    }
}

extern uint8_t __ramdisk_start[], __ramdisk_used_end[];

/** @brief 只挂载实际装入的字节。链接脚本在镜像后面预留的空白不能算进来。 */
void services_mount_course(void) {
    if (oslab_minifs_mount(__ramdisk_start, (size_t)(__ramdisk_used_end - __ramdisk_start)))
        kernel_fail("无法挂载课程提供的 MiniFS 镜像");
}
