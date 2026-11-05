/** @file
 * @brief 验证并挂载 MiniFS v2 镜像，在有界预留槽内完成整文件操作。
 */
/* MiniFS仅管理预分配槽。校验全部几何后才换根；修改文件时最后发布长度。 */
#include "services.h"
/** @brief MiniFS v2 的头部占 64 字节，目录表紧随其后。 */
#define HEADER 64u
/** @brief MiniFS v2 的定长目录项占 64 字节，按槽号可直接计算偏移。 */
#define ENTRY 64u
/** @brief 名字节区从目录项偏移 8 到 55（含），共 48 字节。 */
#define NAME 48u
/** @brief MiniFS 数据槽以 4096 字节为对齐和容量单位。 */
#define ALIGN 4096u
/** @brief 完整验证后发布的挂载视图，描述底层镜像及其槽几何。 */
struct filesystem {
    uint8_t *image; /**< 镜像首字节指针，目录和文件数据均相对此位置寻址。 */
    size_t count, /**< 镜像声明并通过边界校验的目录槽数量。 */
        ordinary; /**< 创建普通文件可使用的数据槽容量，单位为字节。 */
};
/** @brief 当前已挂载文件系统，没有镜像时 image 为空。 */
static struct filesystem root;
/**
 * @brief 从两个连续字节按小端顺序拼出无符号数，允许输入地址未对齐。
 * @param p 指向待解码或编码的原始字节。
 * @return 解码后的 16 位值。
 */
static uint16_t le16(const uint8_t *p) {
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}
/**
 * @brief 按小端顺序读出四字节字段，避免直接解引用未对齐指针。
 * @param p 指向待解码或编码的原始字节。
 * @return 解码后的 32 位值。
 */
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
/**
 * @brief 组合低、高两个小端双字得到文件格式中的 64 位字段。
 * @param p 指向待解码或编码的原始字节。
 * @return 解码后的 64 位值。
 */
static uint64_t le64(const uint8_t *p) {
    return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32;
}
/**
 * @brief 将 32 位整数按低字节在前的顺序写回镜像字段。
 * @param p 指向待解码或编码的原始字节。
 * @param n 要按小端写回的 32 位整数。
 */
static void put32(uint8_t *p, uint32_t n) {
    /* i 从低到高选择 32 位值的四个字节，右移 8*i 后截取低八位。 */
    /* i：编码 32 位值时的字节序号。 */
    for (unsigned i = 0; i < 4; i++)
        p[i] = (uint8_t)(n >> (8 * i));
}
/**
 * @brief 遍历保留区或填充区，检查每个字节是否为零。
 * @param p 指向待解码或编码的原始字节。
 * @param n 输入字节区间的有效长度。
 * @return 区间全部为零时为 true。
 */
static bool zero(const uint8_t *p, size_t n) {
    /* i 逐项检查当前字节区或目录集合，达到上界即遍历完毕。 */
    /* i：正在检查的保留字节或文件名字节下标。 */
    for (size_t i = 0; i < n; i++)
        /* 出现非零字节时，预留区或填充区的规范已被违反。 */
        if (p[i])
            return false;
    return true;
}
/**
 * @brief 按照 MiniFS 文件名规则检查 ASCII 字母或十进制数字。
 * @param c 要与 ASCII 字符区间比较的原始字节。
 * @return 字符落在允许集合时为 true。
 */
static bool alnum(uint8_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}
/**
 * @brief 检查名称长度、首字符及其余字符的允许集合。
 * @param name 待精确匹配的文件名字节。
 * @param n 输入字节区间的有效长度。
 * @return 符合 MiniFS 文件名格式时为 true。
 */
static bool valid_name(const uint8_t *name, size_t n) {
    /* 名字须为 1～48 字节，首字节必须为 ASCII 字母或数字。 */
    if (!n || n > NAME || !alnum(name[0]))
        return false;
    /* 首字节单独检查，其余字节允许的字符集合稍宽。 */
    /* i：正在检查的保留字节或文件名字节下标。 */
    for (size_t i = 1; i < n; i++)
        /* 后续字符仅额外允许点、下划线和连字符，以便按名字节精确比较。 */
        if (!alnum(name[i]) && name[i] != '.' && name[i] != '_' && name[i] != '-')
            return false;
    return true;
}
/**
 * @brief 用镜像头长度和固定目录项长度计算第 i 个槽的位置。
 * @param i 固定表中目标槽的零基索引。
 * @return 指向镜像内原始 64 字节目录项的指针。
 */
static uint8_t *entry(size_t i) {
    return root.image + HEADER + i * ENTRY;
}
/* 不把生产镜像的11项写死：测试和运行时镜像使用同一格式与算法。 */
/* 验证头、目录几何、名称唯一性与各数据槽边界，全部通过后提交新根。 */
int32_t oslab_minifs_mount(void *image, uint64_t bytes) {
    /* p：镜像首字节指针，目录和文件数据均相对此位置寻址。 */
    uint8_t *p = image;
    /* magic：公开 MiniFS 格式的八字节签名。 */
    static const uint8_t magic[8] = OSLAB_MINIFS_MAGIC_INITIALIZER;
    /* 固定头部包含 8 字节魔数、版本 2、头/槽/名称尺寸、目录偏移以及须清零的保留区。 */
    if (!p || bytes < HEADER || memcmp(p, magic, 8) || le16(p + 8) != 2 || le16(p + 10) != HEADER ||
        le16(p + 12) != ENTRY || le16(p + 14) != NAME || le64(p + 24) != HEADER ||
        !zero(p + 48, 16))
        return -OSLAB_EINVAL;
    /* count：镜像声明并通过边界校验的目录槽数量。 */
    /* ordinary：创建普通文件可使用的数据槽容量，单位为字节。 */
    size_t count = le32(p + 16), ordinary = le32(p + 20);
    /* 普通槽容量必须为正且页对齐；目录项数乘 64 并向上对齐时也不能溢出。 */
    if (!count || ordinary < ALIGN || ordinary % ALIGN ||
        count > (SIZE_MAX - HEADER - (ALIGN - 1)) / ENTRY)
        return -OSLAB_EINVAL;
    /* table_end：目录区末尾的镜像内字节偏移。 */
    size_t table_end = HEADER + count * ENTRY,
           /* data：向上对齐到 4096 字节的数据区域起始偏移。 */
           data = (table_end + ALIGN - 1) & ~(size_t)(ALIGN - 1);
    /* 对齐后的数据区偏移与镜像总长须与头部一致，目录后的间隙须全零。 */
    if (data > bytes || le64(p + 32) != data || le64(p + 40) != bytes ||
        !zero(p + table_end, data - table_end))
        return -OSLAB_EINVAL;
    /* next：预期下个数据槽的起点，应与当前槽末界连续。 */
    uint64_t next = data;
    /* i 逐项检查当前字节区或目录集合，达到上界即遍历完毕。 */
    /* i：本次检查或查找的目录槽号。 */
    for (size_t i = 0; i < count; i++) {
        /* e：指向镜像内当前 64 字节目录项，可按格式读写各字段。 */
        uint8_t *e = p + HEADER + i * ENTRY;
        /* start：本文件槽在镜像中的固定起始字节偏移。 */
        /* capacity：本文件槽的固定容量，上界独立于文件当前长度。 */
        uint64_t start = le32(e + 56), capacity = le32(e + 60);
        /* 各槽首地址从前一个末地址连续排列，容量按页对齐且完整落在镜像内。 */
        if (start != next || capacity < ALIGN || capacity % ALIGN || capacity > bytes - start)
            return -OSLAB_EINVAL;
        next = start + capacity;
        /* 空闲槽无文件元数据，保留其起址与容量供以后创建。 */
        if (e[0] == OSLAB_MINIFS_ENTRY_STATE_FREE) {
            /* 目录项前 56 字节是可变元数据；空闲时应已清零。 */
            if (!zero(e, 56))
                return -OSLAB_EINVAL;
            continue;
        }
        /* n：目录文件名的有效字节数。 */
        size_t n = e[1];
        /* 活动项须使用正确状态，内容长度不超过槽容量，名称及其尾部填充都须合法。 */
        if (e[0] != OSLAB_MINIFS_ENTRY_STATE_USED || !zero(e + 2, 2) || le32(e + 4) > capacity ||
            !valid_name(e + 8, n) || !zero(e + 8 + n, NAME - n))
            return -OSLAB_EINVAL;
        /* 只检查更早的目录项，每对文件名只比较一次。 */
        /* j：在当前槽之前参与重名检查的目录槽号。 */
        for (size_t j = 0; j < i; j++) {
            /* prior：指向较早的已检查目录项。 */
            uint8_t *prior = p + HEADER + j * ENTRY;
            /* 相同字节长度及相同内容代表同名文件，拒绝存在歧义的整份镜像。 */
            if (prior[0] == OSLAB_MINIFS_ENTRY_STATE_USED && prior[1] == n &&
                !memcmp(prior + 8, e + 8, n))
                return -OSLAB_EINVAL;
        }
    }
    /* 最后一个槽应恰好结束于镜像末尾，防止隐含空洞或未描述数据。 */
    if (next != bytes)
        return -OSLAB_EINVAL;
    root = (struct filesystem){p, count, ordinary};
    return 0;
}
/* 清空挂载描述符，镜像字节仍由提供者持有。 */
int32_t oslab_minifs_unmount(void) {
    root = (struct filesystem){0};
    return 0;
}
/**
 * @brief 按完整名字节和长度查找已使用的目录项，成功后给出槽号。
 * @param name 待精确匹配的文件名字节。
 * @param n 输入字节区间的有效长度。
 * @param out 输出命中文件的目录槽号。
 * @return 成功返回 0；失败返回负错误码。
 */
static int find(const uint8_t *name, size_t n, size_t *out) {
    /* 名称先过统一格式检查，错误不能混同于文件不存在。 */
    if (!valid_name(name, n))
        return -OSLAB_EINVAL;
    /* i 逐项检查当前字节区或目录集合，达到上界即遍历完毕。 */
    /* i：本次检查或查找的目录槽号。 */
    for (size_t i = 0; i < root.count; i++) {
        /* e：指向镜像内当前 64 字节目录项，可按格式读写各字段。 */
        uint8_t *e = entry(i);
        /* 同时核对活动状态、名字节数及内容才算一次精确命中。 */
        if (e[0] == OSLAB_MINIFS_ENTRY_STATE_USED && e[1] == n && !memcmp(e + 8, name, n)) {
            *out = i;
            return 0;
        }
    }
    return -OSLAB_ENOENT;
}
/* 借出挂载镜像内的文件只读视图，同时写出实际内容长度。 */
int32_t oslab_minifs_lookup(const uint8_t *name, uint64_t n, const uint8_t **out, uint64_t *bytes) {
    /* 视图需同时写回地址和长度，两个输出位置必须齐备。 */
    if (!out || !bytes)
        return -OSLAB_EINVAL;
    *out = NULL;
    *bytes = 0;
    /* 空指针、空名称或超出槽内 48 字节都不能用于查找。 */
    if (!name || !n || n > NAME)
        return -OSLAB_EINVAL;
    /* 没有挂载镜像时无法查找或修改文件。 */
    if (!root.image)
        return -OSLAB_ENOENT;
    /* i：本次检查或查找的目录槽号。 */
    size_t i;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = find(name, n, &i);
    /* 文件操作遇到前一步错误时保留其错误码。 */
    if (rc)
        return rc;
    /* e：指向镜像内当前 64 字节目录项，可按格式读写各字段。 */
    uint8_t *e = entry(i);
    *out = root.image + le32(e + 56);
    *bytes = le32(e + 4);
    return 0;
}
/* 实现按名创建、删除、整文件读写，使用用户复制接口验证跨地址空间传输。 */
int64_t minifs_syscall(struct trap_frame *f) {
    /* space：文件系统调用者所属的用户地址空间。 */
    Space *space = task_current_space();
    /* 用户缓冲区必须属于一个有效的当前空间。 */
    if (!space)
        return -OSLAB_EFAULT;
    /* 没有挂载镜像时无法查找或修改文件。 */
    if (!root.image)
        return -OSLAB_ENOENT;
    /* n：目录文件名的有效字节数。 */
    size_t n = f->x[11];
    /* 零长度不能表示一个有效的 MiniFS 名。 */
    if (!n)
        return -OSLAB_EINVAL;
    /* 页内暂存区只容纳 NAME 个名字节；过长请求返回 ENAMETOOLONG。 */
    if (n > NAME)
        return -OSLAB_ENAMETOOLONG;
    /* name：暂存在内核中的准确名字节。 */
    uint8_t name[NAME];
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_copy_in(space, name, f->x[10], n);
    /* 文件操作遇到前一步错误时保留其错误码。 */
    if (rc)
        return rc;
    /* i：本次检查或查找的目录槽号。 */
    size_t i = 0;
    rc = find(name, n, &i);
    /* 创建需要找空槽；其余服务必须先查到已有文件。 */
    if (f->x[17] == OSLAB_SYS_FILE_CREATE) {
        /* 若名称已经存在，不得覆盖原文件。 */
        if (!rc)
            return -OSLAB_EEXIST;
        /* 仅 ENOENT 表示可以创建；非法名称等错误应返回给用户。 */
        if (rc != -OSLAB_ENOENT)
            return rc;
        /* 依次寻找实际容量等于普通槽容量的一个空槽。 */
        for (i = 0; i < root.count; i++)
            /* 空闲大槽也可能保留给专门文件，此处只允许普通容量。 */
            if (entry(i)[0] == 0 && le32(entry(i) + 60) == root.ordinary)
                break;
        /* 已遍历完整目录仍无空闲普通槽，返回 ENOSPC。 */
        if (i == root.count)
            return -OSLAB_ENOSPC;
        /* e：指向镜像内当前 64 字节目录项，可按格式读写各字段。 */
        uint8_t *e = entry(i);
        e[0] = 1;
        e[1] = (uint8_t)n;
        memcpy(e + 8, name, n);
        return 0;
    }
    /* 文件操作遇到前一步错误时保留其错误码。 */
    if (rc)
        return rc;
    /* e：指向镜像内当前 64 字节目录项，可按格式读写各字段。 */
    uint8_t *e = entry(i);
    /* contents：由槽中起始偏移换算的实际内容指针。 */
    /* 目录项偏移 56 存数据起点、60 存容量；偏移 4 的当前长度决定对用户可见的内容。 */
    uint8_t *contents = root.image + le32(e + 56);
    /* length：此文件当前有效内容的字节数。 */
    /* extent：本次用户缓冲区可接收或提供的字节数。 */
    size_t length = le32(e + 4), extent = f->x[13];
    /* 从陷阱帧 a7 选取文件操作，a0～a3 承载名称与传输区间。 */
    switch (f->x[17]) {
    /* 课程系统调用：删除文件。 */
    case OSLAB_SYS_FILE_DELETE:
        memset(e, 0, 56);
        return 0;
    /* 课程系统调用：按名读取完整文件。 */
    case OSLAB_SYS_FILE_READ:
        /* 接收区放不下完整文件时，在复制前返回 EMSGSIZE。 */
        if (extent < length)
            return -OSLAB_EMSGSIZE;
        rc = user_copy_out(space, f->x[12], contents, length);
        /* 只有复制完全成功才报告文件实际字节数。 */
        return rc ? rc : (int64_t)length;
    /* 课程系统调用：用给定内容改写文件。 */
    case OSLAB_SYS_FILE_WRITE:
        /* 请求写入超过此槽固有容量，返回 EFBIG 并保持原内容。 */
        if (extent > le32(e + 60))
            return -OSLAB_EFBIG;
        /* 整源区间验证成功后复制不能失败，否则不能保证整文件写的原子性。 */
        rc = user_validate(space, f->x[12], extent, false);
        /* 文件操作遇到前一步错误时保留其错误码。 */
        if (rc)
            return rc;
        /* 预检后的复制仍失败表示内核内部映射发生意外变化。 */
        if (user_copy_in(space, contents, f->x[12], extent))
            kernel_fail("MiniFS已验证的源映射变化");
        put32(e + 4, (uint32_t)extent);
        return 0;
    /* 该服务未实现这个操作号，通过 ENOSYS 返回调用者。 */
    default:
        return -OSLAB_ENOSYS;
    }
}
extern uint8_t __ramdisk_start[], /**< 链接器提供的生产镜像首字节地址。 */
    __ramdisk_used_end[]; /**< 镜像实际内容后的首个地址，减去 start 才是可挂载长度。 */
/* 以链接符号标记的实际数据区挂载课程镜像，挂载失败时终止启动。 */
void services_mount_production(void) {
    /* 挂载生产镜像时以 used_end 计有效字节，挂载失败不能启动 shell。 */
    if (oslab_minifs_mount(__ramdisk_start, (size_t)(__ramdisk_used_end - __ramdisk_start)))
        kernel_fail("课程MiniFS挂载失败");
}
