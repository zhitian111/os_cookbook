// SPDX-License-Identifier: MIT
// core::fmt 将格式化结果交给 Write；这里逐字节送入原始 UART，无需临时堆缓冲。
use core::fmt::{self, Write};

use crate::raw;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
/// 区分格式化对象本身失败和此次输出的累计字节数溢出。
pub enum PrintError {
    /// 被格式化对象的 fmt 实现返回错误。
    Formatting,
    /// 已发送字节数不能用 usize 表示。
    LengthOverflow,
}

// 每次 write_str 先检查计数，再原样发送 UTF-8 字节；不做字符集或换行转换。
/// 为一次格式化调用保存 UART 输出状态；fmt 可以分多次调用 write_str。
struct ByteWriter {
    /// 已经完整提交给 UART 的字节数。
    count: usize,
    /// 记录 fmt::Error 是否由计数溢出引起，供外层恢复精确错误类型。
    overflow: bool,
}

impl Write for ByteWriter {
    /// 写入一个 UTF-8 片段，检查整段是否能计数后再发送其中的每个字节。
    fn write_str(&mut self, text: &str) -> fmt::Result {
        // next_count 表示整段发送后的总数；溢出时不发送该片段。
        let Some(next_count) = self.count.checked_add(text.len()) else {
            self.overflow = true;
            return Err(fmt::Error);
        };
        // byte 遍历字符串的 UTF-8 编码字节，字符可能占多个字节。
        for byte in text.bytes() {
            raw::put(byte);
        }
        self.count = next_count;
        Ok(())
    }
}

/// 通过 core::fmt 输出，成功返回原始字节数；部分输出后发生错误不会撤回已发送字节。
pub fn write_fmt(arguments: fmt::Arguments<'_>) -> Result<usize, PrintError> {
    // writer 只在这次调用中累计，返回值不含先前调用的输出。
    let mut writer = ByteWriter {
        count: 0,
        overflow: false,
    };
    // 根据 fmt 的结果及 writer 标志，区分正常完成、长度溢出和对象格式化出错。
    match fmt::write(&mut writer, arguments) {
        Ok(()) => Ok(writer.count),
        Err(_) if writer.overflow => Err(PrintError::LengthOverflow),
        Err(_) => Err(PrintError::Formatting),
    }
}

/// 格式化成功后恰好追加一个 LF，不插入 CR；返回值包含换行字节。
pub fn write_line(arguments: fmt::Arguments<'_>) -> Result<usize, PrintError> {
    // count 是正文的字节数；换行还需发送一个 LF，先预检新的总数。
    let count = write_fmt(arguments)?;
    let Some(total) = count.checked_add(1) else {
        return Err(PrintError::LengthOverflow);
    };
    raw::put(b'\n');
    Ok(total)
}
