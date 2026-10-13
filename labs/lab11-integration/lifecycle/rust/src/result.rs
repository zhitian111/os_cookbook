//! 课程U自己的普通数据，与学生内核内部结构无关。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Record {
    pub kind: u32,
    pub length: u32,
    pub source: u64,
    pub status: i32,
    pub reason: u32,
    pub reserved: u64,
    pub payload: [u8; 64],
}
#[repr(C)]
pub struct Result {
    pub phase: u64,
    pub command: u64,
    pub cycle: u64,
    pub queue: i64,
    pub child: i64,
    pub operation: i64,
    pub replacement: u64,
    pub continued: u64,
    pub records: [Record; 2],
    // read结果独立保存，旧队列错误和替代队列ID仍供原场景核对。
    pub input_return: i64,
    pub input_byte: u64,
}
const EMPTY: Record = Record {
    kind: 0,
    length: 0,
    source: 0,
    status: 0,
    reason: 0,
    reserved: 0,
    payload: [0; 64],
};
#[unsafe(no_mangle)]
pub static mut oslab_lifecycle_result: Result = Result {
    phase: 0,
    command: 0,
    cycle: 0,
    queue: 0,
    child: 0,
    operation: 0,
    replacement: 0,
    continued: 0,
    records: [EMPTY; 2],
    input_return: 0,
    input_byte: 0,
};
pub fn get(index: usize) -> u64 {
    unsafe {
        core::ptr::read_volatile(
            core::ptr::addr_of!(oslab_lifecycle_result)
                .cast::<u64>()
                .add(index),
        )
    }
}
pub fn put(index: usize, value: u64) {
    unsafe {
        core::ptr::write_volatile(
            core::ptr::addr_of_mut!(oslab_lifecycle_result)
                .cast::<u64>()
                .add(index),
            value,
        )
    }
}
pub fn wait(command: u64) {
    while get(1) != command {
        if get(1) == 255 {
            unsafe { oslab_app::basic::oslab_rust_sys_exit(120) }
        }
        unsafe {
            oslab_app::basic::oslab_rust_sys_yield();
        }
    }
}
pub fn pause(phase: u64, command: u64) {
    put(0, phase);
    wait(command);
    put(1, 0);
}
pub fn receive(queue: u64, index: usize) -> bool {
    let mut record = oslab_app::mq::Record {
        kind: 0xa5a5a5a5,
        payload_length: 0xa5a5a5a5,
        source_task_id: 0xa5a5a5a5a5a5a5a5,
        completion_status: 0xa5a5a5a5u32 as i32,
        completion_reason: 0xa5a5a5a5,
        reserved_zero: 0xa5a5a5a5a5a5a5a5,
        payload: [0xa5; 64],
    };
    let rc = oslab_app::mq::mq_recv(queue, &mut record);
    put(5, rc as u64);
    let value = Record {
        kind: record.kind,
        length: record.payload_length,
        source: record.source_task_id,
        status: record.completion_status,
        reason: record.completion_reason,
        reserved: record.reserved_zero,
        payload: record.payload,
    };
    unsafe {
        core::ptr::write_volatile(
            core::ptr::addr_of_mut!(oslab_lifecycle_result.records)
                .cast::<Record>()
                .add(index),
            value,
        )
    };
    rc == 0
}
