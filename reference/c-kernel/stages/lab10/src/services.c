/** @file
 * @brief 将本阶段接入的用户服务连接到任务及其地址空间。
 */
/* 前台输入是一个所有者ID和一个保留字节；spawn提交后移交，退出先归还再通知。 */
#include "services.h"
/** @brief 当前允许消费标准输入的任务 ID。 */
static uint64_t stdin_owner;
/* 0表示无字节，byte+1容纳包括NUL在内的全部串口输入。 */
/** @brief 等待读取的字节编码，0 为空、1～256 对应全部八位字节。 */
static unsigned input_byte;
/* 变更前台输入的任务归属，ID 为零时解除指定。 */
int32_t oslab_task_set_stdin_owner(uint64_t id) {
    /* 零表示解除前台所有者，其他 ID 必须指向存活任务。 */
    if (id && !task_live(id))
        return -OSLAB_ENOENT;
    stdin_owner = id;
    return 0;
}
/* 检查父子任务状态，并为子任务退出预留完成队列。 */
int32_t oslab_task_bind_completion(uint64_t owner, uint64_t queue, uint64_t child) {
    /* 父任务 ID 必须在任务表中有记录，零号不能充当父任务；子任务须处于就绪状态。 */
    if (!task_exists(owner) || !task_runnable(child))
        return -OSLAB_EINVAL;
    return mq_reserve_completion(owner, queue, child);
}
/* 完成绑定被取消时，将仍由子任务持有的前台输入交还给存活的父任务。 */
void services_completion_cancelled(uint64_t owner, uint64_t child) {
    /* 仅当前台仍属被解绑的子任务且父任务尚存活时才交还前台。 */
    if (stdin_owner == child && task_live(owner))
        stdin_owner = owner;
}
/* 处理任务退出时与用户服务关联的状态，包括本阶段已接入的输入与队列资源。 */
void services_task_exit(uint64_t id, int32_t status, uint32_t reason) {
    /* 退出者持有前台输入时先恢复父任务的所有权。 */
    if (stdin_owner == id)
        stdin_owner = mq_foreground_parent(id);
    /* 异常退出用约定状态 -1 发完成通知；正常退出保留用户状态。 */
    mq_complete_task(id, reason == OSLAB_MQ_COMPLETION_REASON_TASK_TRAP ? -1 : status, reason);
    mq_task_exit(id);
}
/* 有等待者且缓存为空时尝试接收 UART 字节，并唤醒一个输入等待者。 */
bool services_poll_stdin(void) {
    /* 无等待者时无需取键；有缓存时要保留现有字节供等待者读取。 */
    if (!task_has_input_waiters() || input_byte)
        return false;
    /* byte：有符号接收结果，使负的无输入哨兵区别于 NUL。 */
    int32_t byte = oslab_uart_try_get();
    /* 负值表示本次轮询没有接收到字节，0 则是有效的 NUL。 */
    if (byte < 0)
        return false;
    input_byte = (unsigned)byte + 1;
    task_wake_input(0);
    return true;
}
/**
 * @brief 先验证完整用户源区间，再按内核暂存区容量分块输出，避免无效尾页造成部分输出。
 * @param fd 用户文件描述符，按读写方向检查是否为标准流。
 * @param address 用户缓冲区的首字节虚拟地址。
 * @param count 用户缓冲区请求的字节数。
 * @return 成功时返回写出的字节数，否则为负错误码。
 */
static int64_t write_output(uint64_t fd, uint64_t address, size_t count) {
    /* UART 写服务只接受标准输出 1 和标准错误 2。 */
    if (fd != 1 && fd != 2)
        return -OSLAB_EBADF;
    /* space：用户缓冲区所在的任务空间。 */
    Space *space = task_current_space();
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_validate(space, address, count, false);
    /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
    if (rc)
        return rc;
    /* bytes：UART 输出前的 128 字节内核暂存区。 */
    uint8_t bytes[128];
    /* done 是已发送的字节数，下一段源地址为用户首址加 done。 */
    /* done：已成功送出的字节数。 */
    for (size_t done = 0; done < count;) {
        /* n：当前这批要暂存和发送的字节数。 */
        size_t n = count - done;
        /* 栈上暂存区只有一个固定块，每次复制长度取请求余量和容量的较小者。 */
        if (n > sizeof(bytes))
            n = sizeof(bytes);
        /* 整区已验证，复制再失败属于内核状态失配，无法继续保证输出边界。 */
        if (user_copy_in(space, bytes, address + done, n))
            kernel_fail("已验证的输出映射变化");
        uart_write(bytes, n);
        done += n;
    }
    return (int64_t)count;
}
/**
 * @brief 为有输入权的任务读取一个字节。空读请求立即完成，无输入时阻塞，坏地址不消费字节。
 * @param fd 用户文件描述符，按读写方向检查是否为标准流。
 * @param address 用户缓冲区的首字节虚拟地址。
 * @param count 用户缓冲区请求的字节数。
 * @return 返回实际字节数或负错误码。
 */
static int64_t read_input(uint64_t fd, uint64_t address, size_t count) {
    /* 输入描述符只有 stdin=0，其余直接返回 EBADF。 */
    if (fd)
        return -OSLAB_EBADF;
    /* id：当前尝试读取标准输入的任务 ID。 */
    uint64_t id = task_current_id();
    /* 读取输入或启动子进程需要有效的用户任务身份。 */
    if (!id)
        return -OSLAB_EPERM;
    /* 后台任务不能消费前台字节。 */
    if (stdin_owner != id)
        return -OSLAB_EBADF;
    /* 零长度读可直接成功，保留输入供下次读取。 */
    if (!count)
        return 0;
    /* 短读一个字节仍先验证请求的整个目标范围，错误不消费输入。 */
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_validate(task_current_space(), address, count, true);
    /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
    if (rc)
        return rc;
    /* 尝试消费已有字节；缓存与硬件都为空时阻塞，恢复后重新检查。 */
    for (;;) {
        /* byte：有符号接收结果，使负的无输入哨兵区别于 NUL。 */
        int32_t byte;
        /* 缓存按 byte+1 编码，取出后减一再清零，因此可以存储 NUL。 */
        if (input_byte) {
            byte = (int32_t)(input_byte - 1);
            input_byte = 0;
        /* 保留字节为空，改为检查硬件接收寄存器。 */
        } else
            byte = oslab_uart_try_get();
        /* 有效字节为 0～255；写回成功才结束这次短读。 */
        if (byte >= 0) {
            /* b：已识别为有效输入的单字节，用于写回用户区。 */
            uint8_t b = (uint8_t)byte;
            /* 写回前已检查整个目标区，失败表示预检与实际映射失配。 */
            if (user_copy_out(task_current_space(), address, &b, 1))
                kernel_fail("已验证的输入映射变化");
            return 1;
        }
        task_block_input();
    }
}
/* 参数可包含UTF-8；拒绝NUL、截断、过长编码、代理区以及超过Unicode上界。 */
/**
 * @brief 逐个解码 UTF-8 标量值；参数字节串禁止内嵌 NUL、过长编码和代理项。
 * @param s 参数内容起点，以显式长度限定，允许非 ASCII UTF-8。
 * @param n 输入字节区间的有效长度。
 * @return 全部字节合法返回 true。
 */
static bool valid_utf8(const uint8_t *s, size_t n) {
    /* i 是 UTF-8 字节游标，每解出一个字符前进到下一首字节。 */
    /* i：当前 UTF-8 输入字节下标。 */
    for (size_t i = 0; i < n;) {
        /* c：正在解码的 Unicode 标量。 */
        /* minimum：此编码长度允许的最小标量。 */
        uint32_t c = s[i++], minimum;
        /* more：当前字符所需续字节的剩余数。 */
        unsigned more;
        /* 参数内容禁止嵌入 NUL，以免复制到 argv 后被提前截断。 */
        if (c == 0)
            return false;
        /* ASCII 首字节自身就完成一个字符，无续字节。 */
        if (c < 0x80)
            continue;
        /* 两字节编码以 0xc2～0xdf 开始，最小标量为 0x80。 */
        if (c >= 0xc2 && c <= 0xdf) {
            more = 1;
            minimum = 0x80;
            c &= 0x1f;
        /* 三字节编码需要两个续字节，至少编码 0x800。 */
        } else if (c >= 0xe0 && c <= 0xef) {
            more = 2;
            minimum = 0x800;
            c &= 0xf;
        /* 四字节编码需要三个续字节，首字节范围上限为 0xf4。 */
        } else if (c >= 0xf0 && c <= 0xf4) {
            more = 3;
            minimum = 0x10000;
            c &= 7;
        /* 未匹配当前编码或事件类型，交回失败状态。 */
        } else
            return false;
        /* 余量不足时拒绝截断参数，禁止越过指定长度读取。 */
        if (more > n - i)
            return false;
        /* 依次接入低六位，直到该字符所需的续字节全部耗尽。 */
        while (more--) {
            /* b：刚读到的续字节。 */
            uint8_t b = s[i++];
            /* 合法续字节的高两位必须为 10，掩码 0xc0 只取这两位。 */
            if ((b & 0xc0) != 0x80)
                return false;
            c = (c << 6) | (b & 0x3f);
        }
        /* 解码结果必须达到该长度的下界并属于 Unicode 标量范围。 */
        if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
            return false;
    }
    return true;
}
/** @brief 发布新子任务时使用的前台事务数据。 */
struct spawn_commit {
    uint64_t owner, /**< 父任务 ID，即准备交出前台的任务。 */
        queue; /**< 接收子任务退出通知的专用队列 ID。 */
};
/**
 * @brief 在任务发布前绑定完成队列，然后将前台输入转交给新子任务。
 * @param child 已分配或正在提交的子任务 ID。
 * @param context 提交事务携带的上下文。
 * @return 成功返回 0；失败返回负错误码。
 */
static int commit_foreground(uint64_t child, void *context) {
    /* c：从提交上下文恢复的父任务与队列绑定信息。 */
    struct spawn_commit *c = context;
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = mq_reserve_completion(c->owner, c->queue, child);
    /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
    if (rc)
        return rc;
    stdin_owner = child;
    return 0;
}
/**
 * @brief 复制文件名和用户参数，检查完成队列，从已挂载的 MiniFS 装载新任务。
 * @param f 由汇编保存的陷阱现场，a0～a5 提供参数，a7 为调用号。
 * @return 成功返回新任务 ID，失败返回负错误码。
 */
static int64_t spawn(struct trap_frame *f) {
    /* owner：父任务 ID，即准备交出前台的任务。 */
    /* argc：包含程序名在内的参数个数。 */
    /* name_length：指向 MiniFS 程序名的有效字节数。 */
    uint64_t owner = task_current_id(), argc = f->x[13], name_length = f->x[11];
    /* 创建子任务需要来自实际运行的父任务。 */
    if (!owner)
        return -OSLAB_EPERM;
    /* ABI 至多容纳 32 个参数，程序名也计入 argc。 */
    if (argc > 32)
        return -OSLAB_E2BIG;
    /* 参数必须含程序名，只有该项时不应传额外参数描述符，名字也不能为空。 */
    if (!argc || (argc == 1 && f->x[12]) || !name_length)
        return -OSLAB_EINVAL;
    /* 程序名同时作为 MiniFS 文件名，受目录名字节上限限制。 */
    if (name_length > OSLAB_MINIFS_NAME_BYTES)
        return -OSLAB_ENAMETOOLONG;
    /* 暂存完整参数后才读文件及建立子任务，调用者后续修改不影响已创建argv。 */
    /* bytes：内核按参数序号独立存放的字符串快照。 */
    uint8_t bytes[32][OSLAB_USER_ARG_BYTES_MAX];
    /* args：传给装载器的参数起址与长度数组。 */
    struct oslab_argument args[32];
    /* space：用户缓冲区所在的任务空间。 */
    Space *space = task_current_space();
    /* rc：当前操作的结果，0 表示成功，负值携带失败原因。 */
    int rc = user_copy_in(space, bytes[0], f->x[10], name_length);
    /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
    if (rc)
        return rc;
    /* 逐字节检查程序名，文件查找要求合法的 ASCII 名称。 */
    /* i：正在检查的名字节或参数项下标。 */
    for (size_t i = 0; i < name_length; i++)
        /* 课程可执行文件名仅由 ASCII 字节组成，普通参数可含 UTF-8。 */
        if (bytes[0][i] >= 0x80)
            return -OSLAB_EINVAL;
    args[0] = (struct oslab_argument){bytes[0], name_length};
    /* total：含各终止 NUL 的总字符串空间。 */
    size_t total = name_length + 1;
    /* 第 0 项已由文件名填入，后续描述符从 argv[1] 开始。 */
    /* i：正在检查的名字节或参数项下标。 */
    for (size_t i = 1; i < argc; i++) {
        /* offset：当前额外参数描述符距数组首地址的字节偏移。 */
        size_t offset = (i - 1) * sizeof(struct oslab_spawn_arg);
        /* 检查描述符指针加偏移后不会回绕到另一用户地址。 */
        if (f->x[12] > UINT64_MAX - offset)
            return -OSLAB_EOVERFLOW;
        /* arg：当前复制进内核的用户参数描述符。 */
        struct oslab_spawn_arg arg;
        rc = user_copy_in(space, &arg, f->x[12] + offset, sizeof(arg));
        /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
        if (rc)
            return rc;
        /* 保留字段必须为零，拒绝未定义的参数布局。 */
        if (arg.reserved_zero)
            return -OSLAB_EINVAL;
        /* 单个参数超出 ABI 上限时不向固定暂存区复制。 */
        if (arg.length > OSLAB_USER_ARG_BYTES_MAX)
            return -OSLAB_ENAMETOOLONG;
        rc = user_copy_in(space, bytes[i], arg.bytes, arg.length);
        /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
        if (rc)
            return rc;
        /* 用户参数必须逐字节组成有效 UTF-8。 */
        if (!valid_utf8(bytes[i], arg.length))
            return -OSLAB_EINVAL;
        args[i] = (struct oslab_argument){bytes[i], arg.length};
        total += arg.length + 1;
    }
    /* 汇总长度包含每个字符串的 NUL，不能超过课程参数区上限。 */
    if (total > OSLAB_USER_ARG_TOTAL_BYTES_MAX)
        return -OSLAB_E2BIG;
    /* queue：接收子任务退出通知的专用队列 ID。 */
    uint64_t queue = f->x[14];
    rc = mq_validate_completion(owner, queue);
    /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
    if (rc)
        return rc;
    /* 仅前台父任务可以把输入权交给新子任务。 */
    if (stdin_owner != owner)
        return -OSLAB_EBUSY;
    /* elf：借自 MiniFS 的文件内容起点，用于 ELF 装载。 */
    const uint8_t *elf;
    /* length：可读 ELF 内容长度，以字节计。 */
    uint64_t length;
    rc = oslab_minifs_lookup(bytes[0], name_length, &elf, &length);
    /* 前一步返回失败时，调用者收到原始错误，后续事务不再推进。 */
    if (rc)
        return rc;
    /* context：在任务 ID 确定后用于提交前台绑定的上下文。 */
    struct spawn_commit context = {owner, queue};
    /* child：任务创建成功后获得的子任务 ID。 */
    uint64_t child = 0;
    rc = task_create_program(elf, length, argc, args, false, commit_foreground, &context, &child);
    /* 任务槽耗尽的内部 EAGAIN 在此接口约定为 ENOMEM。 */
    if (rc == -OSLAB_EAGAIN)
        rc = -OSLAB_ENOMEM;
    /* 成功时交付新子 ID，失败则返回原始负错误码。 */
    return rc ? rc : (int64_t)child;
}
/* 从陷阱帧提取服务号和参数，转交本阶段已实现的用户服务。 */
int64_t services_syscall(struct trap_frame *f) {
    /* 依据 a7 选择输入输出、队列、文件或 spawn 服务。 */
    switch (f->x[17]) {
    /* 课程系统调用：从前台标准输入读取。 */
    case OSLAB_SYS_READ:
        return read_input(f->x[10], f->x[11], f->x[12]);
    /* 课程系统调用：写入标准输出或标准错误。 */
    case OSLAB_SYS_WRITE:
        return write_output(f->x[10], f->x[11], f->x[12]);
    /* 课程系统调用：创建消息队列。 */
    case OSLAB_SYS_MQ_CREATE:
    /* 课程系统调用：发送普通消息。 */
    case OSLAB_SYS_MQ_SEND:
    /* 课程系统调用：接收一条消息。 */
    case OSLAB_SYS_MQ_RECV:
    /* 课程系统调用：删除指定队列。 */
    case OSLAB_SYS_MQ_DESTROY:
        return mq_syscall(f);
    /* 课程系统调用：新建普通文件。 */
    case OSLAB_SYS_FILE_CREATE:
    /* 课程系统调用：删除文件。 */
    case OSLAB_SYS_FILE_DELETE:
    /* 课程系统调用：按名读取完整文件。 */
    case OSLAB_SYS_FILE_READ:
    /* 课程系统调用：用给定内容改写文件。 */
    case OSLAB_SYS_FILE_WRITE:
        return minifs_syscall(f);
    /* 课程系统调用：从 MiniFS 创建前台子任务。 */
    case OSLAB_SYS_SPAWN:
        return spawn(f);
    /* 未实现的服务号向用户返回 ENOSYS。 */
    default:
        return -OSLAB_ENOSYS;
    }
}
/* 挂载课程镜像，装载 shell 并交付前台输入，调度并回收初始任务后关机。 */
_Noreturn void services_run_shell(void) {
    services_mount_production();
    /* elf：借自 MiniFS 的文件内容起点，用于 ELF 装载。 */
    const uint8_t *elf;
    /* length：可读 ELF 内容长度，以字节计。 */
    /* id：新建的初始 shell 任务 ID。 */
    uint64_t length, id;
    /* shell：MiniFS 内初始程序的文件名以及传给程序的 argv[0]。 */
    static const uint8_t shell[] = "shell";
    /* shell 必须在实际课程文件系统中存在，名称长度排除终止 NUL。 */
    if (oslab_minifs_lookup(shell, sizeof(shell) - 1, &elf, &length))
        kernel_fail("MiniFS缺少shell程序");
    /* arg：shell 的首项参数，不把名称最后的 NUL 算入有效长度。 */
    struct oslab_argument arg = {shell, sizeof(shell) - 1};
    /* 创建初始 shell 失败时没有可执行的前台任务。 */
    if (task_create_program(elf, length, 1, &arg, true, NULL, NULL, &id))
        kernel_fail("shell装载失败");
    /* 要在调度前将标准输入指定给 shell，使第一次 read 有合法所有者。 */
    if (oslab_task_set_stdin_owner(id))
        kernel_fail("shell输入归属失败");
    timer_start();
    oslab_printf("OSLAB_INITIAL_TASK_READY\n");
    /* 初始任务调度失败时无法进入或继续会话。 */
    if (oslab_task_run())
        kernel_fail("shell调度失败");
    /* status：shell 终止时留下的状态值。 */
    int32_t status;
    /* reason：shell 终止原因，由 join 一并交付。 */
    uint32_t reason;
    /* join 同时交付退出状态与原因，失败时不能假定已经完全回收。 */
    if (oslab_task_join(id, &status, &reason))
        kernel_fail("shell回收失败");
    irq_off();
    (void)oslab_sbi_time_set_timer(UINT64_MAX);
    oslab_printf("OSLAB_REFERENCE_EXIT status=%d\n", status);
    kernel_shutdown();
}
