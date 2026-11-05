# 实验八：消息队列

这是累计完成到本实验的Rust参考源码，启动、链接、基础库和完整课程资源由上两级的工程框架提供。

新增有限FIFO、代次ID、阻塞接收、删除唤醒和所有者退出清理。接收者登记等待与任务切换在关中断的S路径上衔接，避免丢失唤醒。这里只运行六项基本消息用例；任务完成通知的预留、发布和取消在实验十验收。

## 接收者发现队列为空，下一步去哪？

假设 A 先接收，B 稍后才发送。可以带着三个问题读这次调用。

1. **A 把自己登记在哪里？** 在 `receive` 的循环末尾找 `waiters.push_back(receiver)`。队列空时，A 先把自己的任务 ID 留在等待者列表，再调用 `task::block_current`。这样等 B 能运行时，已经找得到 A。[接收循环](src/mq.rs#L200)
2. **谁把 CPU 让给别的任务？** `block_current` 进入 `block(Wait::Queue)`，记下 A 正在等队列，再由 `switch_current` 保存 A 的内核续点、切回调度器。调度器现在可以选 B。[阻塞与切换](src/task.rs#L312)
3. **B 发出的字节什么时候才进 A 的缓冲？** B 的 `send` 调用 `publish`，先把记录压入队尾，再通过 `task::wake` 把 A 放回就绪队。等 A 再次运行，它从原来的 `block_current` 调用处返回，回到 `receive` 循环重查队首。完整复制到用户缓冲后，A 才用 `pop_front` 取走记录。[消息入队](src/mq.rs#L128) · [等待者就绪](src/task.rs#L329)

读到这里就能回到自己的普通收发实现。`validate_completion` 和 `reserve_completion` 留到实验十，再看 shell 如何等到子任务结束。

```sh
make build
make run
make judge
```

入口是`src/main.rs`，本次主动调用`oslab_judge_lab_8_testcase()`。judge菜单选择当前实验；菜单只筛选判定范围，实际执行由这里的调用决定。

测试返回后显示本章完成信息，再正常关机；此前实验的实现继续保留。

完整内核位于`../../src/`，运行全部实验测试后进入shell。阶段源码已经齐备，直接构建即可；补丁仅供阅读前后变化。

## 对照上一阶段

[本阶段代码变化](changes.patch)展示相对`lab4-abi`的源码变化。
