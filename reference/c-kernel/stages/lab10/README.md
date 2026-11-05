# 实验十：参数、完成通知与应用启动

这是累计完成到本实验的C参考源码，启动、链接、基础库和完整课程资源由上两级的工程框架提供。

复用S态带参数创建和argv栈，增加U态spawn的参数复制、准备与提交。ELF与任务先私有准备，完成队列预留成功后才发布任务并移交stdin。新增完成通知的保留、发布和取消验收；本章共10项，测试返回后挂载生产MiniFS并启动shell。

建议按`src/elf.c`的参数栈 → `src/services.c`的spawn → `src/mq.c`的完成绑定 → `src/task.c`的提交阅读，再对照前一阶段同名文件，跟踪状态和资源怎样变化。

```sh
make build
make run
make judge
```

入口是`src/main.c`，本次主动调用`oslab_judge_lab_10_testcase()`。judge菜单选择当前实验；菜单只筛选判定范围，实际执行由这里的调用决定。

测试返回后会出现阶段完成信息、`OSLAB_INITIAL_TASK_READY`和shell提示符。输入命令时有回显，按Enter执行；输入`exit`并回车可正常关机。

完整内核位于`../../src/`，运行全部实验测试后进入shell。阶段源码已经齐备，直接构建即可；补丁仅供阅读前后变化。

## 对照上一阶段

[本阶段代码变化](changes.patch)展示相对`lab9`的源码变化。
