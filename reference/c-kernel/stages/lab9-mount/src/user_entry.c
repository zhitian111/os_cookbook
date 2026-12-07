/** @file
 * @brief 在指定的根页表上执行一段用户程序。用户代码退出或出错时，让最后一次 sret 回到内核的返回指令。
 */

#include "task.h"

struct return_state {
    uint64_t x[32], sstatus, satp;
};

/* raw_user.S 先保存 32 个通用寄存器，再写 sstatus 和 satp。 */
_Static_assert(offsetof(struct return_state, sstatus) == 256, "sstatus 的偏移须与汇编一致");
_Static_assert(offsetof(struct return_state, satp) == 264, "satp 的偏移须与汇编一致");
_Static_assert(sizeof(struct return_state) == 272, "返回现场须与汇编一致");

static struct {
    bool active;
    bool task_mode;
    uint64_t terminal_cause;
    struct return_state saved;
    _Alignas(16) uint8_t stack[16384];
} execution;

/* 汇编保存调用者的寄存器，换根、换栈，第一次 sret 进入用户态。 */
extern int64_t oslab_raw_user_run(uint64_t satp, uint64_t entry, uint64_t sp,
                                  uint64_t kernel_sp, struct return_state *context,
                                  uint64_t argv);

extern void oslab_raw_user_resume(void);

/** @brief 先检查参数。只有真的进过 U 态，才把结束原因和结果写给调用者。 */
int user_execute_root(uint64_t root, uint64_t entry, uint64_t sp,
                      struct oslab_user_result *out) {
    if (!out || (root & 4095) || root < 0x80200000 || root >= 0x90000000 || entry < USER_LOW ||
        entry >= USER_HIGH || (entry & 1) || sp < USER_LOW || sp > USER_HIGH || (sp & 15))
        return -OSLAB_EINVAL;
    if (execution.active)
        return -OSLAB_EBUSY;

    /* 只有一份 saved 和一张陷阱栈，须等本次调用返回以后才能再借。 */
    execution.active = true;
    execution.terminal_cause = 0;
    uint64_t satp = (UINT64_C(8) << 60) | (root >> 12);
    uintptr_t top = (uintptr_t)execution.stack + sizeof execution.stack;
    uint64_t argv = execution.task_mode ? sp + 8 : 0;
    int64_t status = oslab_raw_user_run(satp, entry, sp, top, &execution.saved, argv);
    *out = (struct oslab_user_result){status, status >= 0 ? 1 : 2};
    /* 这里已经换回最初的栈，汇编也返回了。 */
    execution.active = false;
    return 0;
}

/** @brief 从调用者传入的地址空间里取根页表，结束后地址空间仍归调用者。 */
int32_t oslab_space_execute(void *space, uint64_t entry, uint64_t sp,
                            struct oslab_user_result *out) {
    if (!space)
        return -OSLAB_EINVAL;
    return user_execute_root(((Space *)space)->root, entry, sp, out);
}

/** @brief 把即将恢复的帧改成内核调用者的现场。给它的 a0 留下本次运行的结果。 */
static void finish(struct trap_frame *frame, int64_t result) {
    space_activate_satp(execution.saved.satp);
    for (unsigned i = 0; i < 32; i++)
        frame->x[i] = execution.saved.x[i];
    frame->x[10] = (uint64_t)result;
    /* SPP 置 1，返回 S 态。把原来的 SIE 放进 SPIE，等 sret 恢复。 */
    frame->sstatus = (execution.saved.sstatus & ~UINT64_C(0x122)) | 0x100 |
                     ((execution.saved.sstatus & 2) << 4);
    frame->sepc = (uintptr_t)oslab_raw_user_resume;
    frame->kernel_sp = 0;
}

/** @brief 只处理这次执行从 U 态带回的陷阱。来自内核或别的任务的陷阱交回分派函数。 */
bool user_handle_trap(struct trap_frame *frame) {
    if (!execution.active || (frame->sstatus & 0x100))
        return false;
    if (frame->scause == 8) {
        if (frame->x[17] == OSLAB_SYS_EXIT) {
            uint64_t code = frame->x[10];
            /* 只有任务取低八位。实验三直接调用 exit(4660) 时要保留整个数。 */
            if (execution.task_mode)
                code = (uint8_t)code;
            finish(frame, code <= INT32_MAX ? (int64_t)code : -OSLAB_EINVAL);
        } else {
            int64_t result = execution.task_mode ? user_syscall(frame) : -OSLAB_ENOSYS;
            frame->x[10] = (uint64_t)result;
            /* ecall 占 4 字节，返回时要跳过它。 */
            frame->sepc += 4;
        }
    } else if (frame->scause == ((UINT64_C(1) << 63) | 5)) {
        /* 时钟中断可以打断任意指令。处理完仍从原来的 sepc 继续。 */
        if (oslab_sbi_time_set_timer(UINT64_MAX).error)
            kernel_fail("取消用户程序的时钟失败");
    } else if (!(frame->scause >> 63)) {
        execution.terminal_cause = frame->scause;
        trap_report(frame);
        finish(frame, -OSLAB_EFAULT);
    } else {
        return false;
    }
    return true;
}

/** @brief 无参数 ELF 程序也要准备 argv。程序按任务的退出规则返回，状态取低八位。 */
int user_execute_task_root(uint64_t root, uint64_t entry, uint64_t sp,
                           struct oslab_user_result *out) {
    if (execution.active)
        return -OSLAB_EBUSY;
    execution.task_mode = true;
    int rc = user_execute_root(root, entry, sp, out);
    execution.task_mode = false;
    if (!rc && out->reason == 2)
        out->status = (int64_t)(128 + (execution.terminal_cause & 255));
    return rc;
}
