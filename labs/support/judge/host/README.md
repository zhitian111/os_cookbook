# 统一宿主评判器

本目录读取[中央catalog](../../../catalog.toml)与正常运行捕获的真实字节、进程和图形事实。`stream_judge.py`统一检查记录身份、类型、attempt、阶段和变体，`judge_results.py`持久化并汇总结果；判题器不选择guest入口、不替学生初始化，也不补运行。

原始输出窗口由`uart_observations.py`按catalog中的场景登记解释；图形结果由`pixel_evidence.py`读取QMP实际截图并验证。各实验只提供测试输入和中央登记，不复制一份专用judge脚本。菜单与CLI筛选只改变评判视图。

`summary.json`的`completion`分别保存`base`（所有非选做项）与`optional`。各节的`selected`、`counts`、`complete`、`passed`、`status`只描述本次所选范围；`complete`表示所选阶段/变体均有正常最终结果，FAIL等正常失败结果也可完整，INVALID/CRASH/TIMEOUT不算完整。`status`为PASS、NOT_RUN、INCOMPLETE、FAIL或NOT_SELECTED。`basis`在含基础用例时为`base`，纯选做时为`optional`；`completion.passed`按该节是否全PASS判断，顶层`passed`还要求进程、输入层及观察器均正常。各测试用例的`requirement`、状态、缺失覆盖和分值保持真实，顶层分值仍计全部所选用例。`scope-summary.json`在基础结果先齐全时即可写出，此时`scope_complete`可以为false；全部所选测试用例结果齐全时再次更新。增量结果不代表进程已正常退出。

运行层每轮调用`StreamJudge.timeout_reason(now=None)`，参数为monotonic绝对时间，返回None或中文原因。活动attempt从begin起按catalog期限判断，不因日志或check延长；无正在执行的测试用例时从创建或上一结果发布时间起等待下一个测试用例，默认180秒。已有完整基础范围结果（纯选做则为完整所选范围）后停止闲置等待，保持shell交互。运行层收到超时原因后记录`process.timeout_detail`并以`stop_reason="timeout"`结束；`finish`保留该原因及已有记录。判题器只提供期限与结果，停止QEMU由运行层负责。

学生使用方式见[指导书“项目使用与实验入门”](../../../../docs/lab-manual.pdf)，记录和结果语义见[功能规范](../../../../docs/spec.pdf)。正常课程包已提供全部输入，学生在自己的内核工程执行`make judge`即可。
