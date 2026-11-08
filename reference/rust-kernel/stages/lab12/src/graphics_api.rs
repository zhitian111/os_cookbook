//! 正常C驱动接入层。租约是实际DMA所有权句柄，没有评分事件和内部库存查询。
//! C/Rust驱动均可取得这套HAL；使用者必须等待真实完成/复位后才能unpin。
use crate::dma;
use alloc::{boxed::Box, vec::Vec};
use core::{ffi::c_void, ptr};

use crate::lab_api::{OslabVgpuDmaOps as Ops, OslabVgpuLease as Lease};
// 单hart同步驱动路径；调用者不得跨回调保存对该表的借用。
/// 记录已发给 C 驱动的活动租约地址，释放后立即移除。
static mut HANDLES: Vec<usize> = Vec::new();
/// 在单 hart 的同步回调期间独占访问句柄表。
fn handles() -> &'static mut Vec<usize> {
    unsafe { &mut *(&raw mut HANDLES) }
}
/// 从可读的 C 句柄解析出仍在登记的 Rust 租约；空指针返回 None。
///
/// # 参数
///
/// - `handle`：C 驱动保留的租约句柄，解析前核对所有者登记。
///
/// # Safety
/// handle 应为空或指向仍可读的 ABI 句柄存储；过期的 owner 值只能比较，不能由调用者解引用。
unsafe fn live(handle: *const Lease) -> Option<*mut dma::Lease> {
    // owner 指向内核保管的 Box，核对登记表后才允许解引用。
    let address = unsafe { handle.as_ref()? }.owner as usize;
    handles()
        .contains(&address)
        .then_some(address as *mut dma::Lease)
}
/// 按字节数与对齐要求取得连续 DMA 内存，成功时一次写回完整句柄。
///
/// # 参数
///
/// - `_`：C 回调表预留的上下文指针；本内核的 DMA 回调使用静态表，不读取它。
/// - `bytes`：本次操作涉及的字节数。
/// - `alignment`：对物理起始地址的对齐要求，单位为字节。
/// - `out`：可写的 ABI 租约输出，包含 owner、CPU 地址、GPA 和有效长度。
///
/// # Safety
/// out 必须为空或指向可写、对齐的 Lease 存储。
unsafe extern "C" fn allocate(
    _: *mut c_void,
    bytes: usize,
    alignment: usize,
    out: *mut Lease,
) -> bool {
    // 没有输出槽便无法移交所有权，先于分配返回。
    if out.is_null() {
        return false;
    }
    // 分配或建立映射失败时没有可发布的句柄。
    let Some(lease) = dma::Lease::allocate(bytes, alignment) else {
        return false;
    };
    // cpu 是内核用来访问同一片 RAM 的虚拟地址。
    let cpu = lease.cpu_base();
    // gpa 是设备描述符使用的客体物理地址。
    let gpa = lease.physical_base();
    // Box 固定所有权对象的地址，供后续 C 回调作为标识。
    let owner = Box::into_raw(Box::new(lease));
    handles().push(owner as usize);
    unsafe {
        ptr::write(
            out,
            Lease {
                owner: owner.cast(),
                cookie: owner.cast(),
                cpu: cpu.cast(),
                bytes,
                gpa,
            },
        );
    }
    true
}
/// 将活动租约交给设备；无效句柄或重复 pin 返回 false。
///
/// # 参数
///
/// - `_`：C 回调表预留的上下文指针；本内核的 DMA 回调使用静态表，不读取它。
/// - `handle`：C 驱动保留的租约句柄，解析前核对所有者登记。
///
/// # Safety
/// handle 必须是有效 ABI 句柄存储；设备访问只在本次 pin 成功之后开始。
unsafe extern "C" fn pin(_: *mut c_void, handle: *mut Lease) -> bool {
    // 句柄必须能解析到当前登记的租约才允许移交。
    let Some(lease) = (unsafe { live(handle) }) else {
        return false;
    };
    unsafe { (&mut *lease).pin_for_device() }
}
/// 设备确认完成后解除 pin；驱动负责建立完成顺序。
///
/// # 参数
///
/// - `_`：C 回调表预留的上下文指针；本内核的 DMA 回调使用静态表，不读取它。
/// - `handle`：C 驱动保留的租约句柄，解析前核对所有者登记。
///
/// # Safety
/// 解除前须由驱动确认对应 used 完成或设备复位，handle 仍须可读。
unsafe extern "C" fn unpin(_: *mut c_void, handle: *mut Lease) {
    // 无法找到活动租约时不访问指针指向的历史内存。
    let Some(lease) = (unsafe { live(handle) }) else {
        return;
    };
    // 正常HAL约定：只有匹配used完成或复位确认后，驱动才能调用unpin。
    unsafe { (&mut *lease).device_access_completed() };
}
/// 按字节偏移查询租约子范围的设备地址，整个范围必须有效。
///
/// # 参数
///
/// - `_`：C 回调表预留的上下文指针；本内核的 DMA 回调使用静态表，不读取它。
/// - `handle`：C 驱动保留的租约句柄，解析前核对所有者登记。
/// - `offset`：相对租约首字节的偏移，与 bytes 一起限定需查询的子范围。
/// - `bytes`：本次操作涉及的字节数。
/// - `out`：成功时写入子区间的第一个设备物理地址。
///
/// # Safety
/// handle 须为空或可读；非空 out 必须能写入一个 u64，且与句柄存储互不重叠。
unsafe extern "C" fn gpa(
    _: *mut c_void,
    handle: *const Lease,
    offset: usize,
    bytes: usize,
    out: *mut u64,
) -> bool {
    // 缺少物理地址的输出槽时返回失败。
    if out.is_null() {
        return false;
    }
    // 先验证所有权句柄仍在登记，再检查子区间。
    let Some(lease) = (unsafe { live(handle) }) else {
        return false;
    };
    // 空区间、偏移相加溢出或超出租约长度都无法得到地址。
    let Some(address) = (unsafe { &*lease }).address_for(offset, bytes) else {
        return false;
    };
    unsafe { ptr::write(out, address) };
    true
}
/// 释放活动租约，成功后注销地址并清空调用者的句柄。
///
/// # 参数
///
/// - `_`：C 回调表预留的上下文指针；本内核的 DMA 回调使用静态表，不读取它。
/// - `handle`：C 驱动保留的租约句柄，解析前核对所有者登记。
///
/// # Safety
/// handle 须指向可写句柄；成功后由此回调清空，调用者不可继续使用旧租约。
unsafe extern "C" fn release(_: *mut c_void, handle: *mut Lease) -> bool {
    // 过期句柄不会触发二次释放。
    let Some(lease) = (unsafe { live(handle) }) else {
        return false;
    };
    // 拒绝仍借用的租约时，保留原句柄和全部真实资源；不能先销毁Box再返回失败。
    // 页仍在设备手中或归还失败时保留登记，供随后检查或重试。
    if !unsafe { (&mut *lease).checked_release() } {
        return false;
    }
    // 找到对应登记项，在释放 Box 前先使它对后续查找不可见。
    let index = handles().iter().position(|&p| p == lease as usize).unwrap();
    handles().swap_remove(index);
    unsafe {
        drop(Box::from_raw(lease));
        ptr::write_bytes(handle, 0, 1);
    }
    true
}
/// 轮询回调执行一条 nop，不切出这个同步驱动调用。
///
/// # 参数
///
/// - `_`：C 回调表预留的上下文指针；本内核的 DMA 回调使用静态表，不读取它。
///
/// # Safety
/// 供同步轮询驱动按既定回调 ABI 调用；本实现忽略其上下文指针。
unsafe extern "C" fn yield_now(_: *mut c_void) {
    unsafe { core::arch::asm!("nop", options(nomem, nostack)) };
}
/// 提供给 C 驱动的稳定回调表，生命周期覆盖整个内核运行。
static OPS: Ops = Ops {
    allocate,
    pin,
    unpin,
    gpa,
    release,
    yield_now,
};
/// 返回静态 DMA 回调表；本实现没有私有上下文，因此向调用者写回空指针。
///
/// # 参数
///
/// - `context`：向调用方返回设备回调上下文的指针槽。
///
/// # Safety
/// context 必须为空或指向可写的上下文指针槽。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_dma_ops(context: *mut *mut c_void) -> *const Ops {
    // 没有上下文输出位置时，调用约定要求返回空表指针。
    if context.is_null() {
        return ptr::null();
    }
    unsafe {
        *context = ptr::null_mut();
    }
    &OPS
}
/// 驱动会话由框架管理；内核这里只交付自己已经发现、映射的GPU端点。
/// 查找第一个设备 ID 为 16 的 virtio GPU；无匹配端点返回空指针。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_gpu_mmio() -> *mut u32 {
    crate::devices::matching(16).next().map_or(ptr::null_mut(), |address| address as *mut u32)
}
