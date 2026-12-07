//! 固件接收的是 time 计数器的目标值。

/// 提交计数器的绝对值。要是传入相对时长，固件很可能以为时间已经到了。
pub fn set_absolute(absolute_ticks: u64) -> Result<(), isize> {
    let result = oslab_sbi::oslab_sbi_time_set_timer(absolute_ticks);
    if result.error == oslab_sbi::SBI_SUCCESS {
        Ok(())
    } else {
        Err(result.error)
    }
}
