//! 先原样记下陷阱现场，再看哪种处理办法适用于这次陷阱。

/// 把无符号数写在当前行，换行由调用者决定。
pub fn decimal(value: usize) {
    let _ = crate::console::oslab_print!("{}", value);
}

/// SPP 记录异常发生时的特权级。先打印原值，后面改写返回地址时仍能查到出错的指令。
pub fn report(frame: &crate::trap::TrapFrame) {
    let from = if frame.sstatus & 0x100 == 0 { "U" } else { "S" };
    let _ = crate::console::oslab_println!(
        "[{} 态陷阱] scause=0x{:016x} sepc=0x{:016x} stval=0x{:016x}",
        from,
        frame.scause,
        frame.sepc,
        frame.stval
    );
}
