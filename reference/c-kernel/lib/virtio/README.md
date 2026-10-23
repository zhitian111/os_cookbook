# C VirtIO 驱动库

`gpu/` 与 `input/` 分别持有 C VirtIO GPU 和输入设备驱动的源码、公开头文件及独立 Makefile。正常框架构建已加入两套头文件目录，学生源码可以直接包含 `oslab/virtio_gpu.h` 与 `oslab/virtio_input.h`，无需修改构建参数。

正常构建把两个生产驱动对象放入 `liboslab_virtio.a`；链接器仅在学生代码调用时取出对应对象。公开实验十通过正常DMA HAL与GPU API借用设备，使用本库生产驱动。

调用者提供真实设备映射、物理连续 DMA lease 和有界轮询接口。声明与对象已接入不表示学生 HAL、分配器或设备功能已经实现。各模块 README 还提供单独构建对象的方法。
