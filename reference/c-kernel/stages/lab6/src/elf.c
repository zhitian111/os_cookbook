/** @file
 * @brief 验证 ELF64 程序头与段布局，将用户程序装入私有地址空间。
 */
/* 本阶段装载无参数程序。先校验 ELF 再申请私有页，失败时回收尚未发布的地址空间。 */
#include "task.h"
/** @brief 一个可装载段通过边界和权限检查后的内核描述符。 */
struct segment {
    uint64_t offset, /**< 段载荷在 ELF 文件中的起始字节偏移。 */
        va, /**< 段首个用户虚拟地址。 */
        filesz, /**< 需要从文件复制的字节数；内存余部以零填充。 */
        end; /**< 按页向上对齐后不包含在段映射内的末地址。 */
    uint32_t flags; /**< ELF 程序头中的 PF_R/PF_W/PF_X 原始权限。 */
};
/**
 * @brief 从两个连续字节按小端顺序拼出无符号数，允许输入地址未对齐。
 * @param p 指向待解码或编码的原始字节。
 * @return 解码后的 16 位值。
 */
static uint16_t u16(const uint8_t *p) {
    return p[0] | (uint16_t)p[1] << 8;
}
/**
 * @brief 按小端顺序读出四字节字段，避免直接解引用未对齐指针。
 * @param p 指向待解码或编码的原始字节。
 * @return 解码后的 32 位值。
 */
static uint32_t u32(const uint8_t *p) {
    return u16(p) | (uint32_t)u16(p + 2) << 16;
}
/**
 * @brief 组合低、高两个小端双字得到文件格式中的 64 位字段。
 * @param p 指向待解码或编码的原始字节。
 * @return 解码后的 64 位值。
 */
static uint64_t u64(const uint8_t *p) {
    return u32(p) | (uint64_t)u32(p + 4) << 32;
}
/**
 * @brief 计算无符号和，并用结果是否小于原加数判断回绕。
 * @param a 无符号加数。
 * @param b 第二个无符号加数。
 * @param out 输出无符号和，溢出时包含模 2^64 的结果。
 * @return true 表示加法没有溢出。
 */
static bool add_ok(uint64_t a, uint64_t b, uint64_t *out) {
    *out = a + b;
    return *out >= a;
}
/* 此阶段的启动栈不接收调用者提供的参数字符串。 */
/* 先检查 ELF64 头和各装载段，再构造私有地址空间、映射段数据和用户栈；失败释放未发布的空间。 */
int elf_load(const uint8_t *file, size_t size, uint32_t user, struct loaded_program *out) {
    /* magic：ELF 魔数加类别、数据编码、版本（2=ELF64，1=小端，1=当前版本）。 */
    /* 标识区前四字节为 0x7f 和 ASCII ELF，后三字节分别选择 ELF64、小端与版本 1。 */
    static const uint8_t magic[] = {0x7f, 'E', 'L', 'F', 2, 1, 1};
    /* loads：最多暂存 16 个程序头中可装载的段。 */
    struct segment loads[16];
    /* count：暂存表里实际装载段数。 */
    size_t count = 0;
    /* 至少要有一个完整的 64 字节 ELF64 文件头才能解码字段。 */
    if (!file || size < 64)
        return -OSLAB_ENOEXEC;
    /* 按 ELF 标识长度核对格式签名。 */
    /* i：当前扫描的字段、程序头、段或参数序号，由循环上界限定。 */
    for (size_t i = 0; i < sizeof magic; i++)
        /* 逐字节检查 ELF 标识、64 位类别、小端和版本。 */
        if (file[i] != magic[i])
            return -OSLAB_ENOEXEC;
    /* 文件须为 ET_EXEC=2、EM_RISCV=243、版本 1，ELF64 头和程序头长度分别为 64 与 56。 */
    if (u16(file + 16) != 2 || u16(file + 18) != 243 || u32(file + 20) != 1 ||
        u16(file + 52) != 64 || u16(file + 54) != 56)
        return -OSLAB_ENOEXEC;
    /* entry：来自 e_entry 的用户执行入口。 */
    /* phoff：程序头表在文件中的字节起点。 */
    /* phnum：e_phnum 给出的程序头数量。 */
    /* phend：整张程序头表不包含在内的末端偏移。 */
    /* ELF64 文件头从偏移 24、32、56 分别取入口、程序头表位置和表项数。 */
    uint64_t entry = u64(file + 24), phoff = u64(file + 32), phnum = u16(file + 56), phend;
    /* phnum 受本实现 16 项暂存表限制；程序头表要完整落在文件内，检查加法回绕。 */
    if (!phnum || phnum > 16 || phoff < 64 || !add_ok(phoff, phnum * 56, &phend) || phend > size)
        return -OSLAB_ENOEXEC;
    /* 依次读程序头，只有 PT_LOAD 需要映射。 */
    /* i：当前扫描的字段、程序头、段或参数序号，由循环上界限定。 */
    for (size_t i = 0; i < phnum; i++) {
        /* p：指向当前 56 字节 ELF64 程序头。 */
        const uint8_t *p = file + phoff + i * 56;
        /* type：p_type 原始编码，值 1 才是 PT_LOAD。 */
        uint32_t type = u32(p);
        /* 仅接受 NULL、LOAD、PHDR、GNU_STACK 这几种程序头；其他类型缺少相应装载语义。 */
        if (type != 0 && type != 1 && type != 6 && type != 0x6474e551)
            return -OSLAB_ENOEXEC;
        /* 只有 PT_LOAD（1）描述待映射的文件内容，其余允许的头跳过。 */
        if (type != 1)
            continue;
        /* s：当前候选装载段及其几何、权限。 */
        struct segment s = {
            .offset = u64(p + 8), .va = u64(p + 16), .filesz = u64(p + 32), .flags = u32(p + 4)};
        /* memsz：p_memsz 指定的段内存总字节数，包括零填充区域。 */
        /* align：p_align 指定的地址对齐约束。 */
        /* file_end：文件载荷结束后的第一个字节偏移。 */
        /* end：尚未按页取整的段内存末地址。 */
        /* ELF64 程序头的偏移 40 和 48 保存内存大小与对齐，均为八字节小端字段。 */
        uint64_t memsz = u64(p + 40), align = u64(p + 48), file_end, end;
        /* 文件载荷不能超过内存跨度，两个区间的末地址都须可表示，且文件载荷实际存在。 */
        if (s.filesz > memsz || !memsz || !add_ok(s.offset, s.filesz, &file_end) ||
            file_end > size || !add_ok(s.va, memsz, &end))
            return -OSLAB_ENOEXEC;
        /* 段不得侵入保护页；要求页对齐，额外的 p_align 应是二的幂且文件偏移与 VA 同余。 */
        if (s.va < USER_LOW || end > USER_GUARD || (s.va & 4095) ||
            (align > 1 && ((align & (align - 1)) || s.va % align != s.offset % align)))
            return -OSLAB_ENOEXEC;
        /* ELF PF_R=4、PF_X=1、PF_W=2，只装载 R、RX、RW 三种组合。 */
        if (s.flags != 4 && s.flags != 5 && s.flags != 6)
            return -OSLAB_ENOEXEC;
        s.end = (end + 4095) & ~UINT64_C(4095);
        /* 装载段必须有序且页范围互不重叠，避免后段覆盖前段的权限。 */
        if (count && (loads[count - 1].va >= s.va || loads[count - 1].end > s.va))
            return -OSLAB_ENOEXEC;
        loads[count++] = s;
    }
    /* executable：入口落在具有文件字节的 RX 段中的匹配次数。 */
    unsigned executable = 0;
    /* 遍历已通过校验的装载段。 */
    /* i：当前扫描的字段、程序头、段或参数序号，由循环上界限定。 */
    for (size_t i = 0; i < count; i++)
        executable +=
            loads[i].flags == 5 && entry >= loads[i].va && entry - loads[i].va < loads[i].filesz;
    /* 至少一个段，入口半字对齐且唯一落在可执行段的文件载荷内。 */
    if (!count || (entry & 1) || executable != 1)
        return -OSLAB_ENOEXEC;
    /* 无参数启动只需要argc=0及两个NULL终止字；按16字节对齐。 */
    /* sp：初始用户栈顶，向低地址对齐至 16 字节。 */
    /* argc、argv 末尾的空指针以及空 envp 共占三个额外的八字节槽；清低四位保证 16 字节对齐。 */
    uint64_t sp = USER_STACK_TOP - 32;
    /* frame：暂存待复制到用户栈的启动参数布局；按八字节存入 RV64 指针和计数。 */
    const uint64_t frame[4] = {0};
    /* space：装载器暂持的地址空间，成功后交给任务。 */
    Space *space;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = space_new(user, true, &space);
    /* 失败码由当前步骤产生，保留给调用者；若已有私有空间须先执行回收。 */
    if (rc)
        return rc;
    /* 遍历已通过校验的装载段。 */
    /* i：当前扫描的字段、程序头、段或参数序号，由循环上界限定。 */
    for (size_t i = 0; i < count && !rc; i++) {
        /* s：当前候选装载段及其几何、权限。 */
        struct segment *s = &loads[i];
        /* flags：新建页的课程语义权限。 */
        uint64_t flags = OSLAB_MEM_USER | OSLAB_MEM_READ;
        /* 段权限 5 为读加执行，转成课程公开执行权限。 */
        if (s->flags == 5)
            flags |= OSLAB_MEM_EXEC;
        /* 段权限 6 为读加写，转成课程公开写权限。 */
        if (s->flags == 6)
            flags |= OSLAB_MEM_WRITE;
        /* va 每次前进 4096 字节，按页建立权限一致的叶子。 */
        /* va：当前段中要安装的用户页虚拟地址。 */
        for (uint64_t va = s->va; va < s->end && !rc; va += 4096) {
            /* within：页首到该段起点的字节距离。 */
            /* n：本页实际需要从文件复制的字节数，其余保持清零。 */
            /* 文件数据结束后剩余部分来自清零页，形成 BSS。 */
            size_t within = va - s->va, n = within < s->filesz ? s->filesz - within : 0;
            /* 一次只初始化本页能容纳的至多 4096 字节。 */
            if (n > 4096)
                n = 4096;
            /* 有文件数据时传入对应文件位置，否则只建零页。 */
            rc = space_new_page(space, va, flags, n ? file + s->offset + within : NULL, n);
        }
    }
    /* 只有上一步成功才继续装配私有空间，首次错误留给统一回滚。 */
    if (!rc)
        /* 用户栈跨 16 个 4 KiB 页，也就是从 STACK_LOW 到 STACK_TOP 的 64 KiB。 */
        rc = oslab_space_map_zeroed_range(space, USER_STACK_LOW, 16,
                                          OSLAB_MEM_USER | OSLAB_MEM_READ | OSLAB_MEM_WRITE);
    /* 只有上一步成功才继续装配私有空间，首次错误留给统一回滚。 */
    if (!rc)
        rc = user_copy_out(space, sp, frame, USER_STACK_TOP - sp);
    /* 只有上一步成功才继续装配私有空间，首次错误留给统一回滚。 */
    if (!rc)
        rc = oslab_space_brk_init(space, loads[count - 1].end);
    /* 失败码由当前步骤产生，保留给调用者；若已有私有空间须先执行回收。 */
    if (rc) {
        space->task_owned = false;
        /* 整个空间尚未发布，应能完全收回；失败表示内核账目异常。 */
        if (space_destroy(space))
            kernel_fail("ELF装载回滚失败");
        return rc;
    }
    *out = (struct loaded_program){space, entry, sp};
    return 0;
}
