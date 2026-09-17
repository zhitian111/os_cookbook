# Rust 内核工程

以下命令在本 README 所在目录执行。我们基于这里的工程实现课程内核；工程可以整体复制到其他目录，正常构建、运行和调试所需的源码与配置均在工程内。

我们已经提供物理入口、Sv39 启动页表、高位运行交接、链接脚本、16 MiB 固定内核堆、Rust 全局分配器、SBI BASE/TIME/SRST适配、DBCN启动日志、公开 ABI 类型和平台常量。启动过程设置正式栈、gp、早期异常向量，清理 BSS，再初始化堆并调用 `src/main.rs` 的 `oslab_main`。初始化失败或入口意外返回时在对应终止符号处停止。

UART、完整异常处理、物理页与用户地址空间、ELF 装载、调度、消息队列、文件系统和系统调用等核心功能需要我们依实验要求实现。初始入口只进入 `oslab_unimplemented` 等候；框架会打印中文启动日志，但构建成功或到达入口均不能说明这些核心功能已经完成。`lib/console` 提供格式化与有界行输入，使用前需实现 `oslab_uart_put`、`oslab_uart_try_get`、`oslab_uart_flush` 三个原始 UART 接口；它不提供 UART 驱动。

安装课程固定工具链与运行环境后：

```sh
make build
make run
make debug
```

`build`与`all`构建本工程，成功后更新`/tmp/oslab/kernel.elf`。中间对象、Cargo输出、`kernel.elf`、`kernel.map`和`kernel.dis`保留在本地`build/`。C与Rust共用默认运行ELF；切换语言后重新构建，构建与默认运行不要同时进行。源码和必要记录保存在持久目录。

`run`、`debug`直接读取当前ELF，不会重建。我们修改源码后先执行`make build`。

`make debug` 暂停启动当前ELF。保留这个终端，另开终端进入同一工程执行 `make gdb`，工具将加载本次ELF的符号，连接本次QEMU并在高位 `oslab_main` 停下。构建保留源码行号，便于将指令和自己的代码对应起来。可以使用 `info registers pc sp satp`、`x/8i $pc`、`stepi`。调试结束时在 GDB 执行 `detach`、`quit`，再在启动终端按 Ctrl-C；启动器通过 QMP 结束自己启动的 QEMU，并在 `build/launch-*/launch.json` 保存实际参数和退出状态。`run` 的结束方式相同。

课程环境固定工具链和QEMU，OpenSBI使用课程目录自带的`firmware/opensbi/fw_dynamic.bin`；正常命令不填写环境或设备参数。维护者并行验收可直接使用`tools/*.py`的`--kernel`、`--build-dir`等显式路径；脚本与Make使用同一实现，`--help`列出维护参数。

`boot/start.S` 将启动链集中在一个文件内：OpenSBI 进入 `_start` 并安装临时物理栈；`oslab_boot_after_entry` 建立 Sv39 页表、写 `satp` 并跳至高位；`oslab_boot_after_paging` 换正式栈，设置 `gp/tp/stvec`、关闭中断、清 BSS、保存 DTB 物理地址、初始化堆，最后调用 `oslab_main`。文件末尾放启动页表存储和固定资源段。`build/page_table_map.S` 只保存根据真实 ELF 生成的映射描述符。`lib/sbi`、`lib/heap`、`lib/runtime`、`lib/console` 各有实际实现，继续作为独立库使用。

Rust 固定使用 `nightly-2026-09-01` 和 `riscv64imac-unknown-none-elf`；本工程通过本地路径接入库与驱动，驱动使用的固定上游crate由课程环境预先缓存；正常构建按锁文件离线执行，不下载库，也不运行外部维护生成器。`lib/abi` 保存公开 ABI 类型和常量，`config/platform.rs` 保存按课程平台规范维护的固定声明；直接使用 `crate::abi` 和 `crate::platform`，不要重新声明相似 wire 类型。公开结构体使用固定宽度和 `repr(C)`；私有任务、页表和 trap frame 的设计由我们完成。

`lib/heap` 的 Rust `GlobalAlloc` 将分配/释放交给自身持有的 C 堆实现。该实现通过保存、关闭并恢复 SIE 保护单 hart 元数据；启动 runtime 已在 `oslab_main` 前完成一次初始化。使用 `alloc` 前保留这些接入；分配失败属于内核错误域，不合成用户 errno。SBI 错误属于固件错误域，调用方需分别处理。

选做图形实验时，`lib/virtio/gpu`还提供统一GPU会话管理。接好自己的`KernelHal`和`oslab_gpu_mmio`端点钩子后，用一行`oslab_virtio_gpu::kernel_session!(gpu_session, crate::graphics_hal::KernelHal);`接入四个既有会话接口，无需另写raw/display占用判断。内核继续完成DMA、MMIO、用户范围检查与帧复制；详见[GPU库说明](lib/virtio/gpu/README.md)。

`make clean`只删除本地`build/`，共用运行ELF保留。空工程仍应如实报告未实现。

## 主动调用与检测

我们实现固定语义的功能 API，完成本实验正常初始化，再在 `oslab_main` 调用课程入口。Rust 声明在 `lib/lab_api.rs`。

```rust
// 已完成本实验所需的正常初始化，放在 oslab_main 中。
unsafe { crate::lab_api::oslab_judge_lab_1_testcase(); }
// 普通入口已返回，由我们决定后续运行或正常关机。
```

实验入口为 `oslab_judge_lab_N_testcase()`，N为1–12，另有测试组、单个测试用例和阶段入口函数。所有公开测试入口均无参数、清理后返回。实验一总入口执行三个TX和三个RX测试用例，实验二执行十一项接口、堆与平台练习。实验四完整入口为物理页和Sv39十项，用户坏指针ABI在实验七实现输入等待后补验。实验六至九分别验收用户堆、调度、消息队列和MiniFS；实验十验收应用启动及完成通知，十一验收综合系统，十二为图形选做；也可先调用已满足前置的基础组。具体函数与步骤见各组README和[实验任务书](../../docs/lab-requirements.pdf)。

以下命令从本工程目录执行，使用同一个已经构建的ELF：

```sh
make build
make run
make judge
```

`run`与`judge`使用同一份已有ELF、完整资源、固定QEMU设备和正常输入。所有启动都包含GPU、键盘与鼠标；我们按实验进度实现相应驱动，无需修改硬件配置。judge只旁路评判，实际运行哪些函数由`oslab_main`中的调用决定。

在终端执行`make judge`会显示`all`和`cancel`。右键展开全部实验或当前实验的用例，焦点仍留在父行；上下键移动，左键收起或返回父行，Enter确认当前行。`all`选择全部，实验行选择该实验，case行选择该测试用例。Esc、Ctrl-C或`cancel`取消，不启动内核。菜单退出后恢复终端并把键盘交回正常串口，菜单按键不会进入guest。

仅stdin和stdout均为终端时显示菜单。管道与自动化缺省选择全部，不把输入当菜单键读取。所选但未调用的用例显示`NOT_RUN`；阶段或语言变体不完整时不能算整个测试用例通过。`all`摘要分别展示130项基础用例与18项选做用例：基础全部PASS即可完成基础范围，未调用的选做项仍如实显示`NOT_RUN`。显式选择实验十二或其中用例时，按所选范围单独判定。选择范围不会初始化内核、调用用例、重启或补跑。

run/debug/judge只读取`/tmp/oslab/kernel.elf`，不隐式构建。`make run`没有自动结束期限；`make judge`按已开始的所选用例在catalog中规定的时限评判，并在等待测试输出时采用180秒等待期限。必做范围完成后，后续普通shell没有自动结束期限。维护工具的显式`--timeout N`额外限制整次运行，`--timeout 0`取消这项额外限制。`build/launch-*`保存原始UART、参数、输入、QMP和终态，judge另存JSON/JSONL结果。PASS绿色、FAIL红色，detail陈述实际错误。测试用例说明见[课程检测说明](../../labs/README.md)。

学生无需填JSON、观察快照、资源台账，不维护评分hook或私有TrapFrame，不使用GDB才能拿到判定。GDB仅为自选调试。`lib/judge/diagnostic-uart.o`只输出辅助中文日志；case仍调用学生真实API，用户日志走write，精确UART/flush和观察窗口遵守静默约束。

普通入口返回后，若要结束本轮并立即查看最终汇总，可用已提供的SBI SRST正常关机；若继续进入shell，基础范围完成后可持续交互，最终汇总等待实际退出或中断。显式设置的整次运行期限仍然生效。judge不替学生改变后续流程，已完成记录仍保留。

## 固定完整课程资源

安装包固定解压到`~/oslab`。本工程可以整体复制或移到其他持久目录；工具先使用完整课程目录中的资源，独立移动后自动读取`~/oslab/labs/support/course-resources/artifacts/link.json`及其关联成品，学生无需设置路径变量。教材与公开测试仍保存在`~/oslab/docs/`和`~/oslab/labs/`，因此保留安装目录。

正常构建链接完整25组原生API、正常ramdisk和输入目录。课程包已带成品，不需逐实验改链接或写宿主注入协议。维护者在修改用例后，从维护仓根执行`make assets`重新生产与发布完整成品；普通build只读取现有成品。生产成功不代替内核功能运行。

| 内容 | 物理起点 | 高位起点 | reservation及实际权限 |
| --- | --- | --- | --- |
| 正常ramdisk | `0x83023000` | `0xffffffc003023000` | 36MiB；实际镜像RW/NX |
| 原生课程API | `0x85423000` | `0xffffffc005423000` | 4MiB；代码与常量RX |
| 完整输入目录 | `0x85823000` | `0xffffffc005823000` | 8MiB；只读，无scratch前缀 |

`start/end`表示reservation，`used_end`表示真实载荷末端。API可变状态在正常RW数据/BSS，不建立RWX页。`__course_inputs_start/end`限定目录；整个ELF槽是输入目录，不是一个ELF文件。

`oslab_course_input_count/name/size`枚举路径与实际长度，`oslab_course_input_copy(name,destination,capacity)`把输入复制到调用者合法可写缓冲，返回实际长度，未知名/容量不足返回-1。提供资源不替代学生的校验、装载、文件或系统调用。未实现的普通弱API只如实返回ENOSYS或记录未实现，学生同名强符号覆盖它们。
