# C Virtio-GPU 2D 驱动

本库将 [RT-Thread 的 Virtio-GPU 2D 驱动](https://github.com/RT-Thread/rt-thread/blob/338eb83718e2202d151d6fd0488ad0593beddb2a/components/drivers/virtio/virtio-gpu.c)的命令与持久显示资源流程移植到课程框架，提供 Virtio-MMIO v2、BGRA8888 全帧提交接口。固定上游提交为 `338eb83718e2202d151d6fd0488ad0593beddb2a`；版权、修改范围及 Apache-2.0 许可见本目录的 [NOTICE](NOTICE) 和 [LICENSE](LICENSE)。

底层继续使用课程的 DMA 租约 HAL、MMIO 寄存器和 split virtqueue；RT-Thread 的设备模型、工作队列和 completion 接口由课程接口替代。框架在 `src/session.c` 中统一管理GPU原始会话与显示服务。内核实现 `oslab_gpu_mmio()` 返回已映射端点，并通过 `oslab_dma_ops()`提供DMA回调；随后直接调用 `include/oslab/graphics.h` 声明的 `oslab_display_start/stop` 与 `oslab_display_present`。原始驱动接入仍可使用 `oslab_gpu_open/close` 取得端点，再调用 `include/oslab/virtio_gpu.h` 中的低层接口。

以下命令在本 README 所在目录执行：

```sh
make all BUILD_DIR="$PWD/build" RISCV_PREFIX=riscv64-unknown-elf-
```

产物为 `BUILD_DIR/virtio_gpu.o`，默认使用本目录的 `build`；`make clean` 清理该构建目录。工程的正常 `make build` 会编译并链接本库及会话管理，不需要学生另写会话状态。

调用者枚举固定平台的 VirtIO MMIO 窗口（也可解析 FDT 节点），验证 magic、version 和 DeviceID 16，建立独占设备映射，并提供 `allocate`、`pin`、`unpin`、`gpa`、`release`、`yield` 回调。DMA 租约来自内核的物理页所有权管理；队列、命令和帧存储在设备可能访问期间保持 pinned。固定平台需保证 CPU 写入对 DMA 可见，当前 HAL 没有独立的 cache-sync 回调。

同一会话可连续提交图像，每次调用都先复制像素，返回后调用者可以复用原缓冲区：

| 提交情形 | 显示资源的处理 |
| --- | --- |
| 第一帧 | 创建 2D resource、绑定私有 DMA 帧存储，上传像素后设置 scanout 并刷新。 |
| 后续同尺寸帧 | 沿用 resource 和 DMA 帧存储，复制新像素，再执行 transfer 和 flush；显示输出持续绑定。 |
| 尺寸改变 | 先准备新的 DMA 帧存储和 resource，上传像素后切换 scanout，再回收旧资源。新存储分配失败时保留原画面。 |
| 关闭会话 | 请求设备复位，确认复位完成后回收设备使用的租约；之后可重新初始化。 |

各2D命令等待实际used完成，并验证响应和匹配的fence。等待期间调用 `yield` 提供短暂停顿等轮询提示，回调不要求每次切换任务。任务切换由内核在现场可恢复、相关锁与共享状态借用已结束的边界安排。正常请求不会用轮询次数代替设备完成；复位确认才采用有界读回。`make run` 默认持续运行，使用者可手动中断；`make judge` 的评判期限由宿主工具处理。

设备错误使当前会话停止接受新帧。调用者通过 `shutdown` 完成复位；当前 C 路径以 Status 读回零确认复位。若不能确认完成，驱动保留设备可能仍在访问的租约，调用者也必须保留该实例。公开 API 的 DMA 回收语义与调用方式保持不变，功能通过情况以实际 QEMU 运行结果为准。

## 会话管理与自测

显示服务与原始GPU会话共用同一端点。重复启动显示、与原始会话冲突时返回`-EBUSY`；尚未启用时停止显示返回0。原始会话占用期间，display-stop返回`-EBUSY`，原会话仍可正常关闭。停止失败后保留设备仍可能访问的资源。

`oslab_display_present`只接收S态快照；内核仍负责用户地址检查和复制，以及用户尺寸到设备最小scanout尺寸的适配。驱动完成复制和fence后才返回，之后调用者可以释放快照。返回0表示成功，`-EINVAL`表示参数错误，`-ENOMEM`表示帧存储不足，`-EIO`表示未启用或设备错误。

维护会话逻辑时，可从工程根目录运行`python3 lib/virtio/gpu/tests/run.py`。它用底层驱动替身直接验证提供模块的状态转换，不启动QEMU，也不加入学生构建或公开验收。
