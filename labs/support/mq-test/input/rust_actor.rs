// 公开Rust无参数U角色。全部操作经真实Rust MQ/syscall封装，队列和调度在学生内核。
// 自断言完整96字节record；bootstrap只是正常内核IPC数据，不是学生评分协议。
#![no_std]
use oslab_abi::{oslab_mq_message as Message, oslab_mq_record as Record};
#[repr(C)]
pub struct Input {
    magic: u64,
    case_index: u64,
    role: u64,
    bootstrap: u64,
    reserved: [u64; 4],
}
#[unsafe(no_mangle)]
pub static mut oslab_mq_actor_input: Input = Input {
    magic: 0x4f534c4d51494e31,
    case_index: 0,
    role: 0,
    bootstrap: 0,
    reserved: [0; 4],
};
unsafe extern "C" {
    fn oslab_rust_sys_mq_create() -> i64;
    fn oslab_rust_sys_mq_send(q: u64, p: *const Message) -> i64;
    fn oslab_rust_sys_mq_recv(q: u64, p: *mut Record) -> i64;
    fn oslab_rust_sys_mq_destroy(q: u64) -> i64;
    fn oslab_rust_sys_yield() -> i64;
    fn oslab_rust_sys_write(fd: i32, p: *const u8, n: u64) -> i64;
    fn oslab_rust_sys_exit(status: i32) -> !;
}
fn text(s: &str) {
    unsafe {
        let _ = oslab_rust_sys_write(1, s.as_ptr(), s.len() as u64);
    }
}
fn number(value: i64) {
    let mut buffer = [0u8; 24];
    let mut n = 0usize;
    let mut v = value.unsigned_abs();
    if value < 0 {
        text("-");
    }
    loop {
        unsafe {
            buffer.as_mut_ptr().add(n).write(b'0' + (v % 10) as u8);
        }
        n += 1;
        v /= 10;
        if v == 0 {
            break;
        }
    }
    while n > 0 {
        n -= 1;
        unsafe {
            let _ = oslab_rust_sys_write(1, buffer.as_ptr().add(n), 1);
        }
    }
}
fn trace(op: i64, q: u64, result: i64) {
    text("[MQ Rust U] 操作=");
    number(op);
    text(" 队列=");
    number(q as i64);
    text(" 实际返回=");
    number(result);
    text("\n");
}
fn yield_now() {
    unsafe {
        let _ = oslab_rust_sys_yield();
    }
}
struct Context {
    boot: [u64; 8],
    record: Record,
    failed: i32,
    source: u64,
}
impl Context {
    fn b(&self, i: usize) -> u64 {
        unsafe { self.boot.as_ptr().add(i).read() }
    }
    fn expect(&mut self, ok: bool, step: i32) {
        if !ok && self.failed == 0 {
            self.failed = step;
            text("[MQ Rust U] 断言失败 步骤=");
            number(step as i64);
            text("\n");
        }
    }
    fn send_kind(&mut self, q: u64, kind: u32, tag: u8) -> i64 {
        let mut m = Message {
            requested_kind: kind,
            payload_length: if kind == 0 { 1 } else { 0 },
            payload: [0; 64],
        };
        m.payload[0] = tag;
        let r = unsafe { oslab_rust_sys_mq_send(q, &m) };
        trace(2, q, r);
        r
    }
    fn send(&mut self, q: u64, tag: u8) -> i64 {
        self.send_kind(q, 0, tag)
    }
    fn recv(&mut self, q: u64) -> i64 {
        unsafe {
            core::ptr::write_bytes((&raw mut self.record).cast::<u8>(), 0x5a, 96);
        }
        let r = unsafe { oslab_rust_sys_mq_recv(q, &raw mut self.record) };
        trace(3, q, r);
        r
    }
    fn ordinary(&self, source: u64, tag: u8) -> bool {
        let r = &self.record;
        r.kind == 1
            && r.payload_length == 1
            && r.source_task_id == source
            && r.completion_status == 0
            && r.completion_reason == 0
            && r.reserved_zero == 0
            && r.payload[0] == tag
            && r.payload[1..].iter().all(|x| *x == 0)
    }
    fn unchanged(&self) -> bool {
        unsafe { core::slice::from_raw_parts((&raw const self.record).cast::<u8>(), 96) }
            .iter()
            .all(|x| *x == 0x5a)
    }
    fn ack(&mut self, tag: u8) {
        let r = self.send(self.b(2), tag);
        self.expect(r == 0, 3);
    }
    fn gate(&mut self) {
        let r = self.recv(self.b(1));
        self.expect(r == 0, 4);
        self.expect(self.ordinary(self.b(3), self.record.payload[0]), 5);
    }
    fn announce_wait(&mut self, role: u8) {
        let mut message = Message {
            requested_kind: 0,
            payload_length: 1,
            payload: [0; 64],
        };
        message.payload[0] = role;
        self.expect(
            unsafe { oslab_rust_sys_mq_send(self.b(2), &message) } == 0,
            6,
        );
    }
    fn bad_recv(&mut self, q: u64) -> i64 {
        let r = unsafe { oslab_rust_sys_mq_recv(q, core::ptr::null_mut()) };
        trace(3, q, r);
        r
    }
    fn receive_expected(&mut self, q: u64, source: u64, tag: u8, step: i32) {
        let r = self.recv(q);
        self.expect(r == 0 && self.ordinary(source, tag), step);
    }
    fn send_expected(&mut self, q: u64, tag: u8, expected: i64, step: i32) {
        let r = self.send(q, tag);
        self.expect(r == expected, step);
    }
    fn owner(&mut self, c: u64) {
        let q = self.b(0);
        match c {
            1 => {
                let mut sources = [0u64; 3];
                for i in 0..3 {
                    self.send_expected(self.b(1), 65 + i as u8, 0, 10);
                    let r = self.recv(self.b(2));
                    self.expect(r == 0, 11);
                    let source = self.record.source_task_id;
                    unsafe {
                        sources.as_mut_ptr().add(i).write(source);
                    }
                    self.expect(
                        (source == self.b(4) || source == self.b(5) || source == self.b(6))
                            && self.ordinary(source, 65 + i as u8),
                        11,
                    );
                    for j in 0..i {
                        self.expect(source != unsafe { sources.as_ptr().add(j).read() }, 13);
                    }
                }
                for i in 0..3 {
                    self.receive_expected(
                        q,
                        unsafe { sources.as_ptr().add(i).read() },
                        65 + i as u8,
                        12,
                    );
                }
            }
            2 => {
                self.receive_expected(self.b(2), self.b(4), 1, 20);
                for i in 0..16 {
                    self.receive_expected(q, self.b(4), i, 21);
                }
                self.send_expected(self.b(1), 2, 0, 22);
                self.receive_expected(self.b(2), self.b(4), 2, 23);
                self.receive_expected(q, self.b(4), 16, 24);
            }
            3 => {
                for _ in 0..2 {
                    let r = self.recv(self.b(2));
                    self.expect(r == 0, 29);
                }
                yield_now();
                self.send_expected(self.b(1), 1, 0, 29);
                let (mut sources, mut tags) = (0, 0);
                for _ in 0..2 {
                    let r = self.recv(self.b(2));
                    self.expect(r == 0, 30);
                    self.expect(
                        self.record.source_task_id == self.b(4)
                            || self.record.source_task_id == self.b(5),
                        31,
                    );
                    self.expect(
                        self.record.payload[0] == 65 || self.record.payload[0] == 66,
                        32,
                    );
                    self.expect(
                        self.ordinary(self.record.source_task_id, self.record.payload[0]),
                        33,
                    );
                    sources |= if self.record.source_task_id == self.b(4) {
                        1
                    } else {
                        2
                    };
                    tags |= if self.record.payload[0] == 65 { 1 } else { 2 };
                }
                self.expect(sources == 3 && tags == 3, 34);
            }
            4 => {
                self.receive_expected(self.b(2), self.b(4), 1, 40);
                self.send_expected(self.b(1), 1, 0, 41);
                self.send_expected(self.b(1), 1, 0, 41);
                self.receive_expected(self.b(2), self.b(5), 2, 42);
            }
            5 => {
                for _ in 0..2 {
                    let r = self.recv(self.b(2));
                    self.expect(r == 0, 49);
                }
                yield_now();
                self.expect(unsafe { oslab_rust_sys_mq_destroy(q) } == 0, 50);
                self.send_expected(self.b(1), 1, 0, 51);
                for _ in 0..3 {
                    let r = self.recv(self.b(2));
                    self.expect(r == 0, 52);
                }
            }
            6 => {
                self.receive_expected(self.b(2), self.b(4), 1, 149);
                yield_now();
                let mut message = Message {
                    requested_kind: 0,
                    payload_length: 1,
                    payload: [0; 64],
                };
                message.payload[0] = 1;
                self.expect(
                    unsafe { oslab_rust_sys_mq_send(self.b(1), &message) } == 0,
                    149,
                );
                unsafe {
                    oslab_rust_sys_exit(self.failed);
                }
            }
            7 => {
                let other = unsafe { oslab_rust_sys_mq_create() } as u64;
                self.expect(other > 0 && other < 1 << 63, 60);
                let r = self.send_kind(other, 2, 0);
                self.expect(r == -22, 61);
                self.expect(unsafe { oslab_rust_sys_mq_destroy(other) } == 0, 62);
                self.send_expected(q, 65, -16, 63);
                self.receive_expected(self.b(2), self.b(4), 1, 64);
                let r = self.bad_recv(q);
                self.expect(r == -14, 65);
                self.send_expected(q, 65, -16, 66);
                self.send_expected(self.b(1), 1, 0, 67);
                yield_now();
                let r = self.bad_recv(q);
                self.expect(r == -14, 68);
                self.send_expected(q, 65, -16, 69);
                let r = self.recv(q);
                self.expect(r == 0, 70);
                let record = &self.record;
                let ok = record.kind == 2
                    && record.payload_length == 0
                    && record.source_task_id == self.b(4)
                    && record.completion_status == 23
                    && record.completion_reason == 1
                    && record.reserved_zero == 0
                    && record.payload.iter().all(|x| *x == 0);
                self.expect(ok, 71);
                self.send_expected(q, 65, 0, 72);
                self.receive_expected(q, self.source, 65, 73);
            }
            8 => {
                self.receive_expected(self.b(2), self.b(4), 1, 80);
                self.expect(unsafe { oslab_rust_sys_mq_destroy(q) } == 0, 81);
                let newer = unsafe { oslab_rust_sys_mq_create() } as u64;
                self.expect(
                    newer as u32 == q as u32 && (newer >> 32) == (q >> 32) + 1,
                    82,
                );
                self.send_expected(self.b(1), 1, 0, 83);
                yield_now();
                let r = self.recv(q);
                self.expect(r == -43 && self.unchanged(), 84);
                for i in 0..16 {
                    self.send_expected(newer, i, 0, 85);
                }
                self.send_expected(newer, 16, -11, 86);
                for i in 0..16 {
                    self.receive_expected(newer, self.source, i, 87);
                }
                self.expect(unsafe { oslab_rust_sys_mq_destroy(newer) } == 0, 88);
            }
            _ => self.expect(false, 91),
        }
    }
    fn peer(&mut self, c: u64, role: u64) {
        let q = self.b(0);
        match c {
            1 => {
                self.gate();
                let tag = self.record.payload[0];
                self.send_expected(q, tag, 0, 100);
                self.ack(tag);
            }
            2 => {
                for i in 0..16 {
                    self.send_expected(q, i, 0, 110);
                }
                self.send_expected(q, 16, -11, 111);
                self.ack(1);
                self.gate();
                self.send_expected(q, 16, 0, 112);
                self.ack(2);
            }
            3 => {
                if role == 3 {
                    self.gate();
                    self.send_expected(q, 65, 0, 120);
                    self.send_expected(q, 66, 0, 121);
                } else {
                    self.announce_wait(role as u8);
                    let r = self.recv(q);
                    self.expect(r == 0, 122);
                    let tag = self.record.payload[0];
                    self.expect(
                        self.ordinary(self.b(6), tag) && (tag == 65 || tag == 66),
                        123,
                    );
                    self.ack(tag);
                }
            }
            4 => {
                if role == 1 {
                    // 空指针与地址加长度溢出分别检查，二者都不能入队。
                    self.expect(
                        unsafe { oslab_rust_sys_mq_send(q, core::ptr::null()) } == -14,
                        136,
                    );
                    self.expect(
                        unsafe { oslab_rust_sys_mq_send(q, u64::MAX as *const Message) } == -75,
                        130,
                    );
                    self.send_expected(q, 65, 0, 131);
                    self.ack(1);
                    self.gate();
                    self.send_expected(q, 66, 0, 132);
                } else {
                    self.gate();
                    // 两次拒绝均不消费，后续完整接收仍须保留FIFO顺序。
                    self.expect(
                        unsafe { oslab_rust_sys_mq_recv(q, u64::MAX as *mut Record) } == -75,
                        137,
                    );
                    let r = self.bad_recv(q);
                    self.expect(r == -14, 133);
                    self.receive_expected(q, self.b(4), 65, 134);
                    self.receive_expected(q, self.b(4), 66, 135);
                    self.ack(2);
                }
            }
            5 => {
                if role == 3 {
                    self.gate();
                    self.send_expected(q, 65, -43, 140);
                    self.ack(3);
                } else {
                    self.announce_wait(role as u8);
                    let r = self.recv(q);
                    self.expect(r == -43 && self.unchanged(), 141);
                    self.ack(role as u8);
                }
            }
            6 => {
                if role == 1 {
                    self.announce_wait(role as u8);
                    let r = self.recv(q);
                    self.expect(r == -43 && self.unchanged(), 150);
                } else {
                    self.gate();
                    yield_now();
                    self.send_expected(q, 65, -43, 151);
                    let newer = unsafe { oslab_rust_sys_mq_create() } as u64;
                    self.expect(newer > 0 && newer < 1 << 63, 152);
                    self.send_expected(newer, 65, 0, 153);
                    self.receive_expected(newer, self.source, 65, 154);
                    self.expect(unsafe { oslab_rust_sys_mq_destroy(newer) } == 0, 155);
                }
            }
            7 | 8 => {
                self.ack(1);
                self.gate();
                unsafe {
                    oslab_rust_sys_exit(if self.failed == 0 { 23 } else { self.failed });
                }
            }
            _ => self.expect(false, 92),
        }
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn oslab_user_main(_argc: u64, _argv: *const *const u8) -> ! {
    let input = unsafe { core::ptr::read_volatile(&raw const oslab_mq_actor_input) };
    let mut ctx = Context {
        boot: [0; 8],
        record: Record {
            kind: 0,
            payload_length: 0,
            source_task_id: 0,
            completion_status: 0,
            completion_reason: 0,
            reserved_zero: 0,
            payload: [0; 64],
        },
        failed: 0,
        source: 0,
    };
    ctx.expect(input.magic == 0x4f534c4d51494e31 && input.role <= 3, 90);
    let r = ctx.recv(input.bootstrap);
    ctx.expect(r == 0, 1);
    let record = &ctx.record;
    ctx.expect(
        record.kind == 1
            && record.payload_length == 64
            && record.source_task_id == 0
            && record.completion_status == 0
            && record.completion_reason == 0
            && record.reserved_zero == 0,
        2,
    );
    for i in 0..8 {
        let mut value = 0;
        for j in 0..8 {
            value |=
                (unsafe { ctx.record.payload.as_ptr().add(i * 8 + j).read() } as u64) << (j * 8);
        }
        unsafe {
            ctx.boot.as_mut_ptr().add(i).write(value);
        }
    }
    ctx.source = ctx.b(3 + input.role as usize);
    text("[MQ Rust U] 开始用例=");
    number(input.case_index as i64);
    text(" 角色=");
    number(input.role as i64);
    text("\n");
    if input.role == 0 {
        ctx.owner(input.case_index);
    } else {
        ctx.peer(input.case_index, input.role);
    }
    unsafe { oslab_rust_sys_exit(ctx.failed) }
}
