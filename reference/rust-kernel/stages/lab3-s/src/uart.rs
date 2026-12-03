//! UART 的偏移量按字节计。偏移 0 读写共用，读一次就取走一个字节。

use core::arch::asm;

const UART_THR: usize = 0;
const UART_RBR: usize = 0;
const UART_LSR: usize = 5;

// 线路状态寄存器中，第 0 位管接收，第 5、6 位管发送。
const UART_LSR_DR: u8 = 1 << 0;
const UART_LSR_THRE: u8 = 1 << 5;
const UART_LSR_TEMT: u8 = 1 << 6;

/// 返回寄存器的地址。启动页表已映射整个设备窗口。
fn register(offset: usize) -> *mut u8 {
    (super::platform::UART0_BASE as usize + offset) as *mut u8
}

/// 状态的第 5 位为 1 时，可以再写一个字节。每次都得从设备重新读取状态。
pub(super) fn put(byte: u8) {
    unsafe {
        while core::ptr::read_volatile(register(UART_LSR)) & UART_LSR_THRE == 0 {
            asm!("nop", options(nomem, nostack, preserves_flags));
        }
        core::ptr::write_volatile(register(UART_THR), byte);
    }
}

/// 按长度发送。零字节和换行都照发。
pub(super) fn write(bytes: &[u8]) {
    for &byte in bytes {
        put(byte);
    }
}

/// 等移位寄存器送完最后几位，再让后面的关机操作继续。
pub(super) fn flush() {
    unsafe {
        while core::ptr::read_volatile(register(UART_LSR)) & UART_LSR_TEMT == 0 {
            asm!("nop", options(nomem, nostack, preserves_flags));
        }
        asm!("fence iorw, iorw", options(nostack, preserves_flags));
    }
}

/// 只检查一次。没有数据就返回 `None`，让调用者决定什么时候再来。
pub(super) fn try_get() -> Option<u8> {
    unsafe {
        let status = core::ptr::read_volatile(register(UART_LSR));
        if status & UART_LSR_DR == 0 {
            None
        } else {
            Some(core::ptr::read_volatile(register(UART_RBR)))
        }
    }
}
