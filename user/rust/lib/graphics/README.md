# 图形与输入用户包装（Rust）

本文件所在目录为 `user/rust/lib/graphics`，以下命令从该目录执行。

本库已提供 RV64 用户调用包装和完整本地声明，默认关闭。仅当内核运行环境精确启用 `oslab.ext.graphics` epoch 1、revision 0、version 1.0.0 时使用；包装不实现内核功能。

用户程序以本地 Cargo path 依赖本库，显式启用 `graphics-v1` feature；直接构建库的命令为：

```sh
cargo +nightly-2026-09-01 build --locked --offline --release \
  --target riscv64imac-unknown-none-elf \
  --no-default-features --features graphics-v1
```

需要已安装的课程 `nightly-2026-09-01` 工具链及 `riscv64imac-unknown-none-elf` target。Cargo在workspace根目录生成`target/`构建目录，也可通过`CARGO_TARGET_DIR`指定输出位置；输入只需本库本地声明与源码。失败返回 `Err(正值 errno)`，成功返回包装函数声明的 `Ok` 值。

`display_submit` 成功值严格为零；`input_read` 返回完整事件条数，空队列返回零，返回条数不能超过请求容量或协议上限。事件布局为16字节、4字节对齐、小端；显示 BGRA8888 参数和可访问缓冲区仍由内核验证。调用者负责所传指针和缓冲区的有效性。
