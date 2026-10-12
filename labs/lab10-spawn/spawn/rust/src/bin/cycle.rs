#![no_std]
#![no_main]
use oslab_app::{abi, argv_bytes, mq, spawn, spawn_argument};
#[path = "../../../../common/result.rs"]
mod result;
use result::fact;
#[used]
static mut DATA_ANCHOR: u64 = 1;
fn log_step(s: &str) {
    unsafe {
        let _ = oslab_app::basic::oslab_rust_sys_write(1, s.as_ptr(), s.len() as u64);
    }
}
fn launch(q: u64) -> i64 {
    spawn(
        b"spawn-rust-child",
        &[
            spawn_argument(b"alpha").unwrap(),
            spawn_argument(b"two words").unwrap(),
            spawn_argument(b"").unwrap(),
        ],
        q,
    )
}
fn record() -> abi::oslab_mq_record {
    abi::oslab_mq_record {
        kind: 0,
        payload_length: 0,
        source_task_id: 0,
        completion_status: 0,
        completion_reason: 0,
        reserved_zero: 0,
        payload: [0; 64],
    }
}
fn ordinary(q: u64, msg: &abi::oslab_mq_message) -> bool {
    let mut rec = record();
    let sent = mq::mq_send(q, msg);
    fact(sent);
    // 发送失败时队列可能仍为空；立即返回，让S态驱动读取这次实际错误。
    if sent != 0 {
        log_step("[实验十/Rust] 普通哨兵发送失败，结束用户步骤并返回实际检查结果。\n");
        return false;
    }
    fact(mq::mq_recv(q, &mut rec));
    fact((rec.kind == 1 && rec.payload_length == 1 && rec.payload[0] == b'n') as i64);
    true
}
fn completion(q: u64, child: u64) {
    let mut rec = record();
    fact(mq::mq_recv(q, &mut rec));
    fact(rec.kind as i64);
    fact((rec.source_task_id == child) as i64);
    fact(rec.completion_status as i64);
    fact(rec.completion_reason as i64);
    fact(rec.payload_length as i64);
    fact(rec.reserved_zero as i64);
    fact(rec.payload.iter().all(|v| *v == 0) as i64);
}
fn app_main(argc: usize, argv: *const *const u8) -> i32 {
    result::begin();
    fact(argc as i64);
    fact(
        (argc == 2
            && !argv.is_null()
            && unsafe {
                core::ptr::addr_of!(DATA_ANCHOR).read_volatile() == 1
                    && !(*argv).is_null()
                    && !(*argv.add(1)).is_null()
                    && (*argv.add(2)).is_null()
            }) as i64,
    );
    let Some(text) = (unsafe { argv_bytes(argc, argv, 1) }) else {
        return 1;
    };
    if text.len() != 1 || !(b'0'..=b'5').contains(&text[0]) {
        return 2;
    }
    let which = text[0] - b'0';
    log_step("[实验十/Rust] 创建两条普通队列，开始当前测试用例的前台启动操作。\n");
    let q = mq::oslab_rust_sys_mq_create();
    let spare = mq::oslab_rust_sys_mq_create();
    fact(q);
    fact(spare);
    fact((q != spare) as i64);
    if q <= 0 || spare <= 0 {
        return 3;
    }
    let q = q as u64;
    let spare = spare as u64;
    let mut msg = abi::oslab_mq_message {
        requested_kind: 0,
        payload_length: 1,
        payload: [0; 64],
    };
    msg.payload[0] = b'n';
    if which == 2 {
        log_step("[实验十/Rust] 非空队列应拒绝启动，并保留原来的普通消息。\n");
        fact(mq::mq_send(q, &msg));
        fact(launch(q));
        let mut rec = record();
        fact(mq::mq_recv(q, &mut rec));
        fact((rec.kind == 1 && rec.payload_length == 1 && rec.payload[0] == b'n') as i64);
    }
    let child = if which == 1 {
        log_step("[实验十/Rust] 子任务尝试使用父任务拥有的备用队列，应返回EPERM。\n");
        let mut text = [0u8; 20];
        let mut n = spare;
        let mut start = 20;
        loop {
            start -= 1;
            text[start] = b'0' + (n % 10) as u8;
            n /= 10;
            if n == 0 {
                break;
            }
        }
        spawn(
            b"spawn-rust-owner",
            &[spawn_argument(&text[start..]).unwrap()],
            q,
        )
    } else {
        launch(q)
    };
    fact(child);
    if child <= 0 {
        return 4;
    }
    if which == 3 || which == 5 {
        log_step("[实验十/Rust] 前台关联存在时，同队列和另一空队列都不能再启动子任务。\n");
        fact(launch(q));
        fact(launch(spare));
    }
    if which == 4 || which == 5 {
        log_step("[实验十/Rust] 完成槽已预约，普通发送必须返回EBUSY。\n");
        fact(mq::mq_send(q, &msg));
    }
    log_step("[实验十/Rust] 等待子任务退出，逐字段检查96字节完成记录，再发送哨兵确认恰好一次。\n");
    completion(q, child as u64);
    if !ordinary(q, &msg) {
        return 6;
    }
    if which == 1 && !ordinary(spare, &msg) {
        return 6;
    }
    if which == 5 {
        log_step("[实验十/Rust] 复用同一队列再启动，必须得到另一任务ID及新的完成记录。\n");
        let next = launch(q);
        fact(next);
        fact((next != child) as i64);
        if next <= 0 {
            return 5;
        }
        completion(q, next as u64);
        if !ordinary(q, &msg) {
            return 6;
        }
    }
    fact(mq::oslab_rust_sys_mq_destroy(spare));
    fact(mq::oslab_rust_sys_mq_destroy(q));
    log_step("[实验十/Rust] 本测试用例的用户步骤结束；返回S后核对实测值与资源回收。\n");
    result::complete();
    0
}
oslab_app::rust_app_entry!(app_main);
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! {
    unsafe { oslab_app::basic::oslab_rust_sys_exit(99) }
}
