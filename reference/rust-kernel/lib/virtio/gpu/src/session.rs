//! 固定单GPU的会话接入。端点和DMA由内核提供，raw/display独占由框架负责。
use crate::{PollPlatform, VirtioGpu};
use core::{
    cell::UnsafeCell,
    ptr::{self, NonNull},
    sync::atomic::{AtomicBool, Ordering},
};

/// 课程 ABI 的负 EIO，设备初始化、显示或安全停止失败。
const EIO: i32 = -5;
/// 负 EBUSY，端点正在使用或尚未交还。
const EBUSY: i32 = -16;
/// 负 ENODEV，平台未提供设备窗口。
const ENODEV: i32 = -19;
/// 负 EINVAL，输出位置或原始会话句柄无效。
const EINVAL: i32 = -22;

/// 一组固定端点的生命周期；普通内核不需要再维护raw/display状态副本。
pub struct Session<H: PollPlatform> {
    /// 当前显示会话拥有的驱动。None 表示没有已启动的显示设备。
    gpu: Option<VirtioGpu<'static, H>>,
    /// 已借给原始调用者的唯一端点。
    raw: Option<NonNull<u32>>,
    /// 无法确认 DMA 结束时记住失败，阻止建立新所有者。
    stop_failed: bool,
}

impl<H: PollPlatform> Session<H> {
    /// 构造端点尚未借出且无显示会话的空状态。
    pub const fn new() -> Self {
        Self {
            gpu: None,
            raw: None,
            stop_failed: false,
        }
    }

    /// 在端点空闲、硬件复位完成时将 mmio 借给原始驱动。
    /// # Safety
    /// 非空mmio须指向已发现的GPU完整S态映射，映射保持有效且不绕过会话再次占用。
    pub unsafe fn open_raw(&mut self, mmio: *mut u32) -> Result<*mut u32, i32> {
        // 原始会话和显示会话互斥，失败保留状态也算端点仍被占用。
        if self.raw.is_some() || self.gpu.is_some() || self.stop_failed {
            return Err(EBUSY);
        }
        // 将空地址转换为 ENODEV。硬件仍在工作时返回 EBUSY。
        let mmio = NonNull::new(mmio).ok_or(ENODEV)?;
        if !unsafe { reset_complete(mmio) } {
            return Err(EBUSY);
        }
        self.raw = Some(mmio);
        Ok(mmio.as_ptr())
    }

    /// 只读当前raw会话的端点；无效指针不用于访问寄存器。
    pub fn close_raw(&mut self, mmio: *mut u32) -> i32 {
        // current 仅能来自之前成功借出的相同地址，其余地址返回 EINVAL。
        let Some(current) = self.raw.filter(|p| p.as_ptr() == mmio) else {
            return EINVAL;
        };
        // 尚未读回复位完成时保留原始所有权，调用者可稍后重试。
        if !unsafe { reset_complete(current) } {
            return EBUSY;
        }
        self.raw = None;
        0
    }

    /// 以同一端点启动显示服务，成功后驱动归本 Session 持有。
    /// # Safety
    /// mmio遵守open_raw的映射条件；Hal回调也须满足驱动的DMA借用约定。
    pub unsafe fn start(&mut self, mmio: *mut u32) -> Result<(), i32> {
        // 先拒绝会话冲突，再检查设备存在且当前空闲。
        if self.raw.is_some() || self.gpu.is_some() || self.stop_failed {
            return Err(EBUSY);
        }
        let mmio = NonNull::new(mmio).ok_or(ENODEV)?;
        if !unsafe { reset_complete(mmio) } {
            return Err(EBUSY);
        }
        // region 是固定平台的一页 4096 字节 MMIO 窗口。
        let region = unsafe { core::slice::from_raw_parts_mut(mmio.as_ptr().cast::<u8>(), 4096) };
        match unsafe { VirtioGpu::<H>::attach(region) } {
            Ok(gpu) => {
                self.gpu = Some(gpu);
                Ok(())
            }
            Err(_) => {
                // 初始化失败也必须确认设备已停；不能让后续start覆盖仍有DMA借用的端点。
                self.stop_failed = !unsafe { reset_complete(mmio) };
                Err(EIO)
            }
        }
    }

    /// 停止本会话的显示驱动，先前已经空闲时也返回成功。
    pub fn stop(&mut self) -> Result<(), i32> {
        // 原始占用不能通过显示停止释放，之前停止失败则报告 EIO。
        if self.raw.is_some() {
            return Err(EBUSY);
        }
        if self.stop_failed {
            return Err(EIO);
        }
        // gpu 缺失表示已经空闲。收到 shutdown 失败时须继续保留该实例。
        let Some(gpu) = self.gpu.as_mut() else {
            return Ok(());
        };
        if gpu.shutdown().is_err() {
            self.stop_failed = true;
            return Err(EIO);
        }
        // shutdown已确认设备不再访问DMA；此时Drop只处理已停止对象。
        self.gpu = None;
        Ok(())
    }

    /// 在同一次设备借用里准备、复制和提交帧，切片不能逃出闭包。
    /// 与内核其他syscall实现一致，Err携带正errno。
    /// work 只有在设备已启动且不在失败状态时才执行，成功值 R 由调用方选择。
    pub fn with_display<R>(
        &mut self,
        work: impl FnOnce(&mut VirtioGpu<'static, H>) -> Result<R, i64>,
    ) -> Result<R, i64> {
        // 失败状态或无驱动时向显示闭包调用方返回正 EIO。
        if self.stop_failed {
            return Err(i64::from(-EIO));
        }
        work(self.gpu.as_mut().ok_or(i64::from(-EIO))?)
    }
}

impl<H: PollPlatform> Default for Session<H> {
    /// 返回与 new 相同的空闲端点状态。
    fn default() -> Self {
        Self::new()
    }
}

/// 检查 mmio 的设备状态和两条队列是否均已复位。
/// # Safety
/// mmio 须持续指向本内核独占、可读写的完整设备寄存器页。
unsafe fn reset_complete(mmio: NonNull<u32>) -> bool {
    // r 以 u32 寻址，字节偏移须除以 4。0x70 对应 Status。
    let r = mmio.as_ptr();
    if unsafe { ptr::read_volatile(r.add(0x70 / 4)) } != 0 {
        return false;
    }
    // queue 依次选择控制和光标队列，0x30 选择队列，0x44 读其 Ready。
    for queue in 0..2 {
        unsafe { ptr::write_volatile(r.add(0x30 / 4), queue) };
        if unsafe { ptr::read_volatile(r.add(0x44 / 4)) } != 0 {
            return false;
        }
    }
    true
}

/// 宏持有的唯一会话。重复或回调重入直接返回EBUSY，避免形成两个可变借用。
#[doc(hidden)]
pub struct SessionSlot<H: PollPlatform> {
    /// 原子占用位，防止独占借用重叠或回调重入。
    busy: AtomicBool,
    /// 受 busy 保护的会话存储。
    session: UnsafeCell<Session<H>>,
}
// 固定平台的所有访问经下面的非阻塞独占入口，不跨闭包借出对象。
unsafe impl<H: PollPlatform> Sync for SessionSlot<H> {}
impl<H: PollPlatform> SessionSlot<H> {
    /// 创建可以静态初始化、尚未占用的单会话槽。
    pub const fn new() -> Self {
        Self {
            busy: AtomicBool::new(false),
            session: UnsafeCell::new(Session::new()),
        }
    }
    /// 独占执行 work，已占用时立即返回 EBUSY。
    /// 返回 Ok(R) 表示已实际执行闭包。竞争者或回调重入直接得到负 EBUSY。
    pub fn with<R>(&self, work: impl FnOnce(&mut Session<H>) -> R) -> Result<R, i32> {
        self.busy
            .compare_exchange(false, true, Ordering::Acquire, Ordering::Relaxed)
            .map_err(|_| EBUSY)?;
        /// 退出闭包时释放原子占用位，使下一位使用者看到已完成的状态修改。
        struct Release<'a>(&'a AtomicBool);
        impl Drop for Release<'_> {
            /// 结束本次闭包的独占访问，用 Release 与下一次成功的 Acquire 配对。
            fn drop(&mut self) {
                self.0.store(false, Ordering::Release);
            }
        }
        // _release 的生命周期覆盖整次 work 调用。
        let _release = Release(&self.busy);
        Ok(work(unsafe { &mut *self.session.get() }))
    }
}

/// 在内核根模块调用一次，接入自己的Hal并生成四个已提供的会话C ABI。
/// 内核只需实现oslab_gpu_mmio，返回已发现映射的端点；无设备返回空指针。
#[macro_export]
macro_rules! kernel_session {
    ($module:ident, $hal:ty) => {
        /// 宏实例绑定当前内核的 HAL 与全局设备会话。
        pub mod $module {
            /// 本模块唯一会话槽，串行管理原始和显示访问。
            static SESSION: $crate::session::SessionSlot<$hal> =
                $crate::session::SessionSlot::new();
            unsafe extern "C" {
                /// 从内核获取当前 GPU 的完整 MMIO 映射，无设备时返回空指针。
                fn oslab_gpu_mmio() -> *mut u32;
            }

            /// 成功时在 out 中写入原始端点，失败返回负 errno。
            /// # Safety
            /// 非空 out 须可写入一个指针。设备映射必须满足本会话的约定。
            #[unsafe(no_mangle)]
            pub unsafe extern "C" fn oslab_gpu_open(out: *mut *mut u32) -> i32 {
                // 空的输出位置返回 EINVAL，只有取得 mmio 后才写输出。
                if out.is_null() {
                    return -22;
                }
                SESSION
                    .with(
                        |session| match unsafe { session.open_raw(oslab_gpu_mmio()) } {
                            Ok(mmio) => {
                                unsafe { out.write(mmio) };
                                0
                            }
                            Err(error) => error,
                        },
                    )
                    .unwrap_or_else(|error| error)
            }
            /// 归还先前取得的 mmio，未停止或句柄不匹配时报告错误。
            #[unsafe(no_mangle)]
            pub extern "C" fn oslab_gpu_close(mmio: *mut u32) -> i32 {
                SESSION
                    .with(|session| session.close_raw(mmio))
                    .unwrap_or_else(|error| error)
            }
            /// 通过内核 HAL 启动显示会话，成功返回零。
            #[unsafe(no_mangle)]
            pub extern "C" fn oslab_display_start() -> i32 {
                SESSION
                    .with(|session| {
                        unsafe { session.start(oslab_gpu_mmio()) }.map_or_else(|error| error, |_| 0)
                    })
                    .unwrap_or_else(|error| error)
            }
            /// 同步停止当前显示会话，不能释放其他调用者的原始端点。
            #[unsafe(no_mangle)]
            pub extern "C" fn oslab_display_stop() -> i32 {
                SESSION
                    .with(|session| session.stop().map_or_else(|error| error, |_| 0))
                    .unwrap_or_else(|error| error)
            }
            /// 把单次显示操作 work 限制在独占借用内，向调用者返回正 errno。
            pub fn with_display<R>(
                work: impl FnOnce(&mut $crate::VirtioGpu<'static, $hal>) -> Result<R, i64>,
            ) -> Result<R, i64> {
                SESSION
                    .with(|session| session.with_display(work))
                    .map_err(|error| i64::from(-error))?
            }
        }
    };
}

#[cfg(test)]
mod tests {
    use super::*;
    use virtio_drivers::{BufferDirection, Hal};
    /// 原始端点借用测试专用的 HAL，若意外发生 DMA 操作就使测试失败。
    struct NoDma;
    unsafe impl Hal for NoDma {
        fn dma_alloc(_: usize, _: BufferDirection) -> (u64, NonNull<u8>) {
            panic!("raw不分配DMA")
        }
        unsafe fn dma_dealloc(_: u64, _: NonNull<u8>, _: usize) -> i32 {
            panic!("raw不释放DMA")
        }
        unsafe fn mmio_phys_to_virt(_: u64, _: usize) -> NonNull<u8> {
            panic!("不转换MMIO")
        }
        unsafe fn share(_: NonNull<[u8]>, _: BufferDirection) -> u64 {
            panic!("raw不共享buffer")
        }
        unsafe fn unshare(_: u64, _: NonNull<[u8]>, _: BufferDirection) {
            panic!("raw不回收buffer")
        }
    }
    impl PollPlatform for NoDma {
        fn poll_yield() {}
    }

    /// 初始空闲可重复停止，空设备地址不能启动原始或显示会话。
    #[test]
    fn idle_stop_and_missing_device() {
        let mut session = Session::<NoDma>::new();
        assert_eq!(session.stop(), Ok(()));
        assert_eq!(session.stop(), Ok(()));
        assert_eq!(unsafe { session.open_raw(ptr::null_mut()) }, Err(ENODEV));
        assert_eq!(unsafe { session.start(ptr::null_mut()) }, Err(ENODEV));
    }

    /// 1024 个 32 位字模拟一页寄存器，检查抢占失败时原持有人不变。
    #[test]
    fn raw_conflicts_preserve_the_owner() {
        let mut regs = [0_u32; 1024];
        let mmio = regs.as_mut_ptr();
        let mut session = Session::<NoDma>::new();
        assert_eq!(unsafe { session.open_raw(mmio) }, Ok(mmio));
        assert_eq!(session.stop(), Err(EBUSY));
        assert_eq!(unsafe { session.start(mmio) }, Err(EBUSY));
        assert_eq!(unsafe { session.open_raw(mmio) }, Err(EBUSY));
        assert_eq!(session.close_raw(ptr::null_mut()), EINVAL);
        assert_eq!(session.close_raw(mmio), 0);
        assert_eq!(session.stop(), Ok(()));
        assert_eq!(session.close_raw(mmio), EINVAL);
    }

    /// Status 的 DRIVER_OK 位为 4，未清零时原始持有人无法交还设备。
    #[test]
    fn unfinished_reset_keeps_raw_ownership() {
        let mut regs = [0_u32; 1024];
        let mmio = regs.as_mut_ptr();
        let mut session = Session::<NoDma>::new();
        assert_eq!(unsafe { session.open_raw(mmio) }, Ok(mmio));
        unsafe { ptr::write_volatile(mmio.add(0x70 / 4), 4) };
        assert_eq!(session.close_raw(mmio), EBUSY);
        assert_eq!(session.stop(), Err(EBUSY));
        unsafe { ptr::write_volatile(mmio.add(0x70 / 4), 0) };
        assert_eq!(session.close_raw(mmio), 0);
    }

    /// 在已独占的闭包中再次进入同一槽会报告 EBUSY，退出后仍可访问。
    #[test]
    fn reentrant_call_returns_busy() {
        let slot = SessionSlot::<NoDma>::new();
        assert_eq!(slot.with(|_| slot.with(|_| ())), Ok(Err(EBUSY)));
        assert_eq!(slot.with(|session| session.stop()), Ok(Ok(())));
    }
}
