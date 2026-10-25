// SPDX-License-Identifier: MIT
// 行读取是持久状态机：多次 poll 拼成一行；没有输入时立即返回。
use crate::raw;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
/// 建立读取器时缓冲本身的错误，在消费第一个 UART 字节之前报告。
pub enum LineInitError {
    /// 需要至少一个字节存放末尾 NUL。
    EmptyBuffer,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
/// 单次非阻塞 poll 的结果；已读字节留在读取器借用的切片中。
pub enum LineResult {
    /// 暂无更多字节，行尚未结束；保留已读前缀。
    Pending,
    /// 收到 CR 或 LF，完整行可读取。
    Ready,
    /// 行超过容量，已丢弃余下部分直到换行；缓冲保留容得下的前缀。
    Overflow,
    /// 收到原始 NUL，报告异常字节；不把它追加为行内容。
    Nul,
}

/// 借用调用者缓冲的行输入，不分配堆内存；容量包含结尾 NUL。
/// 每行完成后先读取 line/nul_terminated，再 poll 开始下一行。
pub struct LineReader<'buffer> {
    /// 由调用者借出的整行存储，最后一个可用位置预留给 NUL。
    buffer: &'buffer mut [u8],
    /// 已保留前缀的字节数，始终小于缓冲长度，`buffer[length]` 保存终止零。
    length: usize,
    // 已溢出：忽略普通字节，等到本行终止符才报告 Overflow。
    discarding: bool,
    // 已完成上一行；下一次 poll 才清空，留给调用者读取。
    ready: bool,
    // CRLF 算一个换行：CR 完成行后，忽略紧随的一个 LF。
    skip_lf: bool,
}

impl<'buffer> LineReader<'buffer> {
    /// 初始化借用缓冲并写入结尾 NUL；零容量返回 EmptyBuffer。
    pub fn new(buffer: &'buffer mut [u8]) -> Result<Self, LineInitError> {
        // 零容量放不下空行的终止符，在写 buffer[0] 前拒绝。
        if buffer.is_empty() {
            return Err(LineInitError::EmptyBuffer);
        }
        buffer[0] = 0;
        Ok(Self {
            buffer,
            length: 0,
            discarding: false,
            ready: false,
            skip_lf: false,
        })
    }

    /// 已保留的内容长度，不含结尾 NUL。
    pub const fn len(&self) -> usize {
        self.length
    }

    /// 当前保留的前缀是否为空；空行收到换行后也可能处于 Ready。
    pub const fn is_empty(&self) -> bool {
        self.length == 0
    }

    /// 当前行前缀，不含结尾 NUL；Pending 时也可查看已读部分。
    pub fn line(&self) -> &[u8] {
        &self.buffer[..self.length]
    }

    /// 当前前缀连同末尾 NUL，便于交给采用 C 字符串约定的接口。
    pub fn nul_terminated(&self) -> &[u8] {
        &self.buffer[..=self.length]
    }

    /// 上一行已经交付，重用同一缓冲；保留 skip_lf 以识别跨调用的 CRLF。
    fn begin_next_line(&mut self) {
        self.length = 0;
        self.discarding = false;
        self.ready = false;
        self.buffer[0] = 0;
    }

    /// 只消费已经可用的字节，不等待未来输入。
    /// BS/DEL 删除最后一个已保留字节；CR/LF 结束行；溢出后丢弃到换行。
    pub fn poll(&mut self) -> LineResult {
        // 上一轮调用者已可查看的结果直到下一次轮询才清空。
        if self.ready {
            self.begin_next_line();
        }

        // 每次只取当前可读的一个字节，None 时保留状态并立即返回。
        loop {
            let Some(byte) = raw::try_get() else {
                return LineResult::Pending;
            };

            // 仅 CR 之后紧随的 LF 需要吞掉，其他字节仍按新行内容处理。
            if self.skip_lf {
                self.skip_lf = false;
                if byte == b'\n' {
                    continue;
                }
            }

            // CR、LF 都能结束一行；先保存是否溢出，再清除丢弃状态。
            if byte == b'\r' || byte == b'\n' {
                let result = if self.discarding {
                    LineResult::Overflow
                } else {
                    LineResult::Ready
                };
                // 记住刚看到的 CR，以便设备稍后才送达的 LF 仍与它配对。
                if byte == b'\r' {
                    self.skip_lf = true;
                }
                self.discarding = false;
                self.ready = true;
                return result;
            }

            // 行太长后只等行尾，缓冲中已有前缀保持原样。
            if self.discarding {
                continue;
            }
            // 单独报告输入中的零字节，保留当前字符串的终止位置。
            if byte == 0 {
                return LineResult::Nul;
            }
            // 0x08 与 0x7f 是 ASCII 的 BS 和 DEL，终端退格可能送来其中任一值。
            if byte == 0x08 || byte == 0x7f {
                // 有可删除的前缀才能将字节长度减一，空行上退格没有效果。
                if self.length != 0 {
                    self.length -= 1;
                    self.buffer[self.length] = 0;
                }
                continue;
            }
            // 最后一个位置保留给 NUL；用尽容量后转入丢弃状态。
            if self.length >= self.buffer.len() - 1 {
                self.discarding = true;
                continue;
            }

            self.buffer[self.length] = byte;
            self.length += 1;
            self.buffer[self.length] = 0;
        }
    }
}
