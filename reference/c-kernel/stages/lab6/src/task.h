/** @file
 * @brief 任务与 ELF 装载器共用的状态、接口和所有权约定。
 */
/* 一个可协作让出的无参数任务；暂时没有时钟调度与输入阻塞。 */
#ifndef REFERENCE_TASK_H
#define REFERENCE_TASK_H
#include "memory.h"
/** @brief 完成装载但尚未进入 U 态的程序映像及其初始寄存器。 */
struct loaded_program {
    Space *space; /**< 装载器创建的私有空间；任务发布后持有该空间，发布前放弃创建时由创建路径清理。 */
    uint64_t entry, /**< ELF 指定的第一条用户指令虚拟地址。 */
    sp; /**< 按 RV64 ABI 对齐的初始用户栈指针。 */
};
/**
 * @brief 先检查 ELF64 头和各装载段，再构造私有地址空间、映射段数据和用户栈；失败释放未发布的空间。
 * @param elf 在装载期间可读的完整 ELF 字节视图。
 * @param bytes ELF 输入文件的字节数。
 * @param owner 为新地址空间选择的用户所有者编号。
 * @param out 输出新地址空间、入口和初始用户栈等装载结果。
 * @return 成功为 0，格式、参数、内存或映射错误返回负错误码。
 */
int elf_load(const uint8_t *elf, size_t bytes, uint32_t owner, struct loaded_program *out);
/**
 * @brief 取得当前用户任务的地址空间。
 * @return 没有当前用户任务时返回 NULL。
 */
Space *task_current_space(void);
/**
 * @brief 读取当前正在运行的任务 ID。
 * @return 内核调度器自身运行时为 0。
 */
uint64_t task_current_id(void);
/** @brief 使当前任务重新就绪并交出 CPU，其系统调用在下次调度后继续。 */
void task_yield_current(void);
/**
 * @brief 记录退出状态、通知服务层并离开当前栈，后续由回收路径释放资源。
 * @param status 任务报告的退出状态。
 * @param reason 终止原因，区分正常退出与用户异常。
 */
_Noreturn void task_exit_current(int32_t status, uint32_t reason);
/**
 * @brief 从陷阱帧提取服务号和参数，转交本阶段已实现的用户服务。
 * @param frame 由汇编保存的陷阱现场，a0～a5 提供参数，a7 为调用号。
 * @return 对应服务写回 a0 的结果，包含负错误码。
 */
int64_t services_syscall(struct trap_frame *frame);
#endif
