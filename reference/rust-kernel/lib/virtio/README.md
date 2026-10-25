# Rust VirtIO 驱动库

`gpu/` 与 `input/` 分别保存 Rust VirtIO GPU 和输入设备适配器，`vendor/` 保留固定上游 `virtio-drivers` 源码。正常框架的 Cargo 已声明三个本地依赖，学生源码可以直接使用 `oslab_virtio_gpu`、`oslab_virtio_input` 和 `virtio_drivers`，无需修改 Cargo 配置。各模块 README 还提供单独构建的方法。

调用者提供真实 `virtio_drivers::Hal`、连续 DMA lease、独占设备映射及有界轮询；加入依赖不自动初始化设备，也不实现学生的 HAL 或分配器。

公开DMA用例通过正常HAL、GPU打开/关闭及真实内存压力检查设备借用和回收；本库不要求学生提供测试observer或启用额外feature。普通驱动构建只读取本工程源码与本地依赖。

C、Rust和参考工程分别完整持有各自`lib/virtio/`源码与本地依赖，可独立移动；不跨工程读取源码或对象。
