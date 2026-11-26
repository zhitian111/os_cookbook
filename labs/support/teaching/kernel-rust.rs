// SPDX-License-Identifier: MIT
// 在内核里装载并试跑随课程提供的用户程序。
extern crate alloc;
use alloc::{string::String, vec, vec::Vec};
use core::ffi::CStr;
use crate::lab_api as api;

/// 按课程输入名取出 ELF，创建一个任务。空的 args 表示程序不带参数。
/// create 一返回，临时的 ELF 和参数数组就可以释放。
///
/// # Safety
/// 所需的内核服务已经初始化。创建任务时，内核须在返回前复制所需的内容。
pub unsafe fn create(name: &CStr, args: &[&str]) -> Result<u64, i32> {
    let mut bytes = 0;
    for i in 0..unsafe { api::oslab_course_input_count() } {
        if unsafe { CStr::from_ptr(api::oslab_course_input_name(i)) } == name {
            bytes = unsafe { api::oslab_course_input_size(i) };
            break;
        }
    }
    if bytes == 0 {
        return Err(-22);
    }
    let mut elf = vec![0u8; bytes];
    let copied =
        unsafe { api::oslab_course_input_copy(name.as_ptr(), elf.as_mut_ptr().cast(), bytes) };
    if copied != bytes as i64 {
        return Err(-22);
    }
    let mut task = 0;
    let rc = if args.is_empty() {
        unsafe { api::oslab_task_create(elf.as_ptr(), bytes as u64, &mut task) }
    } else {
        let views: Vec<api::OslabArgument> = args
            .iter()
            .map(|arg| api::OslabArgument {
                bytes: arg.as_ptr(),
                length: arg.len() as u64,
            })
            .collect();
        unsafe {
            api::oslab_task_create_args(
                elf.as_ptr(),
                bytes as u64,
                views.len() as u64,
                views.as_ptr(),
                &mut task,
            )
        }
    };
    if rc == 0 { Ok(task) } else { Err(rc) }
}

/// 用十进制把内核分配的队列号传入 argv。
pub fn decimal(value: u64) -> String {
    alloc::format!("{value}")
}

/// 在没有其他任务的内核里试跑一组程序。例如 hello 打印问候，read 让 A 等键、B 反复让出。
/// 遇到错误会尝试回收已创建的任务和队列，保留最先出错的那次返回值。
///
/// # Safety
/// 所选程序需要的内核服务已经准备好。read 需要从终端输入一个字节。
pub unsafe fn run(mode: &str) -> Result<(), i32> {
    let cat = c"lab11-integration/assets/cat.elf";
    // cat 缺少参数时打印用法并 exit(2)。
    let expected = if mode == "cat" { 2 } else { 0 };
    let mut tasks = Vec::new();
    let mut queues = Vec::new();
    let mut result = (|| -> Result<(), i32> {
        let check = |rc| if rc == 0 { Ok(()) } else { Err(rc) };
        match mode {
            "cat" => tasks.push(unsafe { create(cat, &[]) }?),
            "cat-notes" => tasks.push(unsafe { create(cat, &["cat", "notes"]) }?),
            "hello" => {
                tasks.push(unsafe { create(c"teaching/hello-rust.elf", &[]) }?);
            }
            "frame" => {
                tasks.push(unsafe { create(c"teaching/graphics.elf", &["graphics", "frame"]) }?);
            }
            "heap" | "files" | "install-play" | "graphics" => {
                let name = match mode {
                    "files" => c"teaching/files.elf",
                    "graphics" => c"teaching/graphics.elf",
                    "install-play" => c"teaching/install-play.elf",
                    _ => c"teaching/services.elf",
                };
                tasks.push(unsafe { create(name, &[]) }?);
            }
            "files-rw" => {
                tasks.push(unsafe { create(c"teaching/files.elf", &["files", "readback"]) }?);
            }
            "mq-fifo" => {
                tasks
                    .push(unsafe { create(c"teaching/services.elf", &["services", "mq-fifo"]) }?);
            }
            "mq" => {
                // 先让接收者运行一回合，再创建发送者。
                for _ in 0..2 {
                    let mut queue = 0;
                    check(unsafe { api::oslab_mq_create(0, &mut queue) })?;
                    queues.push(queue);
                }
                let request = decimal(queues[0]);
                let reply = decimal(queues[1]);
                tasks.push(unsafe {
                    create(
                        c"teaching/services.elf",
                        &["services", "mq-recv", &request, &reply],
                    )
                }?);
                check(unsafe { api::oslab_task_run_once() })?;
                tasks.push(unsafe {
                    create(
                        c"teaching/services.elf",
                        &["services", "mq-send", &request, &reply],
                    )
                }?);
            }
            "yield" | "timer" | "sleep" | "read" => {
                tasks
                    .push(unsafe { create(c"teaching/services.elf", &["services", mode, "A"]) }?);
                let companion = if mode == "sleep" { "timer" } else { mode };
                tasks.push(unsafe {
                    create(c"teaching/services.elf", &["services", companion, "B"])
                }?);
                if mode == "read" {
                    check(unsafe { api::oslab_task_set_stdin_owner(tasks[0]) })?;
                }
                check(unsafe { api::oslab_task_run_once() })?;
            }
            _ => return Err(-22),
        }
        check(unsafe { api::oslab_task_run() })
    })();
    if result.is_err() {
        // 先让等输入或等消息的任务离开等待，随后才能回收。
        if mode == "read" && tasks.len() == 2 {
            let _ = unsafe { api::oslab_task_set_stdin_owner(0) };
        }
        for queue in queues.drain(..) {
            let _ = unsafe { api::oslab_mq_destroy(0, queue) };
        }
    }
    for task in tasks {
        let (mut status, mut reason) = (0, 0);
        let rc = unsafe { api::oslab_task_join(task, &mut status, &mut reason) };
        let _ = crate::console::oslab_println!(
            "[{}] join={} reason={} status={}",
            mode,
            rc,
            reason,
            status
        );
        if result.is_ok() && rc != 0 {
            result = Err(rc);
        }
        if result.is_ok() && (status != expected || reason != 1) {
            result = Err(-1);
        }
    }
    for queue in queues {
        let rc = unsafe { api::oslab_mq_destroy(0, queue) };
        if result.is_ok() && rc != 0 {
            result = Err(rc);
        }
    }
    result
}
