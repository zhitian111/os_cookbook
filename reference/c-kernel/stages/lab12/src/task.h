/** @file
 * @brief 任务与 ELF 装载器共用的状态、接口和所有权约定。
 */
/* 单核任务、ELF装载与用户陷阱的内部接口。所有切换点保持SIE关闭。 */
#ifndef REFERENCE_TASK_H
#define REFERENCE_TASK_H
#include "kernel.h"
#include "memory.h"
/** @brief 参考实现预留四个并发任务槽，控制块与相关固定队列按此容量分配。 */
#define TASK_CAPACITY 4
/** @brief 完成装载但尚未进入 U 态的程序映像及其初始寄存器。 */
struct loaded_program {
    Space *space; /**< 装载器创建的私有空间；任务发布后持有该空间，发布前放弃创建时由创建路径清理。 */
    uint64_t entry, /**< ELF 指定的第一条用户指令虚拟地址。 */
        sp, /**< 按 RV64 ABI 对齐的初始用户栈指针。 */
        argc; /**< 传递给程序的参数项数。 */
};
/**
 * @brief 先检查 ELF64 头和各装载段，再构造私有地址空间、映射段数据和用户栈；失败释放未发布的空间。
 * @param elf 在装载期间可读的完整 ELF 字节视图。
 * @param length 可使用或请求处理的字节数。
 * @param argc 参数数组中的元素数。
 * @param args 参数描述符数组，每项给出字节起点和长度。
 * @param user 地址空间的数据页所有者编号。
 * @param out 输出新地址空间、入口和初始用户栈等装载结果。
 * @return 成功为 0，格式、参数、内存或映射错误返回负错误码。
 */
int elf_load(const uint8_t *elf, size_t length, size_t argc, const struct oslab_argument *args,
             uint32_t user, struct loaded_program *out);
/**
 * @brief 从 ELF 构造任务空间和初始现场，在全部准备成功后发布任务 ID。
 * @param elf 在装载期间可读的完整 ELF 字节视图。
 * @param length 可使用或请求处理的字节数。
 * @param argc 参数数组中的元素数。
 * @param args 参数描述符数组，每项给出字节起点和长度。
 * @param joinable 为真时保留终态资源到 join 接手。
 * @param commit 任务发布前执行的可选事务回调；返回非零放弃本次创建。
 * @param ctx 传给 commit 的事务私有数据。
 * @param out 成功后写入分配的任务 ID。
 * @return 成功返回 0；失败返回负错误码。
 */
int task_create_program(const uint8_t *elf, size_t length, size_t argc,
                        const struct oslab_argument *args, bool joinable,
                        int (*commit)(uint64_t, void *), void *ctx, uint64_t *out);
/**
 * @brief 读取当前正在运行的任务 ID。
 * @return 内核调度器自身运行时为 0。
 */
uint64_t task_current_id(void);
/**
 * @brief 取得当前用户任务的地址空间。
 * @return 没有当前用户任务时返回 NULL。
 */
Space *task_current_space(void);
/**
 * @brief 查询任务表里是否保留了指定 ID 的记录。
 * @param id 目标任务的公开 ID。
 * @return 找到了任务记录时为 true。
 */
bool task_exists(uint64_t id);
/**
 * @brief 判断任务是否仍可执行或等待事件。
 * @param id 目标任务的公开 ID。
 * @return 已退出、已回收或 ID 不存在时为 false。
 */
bool task_live(uint64_t id);
/**
 * @brief 检查任务是否排在就绪队列中。
 * @param id 目标任务的公开 ID。
 * @return 对应槽为 RUNNABLE 时为 true。
 */
bool task_runnable(uint64_t id);
/**
 * @brief 在队列接收路径阻塞当前任务；等待者与队列的关系由队列模块记录。
 * @param queue 等待或绑定的队列 ID。
 */
void task_block_queue(uint64_t queue);
/** @brief 挂起读取标准输入的任务，后续由输入事件唤醒。 */
void task_block_input(void);
/**
 * @brief 按 ID 唤醒正在等待队列的任务。
 * @param id 目标任务的公开 ID。
 */
void task_wake(uint64_t id);
/**
 * @brief 扫描任务表检查是否有因标准输入阻塞的任务。
 * @return 发现输入等待者时为 true。
 */
bool task_has_input_waiters(void);
/**
 * @brief 从符合筛选条件的输入等待任务中唤醒 ID 最小的一项。
 * @param id 目标任务的公开 ID。
 */
void task_wake_input(uint64_t id);
/** @brief 使当前任务重新就绪并交出 CPU，其系统调用在下次调度后继续。 */
void task_yield_current(void);
/**
 * @brief 记录退出状态、通知服务层并离开当前栈，后续由回收路径释放资源。
 * @param status 任务报告的退出状态。
 * @param reason 终止原因，区分正常退出与用户异常。
 */
_Noreturn void task_exit_current(int32_t status, uint32_t reason);
/** @brief 处理到期睡眠、标准输入和时间片事件，更新下一次 SBI 计时期限。 */
void task_timer(void);
/**
 * @brief 检查用户 timespec 并向上换算为 tick，阻塞到期限，恢复后按需写回剩余时间。
 * @param frame sleep 的 U 态 ecall 现场，a0 是请求时长的用户指针，a1 是可选的剩余时长输出指针。
 * @return 成功返回 0；失败返回负错误码。
 */
int64_t task_sleep(struct trap_frame *frame);
/**
 * @brief 在返回 U 态的安全边界兑现已到期时间片，避免抢占 S 态服务代码。
 * @param frame 汇编即将恢复的现场，sstatus.SPP 给出 sret 的目标特权级，sepc 是恢复执行的地址。
 */
void task_before_user_return(struct trap_frame *frame);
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
#endif
