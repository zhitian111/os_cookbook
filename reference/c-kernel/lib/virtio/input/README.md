# C Virtio-Input 驱动

工作目录：`kernel/c-kernel/lib/virtio/input`。

```sh
make all BUILD_DIR="$PWD/build" RISCV_PREFIX=riscv64-unknown-elf-
```

输入为本目录 `src/virtio_input.c` 和 `include/oslab/virtio_input.h`，产物为 `BUILD_DIR/virtio_input.o`，默认 `build`；`make clean` 清本次构建目录。正常构建不运行组件检查。

驱动初始化 Virtio-MMIO v2 输入设备，检查 DeviceID 18，协商 `VIRTIO_F_VERSION_1`，查询 `EV_SYN` 与 `EV_KEY` bitmap，在 `DRIVER_OK` 前提交可写事件缓冲区。键盘非阻塞读取保持设备 `EV_KEY` / `EV_SYN` 顺序；status 队列初始化但此键盘实现不提交请求。

QEMU 键盘可不公开 `EV_SYN` bitmap，却在每次按键变化后提供 `SYN_REPORT`；驱动接受这种隐式同步。A 按下/释放的完整更新为 `EV_KEY(KEY_A,1)`、`EV_SYN(SYN_REPORT,0)`、`EV_KEY(KEY_A,0)`、`EV_SYN(SYN_REPORT,0)`。

调用者提供真实 DMA 分配、pin、GPA 转换、cache 同步、release 和轮询等待提示 `yield`，绑定内核唯一物理页所有权表。等待提示可作短暂停顿；任务切换由内核在现场可恢复、相关锁与共享状态借用已结束的边界安排。队列与事件存储在 reset 完成且两个队列确认 not ready 前保持 pinned。该库不提供启动探针的独立 bitmap，不自动装入空内核。实际运行使用现代 MMIO 参数 `-global virtio-mmio.force-legacy=false`；对象构建不代替运行验收。
