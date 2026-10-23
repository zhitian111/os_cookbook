/** @file */
#ifndef OSLAB_SBI_INTERNAL_H
#define OSLAB_SBI_INTERNAL_H

/** 无修饰地承接 RV64 固件调用的两个结果寄存器。 */
struct oslab_sbi_raw_result {
    /** 原样解释 ecall 后 a0 的有符号错误码。 */
    long error;
    /** ecall 后 a1 中的原始机器字。 */
    unsigned long value;
};

/* 库内部的寄存器接口，参数顺序对应 RV64 a0..a7：六个参数、FID、EID。
 * 正常内核使用 sbi_riscv64.c 实现；这是 SBI 库的实现边界，不是要求学生
 * 再实现一套固件接口。 */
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
    unsigned long eid);

/** @brief 在固件复位请求前排序先前的内存与 I/O 操作。 */
void oslab_sbi_arch_fence_iorw(void);

#endif
