/** @file
 * @brief 任务与 ELF 装载器共用的状态、接口和所有权约定。
 */
/* 实验五只有一个无参数ELF任务，运行期间不切换到其他任务。 */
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
 * @brief 为本阶段用户程序解释 a7 指定的系统调用。
 * @param frame 由汇编保存的陷阱现场，a0～a5 提供参数，a7 为调用号。
 * @return 服务结果，未实现的调用返回 -ENOSYS。
 */
int64_t user_syscall(struct trap_frame *frame);
/**
 * @brief 用任务模式执行已经装载的用户空间，使系统调用走本阶段的任务服务路径。
 * @param root 物理页对齐的 Sv39 根表起址。
 * @param entry 第一条用户指令的虚拟地址。
 * @param sp 进入 U 态后使用的用户虚拟栈顶，满足 16 字节对齐。
 * @param out 输出用户退出状态和终止原因。
 * @return 成功返回 0；失败返回负错误码。
 */
int user_execute_task_root(uint64_t root, uint64_t entry, uint64_t sp, struct oslab_user_result *out);
#endif
