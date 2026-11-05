//! 等时间片抢占、绝对睡眠期限与UART等待共用一个SBI TIME事件。
//! 内核操作不被计时器切走；到期抢占只在准备返回U态的安全边界发生。
use crate::{
    task, time,
    trap::TrapFrame,
    user_copy::{self, Direction},
};
use core::{
    arch::asm,
    sync::atomic::{AtomicBool, AtomicU64, Ordering},
};
/// 本课程时间片为一万 tick；10 MHz 平台上相当于一毫秒。
const QUANTUM_TICKS: u64 = 10_000; // 固定10MHz时钟下1ms。
/// 最大的 u64 绝对期限用来表示暂时没有有限的定时事件。
const INFINITE: u64 = u64::MAX;
/// 当前时间片的绝对到期 tick，空闲时取 INFINITE。
static QUANTUM: AtomicU64 = AtomicU64::new(INFINITE);
/// 时钟中断只登记到期，真正让出在返回 U 态之前处理。
static EXPIRED: AtomicBool = AtomicBool::new(false);
/// 输出睡眠子系统无法恢复的内部错误并终止内核。
///
/// # 参数
///
/// - `reason`：标识内部失败位置的简短诊断文字。
fn fail(reason: &str) -> ! {
    // 输出错误不改变内部故障已经发生的事实，后续仍执行终止路径。
    let _ = crate::console::oslab_println!("OSLAB_SLEEP_FAIL:{}", reason);
    crate::shutdown()
}
/// 比较时间片、最早睡眠期限与输入轮询，重设唯一 SBI 定时器。
fn arm_event() {
    // 所有候选事件共用此次硬件时间快照。
    let now = time::now();
    // 获取当前任务时间片的到期值；INFINITE 不参与有限事件比较。
    let quantum = QUANTUM.load(Ordering::Relaxed);
    // 在待处理事件中选最早的绝对 tick，确保一个定时器兼顾三种工作。
    let next = time::next_deadline(
        now,
        [
            (quantum != INFINITE).then_some(quantum),
            task::next_sleep_deadline(now),
            task::has_input_waiters().then(|| now.checked_add(QUANTUM_TICKS).expect("输入期限")),
        ],
    );
    time::set_absolute(next).unwrap_or_else(|_| fail("SBI_TIME"));
}
/// 当等待输入的任务集合变化时重新计算下一个硬件事件。
pub fn arm_input_poll() {
    arm_event();
}
/// 以当前 tick 为起点开始一个完整时间片并更新硬件期限。
pub fn arm_new_quantum() {
    // 采用受检加法得到新截止 tick。
    let next = time::now().checked_add(QUANTUM_TICKS).expect("时间片期限");
    QUANTUM.store(next, Ordering::Relaxed);
    arm_event();
}
/// 每次调度进入用户任务时，按 STIE 是否已开启决定是否开始时间片。
pub fn begin_user_quantum() {
    // 读取 sie 寄存器的使能掩码。
    let enabled: usize;
    unsafe { asm!("csrr {}, sie", out(reg) enabled, options(nostack)) };
    // 32 是 supervisor timer 的 bit 5；只有已启用抢占时才重置时间片。
    if enabled & 32 != 0 {
        arm_new_quantum();
    }
}
/// 为普通生产任务设置时间片并打开 supervisor timer 中断源。
pub fn start_production_preemption() {
    // 内核操作始终关闭SIE；若首个期限已过，短暂开SIE也会反复进入timer，
    // 使尚无当前任务的启动过程无法前进。U态仍可接收STIE允许的S态中断。
    unsafe { asm!("csrci sstatus, 2", options(nostack)) };
    arm_new_quantum();
    unsafe { asm!("csrs sie, {mask}", mask = in(reg) 1usize << 5, options(nostack)) };
}
/// 由用户 timespec 计算绝对期限并阻塞当前任务，正常醒来时剩余时间为零。
///
/// # 参数
///
/// - `frame`：sleep 的 U 态 ecall 现场，a0 是请求时长的用户指针，a1 是可选的剩余时长输出指针。
pub(crate) fn sleep(frame: &TrapFrame) -> Result<(), i64> {
    // a1 可以为零；非零时指定一个可写的剩余时间输出结构。
    let remainder = frame.x[11];
    // ABI 的 timespec 由两个小端 64 位有符号数组成，共 16 字节。
    let mut bytes = [0; 16];
    task::with_current_space(|space| {
        user_copy::validate(space, frame.x[10], 16, Direction::ReadFromUser)?;
        // 只有提供了剩余时间的用户地址，才访问其 16 字节缓冲。
        if remainder != 0 {
            user_copy::validate(space, remainder, 16, Direction::WriteToUser)?;
        }
        user_copy::copy_in(space, frame.x[10], &mut bytes)
    })
    .map_err(user_copy::Error::errno)?;
    // 前八字节是带符号整秒，负时长无效。
    let seconds = i64::from_le_bytes(bytes[..8].try_into().unwrap());
    // 后八字节是这一秒内额外的纳秒数。
    let nanos = i64::from_le_bytes(bytes[8..].try_into().unwrap());
    // 拒绝负秒数或超出单秒范围的纳秒分量。
    if seconds < 0 || !(0..1_000_000_000).contains(&nanos) {
        return Err(22);
    }
    // 零时长立即成功，不需要创建定时等待。
    if seconds == 0 && nanos == 0 {
        return Ok(());
    }
    // 绝对期限以硬件 tick 计；换算溢出时上报 EOVERFLOW（75）。
    let deadline = time::absolute_deadline(time::now(), seconds as u64, nanos as u32).ok_or(75)?;
    // block先发布本任务期限，再统一选TIME事件；无需在另一处重复模拟阻塞队列。
    // 无其他就绪任务时关闭时间片，仍为睡眠和输入事件保留定时器。
    let next = if task::ready_count() == 0 {
        INFINITE
    } else {
        time::now().checked_add(QUANTUM_TICKS).expect("同伴时间片")
    };
    QUANTUM.store(next, Ordering::Relaxed);
    task::sleep_current(deadline);
    // 只有提供了剩余时间的用户地址，才访问其 16 字节缓冲。
    if remainder != 0 {
        task::with_current_space(|space| user_copy::copy_out(space, remainder, &[0; 16]))
            .unwrap_or_else(|_| fail("REMAINDER_COPY"));
    }
    Ok(())
}
/// trap 已确认真实 supervisor timer；这里不再重复解析来源和调用号。
/// 处理一次真实定时中断，唤醒到期任务并登记时间片耗尽。
pub fn timer() {
    // 本次 tick 同时作为唤醒比较和时间片比较的基准。
    let now = time::now();
    // 累计本次睡眠到期者和可能因一个输入字节就绪的任务数。
    let woke = task::wake_due(now) + usize::from(crate::spawn::poll_stdin());
    // 取得当前生效的时间片期限。
    let quantum = QUANTUM.load(Ordering::Relaxed);
    // 只有正在运行的任务可以耗尽时间片；同一到期只登记一次。
    if task::current_id().is_some() && quantum != INFINITE && time::reached(now, quantum) {
        EXPIRED.store(true, Ordering::Relaxed);
        QUANTUM.store(INFINITE, Ordering::Relaxed);
    }
    // 调度器空闲且已有新就绪任务时先取消旧期限，待重新派发时再启动。
    if task::current_id().is_none() && woke > 0 {
        time::set_absolute(INFINITE).unwrap_or_else(|_| fail("IDLE_DISARM"));
    } else {
        arm_event();
    }
}
/// 返回用户态前处理延期的抢占请求，S 态现场保持原执行顺序。
///
/// # 参数
///
/// - `frame`：汇编即将恢复的现场，sstatus.SPP 给出 sret 的目标特权级，sepc 是恢复执行的地址。
pub fn before_user_return(frame: &mut TrapFrame) {
    // SPP 第 8 位清零表示将回到 U 态；原子取走到期标志防止重复让出。
    if frame.sstatus & 0x100 == 0 && EXPIRED.swap(false, Ordering::Relaxed) {
        arm_new_quantum();
        task::yield_current();
    }
}
