//! 固定10MHz时钟、相对时长换算与SBI TIME绝对期限。
//! 调度时间片、睡眠和输入轮询共享同一个硬件事件，由sleep模块统一选择。
use core::arch::asm;

/// 国际单位换算关系，每秒有十亿纳秒。
const NANOS_PER_SECOND: u64 = 1_000_000_000;
/// 64 位计数器半圈为 2^63 tick；较短间隔才能唯一判断前后。
const HALF_RANGE: u64 = 1u64 << 63;
/// 从固定平台取 time 计数器每秒增长的 tick 数。
const TICKS_PER_SECOND: u64 = crate::platform::TIMEBASE_FREQUENCY_HZ;

/// 读取 RISC-V time CSR，返回从硬件时基起点开始的 tick 数。
pub fn now() -> u64 {
    // 汇编将这次硬件时间快照写入 ticks。
    let ticks: u64;
    unsafe { asm!("csrr {out}, time", out = out(reg) ticks, options(nomem, nostack)) };
    ticks
}

/// 正的不足一tick时长向上取整，整tick不额外延长。
/// 距离必须小于计数器半圈，才能用同一环绕比较区分过去与将来。
/// 将秒和纳秒换算成绝对硬件期限；无效分量、溢出或半圈歧义返回 None。
///
/// # 参数
///
/// - `current`：当前硬件时间快照，以 tick 计。
/// - `seconds`：相对时长的完整秒数，后续按平台频率换算 tick。
/// - `nanoseconds`：额外纳秒分量，应处于 0 到 999999999 之间。
pub fn absolute_deadline(current: u64, seconds: u64, nanoseconds: u32) -> Option<u64> {
    // 纳秒是秒的小数部分，必须严格小于十亿。
    if u64::from(nanoseconds) >= NANOS_PER_SECOND {
        return None;
    }
    // 余下纳秒向上取整成 tick，避免正的短等待被截为零。
    let fraction = u64::from(nanoseconds)
        .checked_mul(TICKS_PER_SECOND)?
        .div_ceil(NANOS_PER_SECOND);
    // 整秒换成 tick 后与余数合并，两个阶段均检查溢出。
    let duration = seconds
        .checked_mul(TICKS_PER_SECOND)?
        .checked_add(fraction)?;
    // 距离达到半圈后环绕比较无法唯一确定先后。
    if duration >= HALF_RANGE {
        return None;
    }
    current.checked_add(duration)
}

/// 判断 current 是否已达 deadline，使用半圈规则解释无符号回绕。
///
/// # 参数
///
/// - `current`：当前硬件时间快照，以 tick 计。
/// - `deadline`：等待或比较的绝对 tick 值。
pub fn reached(current: u64, deadline: u64) -> bool {
    current.wrapping_sub(deadline) < HALF_RANGE
}

/// 三类事件一次比较；已经到期的事件立即触发，无有限事件时停止TIME。
/// 从三类可选事件中选择最早的绝对期限；全部缺席时返回最大 tick。
///
/// # 参数
///
/// - `current`：当前硬件时间快照，以 tick 计。
/// - `events`：三个可选绝对期限分别来自时间片、睡眠与输入服务。
pub fn next_deadline(current: u64, events: [Option<u64>; 3]) -> u64 {
    events
        .into_iter()
        .flatten()
        .map(|deadline| {
            // 已到期事件应当立即触发；未来事件仍使用原绝对时间。
            if reached(current, deadline) {
                current
            } else {
                deadline
            }
        })
        .min_by_key(|deadline| deadline.wrapping_sub(current))
        .unwrap_or(u64::MAX)
}

/// 通过 SBI TIME 写入绝对期限，错误时保留固件返回码。
///
/// # 参数
///
/// - `absolute_ticks`：平台 time 计数器坐标系中的绝对截止 tick。
pub fn set_absolute(absolute_ticks: u64) -> Result<(), isize> {
    // SBI 返回的 error 字段决定硬件是否接受此次设置。
    let result = oslab_sbi::oslab_sbi_time_set_timer(absolute_ticks);
    // 成功时无需额外值；否则向调用者报告原始固件错误。
    if result.error == oslab_sbi::SBI_SUCCESS {
        Ok(())
    } else {
        Err(result.error)
    }
}

/// 清除 sstatus.SIE 和 sie.STIE，停止全局及定时器中断入口。
pub fn disable_interrupts() {
    unsafe {
        asm!("csrci sstatus, 2", options(nostack));
        asm!("csrc sie, {mask}", mask = in(reg) 1usize << 5, options(nostack));
    }
}
