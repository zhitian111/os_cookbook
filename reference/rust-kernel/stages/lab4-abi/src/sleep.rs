//! 一个时钟要管三件事。有人跑完一片，有人睡够了，还有人在等串口。
//! 回到调度器时，只有刚交出处理器的那一片可以撤掉。

use crate::{
    task, time,
    trap::TrapFrame,
    user_copy::{self, Direction},
};
use core::{
    arch::asm,
    sync::atomic::{AtomicBool, AtomicU64, Ordering},
};

// 本机每毫秒走 10000 拍。时间片和串口检查间隔可以分开调整。
const QUANTUM_TICKS: u64 = 10_000;
const INPUT_PERIOD: u64 = 10_000;
const INFINITE: u64 = u64::MAX;

static QUANTUM: AtomicU64 = AtomicU64::new(INFINITE);
static NEXT_INPUT: AtomicU64 = AtomicU64::new(INFINITE);
static EXPIRED: AtomicBool = AtomicBool::new(false);

/// 先看谁还在等，再从各自的绝对时刻中挑出最近的一次。
fn arm_event() {
    let now = time::now();
    let quantum = QUANTUM.load(Ordering::Relaxed);
    let mut input = NEXT_INPUT.load(Ordering::Relaxed);
    // 只在还没有约定时间时安排下一次检查。否则另一个任务不停 yield，输入就可能一直被推迟。
    if !task::has_input_waiters() {
        input = INFINITE;
    } else if input == INFINITE {
        input = now.checked_add(INPUT_PERIOD).expect("串口检查时刻溢出");
    }
    NEXT_INPUT.store(input, Ordering::Relaxed);
    let next = time::next_deadline(
        now,
        [
            (quantum != INFINITE).then_some(quantum),
            task::next_sleep_deadline(now),
            (input != INFINITE).then_some(input),
        ],
    );
    time::set_absolute(next).expect("无法设置下一次时钟中断");
}

/// 没有任务运行时，不能再拿上一片的结束时刻设闹钟。过去的时刻会立刻触发下一次中断。
pub fn end_user_quantum() {
    QUANTUM.store(INFINITE, Ordering::Relaxed);
    EXPIRED.store(false, Ordering::Relaxed);
    arm_event();
}

/// 刚选中一个任务，给它完整的一片。别人在这期间醒来，不能给它续期。
fn arm_new_quantum() {
    let next = time::now()
        .checked_add(QUANTUM_TICKS)
        .expect("时间片截止时刻溢出");
    QUANTUM.store(next, Ordering::Relaxed);
    arm_event();
}

/// 看 sie.STIE 是否已经打开。这样同一套切换代码也能用来先试主动让出。
pub fn begin_user_quantum() {
    let enabled: usize;
    unsafe { asm!("csrr {}, sie", out(reg) enabled, options(nostack)) };
    if enabled & 32 != 0 {
        arm_new_quantum();
    }
}

/// 先关 S 态全局中断，设好期限，再允许 S 态时钟中断。进入 U 态以后就可以抢占。
pub fn start_production_preemption() {
    unsafe { asm!("csrci sstatus, 2", options(nostack)) };
    arm_new_quantum();
    unsafe { asm!("csrs sie, {mask}", mask = in(reg) 1usize << 5, options(nostack)) };
}

/// 在睡下以前检查两个用户缓冲区。等这个调用返回，内核仍在原来的任务栈上。
pub(crate) fn sleep(frame: &TrapFrame) -> Result<(), i64> {
    let remainder = frame.x[11];
    let mut bytes = [0; 16];
    task::with_current_space(|space| {
        user_copy::validate(space, frame.x[10], 16, Direction::ReadFromUser)?;
        if remainder != 0 {
            user_copy::validate(space, remainder, 16, Direction::WriteToUser)?;
        }
        user_copy::copy_in(space, frame.x[10], &mut bytes)
    })
    .map_err(user_copy::Error::errno)?;
    // 两个有符号 64 位数，按小端序存放。用户不一定把它们放在同一页里。
    let seconds = i64::from_le_bytes(bytes[..8].try_into().unwrap());
    let nanos = i64::from_le_bytes(bytes[8..].try_into().unwrap());
    if seconds < 0 || !(0..1_000_000_000).contains(&nanos) {
        return Err(crate::abi::EINVAL);
    }
    if seconds == 0 && nanos == 0 {
        return Ok(());
    }
    let deadline = time::absolute_deadline(time::now(), seconds as u64, nanos as u32)
        .ok_or(crate::abi::EOVERFLOW)?;

    // 在这行让出处理器。等我们再运行时，才能把剩余时间写回去。
    task::sleep_current(deadline);
    if remainder != 0 {
        task::with_current_space(|space| user_copy::copy_out(space, remainder, &[0; 16]))
            .expect("唤醒后应能写回剩余时间");
    }
    Ok(())
}

/// 处理已到期的睡眠和输入。时间片也到期时，先记下轮换请求。
pub fn timer() {
    let now = time::now();
    let mut woke = task::wake_due(now);
    let input = NEXT_INPUT.load(Ordering::Relaxed);
    if input != INFINITE && time::reached(now, input) {
        NEXT_INPUT.store(INFINITE, Ordering::Relaxed);
        woke += usize::from(crate::stdio::poll_stdin());
    }
    let quantum = QUANTUM.load(Ordering::Relaxed);
    if task::current_id().is_some() && quantum != INFINITE && time::reached(now, quantum) {
        EXPIRED.store(true, Ordering::Relaxed);
        QUANTUM.store(INFINITE, Ordering::Relaxed);
    }

    // 刚刚叫醒了一个任务，调度器会替它设下一次时钟。先撤下已经到期的那一次。
    if task::current_id().is_none() && woke > 0 {
        time::set_absolute(INFINITE).expect("无法取消空闲时钟");
    } else {
        arm_event();
    }
}

/// 看 SPP。一旦确定下条路是回到 U 态，就可以兑现刚才记下的抢占请求。
pub fn before_user_return(frame: &mut TrapFrame) {
    if frame.sstatus & 0x100 == 0 && EXPIRED.swap(false, Ordering::Relaxed) {
        task::yield_current();
    }
}
