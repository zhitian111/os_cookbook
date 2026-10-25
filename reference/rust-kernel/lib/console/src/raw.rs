// SPDX-License-Identifier: MIT
// 必须由我们的内核导出同名 C ABI 符号：put 发送字节、try_get 非阻塞取字节、
// flush 等待发送完成。Rust console 只包装它们，不访问 UART 寄存器。
unsafe extern "C" {
    /// 调用内核的字节发送符号。链接名必须与 C ABI 的 oslab_uart_put 相同。
    #[link_name = "oslab_uart_put"]
    fn uart_put(byte: u8);
    /// 接收原始 ABI 的有符号结果，以便同时表示全部字节和无数据哨兵。
    #[link_name = "oslab_uart_try_get"]
    fn uart_try_get() -> i32;
    /// 等待内核所驱动的发送硬件排空后返回。
    #[link_name = "oslab_uart_flush"]
    fn uart_flush();
}

/// 发送一个原始字节；保留 NUL、CR、LF，不改变字符内容。
pub fn put(byte: u8) {
    // 安全条件：最终内核提供签名一致的符号，并已建立 UART 所需的 MMIO 映射。
    unsafe { uart_put(byte) };
}

/// 无输入返回 None；真实 NUL 返回 Some(0)，必须与“无输入”区分。
pub fn try_get() -> Option<u8> {
    // 安全条件：内核实现返回 -1 或 0..255；这里把 -1 转换成 None。
    match unsafe { uart_try_get() } {
        -1 => None,
        byte => Some(byte as u8),
    }
}

/// 等待 UART 发送完成；例如关机前调用，以免最后的诊断仍留在硬件中。
pub fn flush() {
    // 安全条件：与 put/try_get 相同，底层符号和 UART 映射已就绪。
    unsafe { uart_flush() };
}
