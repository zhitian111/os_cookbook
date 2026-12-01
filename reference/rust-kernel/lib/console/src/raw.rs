// SPDX-License-Identifier: MIT
//! 这里把 UART 的三个 C 接口包装成 Rust 函数。寄存器读写留给内核。

unsafe extern "C" {
    #[link_name = "oslab_uart_put"]
    fn uart_put(byte: u8);
    #[link_name = "oslab_uart_try_get"]
    fn uart_try_get() -> i32;
    #[link_name = "oslab_uart_flush"]
    fn uart_flush();
}

/// 发一个字节，保留 NUL、CR 和 LF。
pub fn put(byte: u8) {
    // 启动时已映射 UART。三个符号由内核按上面的 C 调用约定导出。
    unsafe { uart_put(byte) };
}

/// 暂时没有输入时立即返回 `None`。读到 NUL 时返回 `Some(0)`。
pub fn try_get() -> Option<u8> {
    // 先判断 -1 再缩为 u8。先转换会把没有输入和字节 255 混在一起。
    match unsafe { uart_try_get() } {
        -1 => None,
        byte => Some(byte as u8),
    }
}

/// 关机前等最后几个字节发完。
pub fn flush() {
    unsafe { uart_flush() };
}
