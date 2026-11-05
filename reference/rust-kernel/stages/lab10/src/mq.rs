//! 有限共享FIFO与任务完成事件。ID含generation，槽复用不能把旧ID变成新队列。
//! 同一队列对象持有记录、等待者和完成预留，删除/退出不会留下另一份影子状态。
use crate::{abi, task, user_copy};
use alloc::collections::VecDeque;
/// 公开消息记录布局，由共享 ABI 定义字段、长度与对齐。
type Record = abi::oslab_mq_record;
/// 可同时存在的队列槽数由课程 ABI 指定。
const SLOTS: usize = abi::MQ_QUEUE_SLOTS as usize;
/// 预留给一个子任务终态通知的队列关联。
#[derive(Clone, Copy)]
struct Completion {
    /// 持有完成队列、等待通知的父任务 ID。
    owner: u64,
    /// 终态记录对应的子任务 ID。
    child: u64,
    /// 完成记录已投递但尚未消费时为真，防止重复投递。
    queued: bool,
}
/// 一个可复用的 FIFO 槽，连同它的等待任务和生命周期信息。
struct Queue {
    /// 每次槽复用递增，使旧队列 ID 无法引用新队列。
    generation: u32,
    /// None 表示未占用；Some(0) 也可表示内核所有者。
    owner: Option<u64>,
    /// 已经提交、尚未领取的记录，按发送次序保存。
    records: VecDeque<Record>,
    /// 阻塞在空队列上的接收者 ID，按到达顺序等待唤醒。
    waiters: VecDeque<u64>,
    /// 存在时此队列专供指定子任务的终态记录。
    completion: Option<Completion>,
}
impl Queue {
    /// 初始槽没有所有者、等待者或记录，代数从零开始。
    const EMPTY: Self = Self {
        generation: 0,
        owner: None,
        records: VecDeque::new(),
        waiters: VecDeque::new(),
        completion: None,
    };
    /// 高 32 位存代数，低 32 位存槽下标，两者一起标识一次队列生命周期。
    ///
    /// # 参数
    ///
    /// - `slot`：当前要访问的槽下标。
    fn id(&self, slot: usize) -> u64 {
        (u64::from(self.generation) << 32) | slot as u64
    }
}
// 单hart，SIE关闭；队列借用在阻塞切换之前结束。
/// 固定队列表，只有受保护的内核队列路径能修改。
static mut QUEUES: [Queue; SLOTS] = [const { Queue::EMPTY }; SLOTS];
/// 短借用队列表；任务阻塞切换前须结束借用。
fn queues() -> &'static mut [Queue; SLOTS] {
    unsafe { &mut *(&raw mut QUEUES) }
}
/// 验证外部 ID 并返回活动槽下标，区分无效编码与队列已删除。
///
/// # 参数
///
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
fn live(id: u64) -> Result<usize, i64> {
    // 截取低 32 位，得到槽下标。
    let slot = id as u32 as usize;
    // 右移 32 位取出创建该 ID 时的代数。
    let generation = (id >> 32) as u32;
    // 不可能的槽号、零代数或超出 ABI 上限的编码属于参数错误。
    if slot >= SLOTS || generation == 0 || generation > abi::MQ_QUEUE_GENERATION_MAX {
        return Err(abi::EINVAL);
    }
    // 下标有效后才能读取该槽当前的所有者和代数。
    let q = &queues()[slot];
    // 槽已空或已被重新分配时报告 EIDRM。
    if q.owner.is_none() || q.generation != generation {
        return Err(abi::EIDRM);
    }
    Ok(slot)
}
/// 分配空槽并递增代数，成功返回新的队列 ID。
///
/// # 参数
///
/// - `owner`：新队列的所有者 ID，0 用于 S 态内核自己的队列。
pub fn create(owner: u64) -> Result<u64, i64> {
    // 只复用还能产生新代数的空槽，代数耗尽的槽不能绕回旧 ID。
    let (slot, q) = queues()
        .iter_mut()
        .enumerate()
        .find(|(_, q)| q.owner.is_none() && q.generation < abi::MQ_QUEUE_GENERATION_MAX)
        .ok_or(abi::ENOSPC)?;
    q.generation += 1;
    q.owner = Some(owner);
    Ok(q.id(slot))
}
/// 由所有者删除队列，清除记录并唤醒阻塞接收者。
///
/// # 参数
///
/// - `owner`：请求销毁队列的所有者 ID，内核所属队列使用 0。
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
pub fn destroy(owner: u64, id: u64) -> Result<(), i64> {
    // 修改前核实调用者的完整 ID 仍指向当前代。
    let q = &mut queues()[live(id)?];
    // 只有拥有该槽的任务能够删除它。
    if q.owner != Some(owner) {
        return Err(abi::EPERM);
    }
    q.owner = None;
    q.records.clear();
    // 先取走完成关联，稍后通知前台输入服务取消该关系。
    let binding = q.completion.take();
    // 从队列先移除全部等待引用，随后才唤醒；恢复的recv会重新检查generation。
    // 整体取出等待队列，防止已删除的槽再持有任务引用。
    let waiters = core::mem::take(&mut q.waiters);
    // 唤醒每个原等待者，它恢复后将重新核对队列 ID。
    for id in waiters {
        task::wake(id);
    }
    // 若存在完成关联，撤销时还需处理前台输入归属。
    if let Some(c) = binding {
        crate::spawn::completion_cancelled(c.owner, c.child);
    }
    Ok(())
}
/// 任务退出时清除其等待登记并销毁其创建的队列。
///
/// # 参数
///
/// - `owner`：正在退出的任务 ID，用于解除它的等待登记并销毁其持有的队列。
pub fn on_task_exit(owner: u64) {
    // 暂存待销毁的完整 ID，结束全表遍历后再逐一处理。
    let mut ids = [None; SLOTS];
    // 扫描每个槽，把退出者从可能存在的接收等待队列中移除。
    for (slot, q) in queues().iter_mut().enumerate() {
        q.waiters.retain(|id| *id != owner);
        // 只记录确属退出者所有的队列。
        if q.owner == Some(owner) {
            ids[slot] = Some(q.id(slot));
        }
    }
    // 跳过空位，销毁每个已记录 ID 并通知其他等待者。
    for id in ids.into_iter().flatten() {
        destroy(owner, id).expect("退出队列在本次trap内仍有效");
    }
}
/// 预检队列是否可独占预留给一次子任务完成事件。
///
/// # 参数
///
/// - `owner`：申请预留完成队列的父任务 ID，必须与队列登记的所有者一致。
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
pub fn validate_completion(owner: u64, id: u64) -> Result<(), i64> {
    // 只在通过 ID 与代数验证后检查当前队列。
    let q = &queues()[live(id)?];
    // 预留只允许队列所有者发起。
    if q.owner != Some(owner) {
        return Err(abi::EPERM);
    }
    // 队列须空且无旧预留；同一父任务也不能同时占用另一预留。
    if !q.records.is_empty()
        || q.completion.is_some()
        || queues()
            .iter()
            .filter_map(|q| q.completion)
            .any(|c| c.owner == owner)
    {
        return Err(abi::EBUSY);
    }
    Ok(())
}
/// 将通过预检的队列绑定给指定孩子，失败不改队列状态。
///
/// # 参数
///
/// - `owner`：申请绑定的父任务 ID，用于核对队列所有权并记录完成关联。
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
/// - `child`：被绑定或正在退出的子任务 ID。
pub fn reserve_completion(owner: u64, id: u64, child: u64) -> Result<(), i64> {
    validate_completion(owner, id)?;
    // 同一子任务只能有一个完成投递目标。
    if queues()
        .iter()
        .filter_map(|q| q.completion)
        .any(|c| c.child == child)
    {
        return Err(abi::EBUSY);
    }
    queues()[live(id)?].completion = Some(Completion {
        owner,
        child,
        queued: false,
    });
    Ok(())
}
/// 按子任务 ID 找到其仍有效的完成关联，返回对应父任务 ID。
///
/// # 参数
///
/// - `child`：被绑定或正在退出的子任务 ID。
pub fn foreground_parent(child: u64) -> Option<u64> {
    queues()
        .iter()
        .filter_map(|q| q.completion)
        .find(|c| c.child == child)
        .map(|c| c.owner)
}
/// 将完整记录追加到 FIFO 尾部，有等待者时唤醒队首任务。
///
/// # 参数
///
/// - `slot`：当前要访问的槽下标。
/// - `record`：将按值拷入 FIFO 的一条固定布局消息记录。
fn publish(slot: usize, record: Record) -> Result<(), i64> {
    // slot 已由调用方验证成活动槽。
    let q = &mut queues()[slot];
    // 达到每槽记录容量时返回 EAGAIN，保留所有旧记录。
    if q.records.len() == abi::MQ_RECORDS_PER_QUEUE as usize {
        return Err(abi::EAGAIN);
    }
    q.records.push_back(record);
    // 只取最早注册的一位接收者，与这一次新增记录相对应。
    let waiter = q.waiters.pop_front();
    // 有任务等待才需要把它送回就绪队列。
    if let Some(id) = waiter {
        task::wake(id);
    }
    Ok(())
}
/// 为子任务发布一次终态记录，有对应未投递的预留才返回 true。
///
/// # 参数
///
/// - `child`：被绑定或正在退出的子任务 ID。
/// - `status`：当前任务的用户退出状态或陷阱状态值。
/// - `reason`：对外报告的退出原因，区分普通 exit 与用户故障。
pub fn complete_task(child: u64, status: i32, reason: u32) -> bool {
    // 筛选同一 child 且尚未提交的预留，没有则无需投递。
    let Some(slot) = queues()
        .iter()
        .position(|q| q.completion.is_some_and(|c| c.child == child && !c.queued))
    else {
        return false;
    };
    // 预留期间普通send被拒绝，保证恰有一个终态记录且投递不会因满队列失败。
    assert!(queues()[slot].records.is_empty());
    // 完成记录携带子任务号、状态和原因；普通消息载荷全部为零。
    let record = Record {
        kind: abi::MQ_RECORD_KIND_TASK_COMPLETION,
        payload_length: 0,
        source_task_id: child,
        completion_status: status,
        completion_reason: reason,
        reserved_zero: 0,
        payload: [0; abi::MQ_PAYLOAD_BYTES as usize],
    };
    queues()[slot].completion.as_mut().unwrap().queued = true;
    publish(slot, record).expect("完成事件独占预留容量");
    true
}
/// 校验普通消息格式并连同真实发送者 ID 一起追加到队列。
///
/// # 参数
///
/// - `source`：本次消息的真实发送者任务 ID，记录中由内核填入。
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
/// - `bytes`：已经复制到内核的固定宽度消息字节，包含消息头与载荷。
fn send(source: u64, id: u64, bytes: &[u8]) -> Result<(), i64> {
    // 取得完整 ID 所对应的当前有效槽。
    let slot = live(id)?;
    // 已为终态通知预留时拒绝普通发送，确保完成事件必有空间。
    if queues()[slot].completion.is_some() {
        return Err(abi::EBUSY);
    }
    // 消息首四字节以小端表示种类。
    let kind = u32::from_le_bytes(bytes[..4].try_into().unwrap());
    // 偏移 4 到 7 是有效载荷长度，单位为字节。
    let length = u32::from_le_bytes(bytes[4..8].try_into().unwrap()) as usize;
    // 普通种类取 0；载荷长度和尾部零填充必须符合固定 ABI。
    if kind != 0
        || length > abi::MQ_PAYLOAD_BYTES as usize
        || bytes[8 + length..].iter().any(|b| *b != 0)
    {
        return Err(abi::EINVAL);
    }
    // 构造定长内核副本，队列不借用外部消息内存。
    let mut payload = [0; abi::MQ_PAYLOAD_BYTES as usize];
    // 前八字节为 kind 和 length 两个 u32；队列只把它们之后的定长载荷送入记录。
    payload.copy_from_slice(&bytes[8..]);
    publish(
        slot,
        Record {
            kind: abi::MQ_RECORD_KIND_ORDINARY,
            payload_length: length as u32,
            source_task_id: source,
            completion_status: 0,
            completion_reason: 0,
            reserved_zero: 0,
            payload,
        },
    )
}
/// 先把用户消息完整读入内核，再沿普通发送路径验证与发布。
///
/// # 参数
///
/// - `source`：本次消息的真实发送者任务 ID，记录中由内核填入。
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
/// - `ptr`：该地址空间中的用户字节地址，不能直接在 S 态解引用。
fn send_user(source: u64, id: u64, ptr: usize) -> Result<(), i64> {
    // 先校验目标 ID，避免对过期队列读取用户内存。
    let slot = live(id)?;
    // 独占完成队列不能接受普通用户消息。
    if queues()[slot].completion.is_some() {
        return Err(abi::EBUSY);
    }
    // 缓冲区大小取自公开消息类型，使用户复制覆盖完整结构。
    let mut bytes = [0; core::mem::size_of::<abi::oslab_mq_message>()];
    task::with_current_space(|s| user_copy::copy_in(s, ptr, &mut bytes))
        .map_err(user_copy::Error::errno)?;
    send(source, id, &bytes)
}
/// 读取 FIFO 头记录；队列为空则阻塞，输出失败时保留该记录。
///
/// # 参数
///
/// - `receiver`：在空队列时需要登记为等待者的任务 ID。
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
/// - `ptr`：该地址空间中的用户字节地址，不能直接在 S 态解引用。
fn receive(receiver: u64, id: u64, ptr: usize) -> Result<(), i64> {
    live(id)?;
    task::with_current_space(|s| {
        user_copy::validate(
            s,
            ptr,
            core::mem::size_of::<Record>(),
            user_copy::Direction::WriteToUser,
        )
    })
    .map_err(user_copy::Error::errno)?;
    // 每次唤醒都重新检查队列存活和是否仍有可读记录。
    loop {
        // 重查代数可识别睡眠期间被删除并复用的槽。
        let slot = live(id)?;
        // 先复制头部记录的值，copy_out 成功前不移动 FIFO。
        let record = queues()[slot].records.front().copied();
        // 有记录时先写给用户，成功后再消费；无记录路径会登记等待。
        if let Some(record) = record {
            // 只读这份内核副本对应的固定 ABI 字节。
            let bytes = unsafe {
                core::slice::from_raw_parts(
                    (&raw const record).cast(),
                    core::mem::size_of::<Record>(),
                )
            };
            task::with_current_space(|s| user_copy::copy_out(s, ptr, bytes))
                .map_err(user_copy::Error::errno)?;
            // 只有完整copy成功才消费；错误输出指针不会丢弃FIFO头或完成关联。
            queues()[slot].records.pop_front();
            // 消费完成事件时一并解除绑定，使队列重新可供普通消息使用。
            if record.kind == abi::MQ_RECORD_KIND_TASK_COMPLETION {
                // 核对已投递的孩子与记录来源一致，然后交还预留。
                let c = queues()[slot].completion.take().unwrap();
                assert!(c.queued && c.child == record.source_task_id);
            }
            return Ok(());
        }
        // 空队列的接收者登记在该槽的等待队列中。
        let waiters = &mut queues()[slot].waiters;
        // 重复唤醒后再阻塞时也只保留一条登记。
        if !waiters.contains(&receiver) {
            waiters.push_back(receiver);
        }
        // 注册在观察空队列之后且切换之前；没有U态交错造成的丢失唤醒。
        task::block_current(id);
    }
}
/// 为 owner 创建队列，成功将新 ID 写入 out。
///
/// # 参数
///
/// - `owner`：新队列的所有者 ID，0 表示内核，非零值须在任务表中有记录。
/// - `out`：接收完整队列 ID 的输出槽，ID 同时包含代数与槽号。
///
/// # Safety
/// out 应为空或指向可写的 u64。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_mq_create(owner: u64, out: *mut u64) -> i32 {
    // 没有 ID 输出位置时不消耗队列槽。
    if out.is_null() {
        return -abi::EINVAL as i32;
    }
    unsafe { out.write(0) };
    // 内核可用所有者 0；非零所有者必须在任务表中存在。
    if owner != 0 && task::state_of(owner).is_none() {
        return -abi::EINVAL as i32;
    }
    // 区分创建成功的真实 ID 和分配失败原因。
    match create(owner) {
        // 成功后将含代数的新 ID 写回。
        Ok(id) => {
            unsafe { out.write(id) };
            0
        }
        // 转换成 C ABI 约定的负 errno。
        Err(e) => -e as i32,
    }
}
/// 从 S 态用显式所有者 ID 删除队列，成功返回零。
///
/// # 参数
///
/// - `owner`：请求删除队列的所有者 ID，内核自己的队列使用 0。
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
#[unsafe(no_mangle)]
pub extern "C" fn oslab_mq_destroy(owner: u64, id: u64) -> i32 {
    destroy(owner, id).map_or_else(|e| -e as i32, |_| 0)
}
/// 从内核提供的定长消息发送普通记录。
///
/// # 参数
///
/// - `source`：本次消息的真实发送者任务 ID，记录中由内核填入。
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
/// - `message`：指向调用者提供的固定布局普通消息，传入时须已填好全部字段。
///
/// # Safety
/// message 必须为空或指向一份可读、已初始化的 ABI 消息。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_mq_send(
    source: u64,
    id: u64,
    message: *const abi::oslab_mq_message,
) -> i32 {
    // 空消息或不存在的非零发送者均非法。
    if message.is_null() || source != 0 && task::state_of(source).is_none() {
        return -abi::EINVAL as i32;
    }
    // 借入恰好一条 ABI 消息的字节，不依赖用户地址空间。
    let bytes = unsafe {
        core::slice::from_raw_parts(
            message.cast(),
            core::mem::size_of::<abi::oslab_mq_message>(),
        )
    };
    send(source, id, bytes).map_or_else(|e| -e as i32, |_| 0)
}
/// 调用号、U 来源和返回 PC 已由共同分派处理，队列只负责实际操作。
/// 按用户调用号分派对应队列操作；调用者身份取自当前任务。
///
/// # 参数
///
/// - `number`：用户在 a7 中指定的课程系统调用号。
/// - `id`：由代数与槽号组成的完整队列 ID，旧代 ID 不能寻址复用后的队列。
/// - `pointer`：用户空间内的缓冲区首地址，本接口负责受检复制。
pub fn dispatch(number: usize, id: u64, pointer: usize) -> Result<usize, i64> {
    // 由调度器取得真实发送或接收任务，禁止通过用户参数伪造身份。
    let owner = task::current_id().ok_or(abi::ENOSYS)?;
    // 进入这里的调用号已经被限制为四种队列操作。
    match number {
        // 创建队列时把新 ID 作为系统调用结果交付。
        abi::SYS_MQ_CREATE => create(owner).map(|id| id as usize),
        // 删除成功不带额外值，返回零。
        abi::SYS_MQ_DESTROY => destroy(owner, id).map(|_| 0),
        // 发送从用户 pointer 受检读取一条完整消息。
        abi::SYS_MQ_SEND => send_user(owner, id, pointer).map(|_| 0),
        // 接收向用户 pointer 写回一条完整记录，可能等待。
        abi::SYS_MQ_RECV => receive(owner, id, pointer).map(|_| 0),
        // 不在此范围的调用号应在共同分派入口处理。
        _ => unreachable!("分派仅传入四个MQ调用号"),
    }
}
