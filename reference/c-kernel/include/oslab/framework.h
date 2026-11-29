/** @file
 * @brief 从内核入口到串口、行输入、固定堆和固件调用。
 *
 * 先在 src/main.c 找到 oslab_main()。实验一要写的三个函数在本页
 * “串口收发”一节。格式化输出和行输入都要用到它们，实现在 lib/uart/。
 */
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

/** 启动汇编已启用 Sv39，准备好栈和堆。内核从这里接手，不返回。 */
__attribute__((noreturn)) void oslab_main(void);

/** 固件交给启动汇编的设备树物理地址。先映射，再核对头部和长度。 */
extern uintptr_t oslab_firmware_dtb_phys;

/** @name 串口收发
 * 原样传递每个字节。回车、换行和退格都留给上层处理。
 * @{ */

/** 等到 THRE 置位，向 THR 写一个字节就返回。此时线路可能仍在发送。 */
void oslab_uart_put(uint8_t byte);

/** DR 为 0 时立即返回 -1。有数据时只读一次 RBR，返回 0 到 255，收到 NUL 返回 0。 */
int32_t oslab_uart_try_get(void);

/** 等到 TEMT 置位。关机前用它等最后几个字节发完。 */
void oslab_uart_flush(void);

/** @} */

/** @name 格式化输出和行输入
 * @{ */

/** @brief 一边格式化，一边调用 oslab_uart_put()。
 *
 * 支持 `%%`、`%c`、`%s`、`%d`、`%u` 和 `%x`。整数只接收 int 或
 * unsigned int，不能直接传 64 位地址。没有宽度、精度和长度修饰符。
 * 空字符串指针按 `(null)` 输出。末尾不加换行，也不调用 oslab_uart_flush()。
 *
 * @return 已交给串口的字节数。格式串为空指针、格式不支持或计数溢出时
 * 返回 -1，出错前发出的内容仍然可见。
 */
int oslab_printf(const char *format, ...);

/** 轮询一次后，根据结果决定是否已经读完这一行。 */
enum oslab_line_result {
    OSLAB_LINE_PENDING = 0,      /**< 还没读到行尾，下次继续。 */
    OSLAB_LINE_READY = 1,        /**< 读到完整一行，缓冲区里不含行尾。 */
    OSLAB_LINE_OVERFLOW = 2,     /**< 行太长，已丢掉多余字节并读过行尾。 */
    OSLAB_LINE_NUL = 3,          /**< 刚读到 NUL。保留前面的字节，下次接着读同一行。 */
    OSLAB_LINE_BAD_ARGUMENT = 4, /**< 参数无效，没从串口取走字节。 */
};

/** 一行可能分好几次到达。两次 poll 之间请保留这个结构和缓冲区。 */
struct oslab_line_reader {
    char *buffer;    /**< 调用者提供的缓冲区。 */
    size_t capacity; /**< 总容量，含结尾的 NUL。 */
    size_t length;   /**< 当前内容的字节数，不计结尾的 NUL。 */
    bool discarding; /**< 本行已放不下，继续读到行尾为止。 */
    bool ready;      /**< 上一行仍可读取，下次 poll 再清空。 */
    bool skip_lf;    /**< 刚遇到 CR，若下一个字节是 LF，两者算一个行尾。 */
};

/** @brief 准备一个空行。长度为 16 的缓冲区最多可以存 15 个输入字节。
 * @return 成功返回 OSLAB_LINE_PENDING。任一指针为空或容量为 0 时返回
 * OSLAB_LINE_BAD_ARGUMENT。
 */
enum oslab_line_result oslab_line_reader_init(
    struct oslab_line_reader *reader,
    char *buffer,
    size_t capacity
);

/** @brief 处理已经到达的字节。没有新输入时立即返回。
 *
 * CR、LF、CRLF 都能结束一行。BS 和 DEL 每次删一个字节。
 * 行太长时一直丢弃到行尾，避免把后半行误当成下一条命令。
 *
 * 除参数错误外，每次都把留下的字节数写入 out_length，内容以 NUL 结尾。
 * 收到 READY 或 OVERFLOW 后，先用完或复制这一行，再调用本函数。
 */
enum oslab_line_result oslab_line_reader_poll(
    struct oslab_line_reader *reader,
    size_t *out_length
);

/** @} */

/** @name 固定的 16 MiB 内核堆
 * 启动时就能按字节分配。实验四管理物理页时要把这个区域留出来。
 * @{ */
#define OSLAB_KERNEL_HEAP_DEFAULT_ALIGNMENT ((size_t)16) /**< 默认按 16 字节对齐。 */
#define OSLAB_KERNEL_HEAP_MAX_ALIGNMENT ((size_t)4096)   /**< 最大对齐为一页。 */

/** @brief 申请 size 字节。alignment 传 0 取默认值，也可以传 16 到 4096 之间的 2 的幂。
 * @return 成功返回首地址。长度为 0、对齐无效、计算溢出或空间不足时返回 NULL。
 */
void *oslab_heap_alloc(size_t size, size_t alignment);

/** 传入分配时得到的原指针，整块归还一次。传 NULL 没有影响。 */
void oslab_heap_free(void *pointer);

/** 返回初始化时的堆区总字节数。分配和释放不会改变它。初始化前返回 0。 */
size_t oslab_heap_usable_bytes(void);

/** 启动汇编调用一次。布局无效或重复初始化时返回 false，已有分配保持原样。 */
bool oslab_heap_initialize(void);

/** @} */

/** @name 内存操作
 * 调用前要保证整段可读或可写。涉及用户地址时还要查页表、核对权限。
 * 填充和复制都返回原来的目的地址。
 * @{ */

/** 将每个字节填为 value 的低 8 位。 */
void *memset(void *destination, int value, size_t bytes);
/** 复制两个互不重叠的区间。 */
void *memcpy(void *destination, const void *source, size_t bytes);
/** 两个区间可以重叠，例如在行首插入一个字符时，把原来的内容向右移一格。 */
void *memmove(void *destination, const void *source, size_t bytes);
/** 按无符号字节比较。第一处差异决定结果的正负，全部相等返回 0。 */
int memcmp(const void *left, const void *right, size_t bytes);

/** @} */

/** @name 从 S 态调用 OpenSBI
 * a7 选扩展，a6 选功能。固件返回的错误值和用户系统调用的错误码分开解释。
 * @{ */
#define OSLAB_SBI_EID_BASE 0x10UL       /**< 查询版本和可用扩展。 */
#define OSLAB_SBI_EID_TIME 0x54494d45UL /**< 设置时钟中断。 */
#define OSLAB_SBI_EID_SRST 0x53525354UL /**< 关机或重启。 */
#define OSLAB_SBI_SRST_TYPE_SHUTDOWN UINT32_C(0) /**< 关机。 */
#define OSLAB_SBI_SRST_REASON_NONE UINT32_C(0)   /**< 正常结束。 */

#define OSLAB_SBI_SUCCESS 0L                    /**< 调用成功。 */
#define OSLAB_SBI_ERR_FAILED (-1L)              /**< 其他失败。 */
#define OSLAB_SBI_ERR_NOT_SUPPORTED (-2L)       /**< 不支持此操作。 */
#define OSLAB_SBI_ERR_INVALID_PARAM (-3L)       /**< 参数无效。 */
#define OSLAB_SBI_ERR_DENIED (-4L)              /**< 操作被拒绝。 */
#define OSLAB_SBI_ERR_INVALID_ADDRESS (-5L)     /**< 地址无效。 */
#define OSLAB_SBI_ERR_ALREADY_AVAILABLE (-6L)   /**< 已经可用。 */
#define OSLAB_SBI_ERR_ALREADY_STARTED (-7L)     /**< 已经启动。 */
#define OSLAB_SBI_ERR_ALREADY_STOPPED (-8L)     /**< 已经停止。 */
#define OSLAB_SBI_ERR_NO_SHMEM (-9L)            /**< 没有可用的共享内存。 */
#define OSLAB_SBI_ERR_INVALID_STATE (-10L)      /**< 当前状态不允许此操作。 */
#define OSLAB_SBI_ERR_BAD_RANGE (-11L)          /**< 范围无效。 */
#define OSLAB_SBI_ERR_TIMEOUT (-12L)            /**< 等待超时。 */
#define OSLAB_SBI_ERR_IO (-13L)                 /**< 输入输出失败。 */
#define OSLAB_SBI_ERR_DENIED_LOCKED (-14L)      /**< 目标已锁定，操作被拒绝。 */

/** 先检查 error。只有调用成功且该功能定义了结果时，才读取 value。 */
typedef struct OslabSbiRet {
    long error;          /**< a0 中的有符号状态值。 */
    unsigned long value; /**< a1 中的结果。 */
} OslabSbiRet;
typedef OslabSbiRet oslab_sbi_word_result_t;

/** 查询 SBI 规范版本。第 30 至 24 位是主版本，低 24 位是次版本。 */
OslabSbiRet oslab_sbi_base_get_spec_version(void);
/** 查询扩展号 eid。调用成功后，value 非零表示支持该扩展。 */
OslabSbiRet oslab_sbi_base_probe_extension(unsigned long eid);
/** 将下一次时钟中断设在 time 达到 absolute_ticks 时。这里传绝对期限，忽略 value。 */
OslabSbiRet oslab_sbi_time_set_timer(uint64_t absolute_ticks);
/** 请求固件关机或复位。成功时不会返回，失败时检查 error。 */
OslabSbiRet oslab_sbi_system_reset(uint32_t reset_type, uint32_t reset_reason);

/** 固件实现编号。 */
oslab_sbi_word_result_t oslab_sbi_get_impl_id(void);
/** 固件自己的版本号，编码方式由实现决定。 */
oslab_sbi_word_result_t oslab_sbi_get_impl_version(void);
/** 处理器厂商编号。 */
oslab_sbi_word_result_t oslab_sbi_get_mvendorid(void);
/** 处理器架构编号。 */
oslab_sbi_word_result_t oslab_sbi_get_marchid(void);
/** 处理器实现编号。 */
oslab_sbi_word_result_t oslab_sbi_get_mimpid(void);

/** @} */

#ifdef __cplusplus
}
#endif
#endif /* OSLAB_FRAMEWORK_H */
