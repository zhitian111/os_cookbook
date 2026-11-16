// SPDX-License-Identifier: MIT
#![no_std]

//! 用户发送的是 Message，接收的是 Record。后者还可以携带子任务的退出通知。

pub use oslab_abi::{oslab_mq_message as Message, oslab_mq_record as Record};

/// 父任务从一条完成记录里读出的三个值。
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct CompletionEvent {
    pub task_id: u64,
    pub status: i32,
    pub reason: u32,
}

/// 只看手里这一条记录。普通消息返回 `None`，完成记录返回来源、状态和原因。
/// 调用者还要核对任务号，并检查原因与状态是否相符。
pub fn completion_event(record: &Record) -> Option<CompletionEvent> {
    if record.kind != oslab_abi::MQ_RECORD_KIND_TASK_COMPLETION {
        return None;
    }
    Some(CompletionEvent {
        task_id: record.source_task_id,
        status: record.completion_status,
        reason: record.completion_reason,
    })
}

#[cfg(target_arch = "riscv64")]
#[inline(always)]
unsafe fn invoke(number: usize, a0: u64, a1: u64) -> i64 {
    let mut result = a0;
    unsafe {
        core::arch::asm!(
            "ecall",
            inlateout("a0") result,
            in("a1") a1,
            in("a2") 0_u64, in("a3") 0_u64, in("a4") 0_u64,
            in("a5") 0_u64, in("a6") 0_u64,
            in("a7") number,
            options(nostack),
        );
    }
    result as i64
}

#[cfg(not(target_arch = "riscv64"))]
compile_error!("oslab-mq requires RV64");

/// 创建属于自己的队列。成功返回正队列号，失败返回负错误码。
#[unsafe(no_mangle)]
#[inline(never)]
pub extern "C" fn oslab_rust_sys_mq_create() -> i64 {
    unsafe { invoke(oslab_abi::SYS_MQ_CREATE, 0, 0) }
}

/// 发送一条普通消息。队列满时直接报错，不睡眠。
///
/// # Safety
/// 调用期间，`message` 指向的一整条 `Message` 必须可读。
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_mq_send(queue_id: u64, message: *const Message) -> i64 {
    unsafe { invoke(oslab_abi::SYS_MQ_SEND, queue_id, message as u64) }
}

/// 等到可以取出一条完整记录。成功返回 0，失败返回负错误码。
///
/// # Safety
/// `record` 要能写入一整条 `Record`，也就是 96 字节。等待期间仍须保留这段内存。
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_mq_recv(queue_id: u64, record: *mut Record) -> i64 {
    unsafe { invoke(oslab_abi::SYS_MQ_RECV, queue_id, record as u64) }
}

/// 删除自己创建的队列。成功返回 0，原本在队列上等待的任务会被唤醒。
#[unsafe(no_mangle)]
#[inline(never)]
pub extern "C" fn oslab_rust_sys_mq_destroy(queue_id: u64) -> i64 {
    unsafe { invoke(oslab_abi::SYS_MQ_DESTROY, queue_id, 0) }
}

/// 把最多 64 个字节填进普通消息，其余位置清零。载荷超长时返回 `Err(-22)`。
pub fn ordinary_message(payload: &[u8]) -> Result<Message, i64> {
    if payload.len() > oslab_abi::MQ_PAYLOAD_BYTES as usize {
        return Err(-oslab_abi::EINVAL);
    }
    let mut message = Message {
        requested_kind: 0,
        payload_length: payload.len() as u32,
        payload: [0; oslab_abi::MQ_PAYLOAD_BYTES as usize],
    };
    message.payload[..payload.len()].copy_from_slice(payload);
    Ok(message)
}

/// 借用一条普通消息送入队列，返回内核给出的 0 或负错误码。
pub fn mq_send(queue_id: u64, message: &Message) -> i64 {
    unsafe { oslab_rust_sys_mq_send(queue_id, message) }
}

/// 等待一条记录并写入 `record`。返回 0 以后再检查记录种类。
pub fn mq_recv(queue_id: u64, record: &mut Record) -> i64 {
    unsafe { oslab_rust_sys_mq_recv(queue_id, record) }
}
