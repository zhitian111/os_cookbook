//! GPU/Input共用的真实DMA HAL。共享buffer先复制到bounce页，used完成后再复制回。
//! 设备仍借用的lease始终保留pin，不能因Rust值drop或错误返回而复用物理页。
use crate::dma::Lease;
use alloc::vec::Vec;
use core::{
    arch::asm,
    ptr::{self, NonNull},
};
use virtio_drivers::{BufferDirection, Hal};
/// 保存一次直接 DMA 分配或一次中转缓冲借用的信息。
struct Handle {
    /// 负责这组连续物理页以及对应内核映射的所有权。
    lease: Lease,
    /// 中转缓冲保存原地址、有效字节数和设备写入方向；直接分配取 None。
    shared: Option<(usize, usize, bool)>,
}
// 单hart同步驱动调用；不在HAL内部yield。
/// 按活动生命周期登记 DMA 与 bounce 两种租约。
static mut HANDLES: Vec<Handle> = Vec::new();
/// 在单 hart 驱动临界区内取得活动表，回调返回前结束借用。
fn handles() -> &'static mut Vec<Handle> {
    unsafe { &mut *(&raw mut HANDLES) }
}
/// 把课程内核的真实页分配与 virtio-drivers 的硬件抽象接口连接起来。
pub struct KernelHal;
unsafe impl Hal for KernelHal {
    /// 按页数申请队列内存并同时返回物理、虚拟地址；失败以零物理地址标识。
    ///
    /// # 参数
    ///
    /// - `pages`：连续物理内存的页数，单页长 4096 字节。
    /// - `_direction`：分配回调传入的设备访问方向；这里为队列提供相同的连续内存。
    fn dma_alloc(pages: usize, _direction: BufferDirection) -> (u64, NonNull<u8>) {
        // 页数乘 4096 可能超出 usize；失败哨兵不可用作有效 RAM。
        let Some(size) = pages.checked_mul(4096) else {
            return (0, NonNull::dangling());
        };
        // 无法取得整页对齐的连续租约时，向上层报告分配失败。
        let Some(lease) = Lease::allocate(size, 4096) else {
            return (0, NonNull::dangling());
        };
        // address 交给设备作 DMA 寻址。
        let address = lease.physical_base();
        // cpu 指向该段的内核映射，只由 CPU 解引用。
        let cpu = NonNull::new(lease.cpu_base()).unwrap();
        handles().push(Handle {
            lease,
            shared: None,
        });
        (address, cpu)
    }
    /// 核对物理地址、内核指针与页数后释放直接分配的页，失败返回 -1。
    ///
    /// # 参数
    ///
    /// - `pa`：目标物理页的地址，页操作要求对齐到 4096 字节。
    /// - `cpu`：分配时交给 CPU 的内核虚拟地址。
    /// - `pages`：连续物理内存的页数，单页长 4096 字节。
    ///
    /// # Safety
    /// 调用者应停止设备访问，并交回同一分配所得的物理基址、CPU 基址和页数。
    unsafe fn dma_dealloc(pa: u64, cpu: NonNull<u8>, pages: usize) -> i32 {
        // 筛选没有中转关联且三项身份相符的记录，防止释放别人的租约。
        let Some(index) = handles().iter().position(|h| {
            h.shared.is_none()
                && h.lease.physical_base() == pa
                && h.lease.cpu_base() == cpu.as_ptr()
                && Some(h.lease.allocated_size()) == pages.checked_mul(4096)
        }) else {
            return -1;
        };
        // 底层归还失败时保持登记，使调用者仍能识别原地址。
        if !handles()[index].lease.checked_release() {
            return -1;
        }
        handles().swap_remove(index);
        0
    }
    /// 该固定 MMIO transport 不经此接口翻译设备地址，意外调用即报错。
    ///
    /// # 参数
    ///
    /// - `_pa`：上层传入的 MMIO 物理地址；本 transport 已有映射。
    /// - `_size`：上层请求的 MMIO 字节跨度；本 transport 已有映射。
    ///
    /// # Safety
    /// 此 HAL 只接入已映射的 MMIO transport；该 trait 钩子在此路径没有可返回的映射。
    unsafe fn mmio_phys_to_virt(_pa: u64, _size: usize) -> NonNull<u8> {
        panic!("课程只使用MMIO transport")
    }
    /// 把单向设备缓冲区放入页对齐的中转租约，返回可写入描述符的物理地址。
    ///
    /// # 参数
    ///
    /// - `buffer`：调用者传入的字节缓冲，方向决定读写与所有权交接。
    /// - `direction`：此次访问需要的读写方向，决定预检权限或中转缓冲的数据流。
    ///
    /// # Safety
    /// 调用者须保持原缓冲有效，直至同一次共享对应的 unshare 返回。
    unsafe fn share(buffer: NonNull<[u8]>, direction: BufferDirection) -> u64 {
        // 从调用者借来源地址和字节范围，其生命周期覆盖 share 到 unshare。
        let bytes = unsafe { buffer.as_ref() };
        // 记录这次传输是否需要在完成时把设备结果复制回去。
        let from_device = match direction {
            // 设备读取，先从原缓冲复制到中转页。
            BufferDirection::DriverToDevice => false,
            // 设备写入，完成后再把中转页内容复制回原缓冲。
            BufferDirection::DeviceToDriver => true,
            // 此处只实现单向共享，双向请求返回无效物理地址零。
            BufferDirection::Both => return 0,
        };
        // 每个缓冲建立独立页对齐租约，耗尽时返回零。
        let Some(mut lease) = Lease::allocate(bytes.len(), 4096) else {
            return 0;
        };
        // 驱动发送的数据须在交给设备前进入中转页。
        if !from_device {
            lease.cpu_bytes_mut().unwrap()[..bytes.len()].copy_from_slice(bytes);
        }
        // 只有 pin 成功才允许设备收到描述符地址。
        if !lease.pin_for_device() {
            return 0;
        }
        // 登记租约后将物理基址交给 virtio 队列。
        let pa = lease.physical_base();
        handles().push(Handle {
            lease,
            shared: Some((bytes.as_ptr() as usize, bytes.len(), from_device)),
        });
        pa
    }
    /// 设备完成后按原缓冲与方向找回中转页，必要时回写并释放。
    ///
    /// # 参数
    ///
    /// - `pa`：share 返回并已由设备完成访问的中转租约物理基址。
    /// - `buffer`：调用者传入的字节缓冲，方向决定读写与所有权交接。
    /// - `direction`：此次访问需要的读写方向，决定预检权限或中转缓冲的数据流。
    ///
    /// # Safety
    /// 设备必须已完成操作，三个参数须与 share 登记的地址、缓冲区和方向匹配。
    unsafe fn unshare(pa: u64, buffer: NonNull<[u8]>, direction: BufferDirection) {
        // 用原缓冲的地址和长度核对完成记录。
        let bytes = unsafe { buffer.as_ref() };
        // 设备写入方向决定是否需要回写。
        let from_device = matches!(direction, BufferDirection::DeviceToDriver);
        assert!(!matches!(direction, BufferDirection::Both));
        // 用物理地址、原缓冲地址、长度和方向共同匹配这次传输。
        let index = handles()
            .iter()
            .position(|h| {
                h.lease.physical_base() == pa
                    && h.shared == Some((bytes.as_ptr() as usize, bytes.len(), from_device))
            })
            .expect("used对应的bounce lease");
        // 移出已匹配的租约，独占完成后的释放工作。
        let mut handle = handles().swap_remove(index);
        // vendor已匹配used token并停止借用，才可解除pin和取得CPU字节。
        unsafe { handle.lease.device_access_completed() };
        // 对于输入传输，原缓冲此时才接收设备写出的字节。
        if from_device {
            // 解除设备持有后得到的 CPU 视图，复制长度限于调用者的缓冲。
            let source = handle.lease.cpu_bytes_mut().unwrap();
            unsafe {
                ptr::copy_nonoverlapping(source.as_ptr(), bytes.as_ptr() as *mut u8, bytes.len())
            };
        }
        assert!(handle.lease.checked_release(), "完成后的bounce归还");
    }
}
impl oslab_virtio_gpu::PollPlatform for KernelHal {
    /// 用 nop 等待设备进度，在同步轮询期间维持原执行上下文。
    fn poll_yield() {
        unsafe { asm!("nop", options(nomem, nostack)) };
    }
}
