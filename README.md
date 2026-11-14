# 山东大学 2026 年操作系统课程实验

在 RV64 QEMU 和 OpenSBI 上用 C 或 Rust 实现一个操作系统内核。从串口输入输出开始，逐步完成异常处理、内存管理、任务调度、文件系统和用户程序。

## 选择一个工程

- [C 内核](kernel/c-kernel/README.md)
- [Rust 内核](kernel/rust-kernel/README.md)

查看[课程环境](oslab-env/README.md)和[公开用例](labs/README.md)，也可以按实验号对照[参考内核](reference/README.md)。修改内核后运行 `make build`，再用 `make run` 启动或用 `make judge` 检查已经调用的测试。
