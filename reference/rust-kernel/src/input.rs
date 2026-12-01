//! 将完整的键盘更新交给用户。先检查缓冲区并复制，最后才从队列中移除。
use crate::{
    abi,
    graphics_hal::KernelHal,
    runtime::KernelCell,
    user_copy::{self, Direction},
};
use core::ptr::NonNull;
use oslab_virtio_input::{EventRecord, InputAdapter, KEYBOARD_SOURCE, MAX_READ_RECORDS};
use virtio_drivers::{
    device::input::VirtIOInput,
    transport::mmio::{MmioTransport, VirtIOHeader},
};

type Keyboard = InputAdapter<KernelHal, MmioTransport<'static>>;
static INPUT: KernelCell<Option<Keyboard>> = KernelCell::new(None);

/// 启动时在单核上执行一次。键盘和 tablet 都报告 18，只有键盘支持 A。
pub fn init() {
    if INPUT.with(|input| input.is_some()) {
        return;
    }
    for address in crate::devices::matching(18) {
        let header = NonNull::new(address as *mut VirtIOHeader).unwrap();
        // devices::discover 已经永久映射这一页，当前还没有其他使用者。
        let transport = unsafe { MmioTransport::new(header, 4096) }.expect("输入设备窗口");
        let device = VirtIOInput::<KernelHal, _>::new(transport).expect("无法启动输入队列");
        if let Ok(keyboard) = InputAdapter::attach(device, KEYBOARD_SOURCE) {
            INPUT.with(|input| *input = Some(keyboard));
            crate::uart_write(
                "OSLAB_VIRTIO_INPUT_READY device_id=18 transport_version=2 source=keyboard queue=64\n",
            );
            return;
        }
    }
    panic!("没有找到支持 A 键的输入设备");
}

/// 系统调用 1034 返回记录数，每条占 16 字节。失败时保留队列。
pub(crate) fn dispatch(args: [usize; 3]) -> Result<usize, i64> {
    let [address, capacity, flags] = args;
    let length = capacity.checked_mul(16).ok_or(abi::EOVERFLOW)?;
    if !(1..=MAX_READ_RECORDS).contains(&capacity) || flags != 0 {
        return Err(abi::EINVAL);
    }

    // 从查看队首到确认取走之间不阻塞、不调度。系统调用返回后才让出处理器。
    INPUT.with(|slot| {
        let keyboard = slot.as_mut().ok_or(abi::ENODEV)?;
        keyboard.ack_interrupt();
        keyboard.poll();
        let mut records = [EventRecord::default(); MAX_READ_RECORDS];
        let n = keyboard
            .peek(&mut records[..capacity])
            .map_err(|_| abi::ENODEV)?;
        if n == 0 {
            return Ok(0);
        }

        crate::task::with_current_space(|space| {
            // 容量为 3，只有两条能交付。检查 48 字节，写入 32 字节。
            user_copy::validate(space, address, length, Direction::WriteToUser)
                .map_err(user_copy::Error::errno)?;
            let mut bytes = [[0u8; 16]; MAX_READ_RECORDS];
            for (record, slot) in records[..n].iter().zip(&mut bytes) {
                record.encode_le(slot);
            }
            user_copy::copy_out(space, address, bytes[..n].as_flattened())
                .map_err(user_copy::Error::errno)
        })?;
        keyboard.commit(n).map_err(|_| abi::ENODEV)?;
        Ok(n)
    })
}
