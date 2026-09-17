// SPDX-License-Identifier: MIT
#![no_std]
//! 已提供的控制台工具：格式化输出和无分配行输入。
//! 依赖我们实现的三个原始 UART 符号；不在库里预先实现串口硬件驱动。

/// 将 core::fmt 的字符串片段交给 UART，累计实际输出的字节数。
mod format;
/// 跨轮询保存终端行编辑、退格、溢出和 CRLF 状态。
mod line;
/// 将三个内核 UART 符号包装为按字节收发的 Rust 接口。
mod raw;

pub use format::{PrintError, write_fmt, write_line};
pub use line::{LineInitError, LineReader, LineResult};
pub use raw::{flush, put, try_get};

/// 无堆分配格式化输出；字节原样发送，不自动添加换行或转换 LF/CR。
#[macro_export]
macro_rules! oslab_print {
    ($($argument:tt)*) => {
        $crate::write_fmt(core::format_args!($($argument)*))
    };
}

/// 格式化后追加一个 LF；输出计数包括这个字节，不额外添加 CR。
#[macro_export]
macro_rules! oslab_println {
    // 空参数形式也要输出一个 LF，其正文为空。
    () => {
        $crate::write_line(core::format_args!(""))
    };
    // 非空形式先格式化参数，再追加一个 LF。
    ($($argument:tt)*) => {
        $crate::write_line(core::format_args!($($argument)*))
    };
}
