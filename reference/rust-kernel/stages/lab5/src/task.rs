//! 实验五只保存无参ELF任务的生命期；一次同步运行到退出后回到S调用者。
//! 还没有ready队列、上下文切换、输入等待或消息队列。
use crate::{elf_loader::LoadedProgram, sv39::RuntimeSpace};
/// 课程运行时预留四个任务槽，并限制同时持有的任务数。
const CAPACITY: usize = 4;
/// 任务槽、编号或调度状态造成的失败。
#[derive(Clone, Copy, Debug)]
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
    /// 拥有用户页表及程序页面；回收时取走并释放。
    program: Option<LoadedProgram>,
    /// 退出后记录状态值及原因，活任务保持 None。
    terminal: Option<(i32, u32)>,
}
/// 同步执行阶段按槽持有程序，槽为空时尚可装入新任务。
static mut TASKS: [Option<Task>; CAPACITY] = [const { None }; CAPACITY];
/// 从 1 开始单调分发任务号，0 用于表示尚无任务。
static mut NEXT_ID: u64 = 1;
/// 同步用户程序正在使用的槽；回到 S 调用者时清空。
static mut CURRENT: Option<usize> = None;
/// 短借静态任务表，当前阶段由单 hart 串行操作。
fn tasks() -> &'static mut [Option<Task>; CAPACITY] {
    unsafe { &mut *(&raw mut TASKS) }
}
/// 预检槽和所有者编号供装载器使用，调用本身不消耗 ID。
pub fn next_id_for_preparation() -> Result<u32, Error> {
    // 所有槽均已装有程序时，先报告容量耗尽。
    if tasks().iter().all(Option::is_some) {
        return Err(Error::Full);
    }
    // 读取候选编号，预检不消耗它。
    let id = unsafe { NEXT_ID };
    // 零与不能编码为用户所有者的编号均不能发布。
    if id == 0 || id > u32::MAX as u64 {
        Err(Error::IdExhausted)
    } else {
        Ok(id as u32)
    }
}
/// 发布可 join 的任务，保留退出结果供创建者等待。
///
/// # 参数
///
/// - `program`：已装载但尚未发布的用户程序，调用方移交其空间所有权。
pub fn create_joinable(program: LoadedProgram) -> Result<u64, Error> {
    // 成功取得可用编号才保留程序，失败立刻回滚新装载的资源。
    let id = match next_id_for_preparation() {
        // 编号经预检后可转换为对外的 u64。
        Ok(id) => id as u64,
        // 预检失败时程序尚未发布，这里负责完整归还。
        Err(error) => {
            program.rollback().expect("创建失败回滚");
            return Err(error);
        }
    };
    // 用先前检查通过的首个空槽保存程序和终态位置。
    let slot = tasks().iter().position(Option::is_none).unwrap();
    tasks()[slot] = Some(Task {
        id,
        program: Some(program),
        terminal: None,
    });
    unsafe {
        NEXT_ID += 1;
    }
    Ok(id)
}
/// 从对外任务 ID 查回当前内部槽位置。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
fn slot(id: u64) -> Option<usize> {
    tasks()
        .iter()
        .position(|t| t.as_ref().is_some_and(|t| t.id == id))
}
/// 借出任务拥有的地址空间句柄，资源回收后不再有效。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn address_space(id: u64) -> Option<*mut core::ffi::c_void> {
    // 按 ID 取得任务，随后借出其仍持有的空间。
    let t = tasks()[slot(id)?].as_mut()?;
    Some((&mut *t.program.as_mut()?.space as *mut RuntimeSpace).cast())
}
/// 短借当前任务的空间来解释该任务的用户虚拟地址。
///
/// # 参数
///
/// - `f`：在当前用户空间借用有效期间同步调用的函数。
pub fn with_current_space<T>(f: impl FnOnce(&RuntimeSpace) -> T) -> T {
    // 同步执行的槽是解释系统调用用户指针的唯一地址空间。
    let current = unsafe { CURRENT }.expect("当前同步ELF");
    f(&tasks()[current]
        .as_ref()
        .unwrap()
        .program
        .as_ref()
        .unwrap()
        .space)
}
/// 从 S 态运行已准备的任务，全部运行条件结束后返回。
pub fn run() -> Result<(), Error> {
    // 同步执行阶段同一时间只能运行一个用户程序。
    if unsafe { CURRENT }.is_some() {
        return Err(Error::AlreadyRunning);
    }
    // 记录本次是否真正执行了一个尚未终止的程序。
    let mut ran = false;
    // 按槽位顺序运行所有存在且尚未结束的程序。
    for slot in 0..CAPACITY {
        // 空槽直接跳过，不产生退出记录。
        let Some(t) = tasks()[slot].as_ref() else {
            continue;
        };
        // 已有终态说明它正在等待 join，不应重复执行。
        if t.terminal.is_some() {
            continue;
        }
        // 借出已装载程序，只提取即将进入 U 态所需的数值。
        let p = t.program.as_ref().unwrap();
        // 物理根、用户入口及初始栈指针均为标量，切换时不跨界保留 Rust 引用。
        let (root, entry, sp) = (p.space.root, p.entry, p.initial_sp);
        unsafe {
            CURRENT = Some(slot);
        }
        // 为同步执行返回的状态和退出原因预留内核存储。
        let mut result = crate::lab_api::OslabUserResult {
            status: 0,
            reason: 0,
        };
        // 接口成功说明已从用户态回到 S 态；用户退出原因另看 result。
        let rc = unsafe { crate::user_entry::execute_root(root, entry, sp, &mut result) };
        assert_eq!(rc, 0, "同步执行准备完成的ELF");
        tasks()[slot].as_mut().unwrap().terminal =
            Some((result.status as i32, result.reason as u32));
        unsafe {
            CURRENT = None;
        }
        ran = true;
    }
    // 至少运行过一个任务才报告成功，否则由调用者处理 NoRunnable。
    if ran { Ok(()) } else { Err(Error::NoRunnable) }
}
/// 等待同步任务结束，取走终态并释放它的程序空间。
///
/// # 参数
///
/// - `id`：要查找或操作的任务 ID，与可复用的槽下标区分。
pub fn join(id: u64) -> Option<(i32, u32)> {
    // 查找目标 ID 所在槽，找不到则没有可等待的结果。
    let index = slot(id)?;
    // 尚无终态时通过同步运行让任务执行到退出。
    if tasks()[index].as_ref()?.terminal.is_none() {
        run().ok()?;
    }
    // 从表中取走任务所有权，空出槽位用于后续创建。
    let t = tasks()[index].take()?;
    // 保存退出值和原因，随后销毁不再活跃的用户程序。
    let result = t.terminal?;
    t.program?
        .rollback()
        .expect("退出后已恢复S根，回收用户空间");
    Some(result)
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
