# 实验四　先分一张页，再给用户程序一张私有页表

分配器刚写好时，先别创建任何地址空间。此时 40,925 张普通页都空着，正好可以把它们数一遍。后来要给用户程序用的根表、下级表和数据页都从这里取。

| 做到哪一步 | 在内核里调用什么 |
| --- | --- |
| 页池已初始化，尚未分出普通页 | [物理页组](physical-pages/README.md) `oslab_judge_lab_4_group_physical_pages_testcase()` |
| 能用私有页表进出 U 态，已经做完[实验三](../lab3-traps/README.md)的返回练习 | [Sv39 组](sv39/README.md) `oslab_judge_lab_4_group_sv39_testcase()` |
| 到实验七，用户程序能等待输入、读到字符并退出 | 另一次启动时用 `oslab_judge_lab_4_testcase()` 替换上面两次调用 |

每次改完代码先 `make build`，再 `make judge`。只测分配器时，展开实验四，选“物理页 4 项”。写好复制函数后，还可以在物理页组之后调用 `oslab_judge_lab_4_case_vm_bad_pointer_testcase()`。在菜单里展开实验四、`Sv39` 和 `SV39-06`，选 `main`。等到能跑 Sv39 组，就删掉这行单独的调用。

## 为什么第一次看到 14/16

只调用前两组，选整章判定，全部做对时也只有 9 个用例通过，得 12 分。`vm.bad-pointer` 的内核检查已经完成，还缺 C、Rust 用户程序各一条记录，所以这一项显示 `NOT_RUN`。

实验七后，整章入口会把两条都补上。仍从所有普通页都空闲的状态开始。最终共 10 个用例、16 条记录，满分 13 分。具体的页表操作和失败时应保留的内容见[任务书](../../docs/lab-requirements.pdf)。
