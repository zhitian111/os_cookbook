#![no_std]
#![no_main]
use oslab_app::{abi, argv_bytes, mq, spawn, spawn_argument};
#[path = "../../../../common/result.rs"]
mod result;
use result::fact;
fn mark(s: &str) -> i64 {
    unsafe { oslab_app::basic::oslab_rust_sys_write(1, s.as_ptr(), s.len() as u64) }
}
fn app_main(argc: usize, argv: *const *const u8) -> i32 {
    result::begin();
    fact(argc as i64);
    fact(
        (argc == 1 && unsafe { argv_bytes(argc, argv, 0).is_some() && (*argv.add(1)).is_null() })
            as i64,
    );
    let q = mq::oslab_rust_sys_mq_create();
    fact(q);
    if q <= 0 {
        return 1;
    }
    let q = q as u64;
    fact(unsafe { oslab_app::basic::oslab_rust_sys_write(3, b"x".as_ptr(), 1) });
    fact(spawn(b"app-abi-not-installed", &[], q));
    let args = [
        spawn_argument(b"alpha").unwrap(),
        spawn_argument(b"two words").unwrap(),
    ];
    fact(unsafe {
        oslab_app::oslab_rust_sys_spawn(b"app-abi-rust-child".as_ptr(), 18, args.as_ptr(), 0, q)
    });
    fact(oslab_app::file_read(
        b"app-abi-not-installed",
        &mut [0u8; 1],
    ));
    let wait = "[实验十/Rust] 父任务准备启动子任务并等待完成。\n";
    fact((mark(wait) == wait.len() as i64) as i64);
    let child = spawn(b"app-abi-rust-child", &args, q);
    fact(child);
    if child <= 0 {
        return 2;
    }
    let mut rec = abi::oslab_mq_record {
        kind: 0,
        payload_length: 0,
        source_task_id: 0,
        completion_status: 0,
        completion_reason: 0,
        reserved_zero: 0,
        payload: [0; 64],
    };
    fact(mq::mq_recv(q, &mut rec));
    fact(rec.kind as i64);
    fact((rec.source_task_id == child as u64) as i64);
    fact(rec.completion_status as i64);
    fact(rec.completion_reason as i64);
    fact(rec.payload_length as i64);
    fact(rec.reserved_zero as i64);
    fact(rec.payload.iter().all(|b| *b == 0) as i64);
    fact(mq::oslab_rust_sys_mq_destroy(q));
    let done = "[实验十/Rust] 父任务收到完成记录，正常退出。\n";
    fact((mark(done) == done.len() as i64) as i64);
    result::complete();
    0
}
oslab_app::rust_app_entry!(app_main);
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! {
    unsafe { oslab_app::basic::oslab_rust_sys_exit(99) }
}
