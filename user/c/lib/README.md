# C 用户态库

工作目录为 `user/c`。`lib` 按职责存放正式用户态包装器；库只依赖本语言本地声明和库，正常构建不需要内部检查器、mock 或示例。基础应用通过上级 `make all` 构建。

| 目录 | 用途与返回语义 |
| --- | --- |
| syscall | read/write/sleep/yield 返回原始有符号内核结果，失败为负 errno；exit 不返回。参数经 RV64 a0–a5 传递，a6 清零、a7 为调用号。timespec 是 16 字节、8 字节对齐的 wire 结构。 |
| brk | brk(0) 查询，拒绝请求返回未改变的 break；sbrk 是用户库算法，成功返回旧 break，失败返回全一指针并设置 ENOMEM，成功不清除已有 errno。调用者必须协调 heap 映射与指针生命周期。 |
| mq | 创建返回非负队列 ID，其余操作成功返回零，失败返回负 errno。record 类型及 completion 判别来自公开 wire 声明；不引入 POSIX 队列语义。 |
| app | whole-file create/delete/write 成功返回零，read 返回长度，失败均为负 errno；spawn 返回正 task ID 或负 errno，argc 包含内核创建的 argv0，传入的描述符只含 argv1 之后的参数。完成队列必须为调用者所有且为空。另提供字节串与 argv 辅助，调用期间输入缓冲区必须有效，不隐藏分配或错误转换。 |
| graphics | 显式启用 graphics v1 后提供 display_submit/input_read 和完整事件类型。C 失败返回 -1 并记录正 errno，Rust 返回 Result；提交只承诺返回前复制帧，展示可异步完成。input_read 返回完整记录数，越界结果转换为 EINVAL。需要内核实现显示、输入与对应 ABI。 |

C 头文件在各模块的 `include/oslab`，实现位于 `src`。编译时加入 `user/c/include` 和所用模块的 `include`。基础声明 `<oslab_abi.h>` 在语言工程的 `include`；graphics 的 wire 声明在本模块 `<oslab/graphics_abi.h>`。图形库要求 `-DOSLAB_ENABLE_GRAPHICS_V1`。C 错误单元为 `oslab_errno`、`oslab_graphics_errno`，彼此独立。
