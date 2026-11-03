//! 用户堆测试需要在yield后回到S调用者：这里只加入协作式暂停和继续。
//! ready保存已经创建的任务；定时抢占、睡眠和输入阻塞在下一单元加入。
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

/// 发布可 join 的任务，保留退出结果供创建者等待。
///
/// # 参数
///
/// - `program`：已装载但尚未发布的用户程序，调用方移交其空间所有权。
pub fn create_joinable(program: LoadedProgram) -> Result<u64, Error> {
    create_inner(program, true)
}

/// 统一处理普通、可 join 和带提交回调的创建请求。
///
/// # 参数
///
/// - `program`：已装载但尚未发布的用户程序，调用方移交其空间所有权。
/// - `joinable`：为真时保留终态相关资源，直到 join 请求接管回收。
fn create_inner(program: LoadedProgram, joinable: bool) -> Result<u64, Error> {
    // 任务表有空位并取得ID后，才发布完整的程序；失败不消耗ID。
    // 预检槽与编号，此阶段没有外部发布回调。
    let prepared = (|| {
        // 把已验证可作页所有者的编号转换成任务 ABI 使用的 u64。
        let id = next_id_for_preparation()? as u64;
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
/// 任务在join之前保留程序页和结果；join允许回收后，再从安全的S栈归还。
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
    // 当前阶段无可运行任务便返回，调用者可稍后再发起调度。
    if scheduler().ready.is_empty() {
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
            break;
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

/// 正常结束当前用户任务并发布其退出状态。
///
/// # 参数
///
/// - `status`：当前任务的用户退出状态或陷阱状态值。
pub fn exit_current_with_status(status: i32) -> ! {
    exit(status, 1)
}
/// 异常终止当前任务，对 join 和完成队列使用各自约定的状态编码。
///
/// # 参数
///
/// - `status`：当前任务的用户退出状态或陷阱状态值。
pub fn exit_current_with_task_trap(status: i32) -> ! {
    exit(status, 2)
}
/// 统一提交终态、通知订阅者、解除关联并永久切离当前任务。
///
/// # 参数
///
/// - `status`：当前任务的用户退出状态或陷阱状态值。
/// - `reason`：对外报告的退出原因，区分普通 exit 与用户故障。
fn exit(status: i32, reason: u32) -> ! {
    // 取得当前任务表，以便在其他路径可见前先登记终态。
    let state = scheduler();
    // 即将退出的是当前执行槽。
    let slot = state.current.unwrap();
    // 终态公布后不得再把此任务送回 ready 队列。
    let task = state.task(slot);
    // 公开原因值 1 为普通退出，其他终态按陷阱记录。
    task.terminal = Some((status, if reason == 1 { 1 } else { 2 }));
    task.state = TaskState::Exited;
    // 先记录终态；切离本栈和页表以后，join才允许真正回收。
    switch_current(true);
    unreachable!("退出任务不能再被调度")
}
/// 新任务第一次恢复时的内核入口，设置用户寄存器并通过 sret 开始运行。
extern "C" fn task_entry() -> ! {
    reap_exited();
    // 分别取出经过校验的 ELF 入口虚址和初始用户栈位置。
    let (pc, sp) = with_current_program(|p| (p.entry, p.initial_sp));
    // 此阶段只装载无参程序，启动时 a0 中的 argc 固定为零。
    let argc: usize = 0;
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

/// 将用户缓冲输出到 UART，成功时返回原请求的字节数。
///
/// # 参数
///
/// - `fd`：用户提供的文件描述符，课程以 0 作为标准输入、1 和 2 作为控制台输出。
/// - `address`：调用任务中的用户缓冲虚拟地址，访问前根据传送方向验证权限。
/// - `count`：用户请求的传输字节数。
pub fn write(fd: usize, address: usize, count: usize) -> Result<usize, i64> {
    // 课程输出只接收 fd 1 和 2，拒绝其他描述符。
    if fd != 1 && fd != 2 {
        return Err(crate::abi::EBADF);
    }
    with_current_space(|space| {
        crate::user_copy::validate(
            space,
            address,
            count,
            crate::user_copy::Direction::ReadFromUser,
        )
        .map_err(crate::user_copy::Error::errno)?;
        // 栈上 128 字节中转区供分块复制，内核不直接读用户指针。
        let mut buffer = [0u8; 128];
        // 累计成功发出的字节数，下一块从这个偏移开始。
        let mut done = 0;
        // 预检全范围后分块从用户映射复制并写 UART。
        while done < count {
            // 本次处理的字节数受剩余数据和中转区容量共同限制。
            let n = (count - done).min(buffer.len());
            crate::user_copy::copy_in(space, address + done, &mut buffer[..n])
                .map_err(crate::user_copy::Error::errno)?;
            crate::uart::write(&buffer[..n]);
            done += n;
        }
        Ok(count)
    })
}
