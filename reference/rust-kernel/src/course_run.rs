//! 从上往下就是一次开机的运行顺序。修改菜单选项不会改变这些调用。

/// 测试结束后继续使用同一个内核。最后一次挂载的磁盘留给 shell 和它启动的程序。
pub fn run() -> ! {
    crate::trap::install();
    assert_eq!(unsafe { crate::pages::map_pool() }, 0);
    // 探测设备只使用静态页表，先让物理页检查数到全部普通页。
    crate::devices::discover().expect("映射 Virtio 设备窗口");
    unsafe {
        crate::lab_api::oslab_judge_lab_1_testcase();
        crate::lab_api::oslab_judge_lab_2_testcase();
        crate::lab_api::oslab_judge_lab_3_testcase();
    }
    crate::sleep::start_production_preemption();
    unsafe {
        crate::lab_api::oslab_judge_lab_4_testcase();
        crate::lab_api::oslab_judge_lab_5_testcase();
        crate::lab_api::oslab_judge_lab_6_testcase();
        crate::lab_api::oslab_judge_lab_7_testcase();
        crate::lab_api::oslab_judge_lab_8_testcase();
        crate::lab_api::oslab_judge_lab_9_testcase();
        crate::lab_api::oslab_judge_lab_10_testcase();
        crate::lab_api::oslab_judge_lab_11_testcase();
    }

    // 到了这里，键盘队列才从普通页池借页。
    crate::input::init();
    crate::uart_write("[参考内核] 开始图形选做公开测试。\n");
    unsafe { crate::lab_api::oslab_judge_lab_12_testcase() };

    // 用例已经卸载各自的镜像，关闭显示服务。重新挂载后才能启动交互用的 shell。
    crate::resources::mount_course();
    // 测试已经结束。用普通的文件调用把 play 放进本次开机的镜像。
    if unsafe { crate::teaching::run("install-play") }.is_err() {
        crate::uart_write("没能装入 play，仍可以使用 shell 的其他命令。\n");
    }
    assert_eq!(crate::stdio::set_stdin_owner(0), Ok(()));
    crate::display_submit::init();
    crate::uart_write("OSLAB_REFERENCE_KERNEL_READY\n");
    crate::resources::run_shell()
}
