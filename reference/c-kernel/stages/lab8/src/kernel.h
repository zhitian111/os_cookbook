/** @file
 * @brief C 内核共用的地址布局、寄存器访问及内部函数声明。
 */
/* C参考实现的内部公共定义。公开ABI仍以include/oslab头文件为准。 */
#ifndef REFERENCE_KERNEL_H
#define REFERENCE_KERNEL_H
#include <oslab/framework.h>
#include <oslab/memory.h>
#include <oslab/core-services.h>
#include <oslab/judge.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
/** @brief Sv39 最小页 2^12 字节；页内偏移占 12 位。 */
#define PAGE_BYTES UINT64_C(4096)
/** @brief 固定机器的内核高位链接起址减去物理装载起址，用于两种别名之间换算。 */
#define KERNEL_OFFSET UINT64_C(0xffffffbf80000000)
/** @brief 课程用户区从 0x10000 开始，低 64 KiB 留空，空指针及低地址不映射为普通用户页。 */
#define USER_LOW UINT64_C(0x10000)
/** @brief 课程用户地址上界 0x3fffff0000；用户栈从这一上界向低地址增长。 */
#define USER_HIGH UINT64_C(0x3fffff0000)
/** @brief 课程保留 16 个 4 KiB 栈页，栈底等于 USER_STACK_TOP 减 64 KiB。 */
#define USER_STACK_LOW UINT64_C(0x3ffffe0000)
/** @brief 课程用户地址上界 0x3fffff0000；用户栈从这一上界向低地址增长。 */
#define USER_STACK_TOP UINT64_C(0x3fffff0000)
/** @brief 用户栈低端再向下的一页为保护页，装载段与堆不得越入。 */
#define USER_GUARD UINT64_C(0x3ffffdf000)
/** @brief 汇编与 C 共享的陷阱现场，字段顺序决定汇编偏移。 */
struct trap_frame {
    uint64_t x[32], /**< 按架构编号保存 x0～x31 的 RV64 通用寄存器，每项八字节。 */
        sstatus, /**< 陷阱时的状态寄存器，含返回特权级与中断使能信息。 */
        sepc, /**< 陷阱返回后恢复执行的指令地址。 */
        scause, /**< 最高位标识中断，低位给出异常或中断原因。 */
        stval, /**< 由硬件提供的附加信息，如触发地址错误的地址。 */
        kernel_sp; /**< 返回 U 后放入 sscratch 的 S 栈顶，返回 S 时使用零哨兵。 */
} __attribute__((aligned(16)));
/* 32 个通用寄存器加五个双字为 296 字节，按栈的 16 字节要求向上取整为 304。 */
_Static_assert(sizeof(struct trap_frame) == 304, "陷阱帧须与汇编一致");
/**
 * @brief 读取硬件 time 计数器的当前值。
 * @return 平台时基的原始 tick 数。
 */
static inline uint64_t ticks_now(void) {
    /* n：从 rdtime 读出的原始 tick。 */
    uint64_t n;
    __asm__ volatile("rdtime %0" : "=r"(n));
    return n;
}
/**
 * @brief 读取本 hart 正在使用的地址转换配置。
 * @return 完整 satp 值，包含 MODE、ASID 和根表物理页号。
 */
static inline uint64_t satp_read(void) {
    /* n：csrr 取得的完整 satp 位模式。 */
    uint64_t n;
    __asm__ volatile("csrr %0, satp" : "=r"(n));
    return n;
}
/** @brief 清除 sstatus.SIE，全局屏蔽当前 hart 在 S 态接收的中断。 */
static inline void irq_off(void) {
    /* sstatus 位 1 对应 SIE，掩码 2 只修改该位。 */
    __asm__ volatile("csrci sstatus, 2" ::: "memory");
}
/** @brief 在页表写入后执行全地址、全 ASID 的本地地址翻译同步。 */
static inline void tlb_all(void) {
    __asm__ volatile("sfence.vma" ::: "memory");
}
/** @brief 执行 fence.i，使本 hart 随后的取指能看见已写入的指令。 */
static inline void instruction_fence(void) {
    __asm__ volatile("fence.i" ::: "memory");
}
/**
 * @brief 将内核错误原因写到串口并结束本次运行。
 * @param message 说明失败原因的 NUL 结尾内核字符串。
 */
_Noreturn void kernel_fail(const char *message);
/** @brief 关闭 S 态中断、排空串口，再通过 SBI 请求关闭机器；固件返回时停驻。 */
_Noreturn void kernel_shutdown(void);
/**
 * @brief 按原顺序将内核缓冲区逐字节送入 UART，保留嵌入的零字节。
 * @param bytes 待发送的内核源缓冲区，可以含零字节。
 * @param length 可使用或请求处理的字节数。
 */
void uart_write(const void *bytes, size_t length);
/** @brief 设置直接模式 stvec，并按 S 态执行约定将 sscratch 清零。 */
void trap_install(void);
/**
 * @brief 查询当前 hart 是否处于同步 U 执行事务中。
 * @return true 表示已有调用者等待此用户现场返回。
 */
bool user_running(void);
/**
 * @brief 识别当前同步 U 执行产生的陷阱，处理退出、故障或可恢复事件。
 * @param frame 同步 U 执行期间的陷阱现场，处理器先检查来源与原因，仅在 U 态 ecall 时按系统调用解释参数。
 * @return 已处理返回 true，其他陷阱交由外层分派。
 */
bool user_handle_trap(struct trap_frame *frame);
/**
 * @brief 以给定 Sv39 根和用户入口启动同步 U 执行，将返回原因与状态交给调用者。
 * @param root 物理页对齐的 Sv39 根表起址。
 * @param entry 第一条用户指令的虚拟地址。
 * @param sp 进入 U 态后使用的用户虚拟栈顶，满足 16 字节对齐。
 * @param out 输出用户退出状态和终止原因。
 * @return 成功返回 0；失败返回负错误码。
 */
int user_execute_root(uint64_t root, uint64_t entry, uint64_t sp, struct oslab_user_result *out);
/** @brief 安装下一次 SBI 计时期限并开启 sie.STIE，允许进入用户态后递交时钟中断。 */
void timer_start(void);
/**
 * @brief 从陷阱帧提取服务号和参数，转交本阶段已实现的用户服务。
 * @param frame 由汇编保存的陷阱现场，a0～a5 提供参数，a7 为调用号。
 * @return 对应服务写回 a0 的结果，包含负错误码。
 */
int64_t services_syscall(struct trap_frame *frame);
/**
 * @brief 处理任务退出时与用户服务关联的状态，包括本阶段已接入的输入与队列资源。
 * @param id 目标任务的公开 ID。
 * @param status 任务报告的退出状态。
 * @param reason 终止原因，区分正常退出与用户异常。
 */
void services_task_exit(uint64_t id, int32_t status, uint32_t reason);
/**
 * @brief 有等待者且缓存为空时尝试接收 UART 字节，并唤醒一个输入等待者。
 * @return 本次捕获输入并安排唤醒时为 true。
 */
bool services_poll_stdin(void);
/**
 * @brief 完成绑定被取消时，将仍由子任务持有的前台输入交还给存活的父任务。
 * @param owner 任务或队列的所有者 ID。
 * @param child 已分配或正在提交的子任务 ID。
 */
void services_completion_cancelled(uint64_t owner, uint64_t child);
#endif
