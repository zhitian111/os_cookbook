/** @file
 * @brief 从保存的陷阱帧解释中断、异常或用户系统调用。
 */
/* 实验三先学完整保存/恢复；本阶段尚无任务调度。 */
#include "kernel.h"
/** @brief 由硬件跳入的汇编入口，选取内核栈、保存陷阱帧，最后以 sret 恢复。 */
extern void oslab_trap_entry(void);
/* 检查保存的 scause 与 SPP，将陷阱交给同步用户执行、系统调用或计时处理。 */
void oslab_trap_dispatch(struct trap_frame *frame);
/* 陷阱返回前的 C 入口。本阶段的返回策略在恢复通用寄存器之前生效。 */
void oslab_pre_user_return(struct trap_frame *frame);
/* 设置直接模式 stvec，并按 S 态执行约定将 sscratch 清零。 */
void trap_install(void) {
    __asm__ volatile("csrw stvec,%0\ncsrw sscratch,zero" ::"r"(oslab_trap_entry) : "memory");
}
/**
 * @brief 检查保存的 scause 与 SPP，将陷阱交给同步用户执行、系统调用或计时处理。
 * @param frame 陷阱入口保存的通用寄存器和 CSR，scause 指示原因，sstatus.SPP 指示陷入前的特权级。
 */
void oslab_trap_dispatch(struct trap_frame *frame) {
    /* 同步 U 执行器已处理这个事件。时钟路径只更新下一次期限，汇编仍从被打断的位置返回。 */
    if (user_handle_trap(frame)) return;
    /* scause 位 63 区分中断，低位原因 5 表示 S 态时钟。 */
    if (frame->scause == ((UINT64_C(1) << 63) | 5)) {
        /* 最大时刻推迟下一次 S 时钟事件，SBI 错误则无法解除当前递交条件。 */
        if (oslab_sbi_time_set_timer(UINT64_MAX).error) kernel_fail("清除时钟中断失败");
        return;
    }
    kernel_fail("未处理的S态陷阱");
}
/**
 * @brief 本阶段无需在返回前调度；汇编可直接恢复寄存器并执行 sret。
 * @param frame 汇编即将恢复的现场，sstatus.SPP 给出 sret 的目标特权级，sepc 是恢复执行的地址。
 */
void oslab_pre_user_return(struct trap_frame *frame) {
    (void)frame;
}
