# DMA租约与真实设备借用

本组有 2 个稳定用例，属于实验12（选做）。完整输入、操作和各测试用例的入口函数见[实验任务书](../../../docs/lab-requirements.pdf)的实验12“DMA租约与真实设备借用”用例说明；实现过程见[实验指导书](../../../docs/lab-manual.pdf)。

**前置功能：** 选做正常DMA HAL和真实GPU端点；U阶段另需display/task/syscall1033；普通页alloc/free用于真实压力与恢复。

GPU的raw/display会话接口由工程框架提供。我们接入自己的设备发现、MMIO映射和DMA回调，再实现用户帧的检查、复制与系统调用；框架处理会话占用、启动和停止。

在自己的 `oslab_main` 完成初始化后调用 `oslab_judge_lab_12_group_dma_testcase()`。它检查当前组并在清理后返回；`oslab_judge_lab_12_testcase()` 运行本实验全部组。C 声明在 [judge.h](../../../kernel/c-kernel/include/oslab/judge.h)，Rust 声明在 [lab_api.rs](../../../kernel/rust-kernel/lib/lab_api.rs)。

课程包已提供预编译对象与输入。我们进入所选C或Rust工程，使用 `make build`、`make run` 和 `make judge`。两种运行方式启动同一份内核；judge 菜单仅选择评判范围，实际调用由内核决定。中文日志说明本测试用例的步骤和实际结果，失败 detail 描述错误。

## 维护

逻辑组为 `lab12-graphics/dma`，源码和成品位于 `labs/lab12-graphics/dma`。本组 `build.py` 生产 `artifacts/`，唯一[catalog](../../catalog.toml)维护身份、判据、阶段和变体；修改后从课程根执行 `make assets`。完整资源由 [link.json](../../support/course-resources/artifacts/link.json)统一装配。
