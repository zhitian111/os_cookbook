//! GPU 和键盘通过同一张回调表向本内核申请 DMA 内存。
//!
//! 驱动可以复制租约描述符。释放后，页和 Vec 的槽位都可以重用，
//! 因此向外只给本次分配的编号。查找时不解引用传回来的 cookie。
use crate::{dma, runtime::KernelCell};
use crate::lab_api::{OslabVgpuDmaOps as Ops, OslabVgpuLease as Lease};
use alloc::vec::Vec;
use core::{ffi::c_void, ptr};

struct Table {
    next: usize,
    live: Vec<(usize, dma::Lease)>,
}

static TABLE: KernelCell<Table> = KernelCell::new(Table {
    next: 1,
    live: Vec::new(),
});

// 只用这个地址区分回调表的使用者。驱动看不到里面的元素，Vec 扩容也不影响它。
fn owner() -> *mut c_void {
    (&raw const TABLE).cast_mut().cast()
}

impl Table {
    // 先按编号查本次分配，再逐项确认句柄中记录的两种地址和申请长度。
    fn locate(&self, view: &Lease) -> Option<usize> {
        if view.owner != owner() {
            return None;
        }
        self.live.iter().position(|(id, lease)| {
            *id == view.cookie.addr()
                && lease.cpu_base().cast() == view.cpu
                && lease.physical_base() == view.gpa
                && lease.requested_size() == view.bytes
        })
    }
}

// 这些回调只在单核 S 态串行调用，访问表期间不调度，也不进入另一个回调。
// 用闭包限定借用期，避免把可能因 Vec 扩容而失效的地址传出。
fn with_table<R>(ctx: *mut c_void, f: impl FnOnce(&mut Table) -> Option<R>) -> Option<R> {
    if ctx != owner() {
        return None;
    }
    TABLE.with(f)
}

unsafe extern "C" fn allocate(
    ctx: *mut c_void,
    bytes: usize,
    alignment: usize,
    out: *mut Lease,
) -> bool {
    if out.is_null() {
        return false;
    }
    with_table(ctx, |table| {
        if table.next == 0 {
            return None;
        }
        // 先给新记录留好位置，免得取到了连续页，却没有地方记下租约。
        table.live.try_reserve(1).ok()?;
        let lease = dma::Lease::allocate(bytes, alignment)?;
        let id = table.next;
        let view = Lease {
            owner: ctx,
            cookie: ptr::without_provenance_mut(id),
            cpu: lease.cpu_base().cast(),
            bytes,
            gpa: lease.physical_base(),
        };
        table.next = id.wrapping_add(1);
        table.live.push((id, lease));
        unsafe { ptr::write(out, view) };
        Some(true)
    })
    .unwrap_or(false)
}

unsafe extern "C" fn pin(ctx: *mut c_void, handle: *mut Lease) -> bool {
    with_table(ctx, |table| {
        let i = table.locate(unsafe { handle.as_ref()? })?;
        Some(table.live[i].1.pin_for_device())
    })
    .unwrap_or(false)
}

unsafe extern "C" fn unpin(ctx: *mut c_void, handle: *mut Lease) {
    with_table(ctx, |table| {
        let i = table.locate(unsafe { handle.as_ref()? })?;
        // 驱动已从设备取得完成通知，或已确认复位。
        unsafe { table.live[i].1.device_access_completed() };
        Some(())
    });
}

unsafe extern "C" fn gpa(
    ctx: *mut c_void,
    handle: *const Lease,
    offset: usize,
    bytes: usize,
    out: *mut u64,
) -> bool {
    if out.is_null() {
        return false;
    }
    let address = with_table(ctx, |table| {
        let i = table.locate(unsafe { handle.as_ref()? })?;
        table.live[i].1.address_for(offset, bytes)
    });
    let Some(address) = address else {
        return false;
    };
    unsafe { ptr::write(out, address) };
    true
}

unsafe extern "C" fn release(ctx: *mut c_void, handle: *mut Lease) -> bool {
    with_table(ctx, |table| {
        let i = table.locate(unsafe { handle.as_ref()? })?;
        if !table.live[i].1.checked_release() {
            return Some(false);
        }
        // 真正归还以后才删除记录。即使外面还留有副本，locate 也找不到旧编号了。
        table.live.swap_remove(i);
        unsafe { ptr::write_bytes(handle, 0, 1) };
        Some(true)
    })
    .unwrap_or(false)
}

unsafe extern "C" fn yield_now(_: *mut c_void) {
    core::hint::spin_loop();
}

static OPS: Ops = Ops {
    allocate,
    pin,
    unpin,
    gpa,
    release,
    yield_now,
};

/// 返回一套共用同一租约表的 DMA 回调。
///
/// # Safety
/// 非空 context 必须指向一个可写指针。驱动须原样传回这个上下文。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_dma_ops(context: *mut *mut c_void) -> *const Ops {
    if context.is_null() {
        return ptr::null();
    }
    unsafe { context.write(owner()) };
    &OPS
}

/// 借出第一个 GPU 的寄存器窗口。设备页只在内核可访问。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_gpu_mmio() -> *mut u32 {
    crate::devices::matching(16)
        .next()
        .map_or(ptr::null_mut(), |address| address as *mut u32)
}
