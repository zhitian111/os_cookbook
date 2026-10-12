# 应用完成通知

本组有 2 个稳定用例，属于实验10。完整输入、操作和各测试用例的入口函数见[实验任务书](../../../docs/lab-requirements.pdf)的实验10“应用完成通知”用例说明；实现过程见[实验指导书](../../../docs/lab-manual.pdf)。

**前置功能：** 前序任务调度与消息队列，正常task/join及task_bind_completion。

在自己的 `oslab_main` 完成初始化后调用 `oslab_judge_lab_10_group_completion_testcase()`。它检查当前组并在清理后返回；`oslab_judge_lab_10_testcase()` 运行本实验全部组。C 声明在 [judge.h](../../../kernel/c-kernel/include/oslab/judge.h)，Rust 声明在 [lab_api.rs](../../../kernel/rust-kernel/lib/lab_api.rs)。

课程包已提供预编译对象与输入。我们进入所选C或Rust工程，使用 `make build`、`make run` 和 `make judge`。两种运行方式启动同一份内核；judge 菜单仅选择评判范围，实际调用由内核决定。中文日志说明本测试用例的步骤和实际结果，失败 detail 描述错误。

## 维护

逻辑组为 `lab10-spawn/completion`，源码和成品位于 `labs/lab10-spawn/completion`。本组 `build.py` 生产 `artifacts/`，唯一[catalog](../../catalog.toml)维护身份、判据、阶段和变体；修改后从课程根执行 `make assets`。完整资源由 [link.json](../../support/course-resources/artifacts/link.json)统一装配。

正常消息角色及共同准备代码位于 [support/mq-test](../../support/mq-test)；当前模块的 `driver.c` 只编排本组用例。
