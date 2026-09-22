# Rust 用户态库

工作目录为 `user/rust`。`lib` 按职责存放正式用户态包装器；库只依赖本语言本地声明和库，正常构建不需要内部检查器、mock 或示例。基础应用通过上级 `make all` 构建。

| 目录 | 用途与返回语义 |
| --- | --- |
| syscall | read/write/sleep/yield 返回原始有符号内核结果，失败为负 errno；exit 不返回。参数经 RV64 a0–a5 传递，a6 清零、a7 为调用号。timespec 是 16 字节、8 字节对齐的 wire 结构。 |
| brk | brk(0) 查询，拒绝请求返回未改变的 break；sbrk 是用户库算法，成功返回旧 break，失败返回全一指针并设置 ENOMEM，成功不清除已有 errno。调用者必须协调 heap 映射与指针生命周期。 |
| mq | 创建返回非负队列 ID，其余操作成功返回零，失败返回负 errno。record 类型及 completion 判别来自公开 wire 声明；不引入 POSIX 队列语义。 |
| app | whole-file create/delete/write 成功返回零，read 返回长度，失败均为负 errno；spawn 返回正 task ID 或负 errno，argc 包含内核创建的 argv0，传入的描述符只含 argv1 之后的参数。完成队列必须为调用者所有且为空。另提供字节串与 argv 辅助，调用期间输入缓冲区必须有效，不隐藏分配或错误转换。 |
| graphics | 显式启用 graphics v1 后提供 display_submit/input_read 和完整事件类型。C 失败返回 -1 并记录正 errno，Rust 返回 Result；提交只承诺返回前复制帧，展示可异步完成。input_read 返回完整记录数，越界结果转换为 EINVAL。需要内核实现显示、输入与对应 ABI。 |

所有 Cargo path 依赖在 `lib` 内，`abi` 保存基础公开类型与常量；graphics 的完整 wire 类型随本模块提供。graphics crate 的 feature 为 `graphics-v1`，默认基础程序不启用该 feature。可以用 `cargo +nightly-2026-09-01 build -p oslab-graphics-v1 --features graphics-v1 --target riscv64imac-unknown-none-elf --release --locked --offline` 构建 graphics 库；需已安装的课程 `nightly-2026-09-01` 工具链与裸机 target。brk 的错误值通过 `oslab_rust_errno()` 读取，graphics 使用 Result，原始基础调用不引入全局 errno。
