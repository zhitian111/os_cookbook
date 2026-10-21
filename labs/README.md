# 公开用例与统一评判

课程提供 25 组、148 个稳定用例：137 项内核功能与 11 项已提供组件练习，共 198 个必要阶段/变体组合。阶段、语言变体和重复运行不重复计分；实验一至十一的130项为基础范围，实验十二的18项图形用例为选做。

课程 VM 和完整包已提供编译好的测试对象、用户 ELF 与输入。我们先实现正常功能并完成初始化，再在自己的 `oslab_main` 中主动调用 `oslab_judge_lab_N_testcase()`，或测试用例说明中的测试组、单个测试用例、阶段入口函数。全部公开入口在检查和清理结束后返回，可继续进入 shell，再运行普通应用。学生只需实现公开语义 API/ABI，无需填写监控结构、安装评分 hook 或通过 GDB 发起测试。

从课程根目录进入所选工程，Rust 路线把第一行改为 `cd kernel/rust-kernel`：

```sh
cd kernel/c-kernel
make build
make run
make judge
```

`build` 固定链接整套课程资源；`run` 与 `judge` 使用同一 ELF、设备和正常输入。judge 将串口原样显示、保存，并旁路评判；TUI 只筛选 `all → 实验 → 用例` 的报告范围。上下键移动，右键展开而保留父行焦点，左键收起或回到父行，Enter 选择当前行；展开后的 all 和实验行仍可选。取消不启动内核。菜单不替内核调用函数，未实际运行项为 `NOT_RUN`，必要阶段或变体不完整不能算整个测试用例通过。

## 输入、说明与判据放在哪里

| 文件或目录 | 职责 |
| --- | --- |
| [catalog.toml](catalog.toml) | 唯一用例登记：身份、目的、入口、阶段/变体、预期检查、输出和精确分值 |
| [实验任务书PDF](../docs/lab-requirements.pdf) | 每个实验的功能、API/ABI、前置、调用函数及完整测试用例说明 |
| 各模块源码 | 通过正常 API/ABI 执行的公开指令流与断言，供必要时理解细节 |
| 各模块 `artifacts/` | 课程已提供的预编译对象、ELF、镜像与资源声明 |
| [support/judge/host](support/judge/host/) | 读取中央登记并追踪实际输出的通用判题器 |
| [完整资源 link.json](support/course-resources/artifacts/link.json) | 两套框架始终装配的完整资源，不随所选测试用例删减 |

单组实验直接在实验目录保存源码和成品，例如 `lab6-user-heap`、`lab7-scheduler`、`lab8-message-queue`；多组实验按功能分目录。逻辑组 ID 由 catalog 维护，输入名称使用模块路径，例如 `lab6-user-heap/inputs/...`。

## 逐组入口

每组README给出前置和组函数，[实验任务书](../docs/lab-requirements.pdf)列出每个测试用例的完整步骤。C 函数声明在 [judge.h](../kernel/c-kernel/include/oslab/judge.h)，Rust 在 [lab_api.rs](../kernel/rust-kernel/lib/lab_api.rs)；使用前不要求阅读驱动源码。

| 实验 | 模块与稳定用例数 |
| --- | --- |
| 一：UART | [字节收发](lab1-uart/README.md)（6） |
| 二：工程基础 | [接口、固件与内核堆](lab2-foundations/interfaces/README.md)（8）、[平台与资源边界](lab2-foundations/platform/README.md)（3） |
| 三：陷阱 | [异常与中断](lab3-traps/README.md)（6） |
| 四：内存 | [物理页](lab4-memory/physical-pages/README.md)（4）、[Sv39](lab4-memory/sv39/README.md)（6） |
| 五：ELF | [装载](lab5-elf/loader/README.md)（15）、[恢复](lab5-elf/recovery/README.md)（4） |
| 六：用户堆 | [brk](lab6-user-heap/README.md)（5） |
| 七：调度 | [任务轮转、等待与回收](lab7-scheduler/README.md)（7） |
| 八：消息队列 | [收发与阻塞唤醒](lab8-message-queue/README.md)（6） |
| 九：文件系统 | [MiniFS](lab9-minifs/minifs/README.md)（33）、[Rust文件封装](lab9-minifs/minifs-interop/README.md)（1） |
| 十：应用启动 | [应用ABI](lab10-spawn/app-abi/README.md)（2）、[spawn](lab10-spawn/spawn/README.md)（6）、[完成通知](lab10-spawn/completion/README.md)（2） |
| 十一：综合场景 | [shell恢复](lab11-integration/shell-recovery/README.md)（4）、[文件往返](lab11-integration/shell-file/README.md)（1）、[并发](lab11-integration/concurrency/README.md)（1）、[生命周期](lab11-integration/lifecycle/README.md)（5）、[持续运行](lab11-integration/soak/README.md)（5） |
| 十二：图形（选做） | [DMA](lab12-graphics/dma/README.md)（2）、[帧边界](lab12-graphics/frame-boundaries/README.md)（8）、[图形负载](lab12-graphics/graphics-workloads/README.md)（7）、[mGBA](lab12-graphics/mgba/README.md)（1） |

普通教学体验见 [teaching](support/teaching/README.md)。有限帧 mGBA 自动测试用例使用原创 `course-test.gba` 并正常返回；完成前序功能与选做实验十二后，可以在生产 shell 执行 `mgba`，加载随课程提供的 `pokemon.gba` 并实际操作。

## 日志与结果

入口与用例应有充分的中文解释性注释和日志：调用前说明输入及目标，返回后记录实际值，失败 detail 只描述错误。精确 UART、计时、热翻译与无 syscall 计算窗口内保持辅助输出静默；用户态内容通过学生 write ABI 输出。资源回收或恢复检查完成后才发布最终结果。

UART 三个发送测试用例使用可返回的原始字节窗口，窗口中只调用学生 put/flush。它们核对完整字节并观察 flush 正常返回；窗口后的辅助输出可能推动硬件继续发送，因此不能据此单独证明 flush 返回瞬间的物理排空。三个发送测试用例结束后仍可执行后继用例和普通 shell。

全部行为判据与格式化源码公开。辅助串口 TX 实现仅以框架各自的 `lib/judge/diagnostic-uart.o` 分发，源码不交付；它只发送辅助信息，不代收输入、不做判定、不替代受测 API。学生不需要重编该对象。协议详见 [功能规范](../docs/spec.pdf)。

判题器按 begin 的身份匹配中央登记，追踪阶段、变体、实际检查与字节窗口，再从 end 和真实终态汇总。固定预期不能由目标自行改写，实测基线按本次真实资源操作前后比较；缺检查不能由 PASS 字样补齐。结果先分别展示130项基础与18项选做的摘要，再按测试用例给出状态与错误 detail。`all`中的基础用例全部PASS即完成基础范围，选做`NOT_RUN`保留但不使基础范围判为未完成；显式选做范围按所选项单独判定。PASS 为绿色、FAIL 为红色，其他状态明确显示。

`make run`没有自动结束期限；judge对已开始的所选用例使用catalog时限，并在等待测试输出时采用180秒等待期限。必做范围完成后，普通shell可持续交互。显式`--timeout N`另加整次运行期限，`--timeout 0`取消额外期限。

## 维护和扩展

修改用例或从源码制作课程包时，维护者才从课程根目录执行：

```sh
make assets
```

统一生产器发布各组对象、用户 ELF、MiniFS 镜像、ROM 和声明，再组装完整固定资源。`make assets` 始终重产全部固定输入，不按实验或用例删减环境。压缩包解压后无需 Git 即可重编；学生日常实验无需执行本节命令。

扩展测试时，将语义 API/ABI 与用例指令流放在所属模块，将身份、预期输出、必要检查、阶段/变体和分值写入唯一 catalog；不要复制组专用 judge.py 或 all.py。共享解析由通用判题器完成，像素、消息或文件内容仍以真实执行所得数据作判断。修改后同步更新任务书、指导书与规范，分发时提供修订后的PDF及完整课程成品。
