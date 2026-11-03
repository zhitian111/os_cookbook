# 实验七：调度、睡眠与输入等待

这是累计完成到本实验的Rust参考源码，启动、链接、基础库和完整课程资源由上两级的工程框架提供。

保留ELF、页表和用户堆，增加RR轮转、定时抢占、睡眠和输入阻塞。一个任务等待时，另一个任务继续推进。S态的`oslab_task_create_args`把角色参数复制进用户栈；按文件名启动和U态参数复制在实验十串联。

建议按`src/task_switch.S` → `src/task.rs` → `src/sleep.rs` → `src/stdio.rs` → `src/syscall.rs`阅读，再对照前一阶段同名文件，跟踪状态和资源怎样变化。

```sh
make build
make run
make judge
```

入口是`src/main.rs`，本次主动调用`oslab_judge_lab_7_testcase()`。judge菜单选择当前实验；菜单只筛选判定范围，实际执行由这里的调用决定。

测试返回后显示本章完成信息，再正常关机；此前实验的实现继续保留。

完整内核位于`../../src/`，运行全部实验测试后进入shell。阶段源码已经齐备，直接构建即可；补丁仅供阅读前后变化。

## 对照上一阶段

[本阶段代码变化](changes.patch)展示相对`lab6`的源码变化。
