//! 连续DMA lease持有真实页和稳定内核映射。GPA是物理地址，不是内核VA。
//! pin期间CPU不能借字节或释放页；只有used完成/复位确认才能unpin。
//! 对外HAL只报告成功或失败，内部也不保存无人使用的第二套错误分类。
use crate::physical_pages::{self as pages, Owner};
use core::{arch::asm, ptr::NonNull};

/// 一段连续物理页的 DMA 租约，同时记录 CPU 地址和设备借用状态。
pub struct Lease {
    /// 首个物理字节地址，交给设备时使用这一地址空间。
    physical: usize,
    /// 内核虚拟基址，仅 CPU 能用它访问内容。
    virtual_address: NonNull<u8>,
    /// 租约实际占用的物理页数，用于撤映射和归还。
    pages: usize,
    /// 调用者请求的有效字节数；最后一页多出的容量不计入设备子区间。
    size: usize,
    /// 设备仍可发起 DMA 时为真，禁止 CPU 可变借用或回收。
    device_owned: bool,
    /// 已完成显式归还时置位，避免析构时二次释放。
    released: bool,
}
impl Lease {
    /// 申请满足字节对齐的连续物理页并建立稳定内核映射，任一步失败返回 None。
    ///
    /// # 参数
    ///
    /// - `size`：需要提供给设备的有效字节数，实际分配按整页向上取整。
    /// - `alignment`：对物理起始地址的对齐要求，单位为字节。
    pub fn allocate(size: usize, alignment: usize) -> Option<Self> {
        // 将字节长度向上换算成 4 KiB 页数，先检查加法能否表示。
        let count = size.checked_add(pages::PAGE_SIZE - 1)? / pages::PAGE_SIZE;
        // 普通页池统一拒绝零页数、越界页数及不足一页的对齐，失败不占库存。
        // 以 DMA 身份申请连续页；既可能参数非法，也可能没有足够的连续页。
        let physical = pages::allocate_contiguous(Owner::Dma, count, alignment).ok()??;
        // 建立 CPU 使用的虚拟窗口，失败时把本次申请的物理页退回。
        let address = match pages::dma_map(physical, count) {
            // 保留窗口返回的首字节内核虚拟地址。
            Ok(address) => address,
            // 物理页已申请但尚未交给设备，可以在此回滚。
            Err(_) => {
                // 解除本次申请的所有权，避免映射失败时消耗页库存。
                let _ = pages::release_contiguous(physical, count, Owner::Dma);
                return None;
            }
        };
        Some(Self {
            physical,
            // dma_map只返回固定高位窗口内的页，该窗口不含NULL。
            virtual_address: NonNull::new(address as *mut u8).unwrap(),
            pages: count,
            size,
            device_owned: false,
            released: false,
        })
    }
    /// 取得设备可见的首地址，用作描述符的物理基址。
    pub fn physical_base(&self) -> u64 {
        self.physical as u64
    }
    /// 返回整页分配的字节数，可能大于请求长度。
    pub fn allocated_size(&self) -> usize {
        self.pages * pages::PAGE_SIZE
    }
    /// 已存在的S映射不代表CPU可以越过device_owned借用它。
    /// 取得租约的 CPU 指针；解引用前仍须保证设备访问已经结束。
    pub(crate) fn cpu_base(&self) -> *mut u8 {
        self.virtual_address.as_ptr()
    }
    /// 将有效的非空字节子区间换算成设备物理地址；越界或溢出返回 None。
    ///
    /// # 参数
    ///
    /// - `offset`：从对应区域首地址起算的字节偏移。
    /// - `length`：参与本次检查或传送的有效字节数。
    pub(crate) fn address_for(&self, offset: usize, length: usize) -> Option<u64> {
        // 子区间须位于请求长度内，不能借用末页的额外填充。
        if length == 0 || offset.checked_add(length)? > self.size {
            return None;
        }
        // offset已落在真实RAM租约内，PA+offset仍小于RAM上界，不可能溢出。
        Some((self.physical + offset) as u64)
    }
    /// 发布 CPU 先前写入，再把租约交给设备；重复提交返回 false。
    pub(crate) fn pin_for_device(&mut self) -> bool {
        // 一个租约同时只能交给设备一次，等待先前访问完成。
        if self.device_owned {
            return false;
        }
        unsafe { asm!("fence rw, w", options(nostack)) };
        self.device_owned = true;
        true
    }
    /// 请求/超时都不构成完成证明；只有used或确认的设备复位后才可调用。
    /// 在设备完成或复位已确认时解除设备借用，使后续 CPU 读取可见。
    ///
    /// # Safety
    /// 调用者必须已经确认设备不会再访问这次提交的页。
    pub(crate) unsafe fn device_access_completed(&mut self) {
        unsafe { asm!("fence r, rw", options(nostack)) };
        self.device_owned = false;
    }
    /// 在 CPU 持有租约期间借出可写字节切片，长度覆盖分配的整页。
    pub fn cpu_bytes_mut(&mut self) -> Option<&mut [u8]> {
        // 设备仍持有时，CPU 不得构造同时可写的别名。
        if self.device_owned {
            return None;
        }
        Some(unsafe {
            core::slice::from_raw_parts_mut(self.virtual_address.as_ptr(), self.allocated_size())
        })
    }
    /// 拒绝device-owned时保留原句柄和全部资源，等待真正完成后仍可重试。
    /// 撤映射/归还失败则保守pin住，不能把设备可能继续访问的页交给新使用者。
    /// 撤销 CPU 映射并将整段物理页归还给分配器，成功后不可重用句柄。
    pub(crate) fn checked_release(&mut self) -> bool {
        // 设备借用尚未结束，保留租约以便完成后重试。
        if self.device_owned {
            return false;
        }
        // 撤映射或归还失败时停止释放链，避免已经失去可靠状态的页再次流转。
        if pages::dma_unmap(self.physical, self.pages).is_err()
            || pages::release_contiguous(self.physical, self.pages, Owner::Dma).is_err()
        {
            self.device_owned = true;
            return false;
        }
        self.released = true;
        true
    }
}
impl Drop for Lease {
    /// 回收仍由 CPU 持有、尚未显式释放的租约。
    fn drop(&mut self) {
        // 只有设备访问已结束且尚未释放才可尝试回收。
        if !self.device_owned && !self.released {
            // 析构没有错误返回通道；失败路径由 checked_release 保持保护状态。
            let _ = self.checked_release();
        }
    }
}
