# 图形与输入（选做）

正常功能、每节任务、准确API/ABI和各测试用例的操作见[实验任务书](../../docs/lab-requirements.pdf)，实现过程见[实验指导书](../../docs/lab-manual.pdf)。在自己的内核中完成相应初始化后主动调用测试入口；宿主菜单只筛选输出，所有公开入口检查与清理后返回。

本实验的源码与预编译成品按功能组织：

- [dma](dma/README.md)
- [frame-boundaries](frame-boundaries/README.md)
- [graphics-workloads](graphics-workloads/README.md)
- [mgba](mgba/README.md)

课程包已经编译好全部测试输入。学生进入C或Rust内核工程，使用make build/run/judge；不在这里按实验裁剪构建或切换运行设备。维护生产入口统一在[labs根目录](../README.md#维护和扩展)。
