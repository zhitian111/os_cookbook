//! 提交一帧像素。返回以后，用户程序可以立即在原地址准备下一帧。

use crate::{
    abi,
    user_copy::{self, Direction},
};
use oslab_virtio_gpu::Error as GpuError;

const BGRA8888: usize = 1;

/// 提交前先启动显示会话。会话结束以前，帧缓冲始终由驱动持有。
pub fn init() {
    assert_eq!(
        crate::gpu_session::oslab_display_start(),
        0,
        "启动显示设备失败"
    );
    crate::uart_write(
        "OSLAB_DISPLAY_GPU_READY device_id=16 transport_version=2 task_root_slot=258\n",
    );
}

/// 这里用正错误号。syscall.rs 把结果写进 a0 时才取负。
fn gpu_errno(error: GpuError) -> i64 {
    match error {
        GpuError::OutOfMemory => abi::ENOMEM,
        GpuError::InvalidGeometry => abi::EINVAL,
        _ => abi::EIO,
    }
}

/// a0 至 a4 依次是用户地址、字节数、宽、高和格式。宽和高以像素为单位。
pub fn dispatch(args: [usize; 5]) -> Result<usize, i64> {
    let [pointer, length, width, height, format] = args;
    // 先按寄存器的原始宽度检查。限制了宽高以后，乘积最大是 3 686 400。
    if format != BGRA8888 || width == 0 || height == 0 || width > 1280 || height > 720 {
        return Err(abi::EINVAL);
    }
    if length != width * height * 4 {
        return Err(abi::EINVAL);
    }

    crate::task::with_current_space(|space| {
        user_copy::validate(space, pointer, length, Direction::ReadFromUser)
            .map_err(user_copy::Error::errno)?;

        // 提交 1 × 1 时，target 恰好有四个字节。设备要求的最小尺寸由驱动另行处理。
        crate::gpu_session::with_display(|gpu| {
            let target = gpu
                .prepare_frame(width as u32, height as u32)
                .map_err(gpu_errno)?;
            user_copy::copy_in(space, pointer, target).map_err(user_copy::Error::errno)?;
            gpu.present_frame().map_err(gpu_errno)?;
            Ok(0)
        })
    })
}
