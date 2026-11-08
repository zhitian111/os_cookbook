# 实验十二（选做）：图形、输入与mGBA

这是累计完成到本实验的Rust参考源码，启动、链接、基础库和完整课程资源由上两级的工程框架提供。

在完整基础系统上接入设备DMA、帧提交和键盘输入。内核提供真实HAL与受检用户调用，GPU及输入支持库继续由框架提供。18项选做测试返回后进入shell，可运行`mgba pokemon.gba`，按Esc保存本次运行存档并回到shell。

建议按`src/dma.rs` → `src/graphics_hal.rs` → `src/display_submit.rs`与`src/input.rs`阅读，再对照前一阶段同名文件，跟踪状态和资源怎样变化。

```sh
make build
make run
make judge
```

入口是`src/main.rs`，本次主动调用`oslab_judge_lab_12_testcase()`。judge菜单选择当前实验；菜单只筛选判定范围，实际执行由这里的调用决定。

测试返回后会出现阶段完成信息、`OSLAB_INITIAL_TASK_READY`和shell提示符。输入命令时有回显，按Enter执行；输入`exit`并回车可正常关机。

完整内核位于`../../src/`，运行全部实验测试后进入shell。阶段源码已经齐备，直接构建即可；补丁仅供阅读前后变化。

## 对照上一阶段

[本阶段代码变化](changes.patch)展示相对`lab11`的源码变化。

GPU会话的raw/display互斥、重复启动与停止错误由本工程`lib/virtio/gpu`提供。`src/main.rs`以一行`kernel_session!`接入，`src/graphics_api.rs`只提供已映射端点与C DMA回调；`src/display_submit.rs`保留用户范围检查、复制和提交。
