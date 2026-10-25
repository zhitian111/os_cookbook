# Rust Virtio-Input 驱动

工作目录：`reference/rust-kernel/lib/virtio/input`。

```sh
cargo +nightly-2026-09-01 build --locked --offline --release --target riscv64imac-unknown-none-elf --target-dir "$PWD/build"
```

产物为所选目录 `riscv64imac-unknown-none-elf/release/liboslab_virtio_input.rlib`。输入为本 crate、锁文件、仓库内固定 `virtio-drivers` 及其已缓存依赖。没有 verify/check 默认前置，也不下载依赖；首次准备缓存按课程环境说明执行。

`InputAdapter::attach` 检查 `EV_KEY` 中的 `KEY_A`，允许 QEMU 10.2.1 的空 SYN bitmap，因为设备仍可发送 `SYN_REPORT`。驱动启用交付前提交有界事件缓冲区；`poll` 每次最多处理 32 个完成项，返回后由调用者在相关锁与共享状态借用已结束的安全边界安排后续调度。非阻塞读取保留完整同步更新，明确以 little-endian 编码 16 字节事件，溢出时先提供标记，再接收后续更新。

平台提供上游 `virtio_drivers::Hal`、连续 DMA lease 与独占 MMIO 映射。所有物理页来自唯一所有权表，GPU 和 input 必须共用该真实所有权体系。组件 host 检查和 target 构建不证明 QEMU 设备功能已经通过。
