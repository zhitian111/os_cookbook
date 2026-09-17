// SBI 的最底层 RV64 后端；寄存器和指令细节集中在这里，上层提供有名称的调用。
use crate::RawResult;

#[cfg(not(target_arch = "riscv64"))]
compile_error!("the production SBI backend requires an RV64 target");

// a0..a5 是参数，a6 是函数 ID，a7 是扩展 ID；ecall 后 a0/a1 是 error/value。
// 此处只能用于 S 态 SBI 调用，不能拿来替代 U 态系统调用入口。
#[cfg(target_arch = "riscv64")]
#[inline(never)]
#[allow(clippy::too_many_arguments)]
/// 在 S 态按 SBI 调用约定执行 ecall。调用方须满足所选扩展对参数、地址及缓冲生命周期的要求。
pub(crate) unsafe fn call(
    arg0: usize,
    arg1: usize,
    arg2: usize,
    arg3: usize,
    arg4: usize,
    arg5: usize,
    fid: usize,
    eid: usize,
) -> RawResult {
    // a0、a1 同时作为输入和输出，调用前装参数，返回时保存状态和结果字。
    let mut a0 = arg0;
    let mut a1 = arg1;
    // 安全条件：寄存器绑定与 RV64 SBI 一致，nostack 表示汇编不改栈。
    // 不声明 nomem，避免编译器把内存访问移过固件调用。
    unsafe {
        core::arch::asm!(
            "ecall",
            inlateout("a0") a0,
            inlateout("a1") a1,
            in("a2") arg2,
            in("a3") arg3,
            in("a4") arg4,
            in("a5") arg5,
            in("a6") fid,
            in("a7") eid,
            options(nostack),
        );
    }
    RawResult {
        error: a0 as isize,
        value: a1,
    }
}

#[cfg(target_arch = "riscv64")]
#[inline(never)]
/// 在固件调用边界给设备访问、普通读写建立顺序。
pub(crate) fn fence_iorw() {
    // 安全条件：fence 只排序前后的内存和 I/O；不声明 nomem，同时保留编译器屏障。
    unsafe {
        core::arch::asm!("fence iorw, iorw", options(nostack));
    }
}
