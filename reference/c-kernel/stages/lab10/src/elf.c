/** @file
 * @brief 用同一张段表做两件事。parse 核对文件并填表，load_segment 按表中的范围逐页装入。
 */
#include "task.h"
#include "argv_stack.h"

enum { ELF_HEADER = 64, PROGRAM_HEADER = 56, MAX_HEADERS = 16 };
enum { PT_NULL = 0, PT_LOAD = 1, PT_PHDR = 6, PT_GNU_STACK = 0x6474e551 };
enum { ELF_R = 4, ELF_RX = 5, ELF_RW = 6 };

struct segment {
    uint64_t offset, filesz;  /**< 从文件的哪里开始读，读多少字节。 */
    uint64_t va, page_end;    /**< 映射的半开区间。末端已向上取整到页边界。 */
    uint32_t flags;
};

struct image {
    uint64_t entry;
    size_t count;
    struct segment loads[MAX_HEADERS];
};

/* ELF 使用小端序。文件可能从任意字节开始，不直接解引用 uint64_t 指针。 */
static uint16_t u16(const uint8_t *p) {
    return p[0] | (uint16_t)p[1] << 8;
}

static uint32_t u32(const uint8_t *p) {
    return u16(p) | (uint32_t)u16(p + 2) << 16;
}

static uint64_t u64(const uint8_t *p) {
    return u32(p) | (uint64_t)u32(p + 4) << 32;
}

static bool add_ok(uint64_t a, uint64_t b, uint64_t *out) {
    *out = a + b;
    return *out >= a;
}

/* 调用者已经确认这一项的 56 字节都在文件里。 */
static bool read_segment(const uint8_t *p, size_t size, struct segment *s) {
    s->flags = u32(p + 4);
    s->offset = u64(p + 8);
    s->va = u64(p + 16);
    s->filesz = u64(p + 32);
    uint64_t memsz = u64(p + 40), align = u64(p + 48);

    /* 文件可以不提供数据，例如整个段都是 BSS。内存里的段不能是空的。 */
    uint64_t file_end, end;
    if (s->filesz > memsz || memsz == 0 || !add_ok(s->offset, s->filesz, &file_end) ||
        file_end > size || !add_ok(s->va, memsz, &end))
        return false;
    if (s->va < USER_LOW || end > USER_GUARD || s->va % PAGE_BYTES)
        return false;
    if (align > 1 && ((align & (align - 1)) || s->va % align != s->offset % align))
        return false;
    if (s->flags != ELF_R && s->flags != ELF_RX && s->flags != ELF_RW)
        return false;

    /* 上面已经检查过栈下的保护页。向上取整后还要避开两张 S 态设备页。 */
    s->page_end = (end + PAGE_BYTES - 1) & ~(PAGE_BYTES - 1);
    if ((s->va <= OSLAB_RTC_BASE && OSLAB_RTC_BASE < s->page_end) ||
        (s->va <= OSLAB_UART0_BASE && OSLAB_UART0_BASE < s->page_end))
        return false;
    return true;
}

/** @brief 一张页也不分配。读完程序头和入口，才能确定这个文件可装载。 */
static bool parse(const uint8_t *file, size_t size, struct image *image) {
    static const uint8_t magic[] = {0x7f, 'E', 'L', 'F', 2, 1, 1};
    if (!file || size < ELF_HEADER || memcmp(file, magic, sizeof magic) != 0)
        return false;

    /* ET_EXEC、RISC-V、版本 1。对照规范中的文件头，核对两种表项的字节数。 */
    if (u16(file + 16) != 2 || u16(file + 18) != 243 || u32(file + 20) != 1 ||
        u16(file + 52) != ELF_HEADER || u16(file + 54) != PROGRAM_HEADER)
        return false;
    image->entry = u64(file + 24);
    image->count = 0;
    uint64_t phoff = u64(file + 32), phnum = u16(file + 56), phend;
    if (!phnum || phnum > MAX_HEADERS || phoff < ELF_HEADER ||
        !add_ok(phoff, phnum * PROGRAM_HEADER, &phend) || phend > size)
        return false;

    bool entry_in_code = false;
    for (size_t i = 0; i < phnum; ++i) {
        const uint8_t *p = file + phoff + i * PROGRAM_HEADER;
        uint32_t type = u32(p);
        if (type == PT_NULL || type == PT_PHDR || type == PT_GNU_STACK)
            continue;
        struct segment *s = &image->loads[image->count];
        if (type != PT_LOAD || !read_segment(p, size, s))
            return false;

        /* 各段非空，按地址递增。只需跟前一个段比较，两段不能共用一张页。 */
        if (image->count && image->loads[image->count - 1].page_end > s->va)
            return false;
        ++image->count;

        /* 指令必须来自文件。补零区虽然也在 RX 页上，却不能当作入口。 */
        if (s->flags == ELF_RX && image->entry >= s->va && image->entry - s->va < s->filesz)
            entry_in_code = true;
    }
    return entry_in_code && image->entry % 2 == 0;
}

/** @brief 每次从文件里取至多一页。space_new_page 已经把这张页的其余部分清零。 */
static int load_segment(Space *space, const uint8_t *file, const struct segment *s) {
    uint64_t flags = OSLAB_MEM_USER | OSLAB_MEM_READ;
    if (s->flags == ELF_RX)
        flags |= OSLAB_MEM_EXEC;
    if (s->flags == ELF_RW)
        flags |= OSLAB_MEM_WRITE;

    for (uint64_t va = s->va; va < s->page_end; va += PAGE_BYTES) {
        size_t within = va - s->va;
        size_t n = within < s->filesz ? s->filesz - within : 0;
        if (n > PAGE_BYTES)
            n = PAGE_BYTES;
        const void *source = n ? file + s->offset + within : NULL;
        int rc = space_new_page(space, va, flags, source, n);
        if (rc)
            return rc;
    }
    return 0;
}

int elf_load(const uint8_t *file, size_t size, size_t argc, const struct oslab_argument *args,
             struct loaded_program *out) {
    struct image image;
    if (!parse(file, size, &image))
        return -OSLAB_ENOEXEC;
    struct initial_stack frame;
    if (!stack_layout(&frame, argc, args))
        return -OSLAB_EINVAL;

    Space *space;
    int rc = space_new(true, &space);
    if (rc)
        return rc;
    for (size_t i = 0; i < image.count && !rc; ++i)
        rc = load_segment(space, file, &image.loads[i]);
    if (!rc)
        rc = oslab_space_map_zeroed_range(space, USER_STACK_LOW, OSLAB_USER_STACK_SIZE / PAGE_BYTES,
                                          OSLAB_MEM_USER | OSLAB_MEM_READ | OSLAB_MEM_WRITE);
    if (!rc)
        rc = stack_write(space, &frame, args);
    if (!rc)
        rc = oslab_space_brk_init(space, image.loads[image.count - 1].page_end);

    /* 失败时私有页表记着已经接好的每一页。任务还没得到指向它的句柄。 */
    if (rc) {
        if (space_destroy(space))
            kernel_fail("无法回收装到一半的程序");
        return rc;
    }
    *out = (struct loaded_program){space, image.entry, frame.sp, argc};
    return 0;
}
