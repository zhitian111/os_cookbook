//! 固定UART的轮询字节接口；格式化、行输入和启动日志由已提供框架分别处理。

use core::arch::asm;

/// 发送保持寄存器在偏移 0；对它写一个字节即提交发送。
const UART_THR: usize = 0;
/// 接收缓冲寄存器同在偏移 0；读取会消费一个接收字节。
const UART_RBR: usize = 0;
/// 16550 的行状态寄存器位于相对 UART 基址的第 5 个字节。
const UART_LSR: usize = 5;
/// LSR 第 0 位为数据就绪。掩码置这一位以检查是否可读。
const UART_LSR_DR: u8 = 1 << 0;
/// LSR 第 5 位为发送保持寄存器空，表示可提交下一个字节。
const UART_LSR_THRE: u8 = 1 << 5;
/// LSR 第 6 位表示发送保持部分与移位寄存器都空，可安全结束输出。
const UART_LSR_TEMT: u8 = 1 << 6;

/// 以字节偏移定位内核映射中的 UART 寄存器，访问者须使用 volatile 读写。
///
/// # 参数
///
/// - `offset`：从对应区域首地址起算的字节偏移。
fn register(offset: usize) -> *mut u8 {
    // 固定平台的寄存器宽度与步长都是一字节，必须保留实际MMIO访问。
    (super::platform::UART0_BASE as usize + offset) as *mut u8
}

/// THRE只说明可再写一个字节；等待后恰好写一次，不改动NUL或换行。
/// 等待发送器有容量后原样发送 byte。
///
/// # 参数
///
/// - `byte`：本次提交给发送器的一个原始字节。
pub(super) fn put(byte: u8) {
    unsafe {
        // THRE 未置位时继续读取真实设备状态，避免覆盖尚待发送的字节。
        while core::ptr::read_volatile(register(UART_LSR)) & UART_LSR_THRE == 0 {
            asm!("nop", options(nomem, nostack, preserves_flags));
        }
        core::ptr::write_volatile(register(UART_THR), byte);
    }
}

/// 保持原始字节顺序；每字节不必等待整个发送器排空。
/// 保持输入切片的次序，将其逐字节交给发送器。
///
/// # 参数
///
/// - `bytes`：按切片次序发送的原始字节，包含可能出现的零值。
pub(super) fn write(bytes: &[u8]) {
    // byte 是本轮要送入 THR 的原始字节，不做换行转换。
    for &byte in bytes {
        put(byte);
    }
}

/// TEMT同时覆盖发送保持寄存器/FIFO与移位寄存器，保证flush后的真实排空。
/// 等待线路上最后一个字节实际发完并完成 I/O 排序。
pub(super) fn flush() {
    unsafe {
        // 直到 TEMT 置位才结束；仅 THRE 置位时移位寄存器可能仍在发送。
        while core::ptr::read_volatile(register(UART_LSR)) & UART_LSR_TEMT == 0 {
            asm!("nop", options(nomem, nostack, preserves_flags));
        }
        asm!("fence iorw, iorw", options(nostack, preserves_flags));
    }
}

/// DR为零时立即返回，不读RBR；否则恰消费一个字节。
/// `Some(0)`表示收到NUL，与无输入不同；公开UART和正常stdin共用这条路径。
/// 非阻塞读取一个字节，空输入返回 None，NUL 字节返回 Some(0)。
pub(super) fn try_get() -> Option<u8> {
    unsafe {
        // status 是本次 LSR 的一次 volatile 快照。
        let status = core::ptr::read_volatile(register(UART_LSR));
        // DR 为零时保留接收缓冲；置位时读取 RBR 恰好一次。
        if status & UART_LSR_DR == 0 {
            None
        } else {
            Some(core::ptr::read_volatile(register(UART_RBR)))
        }
    }
}
