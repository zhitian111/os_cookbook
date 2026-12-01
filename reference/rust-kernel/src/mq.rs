//! 消息进 records，等消息的任务号进 waiters。接收者醒来后还得重看队首，
//! 因为它等 CPU 的这段时间，别人也可能来收。

use crate::{abi, runtime::KernelCell, task, user_copy};
use alloc::collections::VecDeque;

type Message = abi::oslab_mq_message;
type Record = abi::oslab_mq_record;
const SLOTS: usize = abi::MQ_QUEUE_SLOTS as usize;
type Queues = [Queue; SLOTS];
/// 内核可能先回收孩子，父任务稍后才读记录。这里只保留编号，队列里另存退出结果。
#[derive(Clone, Copy)]
struct Completion {
    owner: u64,
    child: u64,
    queued: bool,
}

struct Queue {
    generation: u32,
    owner: Option<u64>, // None 是空槽，Some(0) 表示内核创建的队列。
    records: VecDeque<Record>,
    waiters: VecDeque<u64>,
    completion: Option<Completion>,
}

impl Queue {
    const EMPTY: Self = Self {
        generation: 0,
        owner: None,
        records: VecDeque::new(),
        waiters: VecDeque::new(),
        completion: None,
    };

    fn id(&self, slot: usize) -> u64 {
        (u64::from(self.generation) << 32) | slot as u64
    }

    // 先把完整记录放进队列。返回一个要唤醒的任务号，等归还队列表后再交给调度器。
    fn publish(&mut self, record: Record) -> Result<Option<u64>, i64> {
        if self.records.len() == abi::MQ_RECORDS_PER_QUEUE as usize {
            return Err(abi::EAGAIN);
        }
        self.records.push_back(record);
        Ok(self.waiters.pop_front())
    }
}

static QUEUES: KernelCell<Queues> = KernelCell::new([const { Queue::EMPTY }; SLOTS]);

/// 同一个槽可以反复使用。编码有误和旧队列已经删除是两种不同的错误。
fn live(queues: &Queues, id: u64) -> Result<usize, i64> {
    let slot = id as u32 as usize;
    let generation = (id >> 32) as u32;
    if slot >= SLOTS || generation == 0 || generation > abi::MQ_QUEUE_GENERATION_MAX {
        return Err(abi::EINVAL);
    }
    let q = &queues[slot];
    if q.owner.is_none() || q.generation != generation {
        return Err(abi::EIDRM);
    }
    Ok(slot)
}

/// 从 0 号槽找起。代次用完就跳过这个槽，避免旧编号重新生效。
fn create(owner: u64) -> Result<u64, i64> {
    QUEUES.with(|queues| {
        let (slot, q) = queues
            .iter_mut()
            .enumerate()
            .find(|(_, q)| q.owner.is_none() && q.generation < abi::MQ_QUEUE_GENERATION_MAX)
            .ok_or(abi::ENOSPC)?;
        q.generation += 1;
        q.owner = Some(owner);
        Ok(q.id(slot))
    })
}

/// 先删除再唤醒。所有还在等待的人重试时都会发现手里的 ID 已经过期。
fn destroy(owner: u64, id: u64) -> Result<(), i64> {
    let (waiters, binding) = QUEUES.with(|queues| {
        let slot = live(queues, id)?;
        let q = &mut queues[slot];
        if q.owner != Some(owner) {
            return Err(abi::EPERM);
        }
        q.owner = None;
        q.records.clear();
        Ok((core::mem::take(&mut q.waiters), q.completion.take()))
    })?;
    for waiter in waiters {
        task::wake(waiter);
    }
    if let Some(c) = binding {
        crate::stdio::completion_cancelled(c.owner, c.child);
    }
    Ok(())
}

/// 一个任务可能是甲队列的主人，又在等乙队列。退出时删掉甲，在乙中只撤去自己的等待。
pub fn on_task_exit(owner: u64) {
    let mut ids = [None; SLOTS];
    QUEUES.with(|queues| {
        for (slot, q) in queues.iter_mut().enumerate() {
            q.waiters.retain(|id| *id != owner);
            if q.owner == Some(owner) {
                ids[slot] = Some(q.id(slot));
            }
        }
    });
    for id in ids.into_iter().flatten() {
        destroy(owner, id).expect("退出时删除自己创建的队列");
    }
}

/// 要用一条空队列给孩子留位置。同一父任务上次的通知没领完，也得先去领。
fn available(queues: &Queues, owner: u64, id: u64) -> Result<usize, i64> {
    let slot = live(queues, id)?;
    let q = &queues[slot];
    if q.owner != Some(owner) {
        return Err(abi::EPERM);
    }
    if !q.records.is_empty()
        || q.completion.is_some()
        || queues
            .iter()
            .filter_map(|q| q.completion)
            .any(|c| c.owner == owner)
    {
        return Err(abi::EBUSY);
    }
    Ok(slot)
}

pub fn validate_completion(owner: u64, id: u64) -> Result<(), i64> {
    QUEUES.with(|queues| available(queues, owner, id).map(|_| ()))
}

/// S 态可以直接关联一个已建的孩子。spawn 则在装好程序以后、孩子入队以前走到这里。
pub fn reserve_completion(owner: u64, id: u64, child: u64) -> Result<(), i64> {
    QUEUES.with(|queues| {
        let slot = available(queues, owner, id)?;
        if queues
            .iter()
            .filter_map(|q| q.completion)
            .any(|c| c.child == child)
        {
            return Err(abi::EBUSY);
        }
        queues[slot].completion = Some(Completion {
            owner,
            child,
            queued: false,
        });
        Ok(())
    })
}

/// 孩子交回前台时，原来等它的父任务可能已经退出或取消了通知。
pub fn foreground_parent(child: u64) -> Option<u64> {
    QUEUES.with(|queues| {
        queues
            .iter()
            .filter_map(|q| q.completion)
            .find(|c| c.child == child)
            .map(|c| c.owner)
    })
}

/// 孩子只退出一次。通知被领走以前，普通消息仍然不能占用这个队列。
pub fn complete_task(child: u64, status: i32, reason: u32) {
    let waiter = QUEUES.with(|queues| {
        let q = queues
            .iter_mut()
            .find(|q| q.completion.is_some_and(|c| c.child == child && !c.queued))?;
        assert!(q.records.is_empty());
        let record = Record {
            kind: abi::MQ_RECORD_KIND_TASK_COMPLETION,
            payload_length: 0,
            source_task_id: child,
            completion_status: status,
            completion_reason: reason,
            reserved_zero: 0,
            payload: [0; abi::MQ_PAYLOAD_BYTES as usize],
        };
        q.completion.as_mut().unwrap().queued = true;
        q.publish(record).expect("空队列已为孩子预留位置")
    });
    if let Some(id) = waiter {
        task::wake(id);
    }
}

/// S 态和 U 态都从这里发送。先查队列，再取出请求内容，最后才检查还有没有空位。
fn send(source: u64, id: u64, request: impl FnOnce() -> Result<Message, i64>) -> Result<(), i64> {
    let waiter = QUEUES.with(|queues| {
        let slot = live(queues, id)?;
        let q = &mut queues[slot];
        if q.completion.is_some() {
            return Err(abi::EBUSY);
        }
        let message = request()?;
        let length = message.payload_length as usize;
        if message.requested_kind != 0
            || length > message.payload.len()
            || message.payload[length..].iter().any(|&b| b != 0)
        {
            return Err(abi::EINVAL);
        }
        q.publish(Record {
            kind: abi::MQ_RECORD_KIND_ORDINARY,
            payload_length: message.payload_length,
            source_task_id: source,
            completion_status: 0,
            completion_reason: 0,
            reserved_zero: 0,
            payload: message.payload,
        })
    })?;
    if let Some(id) = waiter {
        task::wake(id);
    }
    Ok(())
}

/// 用户指针可能不对齐，也可能跨页。先把整个请求复制到内核，再按 ABI 解释。
fn user_message(ptr: usize) -> Result<Message, i64> {
    let mut bytes = [0; core::mem::size_of::<Message>()];
    task::with_current_space(|s| user_copy::copy_in(s, ptr, &mut bytes))
        .map_err(user_copy::Error::errno)?;
    // Message 只含无符号整数和字节数组，任意位模式都有效。
    Ok(unsafe { bytes.as_ptr().cast::<Message>().read_unaligned() })
}

/// 第一次到达时就检查目的地址。这样即使队列为空，错误的请求也不会挂起。
fn receive(receiver: u64, id: u64, ptr: usize) -> Result<(), i64> {
    QUEUES.with(|queues| live(queues, id))?;
    task::with_current_space(|space| {
        user_copy::validate(
            space,
            ptr,
            core::mem::size_of::<Record>(),
            user_copy::Direction::WriteToUser,
        )
    })
    .map_err(user_copy::Error::errno)?;

    loop {
        let delivered = QUEUES.with(|queues| -> Result<bool, i64> {
            let slot = live(queues, id)?;
            let q = &mut queues[slot];
            let Some(record) = q.records.front() else {
                if !q.waiters.contains(&receiver) {
                    q.waiters.push_back(receiver);
                }
                return Ok(false);
            };

            // ABI 指定的各字段正好占满 96 字节。保持队首不动，直到最后一字节也写成功。
            let bytes = unsafe {
                core::slice::from_raw_parts(
                    core::ptr::from_ref(record).cast(),
                    core::mem::size_of::<Record>(),
                )
            };
            task::with_current_space(|s| user_copy::copy_out(s, ptr, bytes))
                .map_err(user_copy::Error::errno)?;
            if record.kind == abi::MQ_RECORD_KIND_TASK_COMPLETION {
                let c = q.completion.take().unwrap();
                assert!(c.queued && c.child == record.source_task_id);
            }
            q.records.pop_front();
            Ok(true)
        })?;
        if delivered {
            return Ok(());
        }
        // 单核，陷阱处理期间 SIE 关闭。从登记到阻塞之间，没有别的任务能插进来发消息。
        // 归还队列表以后才切栈，发送者才能借到同一张表。
        task::block_current(id);
    }
}

/// 内核用 0 表示自己。创建失败时，有效输出保持为 0。
///
/// # Safety
/// out 非空时须指向内核中一处可写、对齐的 u64。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_mq_create(owner: u64, out: *mut u64) -> i32 {
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe { out.write(0) };
    if owner != 0 && !task::is_live(owner) {
        return -abi::EINVAL as i32;
    }
    match create(owner) {
        Ok(id) => {
            unsafe { out.write(id) };
            0
        }
        Err(e) => -e as i32,
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn oslab_mq_destroy(owner: u64, id: u64) -> i32 {
    if owner != 0 && !task::is_live(owner) {
        return -abi::EINVAL as i32;
    }
    destroy(owner, id).map_or_else(|e| -e as i32, |_| 0)
}

/// 发送调用者已经放在内核中的请求。
///
/// # Safety
/// message 非空时须指向一份完整、可读且对齐的内核消息。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_mq_send(
    source: u64,
    id: u64,
    message: *const abi::oslab_mq_message,
) -> i32 {
    if message.is_null() || source != 0 && !task::is_live(source) {
        return -abi::EINVAL as i32;
    }
    send(source, id, || Ok(unsafe { message.read() })).map_or_else(|e| -e as i32, |_| 0)
}

/// 用户程序只能用自己的身份收发消息。
pub fn dispatch(number: usize, id: u64, pointer: usize) -> Result<usize, i64> {
    let owner = task::current_id().ok_or(abi::ENOSYS)?;
    match number {
        abi::SYS_MQ_CREATE => create(owner).map(|id| id as usize),
        abi::SYS_MQ_DESTROY => destroy(owner, id).map(|_| 0),
        abi::SYS_MQ_SEND => send(owner, id, || user_message(pointer)).map(|_| 0),
        abi::SYS_MQ_RECV => receive(owner, id, pointer).map(|_| 0),
        _ => unreachable!("只在处理四个队列系统调用时进入这里"),
    }
}
