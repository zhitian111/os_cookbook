/** @file
 * SBI 的 RV64 寄存器桥接：a0..a5 放参数，a6 放 FID，a7 放 EID。
 * ecall 进入固件，返回 a0 为 error、a1 为 value；memory 标记告诉编译器
 * 固件调用可能影响内存，不能把周围内存操作随意跨过调用。 */
#include "sbi_internal.h"

#if !defined(__riscv) || __riscv_xlen != 64
#error "sbi_riscv64.c must be compiled for RV64"
#endif

/**
 * @brief 使用显式 RV64 寄存器约束发出一次 S 态 SBI ecall。
 * @param arg0 第 1 个固件参数字，经 a0 传入，未使用时填零。
 * @param arg1 第 2 个固件参数字，经 a1 传入，未使用时填零。
 * @param arg2 第 3 个固件参数字，经 a2 传入，未使用时填零。
 * @param arg3 第 4 个固件参数字，经 a3 传入，未使用时填零。
 * @param arg4 第 5 个固件参数字，经 a4 传入，未使用时填零。
 * @param arg5 第 6 个固件参数字，经 a5 传入，未使用时填零。
 * @param fid SBI 扩展中的功能编号，放入 a6。
 * @param eid SBI 扩展 ID，或探测接口要查询的目标扩展 ID。
 * @return a0 和 a1 分别携带错误码与该功能的结果。
 */
struct oslab_sbi_raw_result oslab_sbi_arch_call(
    unsigned long arg0,
    unsigned long arg1,
    unsigned long arg2,
    unsigned long arg3,
    unsigned long arg4,
    unsigned long arg5,
    unsigned long fid,
    unsigned long eid)
{
    /* a0、a1 初始传前两个机器字实参，ecall 返回后复用为状态和结果。 */
    register unsigned long a0 __asm__("a0") = arg0;
    register unsigned long a1 __asm__("a1") = arg1;
    /* a2 至 a5 按 SBI 顺序传递余下四个参数。 */
    register unsigned long a2 __asm__("a2") = arg2;
    register unsigned long a3 __asm__("a3") = arg3;
    register unsigned long a4 __asm__("a4") = arg4;
    register unsigned long a5 __asm__("a5") = arg5;
    /* a6 选择扩展内部的功能，a7 指明扩展；两者的次序与用户 ecall 分派约定不同。 */
    register unsigned long a6 __asm__("a6") = fid;
    register unsigned long a7 __asm__("a7") = eid;

    __asm__ volatile(
        "ecall"
        : "+r"(a0), "+r"(a1)
        : "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a6), "r"(a7)
        : "memory");

    return (struct oslab_sbi_raw_result){
        .error = (long)a0,
        .value = a1,
    };
}

/* 在关机/复位请求前排序已有内存和设备 I/O，避免先复位后提交写操作。 */
/** @brief 在固件复位请求前排序先前的内存与 I/O 操作。 */
void oslab_sbi_arch_fence_iorw(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}
