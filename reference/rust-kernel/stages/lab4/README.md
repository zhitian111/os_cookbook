# 实验四：物理页、Sv39与用户复制

这是累计完成到本实验的Rust参考源码，启动、链接、基础库和完整课程资源由上两级的工程框架提供。

沿用实验三的同步U入口，新增普通页库存、空间所有权、映射、查询、撤销、销毁和失败回滚。先执行内核侧验收；涉及read/write的坏指针ABI在实验七实现输入等待后，通过`../lab4-abi/`补验。

建议按`src/physical_pages.rs` → `src/sv39.rs` → `src/user_copy.rs`阅读，再对照前一阶段同名文件，跟踪状态和资源怎样变化。

```sh
make build
make run
make judge
```

入口是`src/main.rs`，本次主动调用`oslab_judge_lab_4_group_physical_pages_testcase()`、`oslab_judge_lab_4_group_sv39_testcase()`。judge菜单选择当前实验；菜单只筛选判定范围，实际执行由这里的调用决定。

基础阶段只运行页管理和Sv39内核侧测试；完整用户ABI会保留为未运行，完成实验七后进入`../lab4-abi/`补验。

测试返回后显示本章完成信息，再正常关机；此前实验的实现继续保留。

完整内核位于`../../src/`，运行全部实验测试后进入shell。阶段源码已经齐备，直接构建即可；补丁仅供阅读前后变化。

## 对照上一阶段

[本阶段代码变化](changes.patch)展示相对`lab3`的源码变化。
