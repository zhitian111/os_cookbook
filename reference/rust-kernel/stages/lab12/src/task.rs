//! 单hart等时间片RR。ready只保存可运行任务，阻塞与退出均先移出ready。
//! 槽位持有固定内核栈；程序退出不立即释放它，必须切离该栈和SATP以后回收。
use crate::{elf_loader::LoadedProgram, runtime_space::RuntimeSpace};
use alloc::collections::VecDeque;
use core::arch::{asm, global_asm};
global_asm!(include_str!("task_switch.S"));
/// 课程运行时预留四个任务槽，并限制同时持有的任务数。
const CAPACITY: usize = 4;
/// 每个槽固定保留 32 KiB 内核栈，避免切换时重新分配。
const STACK_SIZE: usize = 32 * 1024;
/// 一次 S 态函数调用边界需保存的寄存器现场，与 task_switch.S 的偏移对应。
#[repr(C)]
struct KernelContext {
    /// 恢复后 ret 将使用的续执行地址。
    ra: usize,
    /// 恢复后继续使用的内核栈指针。
    sp: usize,
    /// RISC-V 调用约定的十二个被调用者保存寄存器 s0 到 s11。
    s: [usize; 12],
}
impl KernelContext {
    /// 全零占位现场，第一次保存真实调度器上下文时覆盖。
    const EMPTY: Self = Self {
        ra: 0,
        sp: 0,
        s: [0; 12],
    };
    /// 把初始 ra 指向入口、sp 指向栈顶，使首次恢复像普通调用一样进入任务。
    ///
    /// # 参数
    ///
    /// - `entry`：任务首次恢复后进入的 S 态函数，不会按普通函数方式返回。
    /// - `top`：本次新建内核栈的高端开区间边界，作为初始 sp。
    fn entry(entry: extern "C" fn() -> !, top: usize) -> Self {
        Self {
            ra: entry as *const () as usize,
            sp: top,
            s: [0; 12],
        }
    }
}
unsafe extern "C" {
    /// 把当前 callee-saved 现场写入 old，再从 next 恢复另一条内核执行流。
    ///
    /// # 参数
    ///
    /// - `old`：旧执行流的寄存器保存区，汇编在切换前写入。
    /// - `next`：要恢复的下一条内核执行流的现场。
    fn oslab_task_switch(old: *mut KernelContext, next: *const KernelContext);
    /// 启动根页表在链接镜像中的地址，用于退出私有任务根。
    static __boot_page_tables_start: u8;
}
/// 任务在调度与回收过程中可观察的生命周期。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum TaskState {
    /// 等待调度的可运行任务，可出现在就绪队列中。
    Runnable,
    /// 当前 hart 正在执行该任务。
    Running,
    /// 等待时间、输入或队列事件；唤醒前不在 ready 中。
    Sleeping,
    /// 已经发布终态，待切离旧根和旧栈后释放资源。
    Exited,
    /// 程序资源已回收，槽可复用，保存的终态仍可查询。
    Reapable,
}
/// 任务槽、编号或调度状态造成的失败。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    /// 所有槽都在使用，无法发布新任务。
    Full,
    /// 下一个 ID 不能继续作为用户页所有者编号。
    IdExhausted,
    /// 调度器已经在工作，不支持从当前任务嵌套启动。
    AlreadyRunning,
    /// 当前没有此运行入口可调度的任务。
    NoRunnable,
    /// 事务发布前的外部提交失败，保存其原始 errno。
    Commit(i64),
}
/// 阻塞原因决定应由哪种事件重新把任务送入就绪队列。
#[derive(Clone, Copy, Eq, PartialEq)]
enum Wait {
    /// 当前没有等待条件。
    None,
    /// 等待绝对时间 tick 到期。
    Timer(u64),
    /// 等待消息队列提供记录，具体队列保存等待者身份。
    Queue,
    /// 等待前台标准输入的新字节。
    Input,
}
/// 一个用户程序的身份、私有资源和运行或终止状态。
struct Task {
    /// 发布时生成的任务编号，槽复用不能让旧 ID 指向新任务。
    id: u64,
    /// 调度器用它区分可运行、运行、阻塞与终态。
    state: TaskState,
    /// 退出后记录状态值及原因，活任务保持 None。
    terminal: Option<(i32, u32)>,
    /// 为真时退出资源保留到 join，以便调用者观察最终状态。
    retain_until_join: bool,
    /// 该任务暂停在 S 态时需恢复的寄存器和栈指针。
    context: KernelContext,
    /// 本次睡眠由何种事件唤醒。
    wait: Wait,
    /// 拥有用户页表及程序页面；回收时取走并释放。
    program: Option<LoadedProgram>,
}
/// 按 RV64 调用约定对齐到 16 字节的固定内核栈。
#[repr(align(16))]
struct Stack([u8; STACK_SIZE]);
/// 一个可复用位置同时拥有任务记录与它运行时的内核栈。
struct Slot {
    /// 空槽为 None，活动或待回收槽保存 Task。
    task: Option<Task>,
    /// 从用户态陷入或在内核挂起时使用的私有栈。
    stack: Stack,
}
/// 单 hart 调度器，维护任务槽、可运行次序以及 S 态恢复位置。
struct Scheduler {
    /// 所有任务的物理存储与栈，数量由 CAPACITY 限制。
    slots: [Slot; CAPACITY],
    /// 只保存可运行槽号，队首先运行，主动让出的任务回到队尾。
    ready: VecDeque<usize>,
    /// 当前在 hart 上运行的槽；调度器栈上为 None。
    current: Option<usize>,
    /// 下次成功发布任务可用的 ID，只有提交完成才递增。
    next_id: u64,
    /// 调度循环的寄存器现场，任务让出或退出后从这里继续。
    boot: KernelContext,
    /// 调度器入口的重入保护，运行循环开始时置位。
    started: bool,
}
// 单hart，所有入口保持SIE关闭；不跨switch持有引用。
/// 唯一全局调度器，由单 hart、关中断的调度路径串行访问。
static mut SCHEDULER: Scheduler = Scheduler {
    slots: [const {
        Slot {
            task: None,
            stack: Stack([0; STACK_SIZE]),
        }
    }; CAPACITY],
    ready: VecDeque::new(),
    current: None,
    next_id: 1,
    boot: KernelContext::EMPTY,
    started: false,
};
/// 取得调度器短借用，切换执行流时不能继续持有它。
fn scheduler() -> &'static mut Scheduler {
    unsafe { &mut *(&raw mut SCHEDULER) }
}
impl Scheduler {
    /// 按已知有效的活动槽号取得任务记录。
    ///
    /// # 参数
    ///
    /// - `slot`：当前要访问的槽下标。
    fn task(&mut self, slot: usize) -> &mut Task {
        self.slots[slot].task.as_mut().unwrap()
    }
    /// 按不会因槽复用而重复的任务 ID 查找。
    ///
    /// # 参数
    ///
    /// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
    fn find(&mut self, id: u64) -> Option<&mut Task> {
        self.slots
            .iter_mut()
            .filter_map(|s| s.task.as_mut())
            .find(|t| t.id == id)
    }
    /// 选择空槽或资源已回收的槽，新任务可以安全使用其栈。
    fn free_slot(&self) -> Option<usize> {
        self.slots.iter().position(|s| {
            s.task
                .as_ref()
                .is_none_or(|t| t.state == TaskState::Reapable)
        })
    }
    /// 判断是否仍有阻塞任务，决定空闲时应等待事件还是结束调度。
    fn has_sleepers(&self) -> bool {
        self.slots.iter().any(|s| {
            s.task
                .as_ref()
                .is_some_and(|t| t.state == TaskState::Sleeping)
        })
    }
    /// 恢复启动页表，使回收任务资源时不再使用其私有根。
    fn activate_boot(&self) {
        // 高位链接地址减去固定别名偏移，得到 satp 需要的物理根。
        let root =
            (&raw const __boot_page_tables_start as usize).wrapping_sub(0xffff_ffbf_8000_0000);
        // 模式值 8 放入 satp 高四位选择 Sv39；根物理地址除以 4096 得到 PPN。
        unsafe { crate::sv39::activate_satp((8usize << 60) | (root >> 12)) };
    }
    /// 运行槽前切到其私有地址空间，内核高位映射仍共享。
    ///
    /// # 参数
    ///
    /// - `slot`：当前要访问的槽下标。
    fn activate(&mut self, slot: usize) {
        unsafe { self.task(slot).program.as_ref().unwrap().space.activate() };
    }
}
/// 预检槽和所有者编号供装载器使用，调用本身不消耗 ID。
pub fn next_id_for_preparation() -> Result<u32, Error> {
    // 预检与真正发布都访问同一份任务状态。
    let state = scheduler();
    state.free_slot().ok_or(Error::Full)?;
    // 零保留；超过 u32 范围时无法把该 ID 作为页池的用户身份。
    if state.next_id == 0 || state.next_id > u32::MAX as u64 {
        return Err(Error::IdExhausted);
    }
    Ok(state.next_id as u32)
}
/// 发布普通任务，退出后由安全回收点回收程序资源。
///
/// # 参数
///
/// - `program`：已装载但尚未发布的用户程序，调用方移交其空间所有权。
pub fn create(program: LoadedProgram) -> Result<u64, Error> {
    create_inner(program, |_| Ok(()), false)
}
/// 发布可 join 的任务，保留退出结果供创建者等待。
///
/// # 参数
///
/// - `program`：已装载但尚未发布的用户程序，调用方移交其空间所有权。
pub fn create_joinable(program: LoadedProgram) -> Result<u64, Error> {
    create_inner(program, |_| Ok(()), true)
}
/// 执行附加提交操作后才向就绪队列发布任务，失败则回收程序。
///
/// # 参数
///
/// - `program`：已装载但尚未发布的用户程序，调用方移交其空间所有权。
/// - `commit`：发布任务前以候选 ID 执行的最后一步；返回错误时丢弃这次创建。
pub fn create_transaction(
    program: LoadedProgram,
    commit: impl FnOnce(u64) -> Result<(), i64>,
) -> Result<u64, Error> {
    create_inner(program, commit, false)
}
/// 统一处理普通、可 join 和带提交回调的创建请求。
///
/// # 参数
///
/// - `program`：已装载但尚未发布的用户程序，调用方移交其空间所有权。
/// - `commit`：发布任务前以候选 ID 执行的最后一步；返回错误时丢弃这次创建。
/// - `joinable`：为真时保留终态相关资源，直到 join 请求接管回收。
fn create_inner(
    program: LoadedProgram,
    commit: impl FnOnce(u64) -> Result<(), i64>,
    joinable: bool,
) -> Result<u64, Error> {
    // 外部完成队列预留是最后一个可能失败的步骤；失败不消耗任务ID。
    // 选定编号并调用发布前的回调，此时任务对调度器仍不可见。
    let prepared = (|| {
        // 把已验证可作页所有者的编号转换成任务 ABI 使用的 u64。
        let id = next_id_for_preparation()? as u64;
        commit(id).map_err(Error::Commit)?;
        Ok(id)
    })();
    // 按准备是否成功选择提交任务或销毁尚未发布的私有程序。
    let id = match prepared {
        // 没有后续可失败的外部提交步骤，可以使用此 ID。
        Ok(id) => id,
        // 回调或容量检查失败，装载器拥有的全部资源在此归还。
        Err(e) => {
            program.rollback().expect("未发布程序回滚");
            return Err(e);
        }
    };
    // 取得调度器，准备向已知可用的槽发布对象。
    let state = scheduler();
    // 此前已经预检容量，当前不可抢占，空槽仍可用。
    let slot = state.free_slot().unwrap();
    // 固定栈向低地址增长，起始 sp 设为数组末端之后的对齐地址。
    let top = state.slots[slot].stack.0.as_ptr() as usize + STACK_SIZE;
    state.slots[slot].task = Some(Task {
        id,
        state: TaskState::Runnable,
        terminal: None,
        retain_until_join: joinable,
        context: KernelContext::entry(task_entry, top),
        wait: Wait::None,
        program: Some(program),
    });
    state.next_id += 1;
    state.ready.push_back(slot);
    Ok(id)
}
/// 取得当前运行任务的 ID；S 调度循环或尚未启动返回 None。
pub fn current_id() -> Option<u64> {
    scheduler().current.map(|s| scheduler().task(s).id)
}
/// 按已发布 ID 查询调度状态，未命中返回 None。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn state_of(id: u64) -> Option<TaskState> {
    scheduler().find(id).map(|t| t.state)
}
/// 读取已记录的退出状态；尚未退出或 ID 不存在返回 None。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn exit_status(id: u64) -> Option<i32> {
    scheduler().find(id)?.terminal.map(|t| t.0)
}
/// Box保持真实空间地址稳定；借用到join，C destroy仍拒绝任务持有的空间。
/// 借出任务拥有的地址空间句柄，资源回收后不再有效。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn address_space(id: u64) -> Option<*mut core::ffi::c_void> {
    scheduler()
        .find(id)?
        .program
        .as_mut()
        .map(|program| (&mut *program.space as *mut RuntimeSpace).cast())
}
/// 在当前任务的程序对象上执行非阻塞回调，借用不得跨任务切换。
///
/// # 参数
///
/// - `action`：在临时借用有效期间同步调用的操作；执行结束后交还借用。
pub(crate) fn with_current_program<T>(action: impl FnOnce(&mut LoadedProgram) -> T) -> T {
    // 从同一调度器取得当前槽和它拥有的程序。
    let state = scheduler();
    // 只允许在已派发的任务上下文调用，S 调度循环没有当前槽。
    let slot = state.current.expect("任务上下文");
    action(state.task(slot).program.as_mut().unwrap())
}
/// 短借当前任务的空间来解释该任务的用户虚拟地址。
///
/// # 参数
///
/// - `action`：在临时借用有效期间同步调用的操作；执行结束后交还借用。
pub fn with_current_space<T>(action: impl FnOnce(&RuntimeSpace) -> T) -> T {
    with_current_program(|program| action(&program.space))
}
/// 允许回收指定可 join 任务的退出资源；无该 ID 返回 false。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn request_join(id: u64) -> bool {
    // ID 未命中不能登记等待，也不改变其他任务。
    let Some(task) = scheduler().find(id) else {
        return false;
    };
    task.retain_until_join = false;
    reap_exited();
    true
}
/// 只在资源已回收后交付该任务保存的状态与原因。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn joined_result(id: u64) -> Option<(i32, u32)> {
    // 有效且已结束回收的任务才有可以交付的终态。
    let task = scheduler().find(id)?;
    (task.state == TaskState::Reapable).then_some(task.terminal?)
}
/// joinable任务在join之前保留结果页；普通spawn子任务在安全切离后自动归还。
/// 绝不通过清零页库存或重置ID来伪造连续运行没有泄漏。
/// 在已离开退出栈与退出页表后归还私有资源，让对应槽可复用。
pub fn reap_exited() {
    // 读取实际硬件栈指针，确认不会清零仍在运行的栈。
    let sp: usize;
    // 读取当前页表根的页号，防止回收仍在做地址翻译的根。
    let satp: usize;
    unsafe {
        asm!("mv {}, sp", out(reg) sp, options(nostack));
        asm!("csrr {}, satp", out(reg) satp, options(nostack))
    };
    // 依次检查有限槽，可能有不止一个已经切离的退出任务。
    for slot in 0..CAPACITY {
        // 每轮取一次调度状态，回收范围只限此次定位的槽。
        let state = scheduler();
        // 绝对不能清理调度器认定还在执行的任务。
        if state.current == Some(slot) {
            continue;
        }
        // 固定栈数组的低地址，结合 STACK_SIZE 检查当前 sp 是否落在里面。
        let low = state.slots[slot].stack.0.as_ptr() as usize;
        // 空槽没有程序资源，继续检查下一项。
        let Some(task) = state.slots[slot].task.as_mut() else {
            continue;
        };
        // 活任务或明确保留给 join 的已退出任务暂不清理。
        if task.state != TaskState::Exited || task.retain_until_join {
            continue;
        }
        // 取走唯一程序所有权，确保私有页只回收一次。
        let program = task.program.take().unwrap();
        assert!(sp < low || sp >= low + STACK_SIZE, "不能在退出栈上回收");
        assert_ne!(
            satp & ((1usize << 44) - 1),
            program.space.root >> 12,
            "不能回收活跃根"
        );
        program.rollback().expect("退出程序资源回收");
        // 每轮取一次调度状态，回收范围只限此次定位的槽。
        let state = scheduler();
        state.slots[slot].stack.0.fill(0);
        state.task(slot).state = TaskState::Reapable;
    }
}
/// 返回就绪队列长度，只计还在排队的可运行任务。
pub fn ready_count() -> usize {
    scheduler().ready.len()
}
/// 从 S 态运行已准备的任务，全部运行条件结束后返回。
pub fn run() -> Result<(), Error> {
    run_mode(false)
}
/// 运行一次调度回合，从任务切回调度器后把控制权交还调用者。
pub fn run_once() -> Result<(), Error> {
    run_mode(true)
}
/// single_round 选择只切换一个回合或持续运行；调度状态由同一循环维护。
///
/// # 参数
///
/// - `single_round`：为真时只执行一个调度回合后返回 S 调用者。
fn run_mode(single_round: bool) -> Result<(), Error> {
    // 拒绝嵌套调度，避免覆盖调用者的启动现场。
    if scheduler().started {
        return Err(Error::AlreadyRunning);
    }
    // 既无就绪任务也无待唤醒者时，这一轮无法前进。
    if scheduler().ready.is_empty() && !scheduler().has_sleepers() {
        return Err(Error::NoRunnable);
    }
    scheduler().started = true;
    // 持续挑选就绪任务，在耗尽或指定单回合结束时退出。
    loop {
        // 取出最先入队的槽，保持轮转调度的先后次序。
        let next = scheduler().ready.pop_front();
        // 就绪队列为空时先恢复启动根，检查是否还需等待外部事件。
        let Some(slot) = next else {
            scheduler().activate_boot();
            // 没有任何阻塞任务就可以返回；否则在启动栈等待时钟。
            if !scheduler().has_sleepers() {
                break;
            }
            // 所有阻塞任务都保留在各自内核栈。调度器在原S调用栈等待timer，
            // 不再另建idle线程/上下文；中断只把到期任务重新加入ready。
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
        // 只保留两个裸现场地址跨汇编切换，Rust 借用在块末结束。
        let (boot, next) = {
            // 把选中任务标为 Running 并切换页表后才能恢复其 CPU 现场。
            let state = scheduler();
            state.current = Some(slot);
            state.task(slot).state = TaskState::Running;
            state.activate(slot);
            (&raw mut state.boot, &raw const state.task(slot).context)
        };
        crate::sleep::begin_user_quantum();
        unsafe { oslab_task_switch(boot, next) };
        reap_exited();
        // 只要求一回合时，在任务首次切回 S 调度器后退出。
        if single_round {
            break;
        }
    }
    scheduler().started = false;
    Ok(())
}
/// yield/阻塞/退出都返回同一个S调度循环；任务恢复时继续原trap栈，不重跑系统调用。
/// 把现场从任务保存回其槽，再恢复调度器栈；退出路径会先换回启动根。
///
/// # 参数
///
/// - `exiting`：为真表示本任务不再恢复，须在切离前换回启动根。
fn switch_current(exiting: bool) {
    // 取出旧任务和调度器现场地址，二者的保存区域均须跨切换保持稳定。
    let (old, boot) = {
        // 修改当前槽记录后结束借用，汇编才能切换执行流。
        let state = scheduler();
        // 取走当前记录使调度器恢复时处于没有运行任务的状态。
        let slot = state.current.take().expect("当前任务切换");
        // 非退出暂停保留同root的TLB，退出先换根才允许S调度器回收。
        // 退出者将被回收，必须先切离其私有根；普通暂停可保留原根。
        if exiting {
            state.activate_boot();
        }
        (&raw mut state.task(slot).context, &raw const state.boot)
    };
    unsafe { oslab_task_switch(old, boot) };
}
/// 将当前任务放回 ready 队尾再切回调度器，下次从原位置继续。
pub fn yield_current() {
    // 调度器维护就绪队列和当前槽，需一起更新。
    let state = scheduler();
    // 取出正在执行者的槽号，作为队尾登记值。
    let slot = state.current.unwrap();
    state.task(slot).state = TaskState::Runnable;
    state.ready.push_back(slot);
    switch_current(false);
}
/// 将当前任务的等待条件登记为 wait，并切回调度器。
///
/// # 参数
///
/// - `wait`：保存到当前任务上的等待原因与可选唤醒期限。
fn block(wait: Wait) {
    // 先借调度器记录阻塞状态，再离开任务的内核栈。
    let state = scheduler();
    // 阻塞只发生在当前已派发的任务上。
    let slot = state.current.unwrap();
    state.task(slot).state = TaskState::Sleeping;
    state.task(slot).wait = wait;
    crate::sleep::arm_input_poll();
    switch_current(false);
}
/// 挂起当前任务直到指定绝对 tick 到期。
///
/// # 参数
///
/// - `deadline`：等待或比较的绝对 tick 值。
pub fn sleep_current(deadline: u64) {
    block(Wait::Timer(deadline));
}
/// 让当前任务等待队列事件，等待者与队列的对应关系保存在队列对象中。
///
/// # 参数
///
/// - `_queue`：接收者等待的队列 ID，由消息队列保存任务与队列的对应关系。
pub fn block_current(_queue: u64) {
    block(Wait::Queue);
}
/// 暂停当前任务，直到标准输入服务保留字节并唤醒它。
pub fn block_input() {
    block(Wait::Input);
}
/// 清除指定槽的等待条件，送到 ready 队尾。
///
/// # 参数
///
/// - `slot`：当前要访问的槽下标。
fn wake_slot(slot: usize) {
    // 使用同一个调度状态发布唤醒与入队。
    let state = scheduler();
    // 取得正待唤醒的任务，将其转换成可运行态。
    let task = state.task(slot);
    task.wait = Wait::None;
    task.state = TaskState::Runnable;
    state.ready.push_back(slot);
}
/// 按 ID 唤醒队列等待者，未找到相应等待返回 false。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn wake(id: u64) -> bool {
    // 查找 ID 和 Wait::Queue 均匹配的槽，避免唤醒在等其他事件的任务。
    let slot = scheduler().slots.iter().position(|s| {
        s.task
            .as_ref()
            .is_some_and(|t| t.id == id && t.wait == Wait::Queue)
    });
    // 确实找到了队列等待者才调用统一的入队路径。
    if let Some(slot) = slot {
        wake_slot(slot);
    }
    slot.is_some()
}
/// 查询有无等待标准输入的任务，供定时轮询按需工作。
pub fn has_input_waiters() -> bool {
    scheduler()
        .slots
        .iter()
        .any(|s| s.task.as_ref().is_some_and(|t| t.wait == Wait::Input))
}
/// 在输入等待者中优先唤醒任务 ID 最小的一位。
pub fn wake_input() -> bool {
    // 槽号用于入队，任务编号用于决定多个输入等待者的先后。
    let slot = scheduler()
        .slots
        .iter()
        .enumerate()
        .filter_map(|(s, v)| {
            // 跳过空槽，只考虑已登记任务。
            let task = v.task.as_ref()?;
            (task.wait == Wait::Input).then_some((s, task.id))
        })
        .min_by_key(|v| v.1)
        .map(|v| v.0);
    // 选出候选才发布唤醒；没有等待者时返回 false。
    if let Some(slot) = slot {
        wake_slot(slot);
    }
    slot.is_some()
}
/// 按到期次序唤醒所有已经到期的 timer 等待者，返回数量。
///
/// # 参数
///
/// - `now`：所有候选睡眠任务共同使用的当前时间快照，以 tick 计。
pub fn wake_due(now: u64) -> usize {
    // 记录此次实际送回就绪队列的任务数量。
    let mut count = 0;
    // 重复选择一个已到期的任务，直到剩余期限都还在未来。
    loop {
        // 先到期者先入队，同期限按ID；比较使用环绕距离而非简单无符号排序。
        // 按逾期时长再按 ID 挑选最先应得到服务的任务。
        let next = scheduler()
            .slots
            .iter()
            .enumerate()
            .filter_map(|(s, v)| {
                // 无任务的槽无法参与到期比较。
                let task = v.task.as_ref()?;
                // 只有 Wait::Timer 携带可与 now 比较的截止时间。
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
        // 没有到期候选时退出循环并交回本次唤醒数。
        let Some((slot, _, _)) = next else {
            break;
        };
        wake_slot(slot);
        count += 1;
    }
    count
}
/// 选择对当前 tick 而言最近的一个睡眠截止时间。
///
/// # 参数
///
/// - `now`：所有候选睡眠任务共同使用的当前时间快照，以 tick 计。
pub fn next_sleep_deadline(now: u64) -> Option<u64> {
    scheduler()
        .slots
        .iter()
        .filter_map(|s| {
            // 从每个活动槽只提取 timer 等待的期限，忽略输入与队列等待。
            let Wait::Timer(deadline) = s.task.as_ref()?.wait else {
                return None;
            };
            Some(deadline)
        })
        .min_by_key(|deadline| {
            // 已经到期的距离记零；未来期限按环绕 tick 距离比较。
            if crate::time::reached(now, *deadline) {
                0
            } else {
                deadline.wrapping_sub(now)
            }
        })
}

/// 正常结束当前用户任务并发布其退出状态。
///
/// # 参数
///
/// - `status`：当前任务的用户退出状态或陷阱状态值。
pub fn exit_current_with_status(status: i32) -> ! {
    exit(status, status, oslab_abi::MQ_COMPLETION_REASON_NORMAL_EXIT)
}
/// 异常终止当前任务，对 join 和完成队列使用各自约定的状态编码。
///
/// # 参数
///
/// - `status`：当前任务的用户退出状态或陷阱状态值。
pub fn exit_current_with_task_trap(status: i32) -> ! {
    exit(status, -1, oslab_abi::MQ_COMPLETION_REASON_TASK_TRAP)
}
/// 统一提交终态、通知订阅者、解除关联并永久切离当前任务。
///
/// # 参数
///
/// - `status`：当前任务的用户退出状态或陷阱状态值。
/// - `completion_status`：交付给消息队列完成记录的状态值。
/// - `reason`：对外报告的退出原因，区分普通 exit 与用户故障。
fn exit(status: i32, completion_status: i32, reason: u32) -> ! {
    // 用真实退出者 ID 清除消息关系和前台输入归属。
    let id = current_id().unwrap();
    // 取得当前任务表，以便在其他路径可见前先登记终态。
    let state = scheduler();
    // 即将退出的是当前执行槽。
    let slot = state.current.unwrap();
    // 终态公布后不得再把此任务送回 ready 队列。
    let task = state.task(slot);
    task.terminal = Some((
        status,
        // join 原因用 1 表示普通退出、2 表示用户陷阱；与队列记录各自编码。
        if reason == oslab_abi::MQ_COMPLETION_REASON_NORMAL_EXIT {
            1
        } else {
            2
        },
    ));
    task.state = TaskState::Exited;
    task.wait = Wait::None;
    // 清理完成队列时 owner 必须已是终态：取消预留不能把前台输入
    // 从仍存活的 child 归还给这个即将切离的任务。当前槽位直到切换后才回收。
    crate::spawn::on_task_exit(id);
    crate::mq::complete_task(id, completion_status, reason);
    crate::mq::on_task_exit(id);
    switch_current(true);
    unreachable!("退出任务不能再被调度")
}
/// 新任务第一次恢复时的内核入口，设置用户寄存器并通过 sret 开始运行。
extern "C" fn task_entry() -> ! {
    reap_exited();
    // pc 与 sp 是用户入口和栈指针，argc 是要传入用户 a0 的参数个数。
    let (pc, sp, argc) = with_current_program(|p| (p.entry, p.initial_sp, p.argc));
    // 把当前内核栈顶保存到 sscratch，为下次从用户态陷入保留恢复位置。
    let kernel_sp: usize;
    unsafe { asm!("mv {}, sp", out(reg) kernel_sp, options(nostack)) };
    unsafe {
        // sscratch 保存内核栈，sepc 指向用户入口。清除 SPP（0x100）选择 U 态，设置 SPIE（0x20）准备恢复中断。
        asm!("csrw sscratch, a2", "csrw sepc, a0", "li t0, 0x100", "csrc sstatus, t0",
            // 令 a0=argc，argv 紧跟栈首的八字节 argc，故 a1=sp+8；a2 清零表示本入口没有附加参数。
            "li t0, 0x20", "csrs sstatus, t0", "mv sp, a1", "mv a0, a3", "addi a1, sp, 8",
            "li a2, 0", "fence.i", "sret",
            in("a0") pc, in("a1") sp, in("a2") kernel_sp, in("a3") argc, options(noreturn));
    }
}
