// 课程公开 ABI 的本地声明；类型和常量是内核与用户程序约定的接口，不能随意改布局。
#![no_std]
//! 已提供的课程 ABI 类型与常量，不实现系统调用。
//! repr(C) 与下方编译期 size/align/offset 检查共同保证 C/Rust 看到相同字节布局。
//! 内核仍需校验用户地址、长度和参数，不能直接把不可信指针当作 Rust 引用。

// 系统调用号：用户 ecall 时 a7 指定调用号，a0..a5 传参数，a0 接收结果。
/// 课程用户 ABI 给“读取或调整用户堆边界”分配的调用号，ecall 前写入 a7。
pub const SYS_BRK: usize = 214;
/// 课程用户 ABI 给“终止当前用户任务”分配的调用号，ecall 前写入 a7。
pub const SYS_EXIT: usize = 93;
/// 课程用户 ABI 给“创建普通文件”分配的调用号，ecall 前写入 a7。
pub const SYS_FILE_CREATE: usize = 1028;
/// 课程用户 ABI 给“删除指定文件”分配的调用号，ecall 前写入 a7。
pub const SYS_FILE_DELETE: usize = 1029;
/// 课程用户 ABI 给“读取整个文件”分配的调用号，ecall 前写入 a7。
pub const SYS_FILE_READ: usize = 1030;
/// 课程用户 ABI 给“写入整个文件”分配的调用号，ecall 前写入 a7。
pub const SYS_FILE_WRITE: usize = 1031;
/// 课程用户 ABI 给“创建消息队列”分配的调用号，ecall 前写入 a7。
pub const SYS_MQ_CREATE: usize = 1024;
/// 课程用户 ABI 给“销毁消息队列”分配的调用号，ecall 前写入 a7。
pub const SYS_MQ_DESTROY: usize = 1027;
/// 课程用户 ABI 给“从队列接收记录”分配的调用号，ecall 前写入 a7。
pub const SYS_MQ_RECV: usize = 1026;
/// 课程用户 ABI 给“发送普通消息”分配的调用号，ecall 前写入 a7。
pub const SYS_MQ_SEND: usize = 1025;
/// 课程用户 ABI 给“读取文件描述符”分配的调用号，ecall 前写入 a7。
pub const SYS_READ: usize = 63;
/// 课程用户 ABI 给“阻塞至睡眠期限”分配的调用号，ecall 前写入 a7。
pub const SYS_SLEEP: usize = 101;
/// 课程用户 ABI 给“创建子任务”分配的调用号，ecall 前写入 a7。
pub const SYS_SPAWN: usize = 1032;
/// 课程用户 ABI 给“向文件描述符写入”分配的调用号，ecall 前写入 a7。
pub const SYS_WRITE: usize = 64;
/// 课程用户 ABI 给“主动让出处理器”分配的调用号，ecall 前写入 a7。
pub const SYS_YIELD: usize = 124;

// 用户 ABI 的正数 errno 常量；错误返回按规范使用负值，成功值不能与错误混淆。
// 此域与 SBI 固件错误独立，即使名字或数字相同也不能直接转换。
/// 课程 errno 表中表示“参数总量超过上限”的正值，失败返回时取其负数。
pub const E2BIG: i64 = 7;
/// 课程 errno 表中表示“操作暂时无法完成”的正值，失败返回时取其负数。
pub const EAGAIN: i64 = 11;
/// 课程 errno 表中表示“文件描述符无效”的正值，失败返回时取其负数。
pub const EBADF: i64 = 9;
/// 课程 errno 表中表示“资源仍被占用”的正值，失败返回时取其负数。
pub const EBUSY: i64 = 16;
/// 课程 errno 表中表示“目标已经存在”的正值，失败返回时取其负数。
pub const EEXIST: i64 = 17;
/// 课程 errno 表中表示“地址不可访问”的正值，失败返回时取其负数。
pub const EFAULT: i64 = 14;
/// 课程 errno 表中表示“文件超过可容纳大小”的正值，失败返回时取其负数。
pub const EFBIG: i64 = 27;
/// 课程 errno 表中表示“队列等对象已移除”的正值，失败返回时取其负数。
pub const EIDRM: i64 = 43;
/// 课程 errno 表中表示“操作被中断”的正值，失败返回时取其负数。
pub const EINTR: i64 = 4;
/// 课程 errno 表中表示“参数无效”的正值，失败返回时取其负数。
pub const EINVAL: i64 = 22;
/// 课程 errno 表中表示“消息大小不符合接口要求”的正值，失败返回时取其负数。
pub const EMSGSIZE: i64 = 90;
/// 课程 errno 表中表示“名称过长”的正值，失败返回时取其负数。
pub const ENAMETOOLONG: i64 = 36;
/// 课程 errno 表中表示“指定条目不存在”的正值，失败返回时取其负数。
pub const ENOENT: i64 = 2;
/// 课程 errno 表中表示“输入不能作为程序装载”的正值，失败返回时取其负数。
pub const ENOEXEC: i64 = 8;
/// 课程 errno 表中表示“内存不足”的正值，失败返回时取其负数。
pub const ENOMEM: i64 = 12;
/// 课程 errno 表中表示“可用槽或存储空间耗尽”的正值，失败返回时取其负数。
pub const ENOSPC: i64 = 28;
/// 课程 errno 表中表示“系统调用或功能尚未实现”的正值，失败返回时取其负数。
pub const ENOSYS: i64 = 38;
/// 课程 errno 表中表示“结果超出可表示范围”的正值，失败返回时取其负数。
pub const EOVERFLOW: i64 = 75;
/// 课程 errno 表中表示“调用者无权执行该操作”的正值，失败返回时取其负数。
pub const EPERM: i64 = 1;

// 固定用户堆边界与 4 KiB 页粒度，供 brk 参数检查和页映射使用。
/// 用户 break 的最高合法字节地址。上方给固定用户栈和保护页留出空间。
pub const BRK_MAXIMUM: u64 = 274877771776;
/// Sv39 基础页有 12 位页内偏移，1 << 12 得到 4096 字节；按字节请求的 break 以此为分配粒度。
pub const BRK_PAGE_SIZE: u32 = 4096;
// MiniFS：头部和目录项定长，各目录项记录自身预分配数据槽的偏移与容量。
/// 镜像格式按 4096 字节对齐数据区及各文件槽，以便按页划分。
pub const MINIFS_DATA_ALIGNMENT: u32 = 4096;
/// 课程镜像中 64 字节头和 11 个 64 字节目录项能放入第一页，向上取整后数据从偏移 4096 开始。
pub const MINIFS_DATA_OFFSET: u32 = 4096;
/// 课程生产镜像有 4 个基础应用槽、4 个普通空槽和 3 个图形应用相关槽。挂载其他镜像时读取实际项数。
pub const MINIFS_ENTRY_COUNT: u32 = 11;
/// 格式 v2 的每条目录记录占 64 字节；据此从项表起点定位第 i 条。
pub const MINIFS_ENTRY_SIZE: u32 = 64;
/// v2 用状态字节 0 标记空闲目录项，可按槽容量挑选普通创建位置。
pub const MINIFS_ENTRY_STATE_FREE: u32 = 0;
/// v2 用状态字节 1 标记有效目录项，查找时还需匹配名称长度和字节。
pub const MINIFS_ENTRY_STATE_USED: u32 = 1;
/// 固定头占据镜像开头的 64 字节，目录表紧跟其后。
pub const MINIFS_ENTRY_TABLE_OFFSET: u32 = 64;
/// v2 固定头包含格式标识、几何尺寸及保留字段，共占 64 字节。
pub const MINIFS_HEADER_SIZE: u32 = 64;
/// 课程镜像字节数等于 4096 字节元数据区、8 个 100 KiB 槽、1 MiB、32 MiB 和 128 KiB 三个专用槽之和。
pub const MINIFS_IMAGE_SIZE: u32 = 35557376;
/// 64 字节目录项为名字留出 48 字节，实际占用由 name_length 指明。
pub const MINIFS_NAME_BYTES: u32 = 48;
/// 普通创建槽按课程镜像配置为 25 个 4 KiB 页。单个文件的实际容量取该项的 capacity。
pub const MINIFS_SLOT_SIZE: u32 = 102400;
/// 值 2 标识此版头部、目录项和预分配数据槽布局，解析前必须核对。
pub const MINIFS_VERSION: u32 = 2;
// 消息队列句柄槽号/代号、负载大小和任务完成记录标识；避免复用后的旧句柄误用。
/// 标签 1 表示用户任务通过 exit 正常终止，此时状态字段保存退出结果。
pub const MQ_COMPLETION_REASON_NORMAL_EXIT: u32 = 1;
/// 标签 2 表示用户任务因未能恢复的同步异常终止。
pub const MQ_COMPLETION_REASON_TASK_TRAP: u32 = 2;
/// 普通记录中固定的 64 字节负载数组；payload_length 指明其中有效的前缀。
pub const MQ_PAYLOAD_BYTES: u32 = 64;
/// 句柄低 32 位留给槽号；在最高符号位以下还剩 31 位记录复用代数。
pub const MQ_QUEUE_GENERATION_BITS: u32 = 31;
/// 31 位代数的最大正值为 2 的 31 次方减一。
pub const MQ_QUEUE_GENERATION_MAX: u32 = 2147483647;
/// 用 1 作为第一代，避开句柄中的保留代数 0。
pub const MQ_QUEUE_GENERATION_MIN: u32 = 1;
/// 课程 IPC 接口提供 16 个同时存在的队列槽，内核自己创建的队列也占一个。
pub const MQ_QUEUE_SLOTS: u32 = 16;
/// 公开句柄的低 32 位编码队列槽，取高位得到该槽本次使用的代数。
pub const MQ_QUEUE_SLOT_BITS: u32 = 32;
/// 公开 FIFO 队列容量为 16 条记录，入队前须检查空余位置。
pub const MQ_RECORDS_PER_QUEUE: u32 = 16;
/// 记录标签 1 表示发送者提供的普通字节消息，按有效长度解释 payload。
pub const MQ_RECORD_KIND_ORDINARY: u32 = 1;
/// 记录标签 2 留给任务结束通知，按 source_task_id 和完成字段解释。
pub const MQ_RECORD_KIND_TASK_COMPLETION: u32 = 2;
// spawn 参数和初始栈帧上限，以及任务 ID/完成原因的公开约定。
/// 标签 1 表示用户任务通过 exit 正常终止，此时状态字段保存退出结果。
pub const SPAWN_COMPLETION_REASON_NORMAL_EXIT: u32 = 1;
/// 标签 2 表示用户任务因未能恢复的同步异常终止。
pub const SPAWN_COMPLETION_REASON_TASK_TRAP: u32 = 2;
/// 初始 argv 的全部字符串连同逐串 NUL 共可使用 4096 字节，复制时要累计而非逐项独立检查。
pub const SPAWN_MAXIMUM_AGGREGATE_ARGUMENT_BYTES_INCLUDING_NULS: u32 = 4096;
/// 初始 argv 的课程上限是 32 个参数，`argv[0]` 也占一个位置。
pub const SPAWN_MAXIMUM_ARGC_INCLUDING_ARGV0: u32 = 32;
/// 单个参数的有效内容至多 255 字节，加一个终止 NUL 后至多占 256 字节。
pub const SPAWN_MAXIMUM_ARGUMENT_BYTES_EXCLUDING_NUL: u32 = 255;
/// 课程将初始用户栈帧限制在两页内，8192 字节同时容纳指针表、字符串与对齐填充。
pub const SPAWN_MAXIMUM_INITIAL_FRAME_BYTES: u32 = 8192;
/// 任务 ID 作为有符号 ABI 成功值返回，最高位留给负错误码，最大为 2 的 63 次方减一。
pub const SPAWN_TASK_ID_MAXIMUM: u64 = 9223372036854775807;
/// 从 1 开始分配真实任务 ID，0 留给无任务或内核上下文。
pub const SPAWN_TASK_ID_MINIMUM: u32 = 1;
/// 课程用 -1 填写异常终止通知的状态，由 completion_reason 将它与正常退出区分。
pub const SPAWN_TASK_TRAP_COMPLETION_STATUS: i32 = -1;
// RV64 调用寄存器索引：x17=a7，x10=a0；异常保存区可用这些索引定位参数。
/// 课程调用约定依次用 a0 至 a5 传六个机器字参数。
pub const SYSCALL_ARGUMENT_COUNT_MAX: u32 = 6;
/// RV64 的 a7 即整数寄存器 x17，陷阱处理从保存区此处取系统调用号。
pub const SYSCALL_NUMBER_REGISTER_INDEX: u32 = 17;
/// RV64 的 a0 即 x10，恢复 U 态前将结果写入对应保存槽。
pub const SYSCALL_RESULT_REGISTER_INDEX: u32 = 10;
// 用户参数容量、初始栈和保护页布局；保护页不能作为普通可访问栈页映射。
/// 课程用户 ABI 接受最多 32 个 argv 元素，末尾空指针另占一个指针槽。
pub const USER_ARGC_MAX: u32 = 32;
/// 每个 argv 字符串允许的内容长度为 255 字节，终止零另计。
pub const USER_ARG_BYTES_MAX: u32 = 255;
/// 全部参数字符串连同终止符最多占一页 4096 字节。
pub const USER_ARG_TOTAL_BYTES_MAX: u32 = 4096;
/// 固定栈下方保留一个不映射的 4 KiB 页，使向下越过栈底的访问触发故障。
pub const USER_STACK_GUARD_SIZE: u32 = 4096;
/// 固定用户栈覆盖 16 个 4 KiB 页，即 65536 字节，向低地址增长。
pub const USER_STACK_SIZE: u32 = 65536;
/// 用户地址布局指定的栈顶右开边界；建初始帧从此地址向下计算。
pub const USER_STACK_TOP: u64 = 274877841408;
// 镜像格式标识的 8 个原始字节，包含末尾 NUL。
/// 镜像起始的八个识别字节是 ASCII 的 OSLBFS2 和一个零字节，长度计入末尾的零。
pub const MINIFS_MAGIC: [u8; 8] = [79, 83, 76, 66, 70, 83, 50, 0];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
/// sleep 使用的时间记录；按 seconds/nanoseconds 组合解释，参数合法性由内核检查。
pub struct oslab_timespec {
    /// 秒数。
    pub seconds: i64,
    /// 秒内的纳秒部分。
    pub nanoseconds: i64,
}
const _: [(); 16] = [(); core::mem::size_of::<oslab_timespec>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_timespec>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_timespec, seconds)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_timespec, nanoseconds)];

#[repr(C, align(8))]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
/// 发送请求：指定普通消息类型和有效负载长度；填充字节不算有效内容。
pub struct oslab_mq_message {
    /// 请求的消息类型。
    pub requested_kind: u32,
    /// payload 中实际有效的字节数，不能超过固定负载容量。
    pub payload_length: u32,
    /// 固定容量字节数组，不要求是 NUL 结尾字符串。
    pub payload: [u8; 64],
}
const _: [(); 72] = [(); core::mem::size_of::<oslab_mq_message>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_mq_message>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_mq_message, requested_kind)];
const _: [(); 4] = [(); core::mem::offset_of!(oslab_mq_message, payload_length)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_mq_message, payload)];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
/// 接收记录：普通消息和任务完成通知共用固定布局，按 kind 解释字段。
pub struct oslab_mq_record {
    /// 记录种类：普通消息或任务完成通知。
    pub kind: u32,
    /// 有效负载字节数。
    pub payload_length: u32,
    /// 来源任务 ID。
    pub source_task_id: u64,
    /// 完成通知中的任务退出状态。
    pub completion_status: i32,
    /// 正常退出或任务异常终止的原因标识。
    pub completion_reason: u32,
    /// 保留字段，按 ABI 置零。
    pub reserved_zero: u64,
    /// 普通消息负载；其有效部分由 payload_length 指定。
    pub payload: [u8; 64],
}
const _: [(); 96] = [(); core::mem::size_of::<oslab_mq_record>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_mq_record>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_mq_record, kind)];
const _: [(); 4] = [(); core::mem::offset_of!(oslab_mq_record, payload_length)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_mq_record, source_task_id)];
const _: [(); 16] = [(); core::mem::offset_of!(oslab_mq_record, completion_status)];
const _: [(); 20] = [(); core::mem::offset_of!(oslab_mq_record, completion_reason)];
const _: [(); 24] = [(); core::mem::offset_of!(oslab_mq_record, reserved_zero)];
const _: [(); 32] = [(); core::mem::offset_of!(oslab_mq_record, payload)];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
/// MiniFS 镜像头：RV64 小端字段描述目录和数据槽；先验证再按偏移读取。
pub struct oslab_minifs_header {
    /// 8 字节格式标识。
    pub magic: [u8; 8],
    /// 镜像格式版本。
    pub version: u16,
    /// 头部字节数。
    pub header_size: u16,
    /// 每个目录项的字节数。
    pub entry_size: u16,
    /// 目录项文件名缓冲容量。
    pub name_bytes: u16,
    /// 当前镜像头声明的目录槽总数，解析时据此计算项表末尾。
    pub entry_count: u32,
    /// 普通文件创建使用的槽容量，专用文件槽的大小见各目录项。
    pub slot_size: u32,
    /// 从镜像起点到目录表的字节偏移。
    pub entry_table_offset: u64,
    /// 从镜像起点到文件数据区的字节偏移。
    pub data_offset: u64,
    /// 整个镜像的字节数。
    pub image_size: u64,
    /// v2 的保留标志，读入时必须为零。
    pub flags: u32,
    /// 保留字段，要求为零。
    pub reserved0: u32,
    /// 保留字段，要求为零。
    pub reserved1: u64,
}
const _: [(); 64] = [(); core::mem::size_of::<oslab_minifs_header>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_minifs_header>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_minifs_header, magic)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_minifs_header, version)];
const _: [(); 10] = [(); core::mem::offset_of!(oslab_minifs_header, header_size)];
const _: [(); 12] = [(); core::mem::offset_of!(oslab_minifs_header, entry_size)];
const _: [(); 14] = [(); core::mem::offset_of!(oslab_minifs_header, name_bytes)];
const _: [(); 16] = [(); core::mem::offset_of!(oslab_minifs_header, entry_count)];
const _: [(); 20] = [(); core::mem::offset_of!(oslab_minifs_header, slot_size)];
const _: [(); 24] = [(); core::mem::offset_of!(oslab_minifs_header, entry_table_offset)];
const _: [(); 32] = [(); core::mem::offset_of!(oslab_minifs_header, data_offset)];
const _: [(); 40] = [(); core::mem::offset_of!(oslab_minifs_header, image_size)];
const _: [(); 48] = [(); core::mem::offset_of!(oslab_minifs_header, flags)];
const _: [(); 52] = [(); core::mem::offset_of!(oslab_minifs_header, reserved0)];
const _: [(); 56] = [(); core::mem::offset_of!(oslab_minifs_header, reserved1)];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
/// MiniFS 定长目录项：槽位状态、名称长度和文件长度决定如何解释数据槽。
pub struct oslab_minifs_entry {
    /// FREE/USED 槽状态。
    pub state: u8,
    /// 文件名的有效字节数。
    pub name_length: u8,
    /// 保留字段，要求为零。
    pub reserved0: u16,
    /// 实际可读字节数，不能超过此目录项自身的 capacity。
    pub file_length: u32,
    /// 固定容量名称字节数组，用 name_length 确定有效部分。
    pub name: [u8; 48],
    /// 数据槽相对镜像起点的字节偏移。
    pub data_offset: u32,
    /// 数据槽容量，按页对齐。
    pub capacity: u32,
}
const _: [(); 64] = [(); core::mem::size_of::<oslab_minifs_entry>()];
const _: [(); 4] = [(); core::mem::align_of::<oslab_minifs_entry>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_minifs_entry, state)];
const _: [(); 1] = [(); core::mem::offset_of!(oslab_minifs_entry, name_length)];
const _: [(); 2] = [(); core::mem::offset_of!(oslab_minifs_entry, reserved0)];
const _: [(); 4] = [(); core::mem::offset_of!(oslab_minifs_entry, file_length)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_minifs_entry, name)];
const _: [(); 56] = [(); core::mem::offset_of!(oslab_minifs_entry, data_offset)];
const _: [(); 60] = [(); core::mem::offset_of!(oslab_minifs_entry, capacity)];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
/// spawn 的单个参数描述：bytes 是用户虚拟地址数值，而不是内核可直接解引用的指针。
pub struct oslab_spawn_arg {
    /// 参数内容的用户虚拟地址。
    pub bytes: u64,
    /// 不含结尾 NUL 的内容字节数。
    pub length: u32,
    /// 保留字段，按 ABI 置零。
    pub reserved_zero: u32,
}
const _: [(); 16] = [(); core::mem::size_of::<oslab_spawn_arg>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_spawn_arg>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_spawn_arg, bytes)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_spawn_arg, length)];
const _: [(); 12] = [(); core::mem::offset_of!(oslab_spawn_arg, reserved_zero)];
