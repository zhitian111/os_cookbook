//! 显示服务持有GPU及其私有帧；display_submit返回后不再借用用户buffer。
use crate::{
    abi,
    user_copy::{self, Direction},
};
use oslab_virtio_gpu::Error as GpuError;
/// 课程显示 ABI 中格式编号 1 表示四个八位通道，按 BGRA 编码。
const BGRA8888: usize = 1;
/// 设备提交错误使用公开 errno EIO，其数值为 5。
const EIO: i64 = 5;
/// 启动正常 GPU 会话并在设备就绪后给出串口提示。
pub fn init() {
    assert_eq!(crate::gpu_session::oslab_display_start(), 0, "正常GPU初始化");
    crate::uart_write(
        "OSLAB_DISPLAY_GPU_READY device_id=16 transport_version=2 task_root_slot=258\n",
    );
}
/// 把驱动错误映射成系统调用分派需要的正 errno。
///
/// # 参数
///
/// - `error`：来自对应子系统的错误枚举值。
fn gpu_errno(error: GpuError) -> i64 {
    // 保留内存耗尽和几何无效两种调用者可处理的具体原因。
    match error {
        // 无法分配私有帧时报告 ENOMEM。
        GpuError::OutOfMemory => abi::ENOMEM,
        // 尺寸被设备拒绝时报告 EINVAL。
        GpuError::InvalidGeometry => abi::EINVAL,
        // 其他传输或设备故障统一作为 I/O 错误。
        _ => EIO,
    }
}

/// Dispatch `display_submit(a0=ptr,a1=len,a2=width,a3=height,a4=format)`.
///
/// Check the format, nonzero bounded geometry, checked `width * height * 4`,
/// and exact byte length before reading user memory. Then validate the whole
/// user range before allocating or staging a frame. The complete input is
/// copied to the adapter-owned DMA framebuffer before it is submitted, so the
/// device never borrows or rereads the caller's buffer; after this call returns
/// the caller may safely change or reuse that buffer. The adapter waits for
/// the matching GPU flush fence before returning success. Its physical scanout
/// may be larger than the logical frame (at least 16x16); only the private
/// backing is edge-extended, so even a logical 1x1 input stays one pixel at the
/// syscall boundary.
///
/// Validation and copy failures leave the visible frame alone. A private-frame
/// allocation failure also leaves the adapter session and prior frame intact.
/// Other GPU submission failures become I/O errors and invalidate the adapter
/// session; device-visible rollback is not guaranteed, but no user buffer is
/// retained.
/// 将调用者的一帧复制进 GPU 私有缓冲并提交，成功时返回零。
///
/// # 参数
///
/// - `args`：用户 a0 到 a4，依次为帧缓冲区指针、字节数、像素宽、像素高和格式。
pub fn dispatch(args: [usize; 5]) -> Result<usize, i64> {
    // pointer 和 length 描述用户字节区间，width 与 height 以像素计。
    let [pointer, length, width, height, format] = args;
    // 课程显示服务接受非空 BGRA8888 帧，最大逻辑分辨率为 1280×720。
    if format != BGRA8888 || width == 0 || height == 0 || width > 1280 || height > 720 {
        return Err(abi::EINVAL);
    }
    // 上界先验证，乘积最大 1280×720×4，固定 RV64 上不可能溢出。
    // 每像素四字节，整个帧恰好填满所给长度才可继续。
    if length != width * height * 4 {
        return Err(abi::EINVAL);
    }
    crate::task::with_current_space(|space| {
        user_copy::validate(space, pointer, length, Direction::ReadFromUser)
            .map_err(user_copy::Error::errno)?;
        crate::gpu_session::with_display(|gpu| {
            // target 是会话拥有的帧；用户内存通过受检复制读入。
            let target = gpu
                .prepare_frame(width as u32, height as u32)
                .map_err(gpu_errno)?;
            user_copy::copy_in(space, pointer, target).map_err(user_copy::Error::errno)?;
            gpu.present_frame().map_err(gpu_errno)?;
            Ok(0)
        })
    })
}
