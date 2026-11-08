//! 非阻塞输入：先peek完整更新，成功复制到用户后才commit消费；坏指针不丢事件。
use crate::abi;
use crate::{
    graphics_hal::KernelHal,
    user_copy::{self, Direction},
};
use core::ptr::NonNull;
use oslab_virtio_input::{EventRecord, InputAdapter, KEYBOARD_SOURCE, MAX_READ_RECORDS};
use virtio_drivers::{
    device::input::VirtIOInput,
    transport::mmio::{MmioTransport, VirtIOHeader},
};
/// 缓存成功识别为键盘的输入适配器；初始化之前为 None。
static mut INPUT: Option<InputAdapter<KernelHal, MmioTransport<'static>>> = None;
/// 枚举输入设备并选择具有键盘能力的端点，固定平台缺少键盘时终止。
pub fn init() {
    // 已有适配器时直接返回，避免为同一设备重复建立队列。
    if unsafe { (*(&raw mut INPUT)).is_some() } {
        return;
    }
    // 18 是 virtio 输入类设备号，仍需进一步区分键盘和平板。
    for address in crate::devices::matching(18) {
        // 把已映射的非空 MMIO 基址解释成标准 virtio 寄存器头。
        let header = NonNull::new(address as *mut VirtIOHeader).unwrap();
        // transport 的寄存器窗口只覆盖这个设备的一页。
        let transport = unsafe { MmioTransport::new(header, 4096) }.expect("输入MMIO transport");
        // 按选定 HAL 初始化事件队列和设备状态。
        let device = VirtIOInput::<KernelHal, _>::new(transport).expect("输入队列初始化");
        // GPU和输入端点已在物理库存清零前缓存。DeviceID=18也可能是平板，
        // 仍由已提供adapter的KEY_A能力检查选出真正键盘，不依赖槽位顺序。
        // 只有通过能力核验的键盘才成为公开输入源，否则继续尝试下一个端点。
        if let Ok(adapter) = InputAdapter::attach(device, KEYBOARD_SOURCE) {
            unsafe { *(&raw mut INPUT) = Some(adapter) };
            crate::uart_write(
                "OSLAB_VIRTIO_INPUT_READY device_id=18 transport_version=2 source=keyboard queue=64\n",
            );
            return;
        }
    }
    panic!("固定平台缺少键盘");
}
/// Input syscall 1034: `a0=buffer, a1=record_capacity, a2=flags`.
/// This path is always nonblocking; its caller yields after the dispatch.
/// Returns a record count or negative errno: `EINVAL` for capacity/flags,
/// `EOVERFLOW` for unrepresentable sizes, `EFAULT` for invalid user memory,
/// and `ENODEV` if adapter access or the final queue commit fails.
/// 非阻塞读取完整事件记录；成功返回记录数，失败时保留尚未提交的记录。
///
/// # 参数
///
/// - `args`：用户 a0 到 a2，依次为输出地址、记录容量和保留标志。
pub(crate) fn dispatch(args: [usize; 3]) -> Result<usize, i64> {
    // 唯一trap入口保持SIE关闭，此处不阻塞，peek→copy→commit不可交错。
    // user_ptr 指向用户输出区，capacity 以记录计，flags 当前必须为零。
    let [user_ptr, capacity, flags] = args;
    // Each ABI record is exactly 16 bytes. Check multiplication before range
    // validation so an unrepresentable requested extent has EOVERFLOW rather
    // than wrapping into a smaller, apparently valid user range.
    // 每条公开事件 16 字节；先排除容量乘法溢出，再校验用户区间。
    let byte_length = capacity.checked_mul(16).ok_or(abi::EOVERFLOW)?;
    // 一次至少请求一条且不得超过固定批量上限，保留标志必须为零。
    if !(1..=MAX_READ_RECORDS).contains(&capacity) || flags != 0 {
        return Err(abi::EINVAL);
    }
    // 内核暂存 peek 的记录，复制成功之前设备队列仍保有它们。
    let mut records = [EventRecord::default(); MAX_READ_RECORDS];
    // dispatch已为完整事务关闭抢占，直接持有唯一设备借用，无须逐操作再加临界区。
    // 设备尚不可用时返回 ENODEV（19）。
    let adapter = unsafe { (&mut *(&raw mut INPUT)).as_mut() }.ok_or(19)?;
    // 只快照完整SYN_REPORT更新或完整溢出标记。peek不消费，坏指针可重试。
    adapter.ack_interrupt();
    adapter.poll();
    // count 是可在本次读取中完整报告的记录数，最多取 capacity 条。
    let count = adapter.peek(&mut records[..capacity]).map_err(|_| 19)?;
    // 当前没有完整事件时立刻返回零，调用者的缓冲区不被访问。
    if count == 0 {
        // This is a nonblocking read: no event is also success. The historical
        // behavior deliberately avoids touching/validating the user buffer
        // when there is nothing to return.
        return Ok(0);
    }
    crate::task::with_current_space(|space| {
        // Validate the caller's entire requested capacity extent, while copy
        // out writes only the records actually peeked. Encode explicitly so the
        // syscall ABI is little-endian and independent of Rust struct layout.
        user_copy::validate(space, user_ptr, byte_length, Direction::WriteToUser)
            .map_err(user_copy::Error::errno)?;
        // 按 ABI 所需的小端布局编码，避免把 Rust 结构体布局直接发给用户。
        let mut bytes = [0u8; MAX_READ_RECORDS * 16];
        // index 指定本条记录在字节数组中的 16 字节槽位。
        for (index, record) in records[..count].iter().copied().enumerate() {
            record.encode_le(
                bytes[index * 16..(index + 1) * 16]
                    .as_mut()
                    .try_into()
                    .unwrap(),
            );
        }
        user_copy::copy_out(space, user_ptr, &bytes[..count * 16]).map_err(user_copy::Error::errno)
    })?;
    // Consume only after user memory contains the complete snapshot. Adapter
    // validation rejects a partial update commit; the outer critical section
    // guarantees this count still names the snapshot just copied.
    adapter.commit(count).map_err(|_| 19)?;
    Ok(count)
}
