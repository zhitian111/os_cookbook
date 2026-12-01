// SPDX-License-Identifier: MIT
#![no_std]

//! 实验一实现 `oslab_uart_put`、`oslab_uart_try_get` 和 `oslab_uart_flush` 后，
//! 就可以用 [`oslab_println!`] 输出一行，用 [`LineReader`] 收集输入。
//! 两者都只借用现有的内存，发送换行时也不会自动加上回车。

mod format;
mod line;
mod raw;

pub use format::{PrintError, write_fmt, write_line};
pub use line::{LineInitError, LineReader, LineResult};
pub use raw::{flush, put, try_get};

/// 按 UTF-8 原样发送。成功返回已发送的字节数，末尾不加换行。
#[macro_export]
macro_rules! oslab_print {
    ($($argument:tt)*) => {
        $crate::write_fmt(core::format_args!($($argument)*))
    };
}

/// 格式化成功后再发一个 LF。返回的字节数包括这个换行。
#[macro_export]
macro_rules! oslab_println {
    () => {
        $crate::write_line(core::format_args!(""))
    };
    ($($argument:tt)*) => {
        $crate::write_line(core::format_args!($($argument)*))
    };
}
