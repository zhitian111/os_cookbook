// SPDX-License-Identifier: MIT
#![no_std]

//! Message queue user calls. The local ABI crate declares every public number and layout.

pub use oslab_abi::{oslab_mq_message as Message, oslab_mq_record as Record};

/// A kernel-produced task completion, decoded from a received MQ record.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct CompletionEvent {
    pub task_id: u64,
    pub status: i32,
    pub reason: u32,
}

/// Return the completion fields only for a kernel completion record.
/// Ordinary records return `None`; callers should inspect the complete `Record`
/// returned by `mq_recv` rather than silently discarding another record kind.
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

/// Create a queue owned by the caller. Returns a nonnegative opaque ID or -errno.
#[unsafe(no_mangle)]
#[inline(never)]
pub extern "C" fn oslab_rust_sys_mq_create() -> i64 {
    unsafe { invoke(oslab_abi::SYS_MQ_CREATE, 0, 0) }
}

/// Enqueue one ordinary record without blocking. Returns zero or -errno.
///
/// # Safety
/// `message` must address a readable ABI `Message` for the duration of the call.
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_mq_send(queue_id: u64, message: *const Message) -> i64 {
    unsafe { invoke(oslab_abi::SYS_MQ_SEND, queue_id, message as u64) }
}

/// Wait for and consume exactly one complete record. Returns zero or -errno.
///
/// # Safety
/// `record` must address a writable ABI `Record` for the duration of the call.
#[unsafe(no_mangle)]
#[inline(never)]
pub unsafe extern "C" fn oslab_rust_sys_mq_recv(queue_id: u64, record: *mut Record) -> i64 {
    unsafe { invoke(oslab_abi::SYS_MQ_RECV, queue_id, record as u64) }
}

/// Destroy a caller-owned queue. Returns zero or -errno.
#[unsafe(no_mangle)]
#[inline(never)]
pub extern "C" fn oslab_rust_sys_mq_destroy(queue_id: u64) -> i64 {
    unsafe { invoke(oslab_abi::SYS_MQ_DESTROY, queue_id, 0) }
}

/// Construct canonical ordinary input without heap allocation.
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

/// Borrowing Rust interface over the raw syscall; preserves negative errno.
pub fn mq_send(queue_id: u64, message: &Message) -> i64 {
    unsafe { oslab_rust_sys_mq_send(queue_id, message) }
}

/// Borrowing Rust interface over the blocking receive syscall.
pub fn mq_recv(queue_id: u64, record: &mut Record) -> i64 {
    unsafe { oslab_rust_sys_mq_recv(queue_id, record) }
}
