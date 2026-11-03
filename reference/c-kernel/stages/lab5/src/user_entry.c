/** @file
 * @brief 维护同步 U 执行的静态映射、陷阱栈和 S 态续点。
 */
/* 页池和ELF之前也能借用静态代码页完成一次真正的U执行。 */
#include "task.h"
/** @brief 一张对齐的 Sv39 表，一页可存 512 个 PTE。 */
struct table {
    _Alignas(4096) uint64_t pte[512]; /**< 八字节表项；索引由该层九位虚拟页号给出。 */
};
/** @brief 保存 S 调用点的通用寄存器、状态与根表配置，以支持 U 返回。 */
struct return_state {
    uint64_t x[32], /**< 按 x0～x31 原编号保存的调用现场。 */
        sstatus, /**< 进入 U 前的 S 状态，用于合成 sret 返回现场。 */
        satp; /**< 原调用者的地址转换配置，需要时在退出前恢复。 */
};
/** @brief 持有静态 U 执行的私有根、表池、S 续点和陷阱栈。 */
static struct {
    struct table root, /**< 静态执行空间的独立根页表。 */
        pool[16]; /**< 为新建或克隆下级表预留的 16 页静态表池。 */
    size_t used; /**< 已从静态池取用的表页数。 */
    uint64_t terminal_cause; /**< 记录任务模式下终止的陷阱号，用于形成退出状态。 */
    bool initialized, /**< 私有根是否已从启动根复制。 */
        active, /**< 同步执行事务是否正在使用唯一的 S 续点。 */
        task_mode; /**< 是否正在运行需要阶段任务系统调用的用户程序。 */
    struct return_state saved; /**< 汇编保存的 S 现场，由退出陷阱恢复。 */
    _Alignas(16) uint8_t stack[16384]; /**< 16 KiB 的专用陷阱栈，栈顶按 16 字节对齐。 */
} execution;
/** @brief 链接脚本给出的启动页表区首地址。 */
extern uint8_t __boot_page_tables_start[];
/**
 * @brief 保存 S 调用者上下文并进入 U 态；退出或异常后从汇编续点回到原调用。
 * @param satp 准备写入 satp 的完整 Sv39 根配置。
 * @param entry 第一条用户指令的虚拟地址。
 * @param sp 进入 U 态后使用的用户虚拟栈顶，满足 16 字节对齐。
 * @param kernel_sp 供 sscratch 使用的 S 栈顶虚拟地址。
 * @param context 独占的 S 现场保存区，供陷阱恢复调用者续点。
 * @return 同步用户执行的退出状态或负错误码。
 */
extern int64_t oslab_raw_user_run(uint64_t satp, uint64_t entry, uint64_t sp, uint64_t kernel_sp,
                                  struct return_state *context);
/** @brief 接续经陷阱帧重建的 S 态现场，利用已恢复的 ra 回到调用者。 */
extern void oslab_raw_user_resume(void);
/**
 * @brief 从内核高位链接地址减去固定偏移，得到页表硬件需要的物理地址。
 * @param va 位于内核高位直接映射内的链接地址。
 * @return 以字节为单位的物理地址。
 */
static uint64_t pa(const void *va) {
    return (uintptr_t)va - KERNEL_OFFSET;
}
/**
 * @brief 移去物理地址的 12 位页内偏移，把物理页号编码到 PTE 位 10 起并置 V。
 * @param address 下级页表的物理字节地址。
 * @return 编码后的有效 PTE；调用者可再加入叶子权限位。
 */
static uint64_t pte_pointer(uint64_t address) {
    return (address >> 12) << 10 | 1;
}
/**
 * @brief 解码 PTE 中从位 10 开始的物理页号，恢复页对齐物理地址。
 * @param pte 待解码的 64 位 Sv39 页表项。
 * @return 物理页起址，单位为字节。
 */
static uint64_t table_pa(uint64_t pte) {
    return (pte >> 10) << 12;
}
/* 查询当前 hart 是否处于同步 U 执行事务中。 */
bool user_running(void) {
    return execution.active;
}
/* 只读预检整次请求：同一条子树只计一次新建/克隆所需的表页。
 * 先确认冲突与静态池容量，再提交；调用者不必追踪失败请求的部分映射。 */
/**
 * @brief 检查页表地址是否落在同步执行器自己的静态子表池中。
 * @param table 正被遍历或检查的页表。
 * @return 指向池内存储时为 true。
 */
static bool owned_table(const uint64_t *table) {
    /* first：静态子表池的内核虚拟起址，用于判断可直接修改的页表。 */
    uintptr_t first = (uintptr_t)execution.pool;
    return (uintptr_t)table >= first && (uintptr_t)table < first + sizeof execution.pool;
}
/**
 * @brief 递归预检映射冲突，并累计需要新建或复制的表页数。检查阶段保持页表原样。
 * @param table 正被遍历或检查的页表。
 * @param level Sv39 页表层级，根为 2、叶表为 0。
 * @param va 操作对应的用户虚拟字节地址。
 * @param end 要预检的用户区间末地址（不含）。
 * @param needed 累计本次预检发现需要的新子表和私有副本数。
 * @return 成功返回 0；失败返回负错误码。
 */
static int check_mapping(const uint64_t *table, unsigned level, uint64_t va, uint64_t end,
                         size_t *needed) {
    /* shift：页内低 12 位加每层 9 位索引，得到本层槽号的移位量。 */
    unsigned shift = 12 + 9 * level;
    /* 在本层按子树覆盖范围分段预检，直到处理到不含在内的 end。 */
    while (va < end) {
        /* old：原先的 PTE，决定槽为空、为有效子表还是发生冲突。 */
        /* 虚构尚未建立的下层表时，空指针对应全零 PTE。 */
        uint64_t old = table ? table[(va >> shift) & 511] : 0;
        /* next：当前子树覆盖范围之后的第一个虚拟地址。 */
        uint64_t next = ((va >> shift) + 1) << shift;
        /* 最后一棵子树只处理到请求末地址，以免越过请求区间。 */
        if (next > end)
            next = end;
        /* 最后一层是目标叶子，其他层还需要向下一层递归。 */
        if (level == 0) {
            /* V 位置位表示槽已使用；叶子冲突应拒绝，共享子表则需先复制。 */
            if (old & 1)
                return -OSLAB_EEXIST;
        /* 本层为中间表，检查现有节点并累计下层新表需求。 */
        } else {
            /* 低四位若含 RWX 就已是叶子，不能顺此路径继续安装子表。 */
            if ((old & 15) != 0 && (old & 15) != 1)
                return -OSLAB_EEXIST;
            /* child：已有下级表的内核别名，尚无子表时为 NULL。 */
            /* V 有效时从 PPN 还原子表地址，否则按尚未分配处理。 */
            const uint64_t *child = (old & 1) ? (const uint64_t *)(table_pa(old) + KERNEL_OFFSET) : NULL;
            /* 共享子表需要私有副本；累计所需页数超出 16 页池剩余量即提前拒绝。 */
            if (!owned_table(child) && ++*needed > 16 - execution.used)
                return -OSLAB_ENOMEM;
            /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
            int rc = check_mapping(child, level - 1, va, next, needed);
            /* 预检任何子范围失败都必须在写入表项之前返回。 */
            if (rc)
                return rc;
        }
        va = next;
    }
    return 0;
}
/* 预检已排除leaf冲突并预留足够表页；本阶段单hart且提交期间不让出。 */
/**
 * @brief 沿父表槽取得可写子表，必要时复制共享表或建立空表，随后发布父项。
 * @param slot 供读取或发布子表链接的父表项地址。
 * @return 执行器私有子表的内核指针。
 */
static uint64_t *child(uint64_t *slot) {
    /* old：原先的 PTE，决定槽为空、为有效子表还是发生冲突。 */
    uint64_t old = *slot;
    /* address：原子表物理页经高位别名换算后的内核指针。 */
    uint64_t *address = (uint64_t *)(table_pa(old) + KERNEL_OFFSET);
    /* 已属静态私有池的表可以直接更新，避免重复复制同一张表。 */
    if ((old & 1) && owned_table(address))
        return address;
    /* next：从私有池取出的新表位置。 */
    uint64_t *next = execution.pool[execution.used++].pte;
    /* 原父项有效则复制已有子表的全部条目；原项为空则新表清零。 */
    if (old & 1)
        /* i 按槽复制整张表或寄存器现场，保留原索引顺序。 */
        /* i：源表和目标表共用的条目序号。 */
        for (unsigned i = 0; i < 512; i++)
            next[i] = address[i];
    /* 原父项为空，清零整张新子表。 */
    else
        memset(next, 0, 4096);
    *slot = pte_pointer(pa(next));
    return next;
}
/* 将借用物理页映射到同步 U 执行空间，先预检全部范围再提交，禁止可写可执行权限。 */
int32_t oslab_user_map(uint64_t va, uint64_t physical, uint64_t bytes, uint64_t permissions) {
    /* 正在执行 U 代码时不得改变同步执行器的映射或重新进入。 */
    if (execution.active)
        return -OSLAB_EBUSY;
    /* 语义标志转硬件RWX；此借用入口要求U，禁止可写代码页。 */
    /* 只接受带 U 的合法 RWX 组合，W 必须含 R，禁止同时可写可执行。 */
    if ((permissions & ~UINT64_C(15)) || !(permissions & OSLAB_MEM_USER) || !(permissions & 7) ||
        ((permissions & 2) && !(permissions & 1)) || ((permissions & 6) == 6))
        return -OSLAB_EINVAL;
    /* 借用区两端需在固定 RAM 与用户地址范围内，基址和长度均须按 4096 字节对齐。 */
    if (!bytes || (va & 4095) || (physical & 4095) || (bytes & 4095) || va < USER_LOW ||
        va > USER_HIGH || bytes > USER_HIGH - va || physical < 0x80200000 ||
        physical > 0x90000000 || bytes > 0x90000000 - physical)
        return -OSLAB_EINVAL;
    /* boot：可供首次执行复制的启动根。 */
    const uint64_t *boot = (const uint64_t *)__boot_page_tables_start;
    /* needed：整段预检累计需要的新表和克隆表页数。 */
    size_t needed = 0;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    /* 首次预检从启动根出发，后续直接检查当前执行器根。 */
    int rc = check_mapping(execution.initialized ? execution.root.pte : boot,
                           2, va, va + bytes, &needed);
    /* 预检任何子范围失败都必须在写入表项之前返回。 */
    if (rc)
        return rc;
    /* 第一次映射复制启动根，保留供 S 陷阱入口使用的内核映射。 */
    if (!execution.initialized) {
        /* i 按槽复制整张表或寄存器现场，保留原索引顺序。 */
        /* i：源表和目标表共用的条目序号。 */
        for (unsigned i = 0; i < 512; i++)
            execution.root.pte[i] = boot[i];
        execution.initialized = true;
    }
    /* hardware：将课程权限换算成的硬件 U/R/W/X、A/D 标志。 */
    /* 用户权限 RWX 左移一位形成硬件权限，U、A 总置位，可写时另置 D=128。 */
    uint64_t hardware = (permissions & 7) << 1 | 16 | 64 | ((permissions & 2) ? 128 : 0);
    /* offset 是距起点的页偏移，每 4096 字节填写一个 L0 叶子。 */
    /* offset：映射区间中的字节偏移，每次加一个基本页。 */
    for (uint64_t offset = 0; offset < bytes; offset += 4096) {
        /* address：当前要建立映射的用户虚拟页起址。 */
        uint64_t address = va + offset;
        /* l1：逐层取得的私有子表地址。 */
        /* Sv39 虚拟地址中的三段九位索引分别从位 30、21、12 开始，511 为九位全一掩码。 */
        uint64_t *l1 = child(&execution.root.pte[(address >> 30) & 511]);
        /* l0：逐层取得的私有子表地址。 */
        uint64_t *l0 = child(&l1[(address >> 21) & 511]);
        /* slot：指向待安装叶子的八字节槽。 */
        uint64_t *slot = &l0[(address >> 12) & 511];
        *slot = pte_pointer(physical + offset) | hardware;
    }
    return 0;
}
/* 以给定 Sv39 根和用户入口启动同步 U 执行，将返回原因与状态交给调用者。 */
int user_execute_root(uint64_t root, uint64_t entry, uint64_t sp, struct oslab_user_result *out) {
    /* 根表为 RAM 内页对齐物理地址，入口按半字对齐，用户栈顶按 RV64 ABI 的 16 字节对齐。 */
    if (!out || (root & 4095) || root < 0x80200000 || root >= 0x90000000 || entry < USER_LOW ||
        entry >= USER_HIGH || (entry & 1) || sp < USER_LOW || sp > USER_HIGH || (sp & 15))
        return -OSLAB_EINVAL;
    /* 正在执行 U 代码时不得改变同步执行器的映射或重新进入。 */
    if (execution.active)
        return -OSLAB_EBUSY;
    execution.active = true;
    execution.terminal_cause = 0;
    /* status：汇编续点交还的退出值或故障错误码。 */
    int64_t status =
        /* MODE=8 选择 Sv39，移除根表地址低 12 位后得到硬件 PPN。 */
        oslab_raw_user_run((UINT64_C(8) << 60) | (root >> 12), entry, sp,
                           (uintptr_t)execution.stack + sizeof execution.stack, &execution.saved);
    /* 非负值是正常退出，负状态归入故障原因。 */
    *out = (struct oslab_user_result){status, status >= 0 ? 1 : 2};
    return 0;
}
/* 在预先建立的静态用户映射上执行，并在退出或故障后返回 S 调用点。 */
int32_t oslab_user_run(uint64_t entry, uint64_t sp, struct oslab_user_result *out) {
    /* 静态用户根还未建立时，拒绝使用未经初始化的页表执行。 */
    if (!execution.initialized)
        return -OSLAB_EINVAL;
    return user_execute_root(pa(execution.root.pte), entry, sp, out);
}
/* 通过同步执行器进入指定 U 入口，执行结束后关机。 */
_Noreturn void oslab_user_enter(uint64_t entry, uint64_t sp) {
    /* out：承接执行器返回的状态和终止原因。 */
    struct oslab_user_result out;
    /* 入口承诺不返回，U 参数无效时终止而不恢复到任意调用地址。 */
    if (oslab_user_run(entry, sp, &out))
        kernel_fail("U入口参数错误");
    kernel_shutdown();
}
/* 借用指定空间的根页表完成一次同步 U 执行，并写出结构化结果。 */
int32_t oslab_space_execute(void *handle, uint64_t entry, uint64_t sp,
                            struct oslab_user_result *out) {
    /* 有效空间句柄提供真实根页表，空句柄无法执行。 */
    if (!handle)
        return -OSLAB_EINVAL;
    return user_execute_root(((Space *)handle)->root, entry, sp, out);
}
/* 运行指定空间中的用户入口，将退出状态直接交给调用者。 */
int64_t oslab_space_run(void *handle, uint64_t entry, uint64_t sp) {
    /* out：承接执行器返回的状态和终止原因。 */
    struct oslab_user_result out;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = oslab_space_execute(handle, entry, sp, &out);
    /* 执行器失败返回其错误码，否则交付用户自身状态。 */
    return rc ? rc : out.status;
}
/**
 * @brief 重建原 S 调用者的陷阱返回现场，恢复地址空间并将结果放入 a0。
 * @param frame 本次 U 态陷阱的可写现场，将被改写为进入用户态前保存的 S 态续点和返回值。
 * @param result 将通过恢复的 a0 交还给 S 调用者的结果。
 */
static void finish(struct trap_frame *frame, int64_t result) {
    space_activate_satp(execution.saved.satp);
    /* 按架构寄存器编号复制 S 调用者的 32 个槽。 */
    /* i：当前恢复的架构寄存器编号。 */
    for (unsigned i = 0; i < 32; i++)
        frame->x[i] = execution.saved.x[i];
    /* RV64 调用约定用 a0（x10）携带函数返回值。 */
    frame->x[10] = (uint64_t)result;
    /* 0x122 清 SPP、SPIE 和 SIE；将原 SIE（位 1）移到 SPIE（位 5），再置 SPP 以返回 S。 */
    frame->sstatus =
        (execution.saved.sstatus & ~UINT64_C(0x122)) | 0x100 | ((execution.saved.sstatus & 2) << 4);
    frame->sepc = (uintptr_t)oslab_raw_user_resume;
    frame->kernel_sp = 0;
    execution.active = false;
}
/* 处理本阶段同步 U 执行的退出、系统调用与故障，并恢复合适的 S 续点。 */
bool user_handle_trap(struct trap_frame *frame) {
    /* 仅接管本执行器启动且来自 U 的陷阱，SPP 为 1 表示 S 态来源。 */
    if (!execution.active || (frame->sstatus & 0x100))
        return false;
    /* scause=8 为 U 态 ecall，a7 给出具体服务。 */
    if (frame->scause == 8) {
        /* exit 回到保存的 S 续点；其他调用按本阶段已实现的能力处理。 */
        if (frame->x[17] == OSLAB_SYS_EXIT)
            /* 在任务模式中继续使用本阶段系统调用接口，原始同步探针保留独立返回语义。 */
            finish(frame, execution.task_mode ? (uint8_t)frame->x[10] :
                   /* 可正常交付的退出值必须落在非负 int32 范围，否则记录 EINVAL。 */
                   frame->x[10] <= INT32_MAX ? (int64_t)frame->x[10] : -OSLAB_EINVAL);
        /* 非 exit 的 ecall 交给此阶段的用户服务，处理后继续下一条用户指令。 */
        else {
            frame->x[10] = (uint64_t)user_syscall(frame);
            frame->sepc += 4;
        }
    /* 位 63 加原因 5 表示 S 时钟中断，区别于 U 同步异常。 */
    } else if (frame->scause == ((UINT64_C(1) << 63) | 5)) {
        /* 将下一计时期限向后推，避免同一已到期中断立即反复递交。 */
        if (oslab_sbi_time_set_timer(ticks_now() + 1000000000).error)
            kernel_fail("同步U计时器失败");
    /* 最高位清零表示同步异常，借用执行结束并交付错误。 */
    } else if (!(frame->scause >> 63)) {
        execution.terminal_cause = frame->scause;
        finish(frame, -OSLAB_EFAULT);
    }
    /* 未匹配当前编码或事件类型，交回失败状态。 */
    else
        return false;
    return true;
}

/* 同一次S→U执行对不同公开接口有不同终态表示：Space返回负errno，
 * Task以reason区分退出/异常，异常状态采用128+scause。这里作语义转换。 */
/* 用任务模式执行已经装载的用户空间，使系统调用走本阶段的任务服务路径。 */
int user_execute_task_root(uint64_t root, uint64_t entry, uint64_t sp,
                           struct oslab_user_result *out) {
    execution.task_mode = true;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_execute_root(root, entry, sp, out);
    execution.task_mode = false;
    /* 内部执行器成功返回后才解释结果结构。 */
    if (!rc) {
        /* 异常原因 2 需附带终止陷阱号以生成任务公开状态。 */
        if (out->reason == 2) out->status = (int64_t)(128 + (execution.terminal_cause & 255));
        /* 正常任务退出只保留状态低八位，符合任务退出 ABI。 */
        else out->status = (uint8_t)out->status;
    }
    return rc;
}
