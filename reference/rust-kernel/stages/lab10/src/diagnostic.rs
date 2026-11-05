//! 正常main之后的诊断复用已提供、无堆分配的console格式化。
//! 保留原始CSR和固定16位十六进制表示；输出键、顺序与策略值不改写。
/// 按十进制输出一个机器字，用于位置、错误码和退出值。
///
/// # 参数
///
/// - `value`：要按十进制形式输出或编码的整数。
pub fn decimal(value: usize) {
    // 格式化输出只服务诊断；即使输出失败也不改变原有终止处理。
    let _ = crate::console::oslab_print!("{}", value);
}
/// 诊断只记录真实原因；终止、UART排空和复位仍由正常调用者负责。
/// 输出异常原因、出错 PC、附加值、原特权态和调用者选择的处理动作。
///
/// # 参数
///
/// - `cause`：异常发生时读出的 scause，保留最高中断位。
/// - `sepc`：陷阱现场保存的指令虚拟地址。
/// - `stval`：硬件随陷阱提供的附加信息，例如出错的虚拟地址。
/// - `sstatus`：陷阱现场保存的 S 态状态寄存器，含来源特权级位 SPP。
/// - `policy`：要输出到故障诊断中的后续处理动作名称。
pub fn unsupported_trap(cause: usize, sepc: usize, stval: usize, sstatus: usize, policy: &str) {
    // SPP 位记录异常前处于 S 或 U 态；这里打印故障现场时不改写相关 CSR。
    let _ = crate::console::oslab_println!(
        "OSLAB_UNSUPPORTED_TRAP scause=0x{:016x} sepc=0x{:016x} stval=0x{:016x} origin_privilege={} policy={}",
        cause,
        sepc,
        stval,
        if sstatus & 0x100 == 0 { "U" } else { "S" },
        policy
    );
}
