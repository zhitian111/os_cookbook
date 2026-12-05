//! 这里只有一个任务。用两份内核现场就能看清 yield 在哪里停下，又从哪里接着走。

use crate::{elf_loader::LoadedProgram, runtime::KernelCell, sv39::Space};
use core::arch::{asm, global_asm};

global_asm!(include_str!("task_switch.S"));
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

#[repr(align(16))]
struct Stack([u8; STACK_SIZE]);

// 留在静态区，换栈时即使临时借用结束，栈的地址也不变。
static mut STACK: Stack = Stack([0; STACK_SIZE]);

fn stack_base() -> *mut u8 {
    unsafe { (&raw mut STACK.0).cast() }
}

#[derive(Clone, Copy, Debug)]
pub enum Error {
    Full,
    IdExhausted,
    AlreadyRunning,
    NotJoinable,
    NoRunnable,
}

struct Task {
    id: u64,
    program: LoadedProgram,
    running: bool,
    terminal: Option<(i32, u32)>,
    context: KernelContext,
}

struct Slot {
    next_id: u64,
    task: Option<Task>,
    caller: KernelContext,
}

static SLOT: KernelCell<Slot> = KernelCell::new(Slot {
    next_id: 1,
    task: None,
    caller: KernelContext::EMPTY,
});

/// 先检查能不能再建任务。没装好 ELF 时，槽还是空的，编号也没有消耗。
pub fn available_id() -> Result<u64, Error> {
    SLOT.with(|slot| {
        if slot.task.is_some() {
            return Err(Error::Full);
        }
        if slot.next_id > i64::MAX as u64 {
            return Err(Error::IdExhausted);
        }
        Ok(slot.next_id)
    })
}

pub fn create_joinable(program: LoadedProgram) -> Result<u64, Error> {
    let id = match available_id() {
        Ok(id) => id,
        Err(e) => {
            program.release().expect("回收未能启动的程序");
            return Err(e);
        }
    };
    SLOT.with(|slot| {
        slot.task = Some(Task {
            id,
            program,
            running: false,
            terminal: None,
            context: KernelContext::entry(task_entry, stack_base() as usize + STACK_SIZE),
        });
        slot.next_id += 1;
    });
    Ok(id)
}

pub fn current_id() -> Option<u64> {
    SLOT.with(|slot| {
        let task = slot.task.as_ref()?;
        task.running.then_some(task.id)
    })
}

/// 可以在退出后、join 前查看程序写下的最后几个字节。拿到结果以后就不能再用这个地址。
pub fn address_space(id: u64) -> Option<*mut core::ffi::c_void> {
    SLOT.with(|slot| {
        let task = slot.task.as_mut().filter(|t| t.id == id)?;
        Some((&raw mut *task.program.space).cast())
    })
}

/// 处理 brk 时要修改堆边界。完成这一次操作就归还借用，换栈时不能拿着它。
pub(crate) fn with_current_program<T>(action: impl FnOnce(&mut LoadedProgram) -> T) -> T {
    SLOT.with(|slot| {
        let task = slot.task.as_mut().expect("用户程序已经装好");
        assert!(task.running);
        action(&mut task.program)
    })
}

pub fn with_current_space<T>(action: impl FnOnce(&Space) -> T) -> T {
    with_current_program(|program| action(&program.space))
}

/// 第一次从 task_entry 开始，以后每次都从 return_to_caller 的换栈处接着走。
pub fn run_once() -> Result<(), Error> {
    let (caller, next) = SLOT.with(|slot| {
        let task = slot.task.as_mut().ok_or(Error::NoRunnable)?;
        if task.running {
            return Err(Error::AlreadyRunning);
        }
        if task.terminal.is_some() {
            return Err(Error::NoRunnable);
        }
        task.running = true;
        unsafe { task.program.space.activate() };
        Ok((&raw mut slot.caller, &raw const task.context))
    })?;
    // 两个地址在静态区，互不重叠。换栈前已经归还了 SLOT 的借用。
    unsafe { oslab_task_switch(caller, next) };
    Ok(())
}

/// 每次 yield 都让上面的 run_once 返回一次。
pub fn run() -> Result<(), Error> {
    loop {
        run_once()?;
        if SLOT.with(|slot| slot.task.as_ref().unwrap().terminal.is_some()) {
            return Ok(());
        }
    }
}

/// 内核栈和启动栈都在高半区，先换回启动页表，再切换栈。
fn return_to_caller() {
    let (old, caller) = SLOT.with(|slot| {
        let task = slot.task.as_mut().unwrap();
        task.running = false;
        (&raw mut task.context, &raw const slot.caller)
    });
    unsafe { crate::sv39::activate_boot() };
    // 与 run_once 里的切换方向相反。等下一次调用 run_once 时，这里才返回。
    unsafe { oslab_task_switch(old, caller) };
}

pub fn yield_current() {
    return_to_caller();
}

pub fn exit_current_with_status(status: i32) -> ! {
    exit(status, 1)
}

pub fn exit_current_with_task_trap(status: i32) -> ! {
    exit(status, 2)
}

fn exit(status: i32, reason: u32) -> ! {
    SLOT.with(|slot| {
        slot.task.as_mut().unwrap().terminal = Some((status, reason));
    });
    return_to_caller();
    unreachable!("退出的任务不能再次运行")
}

/// 初次运行没有可恢复的用户帧。把内核栈顶交给 sscratch，汇编用入口地址和用户栈完成 sret。
extern "C" fn task_entry() -> ! {
    let (pc, sp) = with_current_program(|p| (p.entry, p.initial_sp));
    let kernel_sp: usize;
    unsafe { asm!("mv {}, sp", out(reg) kernel_sp, options(nostack)) };
    unsafe { oslab_task_enter(pc, sp, kernel_sp, 0) }
}

/// 也可以在 create 之后立即 join。先核对编号，免得一个旧号码启动了新程序。
pub fn join(id: u64) -> Result<(i32, u32), Error> {
    let finished = SLOT.with(|slot| {
        let task = slot
            .task
            .as_ref()
            .filter(|t| t.id == id)
            .ok_or(Error::NotJoinable)?;
        Ok(task.terminal.is_some())
    })?;
    if !finished {
        run()?;
    }
    let task = SLOT.with(|slot| slot.task.take().unwrap());
    task.program.release().expect("换回内核页表后回收用户空间");
    // 已经回到调用者的栈，现在可以清掉旧的内核栈。
    unsafe { stack_base().write_bytes(0, STACK_SIZE) };
    Ok(task.terminal.unwrap())
}

/// 写串口前先检查整个区间。后半段地址有误时，前半段也不能已经出现在屏幕上。
pub fn write(fd: usize, address: usize, count: usize) -> Result<usize, i64> {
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
        let mut buffer = [0u8; 128];
        let mut done = 0;
        while done < count {
            let n = (count - done).min(buffer.len());
            crate::user_copy::copy_in(space, address + done, &mut buffer[..n])
                .map_err(crate::user_copy::Error::errno)?;
            crate::uart::write(&buffer[..n]);
            done += n;
        }
        Ok(count)
    })
}
