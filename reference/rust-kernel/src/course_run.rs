//! 参考内核按普通程序组织启动：自身初始化 → 主动调用课程函数 → 继续真实shell。
//! 宿主菜单只过滤评判，既不决定这些调用，也不另起boot补阶段或变体。
/// 组织发布版的初始化、实验调用与后续交互；所有测试入口返回后仍由内核继续运行。
pub fn run() -> ! {
    crate::trap::install();
    crate::devices::discover().expect("启动时缓存真实MMIO端点");
    // 这时没有用户任务或设备DMA分配，物理页测试用例可以观察完整正常库存。
    // SBI/固定堆由启动框架准备，trap已安装，硬件初始化按首次业务使用推进。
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
    crate::input::init();
    crate::uart_write("[参考内核] 开始图形选做公开测试。\n");
    unsafe { crate::lab_api::oslab_judge_lab_12_testcase() };

    // 每组通过正常API完成join/destroy/unmount；此处不清库存或重置ID掩盖泄漏。
    // 图形测试用例已stop显示服务；测试根已卸载，重新挂载的生产根与shell/mGBA共用。
    crate::resources::mount_production();
    assert_eq!(crate::spawn::set_stdin_owner(0), Ok(()));
    crate::display_submit::init();
    crate::uart_write("OSLAB_REFERENCE_KERNEL_READY\n");
    crate::spawn::run("shell")
}
