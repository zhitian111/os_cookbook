//! 在指定的根页表上运行一段用户代码，退出或出错时回到原来的函数调用处。

use crate::{
    sv39::{USER_END, USER_START},
    trap::TrapFrame,
};
use core::{
    arch::global_asm,
    sync::atomic::{AtomicBool, Ordering},
};

#[repr(C, align(16))]
struct Stack([u8; 16384]);

/// 汇编把寄存器 x0 到 x31 写到前 256 字节，随后是 sstatus 和 satp。
#[repr(C)]
struct ReturnState {
    x: [usize; 32],
    sstatus: usize,
    satp: usize,
}

// raw_user.S 保存的是内核调用者的寄存器。
const _: () = {
    assert!(size_of::<ReturnState>() == 272);
    assert!(core::mem::offset_of!(ReturnState, sstatus) == 256);
    assert!(core::mem::offset_of!(ReturnState, satp) == 264);
};

pub(crate) use crate::lab_api::OslabUserResult as UserResult;

// 陷阱帧本身就在 TRAP_STACK 里。恢复寄存器时只能借用 SAVED，不能把栈一起借走。
static mut TRAP_STACK: Stack = Stack([0; 16384]);
static mut SAVED: ReturnState = ReturnState {
    x: [0; 32],
    sstatus: 0,
    satp: 0,
};
static ACTIVE: AtomicBool = AtomicBool::new(false);

global_asm!(include_str!("raw_user.S"));

unsafe extern "C" {
    /// 保存调用者的寄存器，换根、换栈，第一次 sret 进入用户态。
    fn oslab_raw_user_run(
        satp: usize,
        entry: usize,
        sp: usize,
        kernel_sp: usize,
        context: *mut ReturnState,
        argv: usize,
    ) -> i64;

    /// 最后一次 sret 回到这里，再由 ret 返回调用点。
    fn oslab_raw_user_resume();
}

/// 进入用户态前失败，保留 `out`。真正运行过才写出状态和结束原因。
///
/// # Safety
/// 在本课单核上调用。`root` 是仍然有效的物理根表，保留内核代码、栈和静态区的映射。
/// 非空 `out` 指向一个对齐、可写的内核对象，调用期间不能再从别处借用它。
pub(crate) unsafe fn execute_root(
    root: usize,
    entry: usize,
    sp: usize,
    out: *mut UserResult,
) -> i32 {
    if out.is_null()
        || root % 4096 != 0
        || !(0x80200000..0x9000_0000).contains(&root)
        || !(USER_START..USER_END).contains(&entry)
        || entry % 2 != 0
        || !(USER_START..=USER_END).contains(&sp)
        || sp % 16 != 0
    {
        return -crate::abi::EINVAL as i32;
    }

    // 只有一份内核保存区。调用尚未返回时不能再进入一次。
    if ACTIVE.swap(true, Ordering::Acquire) {
        return -crate::abi::EBUSY as i32;
    }
    // 无参 ELF 的栈顶放 argc，下一格是 argv[0]。短指令练习不接收这个指针。
    let argv = if crate::task::current_id().is_some() {
        sp + 8
    } else {
        0
    };

    // 只把地址传给汇编。陷入期间，Rust 还要在这块栈上读写 TrapFrame。
    let top = (&raw mut TRAP_STACK) as usize + size_of::<Stack>();
    let saved = &raw mut SAVED;
    let satp = (8usize << 60) | (root >> 12);
    let status = unsafe { oslab_raw_user_run(satp, entry, sp, top, saved, argv) };
    unsafe {
        out.write(UserResult {
            status,
            reason: if status >= 0 { 1 } else { 2 },
        })
    };
    // 已经换回原来的栈，汇编也已返回，这次才算用完保存区。
    ACTIVE.store(false, Ordering::Release);
    0
}

/// 把帧的返回目标从用户代码改成内核里的 ret。
fn finish(frame: &mut TrapFrame, result: i64) {
    // 从用户态回来，汇编早已填好 SAVED。这里只读，frame 则在另一块内存里。
    let saved = unsafe { &*(&raw const SAVED) };
    unsafe { crate::sv39::activate_satp(saved.satp) };
    frame.x = saved.x;
    frame.x[10] = result as usize;
    // SPP 置 1，返回 S 态。把原 SIE 移到 SPIE，留给 sret 恢复。
    frame.sstatus = (saved.sstatus & !0x122) | 0x100 | ((saved.sstatus & 2) << 4);
    frame.sepc = oslab_raw_user_resume as *const () as usize;
    frame.kernel_sp = 0;
}

/// 只接手这次调用从用户态带回的陷阱。其他来源交回 trap 模块。
pub fn handle(frame: &mut TrapFrame) -> bool {
    if !ACTIVE.load(Ordering::Relaxed) || frame.sstatus & 0x100 != 0 {
        return false;
    }
    match frame.scause {
        8 if frame.x[17] == crate::abi::SYS_EXIT => {
            let code = frame.x[10];
            let code = if crate::task::current_id().is_some() {
                code & 0xff
            } else {
                code
            };
            let result = i32::try_from(code)
                .map(i64::from)
                .unwrap_or(-crate::abi::EINVAL);
            finish(frame, result);
        }
        8 => {
            let result = match (crate::task::current_id(), frame.x[17]) {
                (Some(_), crate::abi::SYS_WRITE) => {
                    crate::task::write(frame.x[10], frame.x[11], frame.x[12])
                }
                (Some(_), id @ crate::abi::SYS_FILE_CREATE..=crate::abi::SYS_FILE_WRITE) => {
                    let args = [frame.x[10], frame.x[11], frame.x[12], frame.x[13]];
                    crate::minifs_user::dispatch(id, args)
                }
                _ => Err(crate::abi::ENOSYS),
            };
            frame.x[10] = result.unwrap_or_else(|e| (-e as isize) as usize);
            // ecall 占四字节。即使调用号未知，也要跳过它。
            frame.sepc += 4;
        }
        c if c == ((1usize << 63) | 5) => {
            // 时钟可以打断任意指令。原 sepc 要留给 sret。
            crate::time::set_absolute(u64::MAX).expect("取消用户程序的时钟失败");
        }
        c if c & (1usize << 63) == 0 => {
            crate::diagnostic::report(frame);
            finish(frame, -crate::abi::EFAULT);
        }
        _ => return false,
    }
    true
}
