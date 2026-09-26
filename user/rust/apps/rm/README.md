# Rust rm

工作目录为 `user/rust/apps/rm`，执行 `make all` 生成 `build/rm.elf`。工具链、`TOOLCHAIN`、`TARGET`、`BUILD_DIR` 和静态 ELF 前置见 [Rust 工程说明](../../README.md)。这是独立 Rust `no_std` 实现，使用本地 app 库，没有 allocator 或 brk/sbrk 调用。

用法为 `rm NAME`，argc 必须为 2。NAME 为 1–48 字节平坦 ASCII 名称，首字节为字母或数字，之后允许字母、数字、`.`、`_`、`-`；不接受路径、选项、通配符或递归操作。

删除成功仅调用 file_delete，安静退出 0。名称非法、文件不存在或其他删除错误退出 1，并输出有界 stdout 诊断；参数数量错误输出用法并退出 2。诊断处理正数的部分写入，输出失败不改变已经选择的退出状态，不依赖 fd 2。运行依赖内核实现用户加载、argc/argv、file_delete、write 和 exit。
