// SPDX-License-Identifier: MIT
// 由工程 src/teaching.rs 引入，组织普通教学程序的装载与回收。
extern crate alloc;
use alloc::{string::String, vec, vec::Vec};
use core::ffi::CStr;
use crate::lab_api as api;

/// 只复制原始输入并调用学生已实现的正常任务API。
/// ELF和参数只借用至create/create_args返回，不保留资源目录中的裸指针。
/// 调用前需完成UART、用户地址空间、ELF、任务与相应syscall初始化。
/// 依据资源目录中的 name 查找普通用户 ELF，用 args 构造内核任务。
///
/// # 参数
///
/// - `name`：课程资源目录中的 ELF 名称，以 NUL 终止。
/// - `args`：准备交给用户程序的 UTF-8 字符串，空切片选择无参创建接口。
///
/// # Safety
/// 所需任务、页表和系统调用接口须已由当前内核完成初始化。
pub unsafe fn create(name: &CStr, args: &[&str]) -> Result<u64, i32> {
    // 保存查找到的文件有效长度；初始零表示尚未取得可用输入。
    let mut bytes = 0;
    // 按资源目录给定的实际条目数逐项查询名称。
    for i in 0..unsafe { api::oslab_course_input_count() } {
        // 匹配完整 C 字符串名称后取得该项有效字节数并停止查找。
        if unsafe { CStr::from_ptr(api::oslab_course_input_name(i)) } == name {
            bytes = unsafe { api::oslab_course_input_size(i) };
            break;
        }
    }
    // 资源缺失或文件为空时无法装载有效 ELF，返回 EINVAL。
    if bytes == 0 { return Err(-22); }
    // 分配与 ELF 等长的内核字节缓冲，后续创建只借用该副本。
    let mut elf = vec![0u8; bytes];
    // 检查资源复制实际写入的字节数，防止装载截短镜像。
    let copied = unsafe {
        api::oslab_course_input_copy(name.as_ptr(), elf.as_mut_ptr().cast(), bytes)
    };
    // 实际长度不符时拒绝进入任务创建。
    if copied != bytes as i64 { return Err(-22); }
    // 先给输出 ID 一个占位值，创建返回零后才能使用。
    let mut task = 0;
    // 没有参数时走无参 ABI，有参数时需提供指针与长度视图。
    let rc = if args.is_empty() {
        unsafe { api::oslab_task_create(elf.as_ptr(), bytes as u64, &mut task) }
    } else {
        // 每个视图只借用原字符串内存，长度按 UTF-8 字节数计算。
        let views: Vec<api::OslabArgument> = args.iter().map(|arg| api::OslabArgument {
            bytes: arg.as_ptr(), length: arg.len() as u64,
        }).collect();
        unsafe { api::oslab_task_create_args(elf.as_ptr(), bytes as u64,
                    views.len() as u64, views.as_ptr(), &mut task) }
    };
    // elf、views与args内容均在正常create返回后结束借用。
    // 只有 API 成功才交出任务号，其他情况保留错误码。
    if rc == 0 { Ok(task) } else { Err(rc) }
}

/// 将数值任务参数按十进制转成用户程序可以解析的文本。
///
/// # 参数
///
/// - `value`：要按十进制形式输出或编码的整数。
pub fn decimal(value: u64) -> String {
    alloc::format!("{value}")
}

/// 按 mode 组织课程普通体验，运行后回收任务与临时队列。
///
/// # 参数
///
/// - `mode`：选择 hello、heap、files、files-rw、install-play、yield、timer、sleep、mq-fifo 或 mq。
///
/// # Errors
///
/// 创建、调度或收尾失败会返回错误码。无法识别的模式返回 -22。
///
/// # Safety
/// 当前须无其他活动任务；所选模式依赖的内核服务须已准备好。
pub unsafe fn run(mode: &str) -> Result<(), i32> {
    // 保存实际已发布的 ID，即使后续创建失败也能逐个 join。
    let mut tasks = Vec::new();
    // 登记已成功分配的消息队列，便于正常与错误路径统一回收。
    let mut queues = Vec::new();
    // 集中执行模式相关步骤，随后无论成功与否都清理已建立的对象。
    let mut result = (|| -> Result<(), i32> {
        // 课程 C 接口以 0 表示成功，保留原非零码供 Rust 的问号操作传播。
        let check = |rc| if rc == 0 { Ok(()) } else { Err(rc) };
        // 模式名选择普通用户可观察的文件、调度、堆或消息交互。
        match mode {
            // 选择 Rust 版问候程序；空参数切片让它以 argc=0 启动。
            "hello" => {
                tasks.push(unsafe { create(c"teaching/hello-rust.elf", &[]) }?);
                check(unsafe { api::oslab_task_run() })?;
            }
            "heap" | "files" | "install-play" => {
                // 根据场景选择资源目录中的编译成品名称。
                let name = match mode {
                    // 文件场景装载教学文件操作程序。
                    "files" => c"teaching/files.elf",
                    // 安装场景使用专门的安装体验程序。
                    "install-play" => c"teaching/install-play.elf",
                    // 剩余的 heap 场景由通用 services 程序提供。
                    _ => c"teaching/services.elf",
                };
                tasks.push(unsafe { create(name, &[]) }?);
            }
            // 以 readback 参数运行文件程序，观察写入再读回。
            "files-rw" => {
                tasks.push(unsafe { create(c"teaching/files.elf", &["files", "readback"]) }?);
            }
            // 使用单任务的 FIFO 模式依次验证消息先后次序。
            "mq-fifo" => {
                tasks.push(unsafe { create(c"teaching/services.elf", &["services", "mq-fifo"]) }?);
            }
            // 建立请求与应答两条队列，先运行接收者挂起，再创建发送者。
            "mq" => {
                // 分别为请求和应答创建一个内核所有的队列。
                for _ in 0..2 {
                    // 每次创建先准备输出 ID，成功才加入待清理列表。
                    let mut queue = 0;
                    check(unsafe { api::oslab_mq_create(0, &mut queue) })?;
                    queues.push(queue);
                }
                // 用十进制字符串把请求队列号传给用户程序。
                let request = decimal(queues[0]);
                // 第二个任务参数用于指明应答队列，方向与请求相反。
                let reply = decimal(queues[1]);
                tasks.push(unsafe { create(c"teaching/services.elf",
                    &["services", "mq-recv", &request, &reply]) }?);
                check(unsafe { api::oslab_task_run_once() })?;
                tasks.push(unsafe { create(c"teaching/services.elf",
                    &["services", "mq-send", &request, &reply]) }?);
                check(unsafe { api::oslab_task_run() })?;
            }
            // 两任务场景要观察让出、定时抢占或阻塞后由同伴继续运行。
            "yield" | "timer" | "sleep" => {
                tasks.push(unsafe { create(c"teaching/services.elf",
                    &["services", mode, "A"]) }?);
                // 睡眠场景选 timer 作为活跃同伴，其余场景让两任务使用同一模式。
                let companion = if mode == "sleep" { "timer" } else { mode };
                tasks.push(unsafe { create(c"teaching/services.elf",
                    &["services", companion, "B"]) }?);
                check(unsafe { api::oslab_task_run_once() })?;
                check(unsafe { api::oslab_task_run() })?;
            }
            // 模式字符串无法匹配已提供的体验，返回 EINVAL（22）。
            _ => return Err(-22),
        }
        Ok(())
    })();
    // 准备或运行失败时先撤队列，等待者才能退出并完成后面的 join。
    if result.is_err() {
        // drain 取尽已经登记的队列，使公共清理路径不会二次删除。
        for queue in queues.drain(..) { let _ = unsafe { api::oslab_mq_destroy(0, queue) }; }
    }
    // 等待全部实际创建的任务，每个 ID 只 join 一次。
    for task in tasks {
        // 分别预留用户退出状态值和正常退出或异常的原因码。
        let (mut status, mut reason) = (0, 0);
        // rc 只反映 join 调用本身，用户程序结果需另看 status 和 reason。
        let rc = unsafe { api::oslab_task_join(task, &mut status, &mut reason) };
        // Hello 按本章观察顺序输出 join、原因和状态；其余模式保留通用诊断格式。
        if mode == "hello" {
            let _ = crate::console::oslab_println!("教学Hello：join={} reason={} status={}", rc, reason, status);
        } else {
            let _ = crate::console::oslab_println!("[普通体验] join rc={} status={} reason={}", rc, status, reason);
        }
        // reason=1 表示正常 exit；仅在先前步骤成功时才用终止或回收错误更新结果。
        if result.is_ok() && (rc != 0 || status != 0 || reason != 1) { result = Err(-1); }
    }
    // 正常路径最后释放先前创建且仍在列表中的队列。
    for queue in queues {
        // 内核以 owner=0 删除自己的队列，记录 API 的返回码。
        let rc = unsafe { api::oslab_mq_destroy(0, queue) };
        // 仅在此前没有错误时以清理错误作为该体验的最终结果。
        if result.is_ok() && rc != 0 { result = Err(rc); }
    }
    result
}
