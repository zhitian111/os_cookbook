//! 调度器和每个任务各有一份内核现场。找一找两处 oslab_task_switch，
//! 沿着它们的两个参数，就能追到一次 yield 从哪张栈出发、在哪张栈上返回。

use crate::runtime::KernelCell;
use crate::{elf_loader::LoadedProgram, sv39::Space};
use alloc::collections::VecDeque;
use core::arch::{asm, global_asm};
global_asm!(include_str!("task_switch.S"));
const CAPACITY: usize = 4;
const STACK_SIZE: usize = 32 * 1024;

/// 顺序和 task_switch.S 的 sd、ld 一一对应。用户寄存器保存在同一任务的陷阱帧里。
#[repr(C)]
struct KernelContext {
    ra: usize,
    sp: usize,
    s: [usize; 12],
}

// task_switch.S 先存 ra 和 sp，再从偏移 16 起保存 s0 到 s11。
const _: () = {
    assert!(size_of::<KernelContext>() == 112);
    assert!(core::mem::offset_of!(KernelContext, ra) == 0);
    assert!(core::mem::offset_of!(KernelContext, sp) == 8);
    assert!(core::mem::offset_of!(KernelContext, s) == 16);
};

impl KernelContext {
    const EMPTY: Self = Self {
        ra: 0,
        sp: 0,
        s: [0; 12],
    };

    // 第一次被选中也要走 ret。预置的 ra 让它从 task_entry 起步。
    fn entry(entry: extern "C" fn() -> !, top: usize) -> Self {
        Self {
            ra: entry as *const () as usize,
            sp: top,
            s: [0; 12],
        }
    }
}

unsafe extern "C" {
    fn oslab_task_switch(old: *mut KernelContext, next: *const KernelContext);
    fn oslab_task_enter(entry: usize, sp: usize, kernel_sp: usize, argc: usize) -> !;
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum TaskState {
    Runnable,
    Running,
    Sleeping,
    Exited,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    Full,
    IdExhausted,
    AlreadyRunning,
    NotJoinable,
    NoRunnable,
    Commit(i64),
}

#[derive(Clone, Copy, Eq, PartialEq)]
enum Wait {
    None,
    Timer(u64),
    Queue,
    Input,
}

struct Task {
    id: u64,
    state: TaskState,
    terminal: Option<(i32, u32)>,
    retain_until_join: bool, // 退出后，是否有人还要来取结果
    context: KernelContext,
    wait: Wait,
    program: LoadedProgram,
}

#[repr(align(16))]
struct Stack([u8; STACK_SIZE]);
static mut STACKS: [Stack; CAPACITY] = [const { Stack([0; STACK_SIZE]) }; CAPACITY];

fn stack_base(slot: usize) -> *mut u8 {
    unsafe { (&raw mut STACKS[slot].0).cast() }
}

struct Scheduler {
    slots: [Option<Task>; CAPACITY],
    ready: VecDeque<usize>, // 队里存槽号。任务退出后槽能复用，任务号不能复用
    current: Option<usize>,
    next_id: u64,
    boot: KernelContext, // run 或 run_once 调用者的现场
    started: bool,
}

// 单核，操作调度表时 SIE 关闭。切换栈、等待中断或调用可能重入的函数前要结束 with。
static SCHEDULER: KernelCell<Scheduler> = KernelCell::new(Scheduler {
    slots: [const { None }; CAPACITY],
    ready: VecDeque::new(),
    current: None,
    next_id: 1,
    boot: KernelContext::EMPTY,
    started: false,
});

impl Scheduler {
    fn task(&mut self, slot: usize) -> &mut Task {
        self.slots[slot].as_mut().unwrap()
    }
    fn find(&mut self, id: u64) -> Option<&mut Task> {
        self.slots.iter_mut().flatten().find(|t| t.id == id)
    }
    fn free_slot(&self) -> Option<usize> {
        self.slots.iter().position(Option::is_none)
    }
    fn has_sleepers(&self) -> bool {
        self.slots
            .iter()
            .any(|s| s.as_ref().is_some_and(|t| t.state == TaskState::Sleeping))
    }
}

/// 空槽可以反复用，任务号只发一次。新任务真正入队后才把 next_id 加一。
pub fn available_id() -> Result<u64, Error> {
    SCHEDULER.with(|state| {
        state.free_slot().ok_or(Error::Full)?;
        if state.next_id > i64::MAX as u64 {
            return Err(Error::IdExhausted);
        }
        Ok(state.next_id)
    })
}

pub fn create_joinable(program: LoadedProgram) -> Result<u64, Error> {
    create_inner(program, |_| Ok(()), true)
}

/// spawn 还要留出完成通知的位置，再把前台交给孩子。都成功以后才把孩子放进就绪队列。
pub fn create_transaction(
    program: LoadedProgram,
    commit: impl FnOnce(u64) -> Result<(), i64>,
) -> Result<u64, Error> {
    create_inner(program, commit, false)
}

fn create_inner(
    program: LoadedProgram,
    commit: impl FnOnce(u64) -> Result<(), i64>,
    joinable: bool,
) -> Result<u64, Error> {
    // commit 可能唤醒原来的前台任务，它自己也要查调度表。
    let prepared = (|| {
        let id = available_id()?;
        commit(id).map_err(Error::Commit)?;
        Ok(id)
    })();
    let id = match prepared {
        Ok(id) => id,
        Err(e) => {
            program.release().expect("回收未能启动的程序");
            return Err(e);
        }
    };
    SCHEDULER.with(|state| {
        let slot = state.free_slot().unwrap();
        let top = stack_base(slot) as usize + STACK_SIZE;
        state.slots[slot] = Some(Task {
            id,
            state: TaskState::Runnable,
            terminal: None,
            retain_until_join: joinable,
            context: KernelContext::entry(task_entry, top),
            wait: Wait::None,
            program,
        });
        state.next_id += 1;
        state.ready.push_back(slot);
        Ok(id)
    })
}

pub fn current_id() -> Option<u64> {
    SCHEDULER.with(|state| Some(state.slots[state.current?].as_ref()?.id))
}

pub fn state_of(id: u64) -> Option<TaskState> {
    SCHEDULER.with(|state| state.find(id).map(|t| t.state))
}

/// 已退出但尚未 join 的任务仍然占着槽，不能再用它的身份执行操作。
pub fn is_live(id: u64) -> bool {
    matches!(
        state_of(id),
        Some(TaskState::Runnable | TaskState::Running | TaskState::Sleeping)
    )
}

/// 句柄借给 S 态调用者使用。任务回收后，装有页表和映射的 Box 也会释放。
pub fn address_space(id: u64) -> Option<*mut core::ffi::c_void> {
    SCHEDULER.with(|state| {
        let task = state.find(id)?;
        Some((&raw mut *task.program.space as *mut Space).cast())
    })
}

/// 只做这次程序访问。例如，读入口地址或修改 brk。闭包里不能切走任务，也不能再借调度表。
pub(crate) fn with_current_program<T>(action: impl FnOnce(&mut LoadedProgram) -> T) -> T {
    SCHEDULER.with(|state| {
        let slot = state.current.expect("当前程序仍在运行");
        action(&mut state.task(slot).program)
    })
}

pub fn with_current_space<T>(action: impl FnOnce(&Space) -> T) -> T {
    with_current_program(|program| action(&program.space))
}

/// 一次只调度一轮。目标退出就能取到结果，即使另一个任务还在循环。
pub fn join(id: u64) -> Result<(i32, u32), Error> {
    // spawn 的孩子平时自动回收。有人等它时先留住，若等待失败要恢复原来的决定。
    let previous = SCHEDULER.with(|state| {
        let task = state.find(id).ok_or(Error::NotJoinable)?;
        Ok(core::mem::replace(&mut task.retain_until_join, true))
    })?;
    loop {
        let result = SCHEDULER.with(|state| {
            let task = state.find(id).ok_or(Error::NotJoinable)?;
            if task.terminal.is_some() {
                task.retain_until_join = false;
            }
            Ok(task.terminal)
        })?;
        if let Some(result) = result {
            reap_exited();
            return Ok(result);
        }
        if let Err(error) = run_once() {
            SCHEDULER.with(|state| {
                state.find(id).expect("等待中的任务").retain_until_join = previous;
            });
            return Err(error);
        }
    }
}

/// 在调度器一侧做最后的回收。如果还踩在原来的栈上，清零就会抹掉自己的返回地址。
pub fn reap_exited() {
    let sp: usize;
    let satp: usize;
    unsafe {
        asm!("mv {}, sp", out(reg) sp, options(nostack));
        asm!("csrr {}, satp", out(reg) satp, options(nostack))
    };
    for slot in 0..CAPACITY {
        let program = SCHEDULER.with(|state| {
            let task = state.slots[slot].as_ref()?;
            if state.current == Some(slot)
                || task.state != TaskState::Exited
                || task.retain_until_join
            {
                return None;
            }
            let low = stack_base(slot) as usize;
            assert!(sp < low || sp >= low + STACK_SIZE, "还在退出任务的栈上");
            assert_ne!(
                satp & ((1usize << 44) - 1),
                task.program.space.root >> 12,
                "退出任务的页表仍在使用"
            );
            Some(state.slots[slot].take()?.program)
        });
        if let Some(program) = program {
            program.release().expect("归还退出任务的用户页和页表");
            unsafe { stack_base(slot).write_bytes(0, STACK_SIZE) };
        }
    }
}

pub fn run() -> Result<(), Error> {
    run_mode(false)
}

pub fn run_once() -> Result<(), Error> {
    run_mode(true)
}

fn run_mode(single_round: bool) -> Result<(), Error> {
    SCHEDULER.with(|state| {
        if state.started {
            return Err(Error::AlreadyRunning);
        }
        if state.ready.is_empty() && !state.has_sleepers() {
            return Err(Error::NoRunnable);
        }
        state.started = true;
        Ok(())
    })?;
    loop {
        let next = SCHEDULER.with(|state| state.ready.pop_front());
        let Some(slot) = next else {
            unsafe { crate::sv39::activate_boot() };
            if !SCHEDULER.with(|state| state.has_sleepers()) {
                break;
            }
            // 就绪队列空了，可能还有人在等时钟或输入。醒来后短暂打开 SIE，
            // 让中断处理程序把人放回就绪队列。回来时重新取队首。
            unsafe {
                asm!(
                    "wfi",
                    "csrsi sstatus, 2",
                    "csrci sstatus, 2",
                    options(nostack)
                )
            };
            continue;
        };
        crate::sleep::begin_user_quantum();

        let (boot, next) = SCHEDULER.with(|state| {
            state.current = Some(slot);
            let task = state.slots[slot].as_mut().unwrap();
            task.state = TaskState::Running;
            unsafe { task.program.space.activate() };
            (&raw mut state.boot, &raw const task.context)
        });
        // 两个保存区在静态表的不同位置。关中断，直到汇编用完两个地址，表不会再变。
        // 换到任务栈后，它可以重新借用调度表。等它把 CPU 交回来，才执行下一行。
        unsafe { oslab_task_switch(boot, next) };
        reap_exited();
        if single_round {
            break;
        }
    }
    SCHEDULER.with(|state| state.started = false);
    Ok(())
}

/// 从当前任务回到 run_mode。若以后又轮到它，才会从本函数返回。
fn switch_current() {
    // 先撤掉这次时间片。重设时钟还要查调度表，不能放在下面的 with 里面。
    crate::sleep::end_user_quantum();
    let (old, boot) = SCHEDULER.with(|state| {
        let slot = state.current.take().expect("有任务正在运行");
        let task = state.slots[slot].as_mut().unwrap();
        (&raw mut task.context, &raw const state.boot)
    });
    // 和只有一个任务时一样，run_once 返回后，调用者仍然用启动页表。
    unsafe { crate::sv39::activate_boot() };
    // 与 run_mode 中那次切换方向相反。两个地址同样只在汇编换栈时使用。
    unsafe { oslab_task_switch(old, boot) };
}

/// 把自己排到队尾。即使只有它自己，也走同一条恢复路径。
pub fn yield_current() {
    SCHEDULER.with(|state| {
        let slot = state.current.unwrap();
        state.task(slot).state = TaskState::Runnable;
        state.ready.push_back(slot);
    });
    switch_current();
}

/// 等待的任务暂时不入队。先记下原因，时钟程序才能据此选下一次中断的时刻。
fn block(wait: Wait) {
    SCHEDULER.with(|state| {
        let slot = state.current.unwrap();
        let task = state.task(slot);
        task.state = TaskState::Sleeping;
        task.wait = wait;
    });
    switch_current();
}

pub fn sleep_current(deadline: u64) {
    block(Wait::Timer(deadline));
}

pub fn block_current(_queue: u64) {
    block(Wait::Queue);
}

pub fn block_input() {
    block(Wait::Input);
}

impl Scheduler {
    fn wake_slot(&mut self, slot: usize) {
        let task = self.task(slot);
        task.wait = Wait::None;
        task.state = TaskState::Runnable;
        self.ready.push_back(slot);
    }

    // 只响应正在等待的那件事。再次收到同一个通知时，wait 已经清空。
    fn wake_waiter(&mut self, id: u64, reason: Wait) -> bool {
        let slot = self
            .slots
            .iter()
            .position(|s| s.as_ref().is_some_and(|t| t.id == id && t.wait == reason));
        if let Some(slot) = slot {
            self.wake_slot(slot);
        }
        slot.is_some()
    }
}

pub fn wake(id: u64) -> bool {
    SCHEDULER.with(|state| state.wake_waiter(id, Wait::Queue))
}

pub fn has_input_waiters() -> bool {
    SCHEDULER.with(|state| {
        state
            .slots
            .iter()
            .any(|s| s.as_ref().is_some_and(|t| t.wait == Wait::Input))
    })
}

pub fn wake_input(id: u64) -> bool {
    SCHEDULER.with(|state| state.wake_waiter(id, Wait::Input))
}

/// 一次中断可能错过好几个到期时刻。先唤醒等得最久的，同一时刻到期就按任务号从小到大。
pub fn wake_due(now: u64) -> usize {
    SCHEDULER.with(|state| {
        let mut count = 0;
        loop {
            let next = state
                .slots
                .iter()
                .enumerate()
                .filter_map(|(s, v)| {
                    let task = v.as_ref()?;
                    let Wait::Timer(deadline) = task.wait else {
                        return None;
                    };
                    crate::time::reached(now, deadline).then_some((
                        s,
                        now.wrapping_sub(deadline),
                        task.id,
                    ))
                })
                .max_by(|a, b| a.1.cmp(&b.1).then_with(|| b.2.cmp(&a.2)));
            let Some((slot, _, _)) = next else {
                break;
            };
            state.wake_slot(slot);
            count += 1;
        }
        count
    })
}

pub fn next_sleep_deadline(now: u64) -> Option<u64> {
    SCHEDULER.with(|state| {
        state
            .slots
            .iter()
            .filter_map(|s| {
                let Wait::Timer(deadline) = s.as_ref()?.wait else {
                    return None;
                };
                Some(deadline)
            })
            .min_by_key(|deadline| {
                if crate::time::reached(now, *deadline) {
                    0
                } else {
                    deadline.wrapping_sub(now)
                }
            })
    })
}

pub fn exit_current_with_status(status: i32) -> ! {
    exit(status, status, oslab_abi::MQ_COMPLETION_REASON_NORMAL_EXIT)
}

pub fn exit_current_with_task_trap(status: i32) -> ! {
    exit(status, -1, oslab_abi::MQ_COMPLETION_REASON_TASK_TRAP)
}

fn exit(status: i32, completion_status: i32, reason: u32) -> ! {
    let id = current_id().unwrap();
    SCHEDULER.with(|state| {
        let slot = state.current.unwrap();
        let task = state.task(slot);
        task.terminal = Some((
            status,
            if reason == oslab_abi::MQ_COMPLETION_REASON_NORMAL_EXIT {
                1
            } else {
                2
            },
        ));
        task.state = TaskState::Exited;
        task.wait = Wait::None;
    });
    // 交还前台时可能要唤醒另一个任务，回调之前必须把调度表还回去。
    crate::stdio::on_task_exit(id);
    crate::mq::complete_task(id, completion_status, reason);
    crate::mq::on_task_exit(id);
    switch_current();
    unreachable!("退出任务不能再被调度")
}

/// 初次运行没有可恢复的用户帧。把内核栈顶交给 sscratch，汇编用入口地址和用户栈完成 sret。
extern "C" fn task_entry() -> ! {
    let (pc, sp, argc) = with_current_program(|p| (p.entry, p.initial_sp, p.argc));
    let kernel_sp: usize;
    unsafe { asm!("mv {}, sp", out(reg) kernel_sp, options(nostack)) };
    unsafe { oslab_task_enter(pc, sp, kernel_sp, argc) }
}
