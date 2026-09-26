# 用户程序与库

[C](c/README.md)与[Rust](rust/README.md)分别完整持有用户启动、链接、调用库和应用源码；mGBA 资料在[mgba](mgba/README.md)。它们运行在我们实现的 RV64 内核中，不能直接当宿主程序或内核 ELF 启动。

课程 VM 和完整包已经提供普通体验程序：`teaching/hello-c.elf`、`teaching/hello-rust.elf` 和 `teaching/files.elf`。这些是[课程资源目录](../labs/support/teaching/README.md)中的逻辑名称，实际成品在 `labs/support/teaching/artifacts/`。我们在实现 ELF、任务和系统调用后，用正常输入复制与 task API 装载、运行和回收；无需先编译用户源码。

两个 hello 经真实 write 输出中文问候并正常退出。files 使用用户文件 API 创建 notes、写入和读回 `Hello from MiniFS!\n`，删除、确认不存在，再创建供 cat 读取、rm 删除。正常 ramdisk 已提供 shell、cat、rm、editor；文件与前台启动体验按指导书实验七、八推进。完整Rust参考工程先执行全部公开测试，再进入生产shell，可用于比较行为。文件修改保存在当前QEMU的RAM镜像内；重启后恢复初始镜像。

公开测试模块、判据与预编译资料统一在 [labs](../labs/README.md)，检测从选定内核工程执行 `make judge`。用户程序的源码构建只在修改应用或扩展课程时需要，见两种语言工程的“维护和扩展”。
