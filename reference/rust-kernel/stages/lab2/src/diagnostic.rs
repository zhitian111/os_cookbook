//! 报告关机失败的错误码或 panic 时的行号。

/// 把无符号数写在当前行，换行由调用者决定。
pub fn decimal(value: usize) {
    let _ = crate::console::oslab_print!("{}", value);
}
