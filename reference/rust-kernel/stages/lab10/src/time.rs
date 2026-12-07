//! 把用户说的“还要睡多久”换成固件能用的“到哪一拍叫醒我”。

use core::arch::asm;

const NANOS_PER_SECOND: u64 = 1_000_000_000;
const HALF_RANGE: u64 = 1u64 << 63;
const TICKS_PER_SECOND: u64 = crate::platform::TIMEBASE_FREQUENCY_HZ;

/// 读取硬件计数器。每秒的拍数由课程平台决定。
pub fn now() -> u64 {
    let ticks: u64;
    unsafe { asm!("csrr {out}, time", out = out(reg) ticks, options(nomem, nostack)) };
    ticks
}

/// 秒和纳秒分开换算。哪怕只多一纳秒，也要向上取整，多等一拍。
pub fn absolute_deadline(current: u64, seconds: u64, nanoseconds: u32) -> Option<u64> {
    if u64::from(nanoseconds) >= NANOS_PER_SECOND {
        return None;
    }
    let fraction = u64::from(nanoseconds)
        .checked_mul(TICKS_PER_SECOND)?
        .div_ceil(NANOS_PER_SECOND);
    let duration = seconds
        .checked_mul(TICKS_PER_SECOND)?
        .checked_add(fraction)?;
    if duration >= HALF_RANGE {
        return None;
    }
    current.checked_add(duration)
}

/// 只比较相差不到半个计数周期的两个时刻。还差一拍时，无符号减法得到 u64::MAX。
pub fn reached(current: u64, deadline: u64) -> bool {
    current.wrapping_sub(deadline) < HALF_RANGE
}

/// 已经错过的时刻按现在处理。一个事件也没有就把期限推到最大值。
pub fn next_deadline(current: u64, events: [Option<u64>; 3]) -> u64 {
    events
        .into_iter()
        .flatten()
        .map(|deadline| {
            if reached(current, deadline) {
                current
            } else {
                deadline
            }
        })
        .min_by_key(|deadline| deadline.wrapping_sub(current))
        .unwrap_or(u64::MAX)
}

/// 提交计数器的绝对值。要是传入相对时长，固件很可能以为时间已经到了。
pub fn set_absolute(absolute_ticks: u64) -> Result<(), isize> {
    let result = oslab_sbi::oslab_sbi_time_set_timer(absolute_ticks);
    if result.error == oslab_sbi::SBI_SUCCESS {
        Ok(())
    } else {
        Err(result.error)
    }
}

/// 退出调度循环时，关闭 SIE，再清掉时钟使能位 STIE。
pub fn disable_interrupts() {
    unsafe {
        asm!("csrci sstatus, 2", options(nostack));
        asm!("csrc sie, {mask}", mask = in(reg) 1usize << 5, options(nostack));
    }
}
