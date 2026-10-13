// Rust用户变体使用真正的用户库spawn/MQ，不通过S接口替代用户系统调用。
#![no_std]
#![no_main]
mod result;
use result::{get, pause, put, receive};
// 删除后的owner先停在phase3。命令5让本任务调用read，命令6确认S端
// 已观察到返回结果，再恢复原有的DATA哨兵流程；不用内核私有输入字段。
fn pause_after_completion() {
    put(0, 3);
    while get(1) != 3 {
        if get(1) == 255 {
            unsafe { oslab_app::basic::oslab_rust_sys_exit(120) }
        }
        if get(1) == 5 {
            let mut byte = 0xa5;
            put(32, (-99i64) as u64);
            put(33, u64::from(byte));
            put(0, 7);
            let returned = unsafe { oslab_app::basic::oslab_rust_sys_read(0, &mut byte, 1) };
            put(32, returned as u64);
            put(33, u64::from(byte));
            pause(8, 6);
            put(0, 3);
        }
        unsafe { oslab_app::basic::oslab_rust_sys_yield(); }
    }
    put(1, 0);
}
fn owner(argc: usize, argv: *const *const u8) -> i32 {
    let Some(mode) = (unsafe { oslab_app::argv_bytes(argc, argv, 1) })
        .and_then(|x| x.first())
        .map(|x| x - b'0')
    else {
        return 90;
    };
    if mode > 5 {
        return 91;
    }
    if mode == 5 {
        let Some(text) = (unsafe { oslab_app::argv_bytes(argc, argv, 2) }) else {
            return 92;
        };
        let old = text.iter().fold(0u64, |v, b| v * 10 + u64::from(b - b'0'));
        receive(old, 0);
        put(3, oslab_app::mq::oslab_rust_sys_mq_create() as u64);
        pause(1, 1);
        if !receive(get(3), 1) {
            return 93;
        }
        pause(4, 4);
        return if oslab_app::mq::oslab_rust_sys_mq_destroy(get(3)) == 0 {
            0
        } else {
            94
        };
    }
    put(3, oslab_app::mq::oslab_rust_sys_mq_create() as u64);
    if get(3) as i64 <= 0 {
        return 95;
    }
    let cycles = if mode == 0 {
        9
    } else if mode == 2 {
        2
    } else {
        1
    };
    for i in 0..cycles {
        put(2, i);
        pause(1, 1);
        let status = if mode == 0 {
            if i == 8 { 23 } else { i as u8 }
        } else if mode == 1 {
            7
        } else if mode == 2 {
            0
        } else {
            23
        };
        let digits = [b'0' + status / 10, b'0' + status % 10];
        let Some(arg) = oslab_app::spawn_argument(if status < 10 { &digits[1..] } else { &digits })
        else {
            return 96;
        };
        let child = if mode == 2 && i == 1 {
            oslab_app::spawn(b"lifecycle-trap", &[], get(3))
        } else {
            oslab_app::spawn(b"lifecycle-rust-child", &[arg], get(3))
        };
        put(4, child as u64);
        if child <= 0 {
            return 96;
        }
        pause(2, 2);
        if mode == 4 {
            put(0, 3);
            return 0;
        }
        if mode == 3 {
            let rc = oslab_app::mq::oslab_rust_sys_mq_destroy(get(3));
            put(5, rc as u64);
            if rc != 0 {
                return 97;
            }
            receive(get(3), 0);
            put(6, oslab_app::mq::oslab_rust_sys_mq_create() as u64);
        } else {
            put(0, 6);
            if !receive(get(3), 0) {
                return 98;
            }
        }
        pause_after_completion();
        if !receive(if mode == 3 { get(6) } else { get(3) }, 1) {
            return 99;
        }
        pause(4, 4);
    }
    let rc = oslab_app::mq::oslab_rust_sys_mq_destroy(if mode == 3 { get(6) } else { get(3) });
    put(5, rc as u64);
    put(0, 5);
    if rc == 0 { 0 } else { 100 }
}
oslab_app::rust_app_entry!(owner);
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! {
    unsafe { oslab_app::basic::oslab_rust_sys_exit(124) }
}
