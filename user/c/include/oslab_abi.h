/* Directly maintained public ABI declarations; see docs/spec.pdf for their meaning. */
#ifndef OSLAB_ABI_H
#define OSLAB_ABI_H

#include <stddef.h>
#include <stdint.h>

#define OSLAB_SYS_BRK 214
#define OSLAB_SYS_EXIT 93
#define OSLAB_SYS_FILE_CREATE 1028
#define OSLAB_SYS_FILE_DELETE 1029
#define OSLAB_SYS_FILE_READ 1030
#define OSLAB_SYS_FILE_WRITE 1031
#define OSLAB_SYS_MQ_CREATE 1024
#define OSLAB_SYS_MQ_DESTROY 1027
#define OSLAB_SYS_MQ_RECV 1026
#define OSLAB_SYS_MQ_SEND 1025
#define OSLAB_SYS_READ 63
#define OSLAB_SYS_SLEEP 101
#define OSLAB_SYS_SPAWN 1032
#define OSLAB_SYS_WRITE 64
#define OSLAB_SYS_YIELD 124

#define OSLAB_E2BIG 7
#define OSLAB_EAGAIN 11
#define OSLAB_EBADF 9
#define OSLAB_EBUSY 16
#define OSLAB_EEXIST 17
#define OSLAB_EFAULT 14
#define OSLAB_EFBIG 27
#define OSLAB_EIDRM 43
#define OSLAB_EINTR 4
#define OSLAB_EINVAL 22
#define OSLAB_EMSGSIZE 90
#define OSLAB_ENAMETOOLONG 36
#define OSLAB_ENOENT 2
#define OSLAB_ENOEXEC 8
#define OSLAB_ENOMEM 12
#define OSLAB_ENOSPC 28
#define OSLAB_ENOSYS 38
#define OSLAB_EOVERFLOW 75
#define OSLAB_EPERM 1

#define OSLAB_BRK_MAXIMUM 274877771776ULL
#define OSLAB_BRK_PAGE_SIZE 4096U
#define OSLAB_MINIFS_DATA_ALIGNMENT 4096U
#define OSLAB_MINIFS_DATA_OFFSET 4096U
#define OSLAB_MINIFS_ENTRY_COUNT 11U
#define OSLAB_MINIFS_ENTRY_SIZE 64U
#define OSLAB_MINIFS_ENTRY_STATE_FREE 0U
#define OSLAB_MINIFS_ENTRY_STATE_USED 1U
#define OSLAB_MINIFS_ENTRY_TABLE_OFFSET 64U
#define OSLAB_MINIFS_HEADER_SIZE 64U
#define OSLAB_MINIFS_IMAGE_SIZE 35557376U
#define OSLAB_MINIFS_NAME_BYTES 48U
#define OSLAB_MINIFS_SLOT_SIZE 102400U
#define OSLAB_MINIFS_VERSION 2U
#define OSLAB_MQ_COMPLETION_REASON_NORMAL_EXIT 1U
#define OSLAB_MQ_COMPLETION_REASON_TASK_TRAP 2U
#define OSLAB_MQ_PAYLOAD_BYTES 64U
#define OSLAB_MQ_QUEUE_GENERATION_BITS 31U
#define OSLAB_MQ_QUEUE_GENERATION_MAX 2147483647U
#define OSLAB_MQ_QUEUE_GENERATION_MIN 1U
#define OSLAB_MQ_QUEUE_SLOTS 16U
#define OSLAB_MQ_QUEUE_SLOT_BITS 32U
#define OSLAB_MQ_RECORDS_PER_QUEUE 16U
#define OSLAB_MQ_RECORD_KIND_ORDINARY 1U
#define OSLAB_MQ_RECORD_KIND_TASK_COMPLETION 2U
#define OSLAB_SPAWN_COMPLETION_REASON_NORMAL_EXIT 1U
#define OSLAB_SPAWN_COMPLETION_REASON_TASK_TRAP 2U
#define OSLAB_SPAWN_MAXIMUM_AGGREGATE_ARGUMENT_BYTES_INCLUDING_NULS 4096U
#define OSLAB_SPAWN_MAXIMUM_ARGC_INCLUDING_ARGV0 32U
#define OSLAB_SPAWN_MAXIMUM_ARGUMENT_BYTES_EXCLUDING_NUL 255U
#define OSLAB_SPAWN_MAXIMUM_INITIAL_FRAME_BYTES 8192U
#define OSLAB_SPAWN_TASK_ID_MAXIMUM 9223372036854775807ULL
#define OSLAB_SPAWN_TASK_ID_MINIMUM 1U
#define OSLAB_SPAWN_TASK_TRAP_COMPLETION_STATUS -1
#define OSLAB_SYSCALL_ARGUMENT_COUNT_MAX 6U
#define OSLAB_SYSCALL_NUMBER_REGISTER_INDEX 17U
#define OSLAB_SYSCALL_RESULT_REGISTER_INDEX 10U
#define OSLAB_USER_ARGC_MAX 32U
#define OSLAB_USER_ARG_BYTES_MAX 255U
#define OSLAB_USER_ARG_TOTAL_BYTES_MAX 4096U
#define OSLAB_USER_STACK_GUARD_SIZE 4096U
#define OSLAB_USER_STACK_SIZE 65536U
#define OSLAB_USER_STACK_TOP 274877841408ULL
#define OSLAB_MINIFS_MAGIC_INITIALIZER {0x4f, 0x53, 0x4c, 0x42, 0x46, 0x53, 0x32, 0x00}

struct oslab_timespec {
    int64_t seconds;
    int64_t nanoseconds;
};
_Static_assert(sizeof(struct oslab_timespec) == 16, "oslab_timespec size");
_Static_assert(_Alignof(struct oslab_timespec) == 8, "oslab_timespec alignment");
_Static_assert(offsetof(struct oslab_timespec, seconds) == 0, "oslab_timespec.seconds offset");
_Static_assert(offsetof(struct oslab_timespec, nanoseconds) == 8, "oslab_timespec.nanoseconds offset");

struct oslab_mq_message {
    _Alignas(8) uint32_t requested_kind;
    uint32_t payload_length;
    uint8_t payload[64];
};
_Static_assert(sizeof(struct oslab_mq_message) == 72, "oslab_mq_message size");
_Static_assert(_Alignof(struct oslab_mq_message) == 8, "oslab_mq_message alignment");
_Static_assert(offsetof(struct oslab_mq_message, requested_kind) == 0, "oslab_mq_message.requested_kind offset");
_Static_assert(offsetof(struct oslab_mq_message, payload_length) == 4, "oslab_mq_message.payload_length offset");
_Static_assert(offsetof(struct oslab_mq_message, payload) == 8, "oslab_mq_message.payload offset");

struct oslab_mq_record {
    uint32_t kind;
    uint32_t payload_length;
    uint64_t source_task_id;
    int32_t completion_status;
    uint32_t completion_reason;
    uint64_t reserved_zero;
    uint8_t payload[64];
};
_Static_assert(sizeof(struct oslab_mq_record) == 96, "oslab_mq_record size");
_Static_assert(_Alignof(struct oslab_mq_record) == 8, "oslab_mq_record alignment");
_Static_assert(offsetof(struct oslab_mq_record, kind) == 0, "oslab_mq_record.kind offset");
_Static_assert(offsetof(struct oslab_mq_record, payload_length) == 4, "oslab_mq_record.payload_length offset");
_Static_assert(offsetof(struct oslab_mq_record, source_task_id) == 8, "oslab_mq_record.source_task_id offset");
_Static_assert(offsetof(struct oslab_mq_record, completion_status) == 16, "oslab_mq_record.completion_status offset");
_Static_assert(offsetof(struct oslab_mq_record, completion_reason) == 20, "oslab_mq_record.completion_reason offset");
_Static_assert(offsetof(struct oslab_mq_record, reserved_zero) == 24, "oslab_mq_record.reserved_zero offset");
_Static_assert(offsetof(struct oslab_mq_record, payload) == 32, "oslab_mq_record.payload offset");

struct oslab_minifs_header {
    uint8_t magic[8];
    uint16_t version;
    uint16_t header_size;
    uint16_t entry_size;
    uint16_t name_bytes;
    uint32_t entry_count;
    uint32_t slot_size;
    uint64_t entry_table_offset;
    uint64_t data_offset;
    uint64_t image_size;
    uint32_t flags;
    uint32_t reserved0;
    uint64_t reserved1;
};
_Static_assert(sizeof(struct oslab_minifs_header) == 64, "oslab_minifs_header size");
_Static_assert(_Alignof(struct oslab_minifs_header) == 8, "oslab_minifs_header alignment");
_Static_assert(offsetof(struct oslab_minifs_header, magic) == 0, "oslab_minifs_header.magic offset");
_Static_assert(offsetof(struct oslab_minifs_header, version) == 8, "oslab_minifs_header.version offset");
_Static_assert(offsetof(struct oslab_minifs_header, header_size) == 10, "oslab_minifs_header.header_size offset");
_Static_assert(offsetof(struct oslab_minifs_header, entry_size) == 12, "oslab_minifs_header.entry_size offset");
_Static_assert(offsetof(struct oslab_minifs_header, name_bytes) == 14, "oslab_minifs_header.name_bytes offset");
_Static_assert(offsetof(struct oslab_minifs_header, entry_count) == 16, "oslab_minifs_header.entry_count offset");
_Static_assert(offsetof(struct oslab_minifs_header, slot_size) == 20, "oslab_minifs_header.slot_size offset");
_Static_assert(offsetof(struct oslab_minifs_header, entry_table_offset) == 24, "oslab_minifs_header.entry_table_offset offset");
_Static_assert(offsetof(struct oslab_minifs_header, data_offset) == 32, "oslab_minifs_header.data_offset offset");
_Static_assert(offsetof(struct oslab_minifs_header, image_size) == 40, "oslab_minifs_header.image_size offset");
_Static_assert(offsetof(struct oslab_minifs_header, flags) == 48, "oslab_minifs_header.flags offset");
_Static_assert(offsetof(struct oslab_minifs_header, reserved0) == 52, "oslab_minifs_header.reserved0 offset");
_Static_assert(offsetof(struct oslab_minifs_header, reserved1) == 56, "oslab_minifs_header.reserved1 offset");

struct oslab_minifs_entry {
    uint8_t state;
    uint8_t name_length;
    uint16_t reserved0;
    uint32_t file_length;
    uint8_t name[48];
    uint32_t data_offset;
    uint32_t capacity;
};
_Static_assert(offsetof(struct oslab_minifs_entry, capacity) == 60, "oslab_minifs_entry.capacity offset");
_Static_assert(sizeof(struct oslab_minifs_entry) == 64, "oslab_minifs_entry size");
_Static_assert(_Alignof(struct oslab_minifs_entry) == 4, "oslab_minifs_entry alignment");
_Static_assert(offsetof(struct oslab_minifs_entry, state) == 0, "oslab_minifs_entry.state offset");
_Static_assert(offsetof(struct oslab_minifs_entry, name_length) == 1, "oslab_minifs_entry.name_length offset");
_Static_assert(offsetof(struct oslab_minifs_entry, reserved0) == 2, "oslab_minifs_entry.reserved0 offset");
_Static_assert(offsetof(struct oslab_minifs_entry, file_length) == 4, "oslab_minifs_entry.file_length offset");
_Static_assert(offsetof(struct oslab_minifs_entry, name) == 8, "oslab_minifs_entry.name offset");
_Static_assert(offsetof(struct oslab_minifs_entry, data_offset) == 56, "oslab_minifs_entry.data_offset offset");

struct oslab_spawn_arg {
    uint64_t bytes;
    uint32_t length;
    uint32_t reserved_zero;
};
_Static_assert(sizeof(struct oslab_spawn_arg) == 16, "oslab_spawn_arg size");
_Static_assert(_Alignof(struct oslab_spawn_arg) == 8, "oslab_spawn_arg alignment");
_Static_assert(offsetof(struct oslab_spawn_arg, bytes) == 0, "oslab_spawn_arg.bytes offset");
_Static_assert(offsetof(struct oslab_spawn_arg, length) == 8, "oslab_spawn_arg.length offset");
_Static_assert(offsetof(struct oslab_spawn_arg, reserved_zero) == 12, "oslab_spawn_arg.reserved_zero offset");

#endif /* OSLAB_ABI_H */
