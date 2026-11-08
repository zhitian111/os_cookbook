# 实验十一：交互shell与综合系统

这是累计完成到本实验的Rust参考源码，启动、链接、基础库和完整课程资源由上两级的工程框架提供。

沿用页、ELF、调度、消息、文件和spawn，验证并发隔离、任务生命期、shell文件操作、错误恢复与长期复用。测试后继续运行同一内核，使用shell编辑文件、读取文件和启动程序。

建议按`src/resources.rs` → `src/spawn.rs`的`run` → 课程用户shell、editor和cat源码阅读，再对照前一阶段同名文件，跟踪状态和资源怎样变化。

```sh
make build
make run
make judge
```

入口是`src/main.rs`，本次主动调用`oslab_judge_lab_11_testcase()`。judge菜单选择当前实验；菜单只筛选判定范围，实际执行由这里的调用决定。

测试返回后会出现阶段完成信息、`OSLAB_INITIAL_TASK_READY`和shell提示符。输入命令时有回显，按Enter执行；输入`exit`并回车可正常关机。

完整内核位于`../../src/`，运行全部实验测试后进入shell。阶段源码已经齐备，直接构建即可；补丁仅供阅读前后变化。

## 对照上一阶段

[本阶段代码变化](changes.patch)展示相对`lab10`的源码变化。
