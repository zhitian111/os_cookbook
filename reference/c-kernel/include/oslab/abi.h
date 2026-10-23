/** @file
 * 课程公开 ABI 的本地声明，与用户程序和预编译用例共享。
 * 本文件规定系统调用编号、错误码和跨边界结构布局，不提供这些功能的实现。
 * 修改结构成员、对齐或常量会破坏双方约定；静态断言用来及时发现布局变化。 */
#ifndef OSLAB_ABI_H
#define OSLAB_ABI_H

#include <stddef.h>
#include <stdint.h>

/* 用户 ecall 的服务号；参数放在 a0..a5，a7 存放服务号。
 * 与 OpenSBI 的固件 ecall 分属不同的特权边界。 */
/** 课程用户 ABI 给“读取或调整用户堆边界”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_BRK 214
/** 课程用户 ABI 给“终止当前用户任务”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_EXIT 93
/** 课程用户 ABI 给“创建普通文件”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_FILE_CREATE 1028
/** 课程用户 ABI 给“删除指定文件”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_FILE_DELETE 1029
/** 课程用户 ABI 给“读取整个文件”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_FILE_READ 1030
/** 课程用户 ABI 给“写入整个文件”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_FILE_WRITE 1031
/** 课程用户 ABI 给“创建消息队列”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_MQ_CREATE 1024
/** 课程用户 ABI 给“销毁消息队列”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_MQ_DESTROY 1027
/** 课程用户 ABI 给“从队列接收记录”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_MQ_RECV 1026
/** 课程用户 ABI 给“发送普通消息”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_MQ_SEND 1025
/** 课程用户 ABI 给“读取文件描述符”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_READ 63
/** 课程用户 ABI 给“阻塞至睡眠期限”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_SLEEP 101
/** 课程用户 ABI 给“创建子任务”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_SPAWN 1032
/** 课程用户 ABI 给“向文件描述符写入”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_WRITE 64
/** 课程用户 ABI 给“主动让出处理器”分配的调用号，ecall 前写入 a7。 */
#define OSLAB_SYS_YIELD 124

/* errno 常量取正数；具体系统调用失败时按公开 ABI 返回相应负值。 */
/** 课程 errno 表中表示“参数总量超过上限”的正值，失败返回时取其负数。 */
#define OSLAB_E2BIG 7
/** 课程 errno 表中表示“操作暂时无法完成”的正值，失败返回时取其负数。 */
#define OSLAB_EAGAIN 11
/** 课程 errno 表中表示“文件描述符无效”的正值，失败返回时取其负数。 */
#define OSLAB_EBADF 9
/** 课程 errno 表中表示“资源仍被占用”的正值，失败返回时取其负数。 */
#define OSLAB_EBUSY 16
/** 课程 errno 表中表示“目标已经存在”的正值，失败返回时取其负数。 */
#define OSLAB_EEXIST 17
/** 课程 errno 表中表示“地址不可访问”的正值，失败返回时取其负数。 */
#define OSLAB_EFAULT 14
/** 课程 errno 表中表示“文件超过可容纳大小”的正值，失败返回时取其负数。 */
#define OSLAB_EFBIG 27
/** 课程 errno 表中表示“队列等对象已移除”的正值，失败返回时取其负数。 */
#define OSLAB_EIDRM 43
/** 课程 errno 表中表示“操作被中断”的正值，失败返回时取其负数。 */
#define OSLAB_EINTR 4
/** 课程 errno 表中表示“参数无效”的正值，失败返回时取其负数。 */
#define OSLAB_EINVAL 22
/** 课程 errno 表中表示“消息大小不符合接口要求”的正值，失败返回时取其负数。 */
#define OSLAB_EMSGSIZE 90
/** 课程 errno 表中表示“名称过长”的正值，失败返回时取其负数。 */
#define OSLAB_ENAMETOOLONG 36
/** 课程 errno 表中表示“指定条目不存在”的正值，失败返回时取其负数。 */
#define OSLAB_ENOENT 2
/** 课程 errno 表中表示“输入不能作为程序装载”的正值，失败返回时取其负数。 */
#define OSLAB_ENOEXEC 8
/** 课程 errno 表中表示“内存不足”的正值，失败返回时取其负数。 */
#define OSLAB_ENOMEM 12
/** 课程 errno 表中表示“可用槽或存储空间耗尽”的正值，失败返回时取其负数。 */
#define OSLAB_ENOSPC 28
/** 课程 errno 表中表示“系统调用或功能尚未实现”的正值，失败返回时取其负数。 */
#define OSLAB_ENOSYS 38
/** 课程 errno 表中表示“结果超出可表示范围”的正值，失败返回时取其负数。 */
#define OSLAB_EOVERFLOW 75
/** 课程 errno 表中表示“调用者无权执行该操作”的正值，失败返回时取其负数。 */
#define OSLAB_EPERM 1

/* 以下为公开容量、地址和镜像格式常量。用户栈/brk 地址是用户虚拟地址，
 * 内核要通过自身页表与用户内存检查访问，不能直接假设可解引用。 */
/** 用户 break 的最高合法字节地址。上方给固定用户栈和保护页留出空间。 */
#define OSLAB_BRK_MAXIMUM 274877771776ULL
/** Sv39 基础页有 12 位页内偏移，1 << 12 得到 4096 字节；按字节请求的 break 以此为分配粒度。 */
#define OSLAB_BRK_PAGE_SIZE 4096U
/** 镜像格式按 4096 字节对齐数据区及各文件槽，以便按页划分。 */
#define OSLAB_MINIFS_DATA_ALIGNMENT 4096U
/** 课程镜像中 64 字节头和 11 个 64 字节目录项能放入第一页，向上取整后数据从偏移 4096 开始。 */
#define OSLAB_MINIFS_DATA_OFFSET 4096U
/** 课程生产镜像有 4 个基础应用槽、4 个普通空槽和 3 个图形应用相关槽。挂载其他镜像时读取实际项数。 */
#define OSLAB_MINIFS_ENTRY_COUNT 11U
/** 格式 v2 的每条目录记录占 64 字节；据此从项表起点定位第 i 条。 */
#define OSLAB_MINIFS_ENTRY_SIZE 64U
/** v2 用状态字节 0 标记空闲目录项，可按槽容量挑选普通创建位置。 */
#define OSLAB_MINIFS_ENTRY_STATE_FREE 0U
/** v2 用状态字节 1 标记有效目录项，查找时还需匹配名称长度和字节。 */
#define OSLAB_MINIFS_ENTRY_STATE_USED 1U
/** 固定头占据镜像开头的 64 字节，目录表紧跟其后。 */
#define OSLAB_MINIFS_ENTRY_TABLE_OFFSET 64U
/** v2 固定头包含格式标识、几何尺寸及保留字段，共占 64 字节。 */
#define OSLAB_MINIFS_HEADER_SIZE 64U
/** 课程镜像字节数等于 4096 字节元数据区、8 个 100 KiB 槽、1 MiB、32 MiB 和 128 KiB 三个专用槽之和。 */
#define OSLAB_MINIFS_IMAGE_SIZE 35557376U
/** 64 字节目录项为名字留出 48 字节，实际占用由 name_length 指明。 */
#define OSLAB_MINIFS_NAME_BYTES 48U
/** 普通创建槽按课程镜像配置为 25 个 4 KiB 页。单个文件的实际容量取该项的 capacity。 */
#define OSLAB_MINIFS_SLOT_SIZE 102400U
/** 值 2 标识此版头部、目录项和预分配数据槽布局，解析前必须核对。 */
#define OSLAB_MINIFS_VERSION 2U
/** 标签 1 表示用户任务通过 exit 正常终止，此时状态字段保存退出结果。 */
#define OSLAB_MQ_COMPLETION_REASON_NORMAL_EXIT 1U
/** 标签 2 表示用户任务因未能恢复的同步异常终止。 */
#define OSLAB_MQ_COMPLETION_REASON_TASK_TRAP 2U
/** 普通记录中固定的 64 字节负载数组；payload_length 指明其中有效的前缀。 */
#define OSLAB_MQ_PAYLOAD_BYTES 64U
/** 句柄低 32 位留给槽号；在最高符号位以下还剩 31 位记录复用代数。 */
#define OSLAB_MQ_QUEUE_GENERATION_BITS 31U
/** 31 位代数的最大正值为 2 的 31 次方减一。 */
#define OSLAB_MQ_QUEUE_GENERATION_MAX 2147483647U
/** 用 1 作为第一代，避开句柄中的保留代数 0。 */
#define OSLAB_MQ_QUEUE_GENERATION_MIN 1U
/** 课程 IPC 接口提供 16 个同时存在的队列槽，内核自己创建的队列也占一个。 */
#define OSLAB_MQ_QUEUE_SLOTS 16U
/** 公开句柄的低 32 位编码队列槽，取高位得到该槽本次使用的代数。 */
#define OSLAB_MQ_QUEUE_SLOT_BITS 32U
/** 公开 FIFO 队列容量为 16 条记录，入队前须检查空余位置。 */
#define OSLAB_MQ_RECORDS_PER_QUEUE 16U
/** 记录标签 1 表示发送者提供的普通字节消息，按有效长度解释 payload。 */
#define OSLAB_MQ_RECORD_KIND_ORDINARY 1U
/** 记录标签 2 留给任务结束通知，按 source_task_id 和完成字段解释。 */
#define OSLAB_MQ_RECORD_KIND_TASK_COMPLETION 2U
/** 标签 1 表示用户任务通过 exit 正常终止，此时状态字段保存退出结果。 */
#define OSLAB_SPAWN_COMPLETION_REASON_NORMAL_EXIT 1U
/** 标签 2 表示用户任务因未能恢复的同步异常终止。 */
#define OSLAB_SPAWN_COMPLETION_REASON_TASK_TRAP 2U
/** 初始 argv 的全部字符串连同逐串 NUL 共可使用 4096 字节，复制时要累计而非逐项独立检查。 */
#define OSLAB_SPAWN_MAXIMUM_AGGREGATE_ARGUMENT_BYTES_INCLUDING_NULS 4096U
/** 初始 argv 的课程上限是 32 个参数，argv[0] 也占一个位置。 */
#define OSLAB_SPAWN_MAXIMUM_ARGC_INCLUDING_ARGV0 32U
/** 单个参数的有效内容至多 255 字节，加一个终止 NUL 后至多占 256 字节。 */
#define OSLAB_SPAWN_MAXIMUM_ARGUMENT_BYTES_EXCLUDING_NUL 255U
/** 课程将初始用户栈帧限制在两页内，8192 字节同时容纳指针表、字符串与对齐填充。 */
#define OSLAB_SPAWN_MAXIMUM_INITIAL_FRAME_BYTES 8192U
/** 任务 ID 作为有符号 ABI 成功值返回，最高位留给负错误码，最大为 2 的 63 次方减一。 */
#define OSLAB_SPAWN_TASK_ID_MAXIMUM 9223372036854775807ULL
/** 从 1 开始分配真实任务 ID，0 留给无任务或内核上下文。 */
#define OSLAB_SPAWN_TASK_ID_MINIMUM 1U
/** 课程用 -1 填写异常终止通知的状态，由 completion_reason 将它与正常退出区分。 */
#define OSLAB_SPAWN_TASK_TRAP_COMPLETION_STATUS -1
/** 课程调用约定依次用 a0 至 a5 传六个机器字参数。 */
#define OSLAB_SYSCALL_ARGUMENT_COUNT_MAX 6U
/** RV64 的 a7 即整数寄存器 x17，陷阱处理从保存区此处取系统调用号。 */
#define OSLAB_SYSCALL_NUMBER_REGISTER_INDEX 17U
/** RV64 的 a0 即 x10，恢复 U 态前将结果写入对应保存槽。 */
#define OSLAB_SYSCALL_RESULT_REGISTER_INDEX 10U
/** 课程用户 ABI 接受最多 32 个 argv 元素，末尾空指针另占一个指针槽。 */
#define OSLAB_USER_ARGC_MAX 32U
/** 每个 argv 字符串允许的内容长度为 255 字节，终止零另计。 */
#define OSLAB_USER_ARG_BYTES_MAX 255U
/** 全部参数字符串连同终止符最多占一页 4096 字节。 */
#define OSLAB_USER_ARG_TOTAL_BYTES_MAX 4096U
/** 固定栈下方保留一个不映射的 4 KiB 页，使向下越过栈底的访问触发故障。 */
#define OSLAB_USER_STACK_GUARD_SIZE 4096U
/** 固定用户栈覆盖 16 个 4 KiB 页，即 65536 字节，向低地址增长。 */
#define OSLAB_USER_STACK_SIZE 65536U
/** 用户地址布局指定的栈顶右开边界；建初始帧从此地址向下计算。 */
#define OSLAB_USER_STACK_TOP 274877841408ULL
/** 镜像起始的八个识别字节是 ASCII 的 OSLBFS2 和一个零字节，长度计入末尾的零。 */
#define OSLAB_MINIFS_MAGIC_INITIALIZER {0x4f, 0x53, 0x4c, 0x42, 0x46, 0x53, 0x32, 0x00}

/** 跨系统调用传递的秒/纳秒时间结构，使用固定宽度的有符号字段。 */
struct oslab_timespec {
    /** 秒数。 */
    int64_t seconds;
    /** 秒内的纳秒部分。 */
    int64_t nanoseconds;
};
_Static_assert(sizeof(struct oslab_timespec) == 16, "oslab_timespec size");
_Static_assert(_Alignof(struct oslab_timespec) == 8, "oslab_timespec alignment");
_Static_assert(offsetof(struct oslab_timespec, seconds) == 0, "oslab_timespec.seconds offset");
_Static_assert(offsetof(struct oslab_timespec, nanoseconds) == 8, "oslab_timespec.nanoseconds offset");

/** 发送消息的请求：声明记录类型与有效负载长度，剩余数组空间不算有效数据。 */
struct oslab_mq_message {
    /** 请求的消息类型。 */
    _Alignas(8) uint32_t requested_kind;
    /** payload 中实际有效的字节数，不能超过固定负载容量。 */
    uint32_t payload_length;
    /** 固定容量字节数组，不要求是 NUL 结尾字符串。 */
    uint8_t payload[64];
};
_Static_assert(sizeof(struct oslab_mq_message) == 72, "oslab_mq_message size");
_Static_assert(_Alignof(struct oslab_mq_message) == 8, "oslab_mq_message alignment");
_Static_assert(offsetof(struct oslab_mq_message, requested_kind) == 0, "oslab_mq_message.requested_kind offset");
_Static_assert(offsetof(struct oslab_mq_message, payload_length) == 4, "oslab_mq_message.payload_length offset");
_Static_assert(offsetof(struct oslab_mq_message, payload) == 8, "oslab_mq_message.payload offset");

/** 接收结果可为普通消息或任务完成通知；reserved_zero 按 ABI 必须为零。
 * source_task_id/completion_* 描述完成通知，不替代学生的任务管理结构。 */
struct oslab_mq_record {
    /** 记录种类：普通消息或任务完成通知。 */
    uint32_t kind;
    /** 有效负载字节数。 */
    uint32_t payload_length;
    /** 来源任务 ID。 */
    uint64_t source_task_id;
    /** 完成通知中的任务退出状态。 */
    int32_t completion_status;
    /** 正常退出或任务异常终止的原因标识。 */
    uint32_t completion_reason;
    /** 保留字段，按 ABI 置零。 */
    uint64_t reserved_zero;
    /** 普通消息负载；其有效部分由 payload_length 指定。 */
    uint8_t payload[64];
};
_Static_assert(sizeof(struct oslab_mq_record) == 96, "oslab_mq_record size");
_Static_assert(_Alignof(struct oslab_mq_record) == 8, "oslab_mq_record alignment");
_Static_assert(offsetof(struct oslab_mq_record, kind) == 0, "oslab_mq_record.kind offset");
_Static_assert(offsetof(struct oslab_mq_record, payload_length) == 4, "oslab_mq_record.payload_length offset");
_Static_assert(offsetof(struct oslab_mq_record, source_task_id) == 8, "oslab_mq_record.source_task_id offset");
_Static_assert(offsetof(struct oslab_mq_record, completion_status) == 16, "oslab_mq_record.completion_status offset");
_Static_assert(offsetof(struct oslab_mq_record, completion_reason) == 20, "oslab_mq_record.completion_reason offset");
_Static_assert(offsetof(struct oslab_mq_record, reserved_zero) == 24, "oslab_mq_record.reserved_zero offset");
_Static_assert(offsetof(struct oslab_mq_record, payload) == 32, "oslab_mq_record.payload offset");

/** MiniFS 镜像的磁盘字节布局：先检查 magic、版本、各偏移和容量，
 * 再按条目表读取文件；结构声明本身不保证输入镜像合法。 */
struct oslab_minifs_header {
    /** 8 字节格式标识。 */
    uint8_t magic[8];
    /** 镜像格式版本。 */
    uint16_t version;
    /** 头部字节数。 */
    uint16_t header_size;
    /** 每个目录项的字节数。 */
    uint16_t entry_size;
    /** 目录项文件名缓冲容量。 */
    uint16_t name_bytes;
    /** 当前镜像头声明的目录槽总数，解析时据此计算项表末尾。 */
    uint32_t entry_count;
    /** 普通文件创建使用的槽容量，专用文件槽的大小见各目录项。 */
    uint32_t slot_size;
    /** 从镜像起点到目录表的字节偏移。 */
    uint64_t entry_table_offset;
    /** 从镜像起点到文件数据区的字节偏移。 */
    uint64_t data_offset;
    /** 整个镜像的字节数。 */
    uint64_t image_size;
    /** v2 的保留标志，读入时必须为零。 */
    uint32_t flags;
    /** 保留字段，要求为零。 */
    uint32_t reserved0;
    /** 保留字段，要求为零。 */
    uint64_t reserved1;
};
_Static_assert(sizeof(struct oslab_minifs_header) == 64, "oslab_minifs_header size");
_Static_assert(_Alignof(struct oslab_minifs_header) == 8, "oslab_minifs_header alignment");
_Static_assert(offsetof(struct oslab_minifs_header, magic) == 0, "oslab_minifs_header.magic offset");
_Static_assert(offsetof(struct oslab_minifs_header, version) == 8, "oslab_minifs_header.version offset");
_Static_assert(offsetof(struct oslab_minifs_header, header_size) == 10, "oslab_minifs_header.header_size offset");
_Static_assert(offsetof(struct oslab_minifs_header, entry_size) == 12, "oslab_minifs_header.entry_size offset");
_Static_assert(offsetof(struct oslab_minifs_header, name_bytes) == 14, "oslab_minifs_header.name_bytes offset");
_Static_assert(offsetof(struct oslab_minifs_header, entry_count) == 16, "oslab_minifs_header.entry_count offset");
_Static_assert(offsetof(struct oslab_minifs_header, slot_size) == 20, "oslab_minifs_header.slot_size offset");
_Static_assert(offsetof(struct oslab_minifs_header, entry_table_offset) == 24, "oslab_minifs_header.entry_table_offset offset");
_Static_assert(offsetof(struct oslab_minifs_header, data_offset) == 32, "oslab_minifs_header.data_offset offset");
_Static_assert(offsetof(struct oslab_minifs_header, image_size) == 40, "oslab_minifs_header.image_size offset");
_Static_assert(offsetof(struct oslab_minifs_header, flags) == 48, "oslab_minifs_header.flags offset");
_Static_assert(offsetof(struct oslab_minifs_header, reserved0) == 52, "oslab_minifs_header.reserved0 offset");
_Static_assert(offsetof(struct oslab_minifs_header, reserved1) == 56, "oslab_minifs_header.reserved1 offset");

/** 固定长度文件条目，state 区分空槽/已用槽，file_length 界定实际内容长度。 */
struct oslab_minifs_entry {
    /** FREE/USED 槽状态。 */
    uint8_t state;
    /** 文件名的有效字节数。 */
    uint8_t name_length;
    /** 保留字段，要求为零。 */
    uint16_t reserved0;
    /** 实际可读字节数，不能超过此目录项自身的 capacity。 */
    uint32_t file_length;
    /** 固定容量名称字节数组，用 name_length 确定有效部分。 */
    uint8_t name[48];
    /** 数据槽相对镜像起点的字节偏移。 */
    uint32_t data_offset;
    /** 数据槽容量，按页对齐。 */
    uint32_t capacity;
};
_Static_assert(offsetof(struct oslab_minifs_entry, capacity) == 60, "oslab_minifs_entry.capacity offset");
_Static_assert(sizeof(struct oslab_minifs_entry) == 64, "oslab_minifs_entry size");
_Static_assert(_Alignof(struct oslab_minifs_entry) == 4, "oslab_minifs_entry alignment");
_Static_assert(offsetof(struct oslab_minifs_entry, state) == 0, "oslab_minifs_entry.state offset");
_Static_assert(offsetof(struct oslab_minifs_entry, name_length) == 1, "oslab_minifs_entry.name_length offset");
_Static_assert(offsetof(struct oslab_minifs_entry, reserved0) == 2, "oslab_minifs_entry.reserved0 offset");
_Static_assert(offsetof(struct oslab_minifs_entry, file_length) == 4, "oslab_minifs_entry.file_length offset");
_Static_assert(offsetof(struct oslab_minifs_entry, name) == 8, "oslab_minifs_entry.name offset");
_Static_assert(offsetof(struct oslab_minifs_entry, data_offset) == 56, "oslab_minifs_entry.data_offset offset");

/** spawn 的单个用户参数描述；bytes 保存用户地址的 64 位数值。
 * 内核必须检查地址和 length，再复制内容，不能信任用户指针或保留字段。 */
struct oslab_spawn_arg {
    /** 参数内容的用户虚拟地址。 */
    uint64_t bytes;
    /** 不含结尾 NUL 的内容字节数。 */
    uint32_t length;
    /** 保留字段，按 ABI 置零。 */
    uint32_t reserved_zero;
};
_Static_assert(sizeof(struct oslab_spawn_arg) == 16, "oslab_spawn_arg size");
_Static_assert(_Alignof(struct oslab_spawn_arg) == 8, "oslab_spawn_arg alignment");
_Static_assert(offsetof(struct oslab_spawn_arg, bytes) == 0, "oslab_spawn_arg.bytes offset");
_Static_assert(offsetof(struct oslab_spawn_arg, length) == 8, "oslab_spawn_arg.length offset");
_Static_assert(offsetof(struct oslab_spawn_arg, reserved_zero) == 12, "oslab_spawn_arg.reserved_zero offset");

#endif /* OSLAB_ABI_H */
