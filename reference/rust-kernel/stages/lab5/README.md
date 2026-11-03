# 实验五：第一个ELF程序

这是累计完成到本实验的Rust参考源码，启动、链接、基础库和完整课程资源由上两级的工程框架提供。

将文件中的PT_LOAD段装入独立地址空间，准备栈和入口，再让无参数Hello通过write/exit输出并退出。create只准备任务，run才进入U态，join在回到S根后回收；此时输入阻塞和多任务调度留待实验七。

建议按`src/elf_validate.rs` → `src/elf_loader.rs` → `src/task.rs` → `src/user_entry.rs` → `src/trap.rs`阅读。`task.rs`串起创建、运行和回收，并提供write；`user_entry.rs`处理用户ecall和exit，`trap.rs`接入陷阱分派。再对照前一阶段已有的同名文件，跟踪状态和资源怎样变化。

```sh
make build
make run
make judge
```

入口是`src/main.rs`，本次主动调用`oslab_judge_lab_5_testcase()`。judge菜单选择当前实验；菜单只筛选判定范围，实际执行由这里的调用决定。

测试返回后显示本章完成信息，再正常关机；此前实验的实现继续保留。

完整内核位于`../../src/`，运行全部实验测试后进入shell。阶段源码已经齐备，直接构建即可；补丁仅供阅读前后变化。

## 对照上一阶段

[本阶段代码变化](changes.patch)展示相对`lab4`的源码变化。
