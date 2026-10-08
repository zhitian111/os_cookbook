/* 公开无参数U角色：只经正常MQ/write/yield/exit ABI执行与自断言。
 * 初始bootstrap消息来自真实内核队列，内容为本轮真实qid/任务ID。
 * 不请求学生打印状态、记录syscall trace或提供私有waiter结构。 */
#include "oslab/mq.h"
#include "oslab/syscall.h"
struct actor_input {
  uint64_t magic, case_index, role, bootstrap, reserved[4];
};
__attribute__((used)) volatile struct actor_input oslab_mq_actor_input = {
    UINT64_C(0x4f534c4d51494e31), 0, 0, 0, {0}};
static struct oslab_mq_message message;
static struct oslab_mq_record record;
static uint64_t boot[8], own_source;
static int failed;
static void number(int64_t value) {
  char s[24];
  unsigned n = 0;
  uint64_t v = value < 0 ? (uint64_t)(-(value + 1)) + 1 : (uint64_t)value;
  if (value < 0)
    (void)oslab_sys_write(1, "-", 1);
  do {
    s[n++] = (char)('0' + v % 10);
    v /= 10;
  } while (v);
  while (n)
    (void)oslab_sys_write(1, &s[--n], 1);
}
static void text(const char *s) {
  unsigned n = 0;
  while (s[n])
    ++n;
  (void)oslab_sys_write(1, s, n);
}
static void expect(int condition, unsigned step) {
  if (!condition && !failed) {
    failed = (int)step;
    text("[MQ U] 断言失败 步骤=");
    number(step);
    text("\n");
  }
}
static void trace(unsigned op, uint64_t q, int64_t result) {
  text("[MQ U] 操作=");
  number(op);
  text(" 队列=");
  number((int64_t)q);
  text(" 实际返回=");
  number(result);
  text("\n");
}
static int64_t send_kind(uint64_t q, uint32_t kind, uint8_t tag) {
  message = (struct oslab_mq_message){0};
  message.requested_kind = kind;
  message.payload_length = kind ? 0 : 1;
  message.payload[0] = tag;
  int64_t r = oslab_sys_mq_send(q, &message);
  trace(2, q, r);
  return r;
}
static int64_t send(uint64_t q, uint8_t tag) { return send_kind(q, 0, tag); }
static int64_t receive(uint64_t q) {
  for (unsigned i = 0; i < sizeof record; ++i)
    ((unsigned char *)&record)[i] = 0x5a;
  int64_t r = oslab_sys_mq_recv(q, &record);
  trace(3, q, r);
  return r;
}
static int ordinary(uint64_t source, int tag) {
  int ok = record.kind == 1 && record.payload_length == 1 &&
           record.source_task_id == source && record.completion_status == 0 &&
           record.completion_reason == 0 && record.reserved_zero == 0 &&
           record.payload[0] == tag;
  for (unsigned i = 1; i < 64; ++i)
    ok = ok && record.payload[i] == 0;
  return ok;
}
static int unchanged(void) {
  for (unsigned i = 0; i < sizeof record; ++i)
    if (((unsigned char *)&record)[i] != 0x5a)
      return 0;
  return 1;
}
static void yield_now(void) { (void)oslab_sys_yield(); }
static void initialize(void) {
  expect(receive(oslab_mq_actor_input.bootstrap) == 0, 1);
  expect(record.kind == 1 && record.payload_length == 64 &&
             record.source_task_id == 0 && record.completion_status == 0 &&
             record.completion_reason == 0 && record.reserved_zero == 0,
         2);
  for (unsigned i = 0; i < 8; ++i) {
    boot[i] = 0;
    for (unsigned j = 0; j < 8; ++j)
      boot[i] |= (uint64_t)record.payload[i * 8 + j] << (j * 8);
  }
  own_source = oslab_mq_actor_input.role == 0
                   ? boot[3]
                   : boot[3 + oslab_mq_actor_input.role];
}
static void ack(uint8_t tag) { expect(send(boot[2], tag) == 0, 3); }
static void gate(void) {
  expect(receive(boot[1]) == 0, 4);
  expect(ordinary(boot[3], record.payload[0]), 5);
}
/* 等待者先用普通IPC通知owner，随后立即recv，中间不插UART日志或yield。
 * owner收到全部通知后主动yield，让实际recv进入；CPU观察还必须独立证明未返回。
 */
static void announce_wait(void) {
  message = (struct oslab_mq_message){0};
  message.payload_length = 1;
  message.payload[0] = (uint8_t)oslab_mq_actor_input.role;
  expect(oslab_sys_mq_send(boot[2], &message) == 0, 6);
}
static void complete_record(uint64_t child) {
  expect(record.kind == 2 && record.payload_length == 0 &&
             record.source_task_id == child && record.completion_status == 23 &&
             record.completion_reason == 1 && record.reserved_zero == 0,
         70);
  for (unsigned i = 0; i < 64; ++i)
    expect(record.payload[i] == 0, 71);
}
static int64_t bad_receive(uint64_t q) {
  int64_t r =
      oslab_sys_mq_recv(q, (struct oslab_mq_record *)(uintptr_t)0);
  trace(3, q, r);
  return r;
}
static void owner(unsigned c) {
  uint64_t q = boot[0];
  if (c == 1) {
    uint64_t sources[3] = {0};
    for (unsigned i = 0; i < 3; ++i) {
      expect(send(boot[1], (uint8_t)(65 + i)) == 0, 10);
      expect(receive(boot[2]) == 0, 11);
      sources[i] = record.source_task_id;
      expect((sources[i] == boot[4] || sources[i] == boot[5] ||
              sources[i] == boot[6]) &&
                 ordinary(sources[i], 65 + i),
             11);
      for (unsigned j = 0; j < i; ++j)
        expect(sources[i] != sources[j], 13);
    }
    for (unsigned i = 0; i < 3; ++i)
      expect(receive(q) == 0 && ordinary(sources[i], 65 + i), 12);
  }
  if (c == 2) {
    expect(receive(boot[2]) == 0 && ordinary(boot[4], 1), 20);
    for (unsigned i = 0; i < 16; ++i)
      expect(receive(q) == 0 && ordinary(boot[4], (int)i), 21);
    expect(send(boot[1], 2) == 0, 22);
    expect(receive(boot[2]) == 0 && ordinary(boot[4], 2), 23);
    expect(receive(q) == 0 && ordinary(boot[4], 16), 24);
  }
  if (c == 3) {
    for (unsigned i = 0; i < 2; ++i)
      expect(receive(boot[2]) == 0, 29);
    yield_now();
    expect(send(boot[1], 1) == 0, 29);
    unsigned sources = 0, tags = 0;
    for (unsigned i = 0; i < 2; ++i) {
      expect(receive(boot[2]) == 0, 30);
      expect(record.source_task_id == boot[4] ||
                 record.source_task_id == boot[5],
             31);
      expect(record.payload[0] == 65 || record.payload[0] == 66, 32);
      expect(ordinary(record.source_task_id, record.payload[0]), 33);
      sources |= record.source_task_id == boot[4] ? 1 : 2;
      tags |= record.payload[0] == 65 ? 1 : 2;
    }
    expect(sources == 3 && tags == 3, 34);
  }
  if (c == 4) {
    expect(receive(boot[2]) == 0 && ordinary(boot[4], 1), 40);
    expect(send(boot[1], 1) == 0, 41);
    expect(send(boot[1], 1) == 0, 41);
    expect(receive(boot[2]) == 0 && ordinary(boot[5], 2), 42);
  }
  if (c == 5) {
    for (unsigned i = 0; i < 2; ++i)
      expect(receive(boot[2]) == 0, 49);
    yield_now();
    expect(oslab_sys_mq_destroy(q) == 0, 50);
    expect(send(boot[1], 1) == 0, 51);
    for (unsigned i = 0; i < 3; ++i)
      expect(receive(boot[2]) == 0, 52);
  }
  if (c == 6) {
    expect(receive(boot[2]) == 0 && ordinary(boot[4], 1), 149);
    yield_now();
    message = (struct oslab_mq_message){0};
    message.payload_length = 1;
    message.payload[0] = 1;
    expect(oslab_sys_mq_send(boot[1], &message) == 0, 149);
    oslab_sys_exit(failed);
  }
  if (c == 7) {
    uint64_t other = (uint64_t)oslab_sys_mq_create();
    expect(other > 0 && other < (UINT64_C(1) << 63), 60);
    expect(send_kind(other, 2, 0) == -OSLAB_EINVAL, 61);
    expect(oslab_sys_mq_destroy(other) == 0, 62);
    expect(send(q, 65) == -OSLAB_EBUSY, 63);
    expect(receive(boot[2]) == 0 && ordinary(boot[4], 1), 64);
    expect(bad_receive(q) == -OSLAB_EFAULT, 65);
    expect(send(q, 65) == -OSLAB_EBUSY, 66);
    expect(send(boot[1], 1) == 0, 67);
    yield_now();
    expect(bad_receive(q) == -OSLAB_EFAULT, 68);
    expect(send(q, 65) == -OSLAB_EBUSY, 69);
    expect(receive(q) == 0, 70);
    complete_record(boot[4]);
    expect(send(q, 65) == 0, 72);
    expect(receive(q) == 0 && ordinary(own_source, 65), 73);
  }
  if (c == 8) {
    expect(receive(boot[2]) == 0 && ordinary(boot[4], 1), 80);
    expect(oslab_sys_mq_destroy(q) == 0, 81);
    uint64_t newer = (uint64_t)oslab_sys_mq_create();
    expect((uint32_t)newer == (uint32_t)q && (newer >> 32) == (q >> 32) + 1,
           82);
    expect(send(boot[1], 1) == 0, 83);
    yield_now();
    expect(receive(q) == -OSLAB_EIDRM && unchanged(), 84);
    for (unsigned i = 0; i < 16; ++i)
      expect(send(newer, (uint8_t)i) == 0, 85);
    expect(send(newer, 16) == -OSLAB_EAGAIN, 86);
    for (unsigned i = 0; i < 16; ++i)
      expect(receive(newer) == 0 && ordinary(own_source, (int)i), 87);
    expect(oslab_sys_mq_destroy(newer) == 0, 88);
  }
}
static void peer(unsigned c, unsigned role) {
  uint64_t q = boot[0];
  if (c == 1) {
    gate();
    uint8_t tag = record.payload[0];
    expect(send(q, tag) == 0, 100);
    ack(tag);
  }
  if (c == 2) {
    for (unsigned i = 0; i < 16; ++i)
      expect(send(q, (uint8_t)i) == 0, 110);
    expect(send(q, 16) == -OSLAB_EAGAIN, 111);
    ack(1);
    gate();
    expect(send(q, 16) == 0, 112);
    ack(2);
  }
  if (c == 3) {
    if (role == 3) {
      gate();
      expect(send(q, 65) == 0, 120);
      expect(send(q, 66) == 0, 121);
    } else {
      announce_wait();
      expect(receive(q) == 0, 122);
      expect(ordinary(boot[6], record.payload[0]) &&
                 (record.payload[0] == 65 || record.payload[0] == 66),
             123);
      ack(record.payload[0]);
    }
  }
  if (c == 4) {
    if (role == 1) {
      /* 空指针没有算术溢出，应报EFAULT；最高地址加72字节则报EOVERFLOW。 */
      expect(oslab_sys_mq_send(q, (const struct oslab_mq_message *)0) ==
                 -OSLAB_EFAULT, 136);
      expect(oslab_sys_mq_send(
                 q, (const struct oslab_mq_message *)(uintptr_t)UINT64_MAX) ==
                 -OSLAB_EOVERFLOW,
             130);
      expect(send(q, 65) == 0, 131);
      ack(1);
      gate();
      expect(send(q, 66) == 0, 132);
    } else {
      gate();
      /* 两次拒绝都不得消费队首；后续仍应按65、66顺序收到两条消息。 */
      expect(oslab_sys_mq_recv(q, (struct oslab_mq_record *)(uintptr_t)UINT64_MAX)
                 == -OSLAB_EOVERFLOW, 137);
      expect(bad_receive(q) == -OSLAB_EFAULT, 133);
      expect(receive(q) == 0 && ordinary(boot[4], 65), 134);
      expect(receive(q) == 0 && ordinary(boot[4], 66), 135);
      ack(2);
    }
  }
  if (c == 5) {
    if (role == 3) {
      gate();
      expect(send(q, 65) == -OSLAB_EIDRM, 140);
      ack(3);
    } else {
      announce_wait();
      expect(receive(q) == -OSLAB_EIDRM && unchanged(), 141);
      ack((uint8_t)role);
    }
  }
  if (c == 6) {
    if (role == 1) {
      announce_wait();
      expect(receive(q) == -OSLAB_EIDRM && unchanged(), 150);
    } else {
      gate();
      yield_now();
      expect(send(q, 65) == -OSLAB_EIDRM, 151);
      uint64_t newer = (uint64_t)oslab_sys_mq_create();
      expect(newer > 0 && newer < (UINT64_C(1) << 63), 152);
      expect(send(newer, 65) == 0, 153);
      expect(receive(newer) == 0 && ordinary(own_source, 65), 154);
      expect(oslab_sys_mq_destroy(newer) == 0, 155);
    }
  }
  if (c == 7 || c == 8) {
    ack(1);
    gate();
    oslab_sys_exit(failed ? failed : 23);
  }
}
__attribute__((noreturn)) void oslab_user_main(uint64_t argc, char **argv) {
  (void)argc;
  (void)argv;
  expect(oslab_mq_actor_input.magic == UINT64_C(0x4f534c4d51494e31), 90);
  initialize();
  unsigned c = (unsigned)oslab_mq_actor_input.case_index,
           role = (unsigned)oslab_mq_actor_input.role;
  text("[MQ U] 开始用例=");
  number(c);
  text(" 角色=");
  number(role);
  text("\n");
  if (role == 0)
    owner(c);
  else
    peer(c, role);
  oslab_sys_exit(failed);
}
