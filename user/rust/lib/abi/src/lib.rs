// Directly maintained public ABI declarations; see docs/spec.pdf for their meaning.
#![no_std]

pub const SYS_BRK: usize = 214;
pub const SYS_EXIT: usize = 93;
pub const SYS_FILE_CREATE: usize = 1028;
pub const SYS_FILE_DELETE: usize = 1029;
pub const SYS_FILE_READ: usize = 1030;
pub const SYS_FILE_WRITE: usize = 1031;
pub const SYS_MQ_CREATE: usize = 1024;
pub const SYS_MQ_DESTROY: usize = 1027;
pub const SYS_MQ_RECV: usize = 1026;
pub const SYS_MQ_SEND: usize = 1025;
pub const SYS_READ: usize = 63;
pub const SYS_SLEEP: usize = 101;
pub const SYS_SPAWN: usize = 1032;
pub const SYS_WRITE: usize = 64;
pub const SYS_YIELD: usize = 124;

pub const E2BIG: i64 = 7;
pub const EAGAIN: i64 = 11;
pub const EBADF: i64 = 9;
pub const EBUSY: i64 = 16;
pub const EEXIST: i64 = 17;
pub const EFAULT: i64 = 14;
pub const EFBIG: i64 = 27;
pub const EIDRM: i64 = 43;
pub const EINTR: i64 = 4;
pub const EINVAL: i64 = 22;
pub const EMSGSIZE: i64 = 90;
pub const ENAMETOOLONG: i64 = 36;
pub const ENOENT: i64 = 2;
pub const ENOEXEC: i64 = 8;
pub const ENOMEM: i64 = 12;
pub const ENOSPC: i64 = 28;
pub const ENOSYS: i64 = 38;
pub const EOVERFLOW: i64 = 75;
pub const EPERM: i64 = 1;

pub const BRK_MAXIMUM: u64 = 274877771776;
pub const BRK_PAGE_SIZE: u32 = 4096;
pub const MINIFS_DATA_ALIGNMENT: u32 = 4096;
pub const MINIFS_DATA_OFFSET: u32 = 4096;
pub const MINIFS_ENTRY_COUNT: u32 = 11;
pub const MINIFS_ENTRY_SIZE: u32 = 64;
pub const MINIFS_ENTRY_STATE_FREE: u32 = 0;
pub const MINIFS_ENTRY_STATE_USED: u32 = 1;
pub const MINIFS_ENTRY_TABLE_OFFSET: u32 = 64;
pub const MINIFS_HEADER_SIZE: u32 = 64;
pub const MINIFS_IMAGE_SIZE: u32 = 35557376;
pub const MINIFS_NAME_BYTES: u32 = 48;
pub const MINIFS_SLOT_SIZE: u32 = 102400;
pub const MINIFS_VERSION: u32 = 2;
pub const MQ_COMPLETION_REASON_NORMAL_EXIT: u32 = 1;
pub const MQ_COMPLETION_REASON_TASK_TRAP: u32 = 2;
pub const MQ_PAYLOAD_BYTES: u32 = 64;
pub const MQ_QUEUE_GENERATION_BITS: u32 = 31;
pub const MQ_QUEUE_GENERATION_MAX: u32 = 2147483647;
pub const MQ_QUEUE_GENERATION_MIN: u32 = 1;
pub const MQ_QUEUE_SLOTS: u32 = 16;
pub const MQ_QUEUE_SLOT_BITS: u32 = 32;
pub const MQ_RECORDS_PER_QUEUE: u32 = 16;
pub const MQ_RECORD_KIND_ORDINARY: u32 = 1;
pub const MQ_RECORD_KIND_TASK_COMPLETION: u32 = 2;
pub const SPAWN_COMPLETION_REASON_NORMAL_EXIT: u32 = 1;
pub const SPAWN_COMPLETION_REASON_TASK_TRAP: u32 = 2;
pub const SPAWN_MAXIMUM_AGGREGATE_ARGUMENT_BYTES_INCLUDING_NULS: u32 = 4096;
pub const SPAWN_MAXIMUM_ARGC_INCLUDING_ARGV0: u32 = 32;
pub const SPAWN_MAXIMUM_ARGUMENT_BYTES_EXCLUDING_NUL: u32 = 255;
pub const SPAWN_MAXIMUM_INITIAL_FRAME_BYTES: u32 = 8192;
pub const SPAWN_TASK_ID_MAXIMUM: u64 = 9223372036854775807;
pub const SPAWN_TASK_ID_MINIMUM: u32 = 1;
pub const SPAWN_TASK_TRAP_COMPLETION_STATUS: i32 = -1;
pub const SYSCALL_ARGUMENT_COUNT_MAX: u32 = 6;
pub const SYSCALL_NUMBER_REGISTER_INDEX: u32 = 17;
pub const SYSCALL_RESULT_REGISTER_INDEX: u32 = 10;
pub const USER_ARGC_MAX: u32 = 32;
pub const USER_ARG_BYTES_MAX: u32 = 255;
pub const USER_ARG_TOTAL_BYTES_MAX: u32 = 4096;
pub const USER_STACK_GUARD_SIZE: u32 = 4096;
pub const USER_STACK_SIZE: u32 = 65536;
pub const USER_STACK_TOP: u64 = 274877841408;
pub const MINIFS_MAGIC: [u8; 8] = [79, 83, 76, 66, 70, 83, 50, 0];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
pub struct oslab_timespec {
    pub seconds: i64,
    pub nanoseconds: i64,
}
const _: [(); 16] = [(); core::mem::size_of::<oslab_timespec>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_timespec>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_timespec, seconds)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_timespec, nanoseconds)];

#[repr(C, align(8))]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct oslab_mq_message {
    pub requested_kind: u32,
    pub payload_length: u32,
    pub payload: [u8; 64],
}
const _: [(); 72] = [(); core::mem::size_of::<oslab_mq_message>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_mq_message>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_mq_message, requested_kind)];
const _: [(); 4] = [(); core::mem::offset_of!(oslab_mq_message, payload_length)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_mq_message, payload)];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct oslab_mq_record {
    pub kind: u32,
    pub payload_length: u32,
    pub source_task_id: u64,
    pub completion_status: i32,
    pub completion_reason: u32,
    pub reserved_zero: u64,
    pub payload: [u8; 64],
}
const _: [(); 96] = [(); core::mem::size_of::<oslab_mq_record>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_mq_record>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_mq_record, kind)];
const _: [(); 4] = [(); core::mem::offset_of!(oslab_mq_record, payload_length)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_mq_record, source_task_id)];
const _: [(); 16] = [(); core::mem::offset_of!(oslab_mq_record, completion_status)];
const _: [(); 20] = [(); core::mem::offset_of!(oslab_mq_record, completion_reason)];
const _: [(); 24] = [(); core::mem::offset_of!(oslab_mq_record, reserved_zero)];
const _: [(); 32] = [(); core::mem::offset_of!(oslab_mq_record, payload)];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
pub struct oslab_minifs_header {
    pub magic: [u8; 8],
    pub version: u16,
    pub header_size: u16,
    pub entry_size: u16,
    pub name_bytes: u16,
    pub entry_count: u32,
    pub slot_size: u32,
    pub entry_table_offset: u64,
    pub data_offset: u64,
    pub image_size: u64,
    pub flags: u32,
    pub reserved0: u32,
    pub reserved1: u64,
}
const _: [(); 64] = [(); core::mem::size_of::<oslab_minifs_header>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_minifs_header>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_minifs_header, magic)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_minifs_header, version)];
const _: [(); 10] = [(); core::mem::offset_of!(oslab_minifs_header, header_size)];
const _: [(); 12] = [(); core::mem::offset_of!(oslab_minifs_header, entry_size)];
const _: [(); 14] = [(); core::mem::offset_of!(oslab_minifs_header, name_bytes)];
const _: [(); 16] = [(); core::mem::offset_of!(oslab_minifs_header, entry_count)];
const _: [(); 20] = [(); core::mem::offset_of!(oslab_minifs_header, slot_size)];
const _: [(); 24] = [(); core::mem::offset_of!(oslab_minifs_header, entry_table_offset)];
const _: [(); 32] = [(); core::mem::offset_of!(oslab_minifs_header, data_offset)];
const _: [(); 40] = [(); core::mem::offset_of!(oslab_minifs_header, image_size)];
const _: [(); 48] = [(); core::mem::offset_of!(oslab_minifs_header, flags)];
const _: [(); 52] = [(); core::mem::offset_of!(oslab_minifs_header, reserved0)];
const _: [(); 56] = [(); core::mem::offset_of!(oslab_minifs_header, reserved1)];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct oslab_minifs_entry {
    pub state: u8,
    pub name_length: u8,
    pub reserved0: u16,
    pub file_length: u32,
    pub name: [u8; 48],
    pub data_offset: u32,
    pub capacity: u32,
}
const _: [(); 64] = [(); core::mem::size_of::<oslab_minifs_entry>()];
const _: [(); 4] = [(); core::mem::align_of::<oslab_minifs_entry>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_minifs_entry, state)];
const _: [(); 1] = [(); core::mem::offset_of!(oslab_minifs_entry, name_length)];
const _: [(); 2] = [(); core::mem::offset_of!(oslab_minifs_entry, reserved0)];
const _: [(); 4] = [(); core::mem::offset_of!(oslab_minifs_entry, file_length)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_minifs_entry, name)];
const _: [(); 56] = [(); core::mem::offset_of!(oslab_minifs_entry, data_offset)];
const _: [(); 60] = [(); core::mem::offset_of!(oslab_minifs_entry, capacity)];

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
pub struct oslab_spawn_arg {
    pub bytes: u64,
    pub length: u32,
    pub reserved_zero: u32,
}
const _: [(); 16] = [(); core::mem::size_of::<oslab_spawn_arg>()];
const _: [(); 8] = [(); core::mem::align_of::<oslab_spawn_arg>()];
const _: [(); 0] = [(); core::mem::offset_of!(oslab_spawn_arg, bytes)];
const _: [(); 8] = [(); core::mem::offset_of!(oslab_spawn_arg, length)];
const _: [(); 12] = [(); core::mem::offset_of!(oslab_spawn_arg, reserved_zero)];
