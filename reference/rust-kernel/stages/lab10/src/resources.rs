//! 从链接脚本找到本次开机的可写 MiniFS 镜像。shell 自己也在这份镜像里。

use crate::{diagnostic, elf_loader, minifs_user, sleep, stdio, task, time, uart_write};

unsafe extern "C" {
    static __ramdisk_start: u8;
    static __ramdisk_used_end: u8;
}

/// 用例已经卸载各自的镜像。换回课程镜像，长度只算到有效内容的末尾。
pub fn mount_course() {
    let start = &raw const __ramdisk_start as usize;
    let end = &raw const __ramdisk_used_end as usize;
    let length = end.checked_sub(start).expect("镜像末端应在起点之后");
    // 链接脚本给镜像留出可写内存，挂载期间由文件系统独占。
    let rc = unsafe { minifs_user::oslab_minifs_mount(start as *mut u8, length as u64) };
    assert_eq!(rc, 0, "挂载课程镜像失败");
}

/// 第一个前台任务由内核直接创建。等到用户输入命令，shell 才需要调用 spawn。
pub fn run_shell() -> ! {
    let id = minifs_user::with_root(|fs| {
        let elf = fs
            .lookup(b"shell")
            .expect("文件名应当合法")
            .expect("课程镜像里缺少 shell");
        task::available_id().expect("没有空闲任务槽或任务号");
        let program = elf_loader::load(elf, &[b"shell"]).expect("装载 shell 失败");
        Ok(task::create_joinable(program).expect("创建 shell 任务失败"))
    })
    .expect("还没有挂载课程镜像");

    stdio::set_stdin_owner(id).expect("无法把标准输入交给 shell");
    sleep::start_production_preemption();
    uart_write("OSLAB_INITIAL_TASK_READY\n");
    task::run().expect("运行 shell 失败");
    time::disable_interrupts();
    time::set_absolute(u64::MAX).expect("停止定时器失败");
    let (status, _) = task::join(id).expect("回收 shell 失败");
    uart_write("OSLAB_REFERENCE_EXIT status=");
    diagnostic::decimal(status.unsigned_abs() as usize);
    uart_write("\n");
    crate::shutdown()
}
