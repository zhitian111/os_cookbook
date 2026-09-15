/** @file
 * 已提供的工程基础接口，实现位于 lib/ 和 boot/start.S。
 * 学生从 src/main.c 编写内核；这里的原始UART三个符号需要学生实现。
 * 头文件只声明接口，不规定学生的模块划分。 */
#ifndef OSLAB_FRAMEWORK_H
#define OSLAB_FRAMEWORK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <oslab/abi.h>
#include <oslab/platform.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 内核入口与固件信息：启动汇编完成地址空间、栈与堆初始化后调用
 * oslab_main；其函数体由学生维护，按 noreturn 约定不能返回启动代码。 */
/**
 * @brief 由启动汇编交接到本语言的内核主入口，栈和固定堆已经可用。
 * @note 正常流程不返回启动汇编。
 */
__attribute__((noreturn)) void oslab_main(void);

/** 固件传入的设备树物理地址。物理地址不是可直接解引用的高位虚拟指针；
 * 学生需要先建立相应映射并验证设备树头、长度，再读取设备信息。 */
extern uintptr_t oslab_firmware_dtb_phys;

/* 已提供的固定内核堆 */
/* 这是已提供的字节堆，不是实验中需要实现的物理页分配器。
 * alignment 为 0 时使用默认 16 字节；有效显式对齐为 16..4096 的二次幂。
 * size 为 0、对齐无效或空间不足时分配返回 NULL；释放 NULL 不产生效果。
 * 地址边界由内部 lib/heap/layout.h 与链接脚本维护，调用者无需硬编码。 */
/** 分配器切块和布局默认按 16 字节对齐，在 RV64 足以放入空闲块的长度和后继指针。 */
#define OSLAB_KERNEL_HEAP_DEFAULT_ALIGNMENT ((size_t)16)
/** 课程固定堆接受的最大显式对齐是一页，即 4096 字节。 */
#define OSLAB_KERNEL_HEAP_MAX_ALIGNMENT ((size_t)4096)

/**
 * @brief 从固定堆取出一块满足对齐要求的独占区域。
 * @param size 请求的可用载荷字节数，不包含分配头和对齐填充。
 * @param alignment 请求的字节对齐；0 取默认 16，显式值须为 16～4096 的二次幂。
 * @return 大小为零、对齐无效或空间不足返回 NULL，成功返回载荷首址。
 */
void *oslab_heap_alloc(size_t size, size_t alignment);
/**
 * @brief 归还一整块此前成功取得的载荷，与地址连续的空闲邻块合并。
 * @param pointer 本堆交付且仍然活跃的原始载荷指针；空指针可以直接传入。
 */
void oslab_heap_free(void *pointer);
/* 返回整个可用堆区间的容量，不是当前剩余空闲字节数。 */
/**
 * @brief 查询已经初始化的整个堆区间容量。
 * @return 返回总字节数，尚未初始化时为零。
 */
size_t oslab_heap_usable_bytes(void);

/* 启动使用的堆初始化 */
/* 启动代码在高位映射可用后、进入 oslab_main 前调用一次。
 * 成功初始化后才能分配；重复初始化返回 false，不重置已有分配。 */
/**
 * @brief 在高位映射生效后核对链接边界并建立初始空闲链表。
 * @return 首次建立成功为 true，重复调用或布局无效为 false。
 */
bool oslab_heap_initialize(void);

/* 基础内存操作 */
/* freestanding 内核没有宿主 libc，这个已提供的逐字节填充也供编译器和
 * 原生测试对象调用。写入 value 的低 8 位，返回原 destination。 */
/**
 * @brief 将目的区指定数量的字节填为同一个低八位值。
 * @param destination 容纳完整结果的可写目的区间。
 * @param value 写入各目的字节的值，截取低八位。
 * @param bytes 此次操作的字节数。
 * @return 返回原始目的地址。
 */
void *memset(void *destination, int value, size_t bytes);
/**
 * @brief 按递增字节地址复制两个不重叠的区间。
 * @param destination 容纳完整结果的可写目的区间。
 * @param source 提供要复制字节的只读源区间。
 * @param bytes 此次操作的字节数。
 * @return 返回原始目的地址。
 */
void *memcpy(void *destination, const void *source, size_t bytes);
/**
 * @brief 复制可能重叠的两个字节区间，按地址关系选择安全的方向。
 * @param destination 容纳完整结果的可写目的区间。
 * @param source 提供要复制字节的只读源区间。
 * @param bytes 此次操作的字节数。
 * @return 返回原始目的地址。
 */
void *memmove(void *destination, const void *source, size_t bytes);
/**
 * @brief 按无符号字节顺序比较两个区间。
 * @param left 参与比较的第一个只读区间。
 * @param right 参与比较的第二个只读区间。
 * @param bytes 此次操作的字节数。
 * @return 首处差异决定正负，相等时返回零。
 */
int memcmp(const void *left, const void *right, size_t bytes);

/* SBI 薄封装：通过 ecall 请求 OpenSBI 固件服务，内核仍运行于 S-mode。
 * BASE 查询能力，TIME 设置绝对时钟计数期限，SRST 请求关机/重启。
 * 这些服务不会替学生建立陷阱入口、处理中断或执行调度。 */
/** SBI 规范将 0x10 分给基础扩展，a7 放此值，a6 再选择具体查询。 */
#define OSLAB_SBI_EID_BASE 0x10UL
/** SBI 扩展编号由 ASCII 的 TIME 四字节组成，用于设置绝对计时期限。 */
#define OSLAB_SBI_EID_TIME 0x54494d45UL
/** SBI 扩展编号由 ASCII 的 SRST 四字节组成，用于请求系统复位。 */
#define OSLAB_SBI_EID_SRST 0x53525354UL
/** SRST 的类型 0 表示关闭系统，复位原因另行传递。 */
#define OSLAB_SBI_SRST_TYPE_SHUTDOWN UINT32_C(0)
/** SRST 的原因 0 表示无附加原因。 */
#define OSLAB_SBI_SRST_REASON_NONE UINT32_C(0)

/** SBI 在 a0 返回 0 表示成功，随后可按所调用的功能解释 a1。 */
#define OSLAB_SBI_SUCCESS 0L
/** SBI 规范在返回寄存器 a0 中用此负数表示“通用失败”。 */
#define OSLAB_SBI_ERR_FAILED (-1L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“不支持所请求功能”。 */
#define OSLAB_SBI_ERR_NOT_SUPPORTED (-2L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“参数无效”。 */
#define OSLAB_SBI_ERR_INVALID_PARAM (-3L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“固件拒绝请求”。 */
#define OSLAB_SBI_ERR_DENIED (-4L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“传入的地址无效”。 */
#define OSLAB_SBI_ERR_INVALID_ADDRESS (-5L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“资源已可用”。 */
#define OSLAB_SBI_ERR_ALREADY_AVAILABLE (-6L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“目标已启动”。 */
#define OSLAB_SBI_ERR_ALREADY_STARTED (-7L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“目标已停止”。 */
#define OSLAB_SBI_ERR_ALREADY_STOPPED (-8L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“共享内存不可用”。 */
#define OSLAB_SBI_ERR_NO_SHMEM (-9L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“当前状态不允许该操作”。 */
#define OSLAB_SBI_ERR_INVALID_STATE (-10L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“请求范围无效”。 */
#define OSLAB_SBI_ERR_BAD_RANGE (-11L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“操作超时”。 */
#define OSLAB_SBI_ERR_TIMEOUT (-12L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“输入输出失败”。 */
#define OSLAB_SBI_ERR_IO (-13L)
/** SBI 规范在返回寄存器 a0 中用此负数表示“资源锁定导致请求被拒绝”。 */
#define OSLAB_SBI_ERR_DENIED_LOCKED (-14L)

/** error 原样保留 SBI 错误码，与用户系统调用的 errno 分属两个接口。
 * value 是固件返回的 a1；error 非零时通常未定义，不能继续当有效结果用。 */
typedef struct OslabSbiRet {
    /** 固件在 a0 中返回的有符号 SBI 状态。 */
    long error;
    /** 来自 a1 的机器字，调用者先检查 error。 */
    unsigned long value;
} OslabSbiRet;
/** 返回一个机器字查询值和 SBI 状态的接口共用此别名，布局与 OslabSbiRet 相同。 */
typedef OslabSbiRet oslab_sbi_word_result_t;

/* 所有封装均返回 RV64 的 error/value 双字结果，调用者先检查 error。 */
/**
 * @brief 查询固件支持的SBI规范版本。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
OslabSbiRet oslab_sbi_base_get_spec_version(void);
/**
 * @brief 探测目标扩展是否可用。
 * @param eid SBI 扩展 ID，或探测接口要查询的目标扩展 ID。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
OslabSbiRet oslab_sbi_base_probe_extension(unsigned long eid);
/**
 * @brief 设置绝对 time 计数截止值，由内核处理随后的 S 态时钟中断。
 * @param absolute_ticks 以 time 计数器为基准的绝对截止 tick。
 * @return error 为零表示固件已接受新的期限。
 */
OslabSbiRet oslab_sbi_time_set_timer(uint64_t absolute_ticks);
/**
 * @brief 先排序内存与 I/O，再请求固件执行系统复位。
 * @param reset_type SRST 复位类别，0 请求关机。
 * @param reset_reason SRST 原因代码，0 表示没有附加原因。
 * @return 正常关机或复位不会返回；失败时可从 error 取得固件错误。
 */
OslabSbiRet oslab_sbi_system_reset(uint32_t reset_type, uint32_t reset_reason);

/**
 * @brief 查询SBI固件实现标识。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_impl_id(void);
/**
 * @brief 查询该固件实现自己的版本。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_impl_version(void);
/**
 * @brief 查询处理器厂商编号。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_mvendorid(void);
/**
 * @brief 查询处理器架构编号。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_marchid(void);
/**
 * @brief 查询处理器实现编号。
 * @return 先检查 SBI error，成功后才可解释 value。
 */
oslab_sbi_word_result_t oslab_sbi_get_mimpid(void);

/* 需要由内核实现的原始UART接口 */
/* 这三个符号需要学生为真实 UART 实现，并由下方已提供的控制台库调用。
 * try_get 非阻塞：-1 表示暂无输入，0..255 表示已取走一个字节；0 是真实
 * NUL 字节，不能当作“无输入”。put 原样发送 8 位字节；flush 等待发送完成。
 * 本头文件及格式化/行输入库没有提供硬件 UART 驱动。 */
/**
 * @brief 轮询至发送保持寄存器能接收数据后，按原值发送一个字节。
 * @param byte 原始八位字节，包括数值 0。
 */
void oslab_uart_put(uint8_t byte);
/**
 * @brief 检查一次接收状态，有数据时取走一个字节。
 * @return 返回 0～255；暂无数据立即返回 -1，成功读入 NUL 的结果为 0。
 */
int32_t oslab_uart_try_get(void);
/** @brief 等待发送保持部分和移位寄存器都空，再把控制权交回调用者。 */
void oslab_uart_flush(void);

/* 已提供的格式化与行输入支持 */
/* 已提供的简化 printf 支持 %% %c %s %d %u %x；不支持宽度、精度、
 * 长度修饰或浮点数。返回交给 oslab_uart_put 的原始字节数；格式为 NULL、
 * 出现不支持的格式或计数溢出时返回 -1，已发送的字节不会撤回。 */
/**
 * @brief 在 UART 上依次发送格式化的字节。
 * @param format 以 NUL 终止的格式串，转换说明决定后续可变实参类型。
 * @param ... 与转换说明类型一致的可变实参。
 * @return 返回已发送字节数，计数溢出或格式无效时返回 -1，已发送部分仍然可见。
 */
int oslab_printf(const char *format, ...);

/** 一次非阻塞行读取的公开结果值。一次调用可能只取得行前缀，调用者应保留读取器继续轮询。 */
enum oslab_line_result {
    /** 读者初始化完成或目前尚无行结束符，继续轮询同一个读者。 */
    OSLAB_LINE_PENDING = 0,
    /** 已遇到 CR 或 LF，可读取完整的 NUL 结尾行。 */
    OSLAB_LINE_READY = 1,
    /** 输入超过容量，已丢弃其余字节至行末，缓冲保留可容纳的前缀。 */
    OSLAB_LINE_OVERFLOW = 2,
    /** 收到了值为零的输入字节；保留原行并单独报告。 */
    OSLAB_LINE_NUL = 3,
    /** 读者、缓冲、容量或必要输出位置无效，本次无法读取。 */
    OSLAB_LINE_BAD_ARGUMENT = 4,
};

/** 每个读取器保存一行的状态，缓冲区由调用者持有并保证整个读取期间有效。
 * discarding 表示行已超容量，ready 表示上一行已结束，skip_lf 用于合并 CRLF。 */
struct oslab_line_reader {
    /** 由调用者持有的行缓冲，保留前缀以 NUL 终止。 */
    char *buffer;
    /** 整个缓冲的字节数，含结尾的 NUL。 */
    size_t capacity;
    /** 当前可见前缀的字节数，排除结尾的 NUL。 */
    size_t length;
    /** 容量耗尽后丢弃后续普通字节，直到遇到行尾。 */
    bool discarding;
    /** 上一轮已经交付一行；下次轮询才清空其内容。 */
    bool ready;
    /** 上一行以 CR 结束，仅吞掉紧随其后的 LF。 */
    bool skip_lf;
};

/* capacity 包含末尾的 NUL，至少为 1；初始化只设置状态，不等待输入。 */
/**
 * @brief 为借用的可写缓冲建立空行状态，容量必须包含末尾 NUL。
 * @param reader 跨轮询保存当前行的状态对象。
 * @param buffer 调用者保存至本行读取结束的可写字节缓冲。
 * @param capacity 缓冲区可容纳的总字节数。
 * @return 可继续轮询时返回 PENDING，参数无效时返回 BAD_ARGUMENT。
 */
enum oslab_line_result oslab_line_reader_init(
    struct oslab_line_reader *reader,
    char *buffer,
    size_t capacity
);

/* 一次 poll 消费当前可读字节，无输入即返回 PENDING，不等待未来输入。
 * CR/LF 结束一行，CR 紧随的一个 LF 被吞掉；BS/DEL 删除一个缓冲字节。
 * NUL 单独报告且不插入字符串。超容量后保留前缀并丢弃到行末，届时返回
 * OVERFLOW。out_length 报告保留前缀长度，缓冲区始终以 NUL 结束。
 * READY/OVERFLOW 后下一次 poll 开始新行，请先使用或复制上一行结果。 */
/**
 * @brief 消费当前可读字节，保留未结束的行供下次轮询。
 * @param reader 跨轮询保存当前行的状态对象。
 * @param out_length 写回当前保留前缀的有效字节数，末尾 NUL 另计。
 * @return 报告等待、行结束、超容量行、内嵌 NUL 或参数无效。
 */
enum oslab_line_result oslab_line_reader_poll(
    struct oslab_line_reader *reader,
    size_t *out_length
);

#ifdef __cplusplus
}
#endif
#endif /* OSLAB_FRAMEWORK_H */
