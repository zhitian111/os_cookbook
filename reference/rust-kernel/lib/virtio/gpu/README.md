# Rust Virtio-GPU 2D 驱动

工作目录：`reference/rust-kernel/lib/virtio/gpu`。

```sh
cargo +nightly-2026-09-01 build --locked --offline --release --target riscv64imac-unknown-none-elf --target-dir "$PWD/build"
```

产物是所选目录 `riscv64imac-unknown-none-elf/release/liboslab_virtio_gpu.rlib`。输入包括本 crate、锁文件、固定 `virtio-drivers` 0.13.0 与已缓存依赖；没有内部 verify/check 默认前置。平台提供解析 FDT、检查 DeviceID 16 后的独占 MMIO 映射及基于真实 DMA lease 的 unsafe `virtio_drivers::Hal`。

`VirtioGpu::<Platform>::attach(region)` 要求设备支持固定 1280×720 resource。`prepare_frame()` 接受 1..1280 × 1..720 的 BGRA8888 几何并返回 adapter 自有 DMA 帧缓冲区的紧凑可写切片。`present_frame()` 将行扩展到 resource stride，设置 scanout、transfer、flush，等待正确 fence 回显后返回。固定 QEMU 的物理 scanout 每边至少 16 像素，因此较小逻辑帧仅在私有 backing 内延展到至少 16×16；`FrameEvidence` 保留逻辑宽高。同步返回不表示 host 已捕获画面。

```rust,ignore
let mut gpu = unsafe { VirtioGpu::<PlatformHal>::attach(mmio_region)? };
let pixels = gpu.prepare_frame(320, 200)?;
pixels.fill(0);
let frame = gpu.present_frame()?;
assert_eq!((frame.width, frame.height, frame.fence_id), (320, 200, 1));
```

Hal 必须返回清零、页对齐连续内存，保持物理 backing 与映射到 dealloc，且只翻译 lease-backed 地址。所有 descriptor 与 framebuffer allocation 在 reset 的 Status=0 与两个 QueueReady=0 确认前保留。`PollPlatform::poll_yield()` 提供短暂停顿等轮询提示，回调不要求每次切换任务；调度由内核在现场可恢复、相关锁与共享状态借用已结束的安全边界安排。命令提交持续调用该回调并等待实际 used 完成，不按轮询次数判设备失败；不能完成的设备由 judge 现有期限或使用者手动中断结束；正常 `make run` 不另设期限。复位仍采用既有有界读回；无法确认复位时保留 DMA 存储和 MMIO 映射，不授权释放。

内核 syscall 应先完整验证用户范围，再拷贝进自有切片并等待 fence；驱动不保留或重读用户缓冲区。设备失败使 session 失效，直到 Drop 成功 reset/quiesce。`show_test_frame()` 的 64×64 四象限帮助函数保留，首个 flush fence 为 1。FDT 与 allocator 由所选内核提供，无 reference 源码依赖。公开DMA用例使用正常HAL与GPU接口，无需observer链接接口。target build 和 host controls 不等于实际设备验收。

## 已提供的GPU会话管理

普通内核不必再次编写raw/display占用状态。完成自己的`KernelHal: PollPlatform`后，在内核根模块接入一次：

```rust
oslab_virtio_gpu::kernel_session!(gpu_session, crate::graphics_hal::KernelHal);

#[unsafe(no_mangle)]
pub extern "C" fn oslab_gpu_mmio() -> *mut u32 {
    // 返回自己发现并完成S态映射的GPU端点；没有设备时返回空指针。
    gpu_endpoint()
}
```

这里的`gpu_endpoint()`代表自己已有的设备发现结果。映射在会话使用期间保持有效。宏生成`oslab_gpu_open/close`和`oslab_display_start/stop`四个C ABI；它们统一处理raw/display独占、重复启动返回`-EBUSY`、未启动时停止返回0，以及停止失败时保留设备和DMA资源。raw会话占用时，display-stop返回`-EBUSY`，raw仍可正常关闭。

用户显示系统调用仍由内核检查几何和完整用户范围，再通过`crate::gpu_session::with_display(|gpu| { ... })`执行`prepare_frame`、受检复制和`present_frame`。闭包返回`Result<R, i64>`，错误为正errno，与内核系统调用实现一致。库不直接读取用户地址，也不替代DMA HAL、页所有权或输入事件接口。普通应用由内核先启动显示、退出后停止；公开图形场景自行启动和停止，调用前不额外占用会话。

维护会话逻辑时，可直接运行`cargo +nightly-2026-09-01 test --offline --locked --lib`。这些自测不参与普通构建，也不是学生公开验收项。
