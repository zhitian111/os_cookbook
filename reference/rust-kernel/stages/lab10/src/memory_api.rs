//! C 调用者只保存句柄。建好地址空间后把 Box 的地址交出去，销毁成功后再取回 Box。

use crate::{
    lab_api::OslabMapping as Mapping,
    physical_pages as pages,
    sv39::{activate_boot, Error, Permissions, Space},
    user_copy,
};
use alloc::boxed::Box;
use core::ffi::c_void;

pub(crate) fn error(e: Error) -> i32 {
    match e {
        Error::NoPage => -12,
        Error::NotMapped => -2,
        Error::AlreadyMapped => -17,
        Error::ActiveRoot => -16,
        Error::WrongOwner => -1,
        Error::ForeignTable | Error::Allocator(_) => -5,
        _ => -22,
    }
}

fn copy_error(e: user_copy::Error) -> i32 {
    match e {
        user_copy::Error::Overflow => -75,
        user_copy::Error::Fault => -14,
        user_copy::Error::Internal => -5,
    }
}

/// 把句柄临时借成一个可修改的 Space。
///
/// # Safety
/// 调用者保证返回的引用在使用期间独占。这段时间不得释放或移动对象。
unsafe fn object<'a>(handle: *mut c_void) -> Result<&'a mut Space, i32> {
    unsafe { handle.cast::<Space>().as_mut().ok_or(-22) }
}

/// 让闭包自己决定返回值。例如 brk 要返回一个地址。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。
pub(crate) unsafe fn with_space_mut<T>(
    handle: *mut c_void,
    action: impl FnOnce(&mut Space) -> T,
) -> Result<T, i32> {
    unsafe { object(handle) }.map(action)
}

/// 需要返回错误码的操作走这里。成功传回 0。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。
pub(crate) unsafe fn apply(
    handle: *mut c_void,
    action: impl FnOnce(&mut Space) -> Result<(), i32>,
) -> i32 {
    unsafe { object(handle) }
        .and_then(action)
        .map_or_else(|e| e, |_| 0)
}

/// 在输出位置写下新空间的句柄。
///
/// # Safety
/// 非空的输出指针必须对齐、可写，且不与空间对象重叠。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_create(out: *mut *mut c_void) -> i32 {
    if out.is_null() {
        return -22;
    }
    match Space::new(None) {
        Ok(object) => {
            unsafe { out.write(Box::into_raw(object).cast()) };
            0
        }
        Err(e) => error(e),
    }
}

/// 把调用者的物理页交给空间。建表失败时还回原来的页。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_map(
    handle: *mut c_void,
    va: u64,
    pa: u64,
    flags: u64,
) -> i32 {
    unsafe {
        apply(handle, |obj| {
            let flags = Permissions::from_flags(flags).ok_or(-22)?;
            let owner = obj.owner();
            pages::transfer(pa as usize, pages::Owner::Kernel, owner).map_err(|_| -22)?;
            if let Err(e) = obj.map_user_page(va as usize, pa as usize, flags) {
                pages::transfer(pa as usize, owner, pages::Owner::Kernel)
                    .expect("无法把物理页还给调用者");
                return Err(error(e));
            }
            Ok(())
        })
    }
}

/// 撤销成功后把页交还给调用者，写出页首物理地址。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。非空的输出指针必须对齐、可写，且不与空间对象重叠。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_unmap(handle: *mut c_void, va: u64, out: *mut u64) -> i32 {
    if out.is_null() {
        return -22;
    }
    unsafe {
        apply(handle, |obj| {
            let pa = obj.unmap_user_page(va as usize).map_err(error)?;
            pages::transfer(pa, obj.owner(), pages::Owner::Kernel).map_err(|_| -5)?;
            out.write(pa as u64);
            Ok(())
        })
    }
}

/// 查地址时保留页内偏移。将 PTE 中的 R、W、X 移回接口使用的低三位。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。非空的输出指针必须对齐、可写，且不与空间对象重叠。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_lookup(
    handle: *mut c_void,
    va: u64,
    out: *mut Mapping,
) -> i32 {
    if out.is_null() {
        return -22;
    }
    unsafe {
        apply(handle, |obj| {
            let t = obj.lookup_user(va as usize).map_err(error)?.ok_or(-2)?;
            out.write(Mapping {
                physical: t.physical as u64,
                permissions: (t.permissions.bits() >> 1) as u64 | if t.user { 8 } else { 0 },
                page_bytes: 4096,
            });
            Ok(())
        })
    }
}

/// 以页为单位建立一段初值为零的用户映射。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_map_zeroed_range(
    handle: *mut c_void,
    va: u64,
    count: u64,
    flags: u64,
) -> i32 {
    unsafe {
        apply(handle, |obj| {
            let flags = Permissions::from_flags(flags).ok_or(-22)?;
            obj.map_user_range_atomic(va as usize, count as usize, flags)
                .map_err(error)
        })
    }
}

/// 内部复制函数成功返回 ()。这里换成 C 调用者要的字节数。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。非空的内核缓冲区覆盖指定范围，按方向可读或可写，不与用户页重叠。
unsafe fn copy(handle: *mut c_void, buffer: *mut u8, va: u64, len: u64, to_user: bool) -> i64 {
    let result = (|| {
        let obj = unsafe { object(handle) }?;
        if len == 0 {
            return Ok(0);
        }
        // 切片的总字节数不能超过 isize 的正上限。
        if len > isize::MAX as u64 {
            return Err(-75);
        }
        if buffer.is_null() {
            return Err(-22);
        }
        if to_user {
            let bytes = unsafe { core::slice::from_raw_parts(buffer, len as usize) };
            user_copy::copy_out(obj, va as usize, bytes).map_err(copy_error)?;
        } else {
            let bytes = unsafe { core::slice::from_raw_parts_mut(buffer, len as usize) };
            user_copy::copy_in(obj, va as usize, bytes).map_err(copy_error)?;
        }
        Ok(len as i64)
    })();
    result.unwrap_or_else(i64::from)
}

/// 从用户页读出字节，写入内核缓冲区。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。非空的 out 提供独占、可写的 len 字节，不与用户页重叠。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_copy_in(
    handle: *mut c_void,
    out: *mut u8,
    va: u64,
    len: u64,
) -> i64 {
    unsafe { copy(handle, out, va, len, false) }
}

/// 把内核缓冲区的内容写进用户页。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。非空的 source 提供可读的 len 字节，不与用户页重叠。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_copy_out(
    handle: *mut c_void,
    va: u64,
    source: *const u8,
    len: u64,
) -> i64 {
    unsafe { copy(handle, source.cast_mut(), va, len, true) }
}

/// 传空指针时切回启动页表，传有效句柄时使用对应的根。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。切换后要保留新根。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_activate(handle: *mut c_void) -> i32 {
    if handle.is_null() {
        unsafe { activate_boot() };
    } else {
        match unsafe { object(handle) } {
            Ok(space) => unsafe { space.activate() },
            Err(e) => return e,
        }
    }
    0
}

/// 只传根页地址。进入 U 态以前已经结束对 Space 的借用。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。非空的输出指针必须对齐、可写，且不与空间对象重叠。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_execute(
    handle: *mut c_void,
    entry: u64,
    sp: u64,
    out: *mut crate::user_entry::UserResult,
) -> i32 {
    let root = match unsafe { object(handle) } {
        Ok(obj) => obj.root,
        Err(e) => return e,
    };
    unsafe { crate::user_entry::execute_root(root, entry as usize, sp as usize, out) }
}

/// 先检查能否销毁。仍在使用的空间要保留句柄，不能提前取回 Box。
///
/// # Safety
/// 非空句柄指向仍在使用的 Space，调用期间由本函数独占。成功返回后不能再使用旧句柄。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_space_destroy(handle: *mut c_void) -> i32 {
    let rc = unsafe {
        apply(handle, |obj| {
            // 从任务借来的句柄没有销毁权，等 join 回收。
            if obj.task_owned {
                return Err(-1);
            }
            obj.release_pages().map_err(error)
        })
    };
    if rc != 0 {
        return rc;
    }
    // 私有页和根都已归还。最后释放保存 Space 对象的那块内核堆内存。
    unsafe { drop(Box::from_raw(handle.cast::<Space>())) };
    0
}
