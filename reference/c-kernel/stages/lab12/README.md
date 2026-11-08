# 实验十二（选做）：图形、输入与mGBA

这是累计完成到本实验的C参考源码，启动、链接、基础库和完整课程资源由上两级的工程框架提供。

在完整基础系统上接入设备DMA、帧提交和键盘输入。内核提供真实HAL与受检用户调用，GPU、输入驱动及GPU会话管理由框架提供。`src/graphics.c`的`oslab_gpu_mmio`只返回自己映射的设备端点，start/stop与raw独占状态由框架统一处理。18项选做测试返回后进入shell，可运行`mgba pokemon.gba`，按Esc保存本次运行存档并回到shell。

建议按`src/dma.c` → `src/graphics.c` → `../../lib/virtio/`阅读，再对照前一阶段同名文件，跟踪状态和资源怎样变化。

```sh
make build
make run
make judge
```

入口是`src/main.c`，本次主动调用`oslab_judge_lab_12_testcase()`。judge菜单选择当前实验；菜单只筛选判定范围，实际执行由这里的调用决定。

测试返回后会出现阶段完成信息、`OSLAB_INITIAL_TASK_READY`和shell提示符。输入命令时有回显，按Enter执行；输入`exit`并回车可正常关机。

完整内核位于`../../src/`，运行全部实验测试后进入shell。阶段源码已经齐备，直接构建即可；补丁仅供阅读前后变化。

## 对照上一阶段

[本阶段代码变化](changes.patch)展示相对`lab11`的源码变化。
