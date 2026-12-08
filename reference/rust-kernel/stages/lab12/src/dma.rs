//! 连续物理页和 CPU 映射由同一份租约持有。
use crate::physical_pages::{self as pages, Owner};
use core::arch::asm;

/// 一次申请只有三个状态。设备还在用时，即使调用者已经返回也得保留页。
#[derive(Clone, Copy, PartialEq)]
enum State {
    Cpu,
    Device,
    Released,
}

/// 申请长度决定最后一个可用字节。分配页数只在归还时用。
pub struct Lease {
    physical: usize,
    pages: usize,
    size: usize,
    state: State,
}

impl Lease {
    /// 申请连续的空白页。内核沿用实验四的映射，设备使用物理地址。
    pub fn allocate(size: usize, alignment: usize) -> Option<Self> {
        let count = size.checked_add(pages::PAGE_SIZE - 1)? / pages::PAGE_SIZE;
        let physical = pages::allocate_contiguous(Owner::Dma, count, alignment).ok()??;
        Some(Self {
            physical,
            pages: count,
            size,
            state: State::Cpu,
        })
    }

    pub fn physical_base(&self) -> u64 {
        self.physical as u64
    }

    pub fn requested_size(&self) -> usize {
        self.size
    }

    pub(crate) fn cpu_base(&self) -> *mut u8 {
        // 从实验四起，内核一直用同一段高地址访问普通页池。
        pages::kernel_ptr(self.physical_base())
    }

    /// 按 4097 字节申请时，第二页只有第一个字节可用。
    pub(crate) fn address_for(&self, offset: usize, length: usize) -> Option<u64> {
        if self.state == State::Released || length == 0 || offset.checked_add(length)? > self.size
        {
            return None;
        }
        Some((self.physical + offset) as u64)
    }

    /// 交给设备前，先让这段内存里的写入排在之后的通知之前。
    pub(crate) fn pin_for_device(&mut self) -> bool {
        if self.state != State::Cpu {
            return false;
        }
        unsafe { asm!("fence rw, w", options(nostack)) };
        self.state = State::Device;
        true
    }

    /// 重新由 CPU 访问。读到完成标志后，才能读取设备写回的数据。
    ///
    /// # Safety
    /// 必须已经收到完成通知或确认设备复位。超时后不能直接调用。
    pub(crate) unsafe fn device_access_completed(&mut self) {
        if self.state == State::Device {
            unsafe { asm!("fence r, rw", options(nostack)) };
            self.state = State::Cpu;
        }
    }

    /// 保留借出中的租约，待驱动确认完成后重试。
    pub(crate) fn checked_release(&mut self) -> bool {
        if self.state != State::Cpu {
            return false;
        }
        if pages::release_contiguous(self.physical, self.pages, Owner::Dma).is_err() {
            return false;
        }
        // 高半区映射仍在，租约已经失效。驱动不能再沿用原来的 CPU 地址。
        self.state = State::Released;
        true
    }
}

impl Drop for Lease {
    fn drop(&mut self) {
        if self.state == State::Cpu {
            let _ = self.checked_release();
        }
    }
}
