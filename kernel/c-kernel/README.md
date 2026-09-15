# C 内核工程

以下命令在本 README 所在目录执行。我们从这个工程开始编写自己的内核；选择 Rust 的同学使用另一个独立的 Rust 内核工程。

工程已经提供物理入口、临时栈、Sv39 启动页表、高半链接、正式内核栈、`gp` 设置、BSS 清零、固定 16 MiB 内核堆，以及 SBI BASE/TIME/SRST薄封装及DBCN启动日志。`src/main.c` 中的 `oslab_main` 是高级语言入口；进入时这些基础已经就绪，S 模式中断仍关闭。当前入口只等待事件，核心状态为 `UNIMPLEMENTED`。我们接下来实现 UART、陷阱、物理页管理、运行期地址空间、用户 ELF、系统调用、调度、消息队列和文件系统。空工程可以启动，不表示这些功能通过测试。

## 构建、运行和调试

先按安装包说明准备固定课程环境，其中包含 RV64 GNU 工具链、Python 3.11 或更新版本、QEMU和支持RISC-V的GDB。OpenSBI固件已随课程文件提供在`firmware/opensbi/fw_dynamic.bin`，启动器自动读取。环境安装完成后，本工程的编译、启动与调试不需要另一语言的源码、仓库外的共享源码或环境清单，也不需要联网取依赖。

```sh
make build
make run
```

`make` 和 `make all` 都调用 `build`。构建成功后，内核 ELF 位于 `/tmp/oslab/kernel.elf`；C、Rust 共用这一位置。每次选择一种语言构建，成功产物会替换该文件。构建失败时不会安装失败的产物。`build/` 保留本工程的对象、`kernel.elf`、`kernel.map`、`kernel.dis`、页表描述符及首次链接产物。

`run` 直接启动 `/tmp/oslab/kernel.elf`，不先构建。我们修改源码后需要重新 `make build`。运行时框架会打印中文启动日志；空工程尚未实现学生UART，启动日志不表示UART功能通过。

```sh
make debug
```

`make debug` 使用当前 ELF 并暂停 QEMU。保留这个终端，另开终端进入同一工程执行 `make gdb`；工具会加载本次 ELF、连接本次调试端口，在 `oslab_main` 设置硬件断点并继续到入口。到达入口后可用 `info registers pc sp gp`、`x/8i $pc` 或 `stepi` 检查。结束时在 GDB 执行 `detach`、`quit`，再回到启动终端按 Ctrl-C；运行终端的 Ctrl-C 同样通过 QMP 正常退出本次 QEMU。

每次启动在 `build/launch-*/` 保存真实 ELF 路径、完整 QEMU 参数、PID 和退出状态；调试另存连接脚本。必要原始记录留在工程的持久目录，不放在共用 ELF 所在的 `/tmp` 中。

## 固定环境与产物

课程环境已经固定GNU工具前缀`riscv64-unknown-elf-`和QEMU；OpenSBI使用课程目录自带的固件。我们直接使用上面的命令，不需要填写工具链、ELF、设备或评判参数。`make clean`只删除本地`build/`，共用运行ELF保留。源码与必要日志应保存在持久目录。

维护者并行验收时可直接调用`tools/*.py`，用`--kernel`、`--build-dir`等显式路径保存独立产物；`--help`列出维护参数。这些脚本与Make使用同一构建和启动实现，返回真实退出码。

## 文件与基础接口

- `boot/start.S` 按执行顺序集中入口、分页、运行交接、启动页表存储和固定资源汇编；`kernel.ld` 给出高半 VMA、物理 LMA、资源符号和完整保留区。
- `src/` 是我们编写内核的起点。构建自动包含其中的 `.c` 与 `.S` 文件；内核模块和内部数据结构由我们自行设计。
- `include/oslab/abi.h` 提供调用号、错误码、时间/消息/MiniFS/spawn 的线格式结构与布局断言。地址字段来自不可信用户输入，不能仅凭类型就直接解引用。
- `include/oslab/platform.h` 提供固定 RAM、UART、计时频率等机器常量。`framework.h` 声明 `oslab_main` 和固件传来的 DTB **物理**地址；保存这个值不表示我们可以在当前页表下解引用 DTB。
- `lib/sbi/` 提供 BASE 查询、TIME 设置绝对计时事件及 SRST 关机。返回值属于 SBI 错误域，不能直接当成用户系统调用 errno；学生仍负责调用时机、计时器重设和结果处理。
- `lib/heap/` 提供 `oslab_heap_alloc(size, alignment)`、`oslab_heap_free(pointer)` 与 `oslab_heap_usable_bytes()`。启动运行交接先初始化堆；请求失败返回空指针。分配器在单 hart 下保存、关闭并恢复 SIE，临界区不调度、不阻塞。我们实现物理页管理时排除整个 heap reservation，更换页表时保留已有堆对象的高位地址。
- `lib/runtime/` 提供基础 `memset` 字节填充，供正常内核代码与预编译原生对象使用；它不分配内存。声明在 `framework.h`。
- `lib/uart/` 提供 `oslab_printf` 和有界行输入库，声明在 `framework.h`。我们先实现其中的 `oslab_uart_put`、`oslab_uart_try_get`、`oslab_uart_flush`；支持库不包含 UART 驱动。它以静态归档按需链接，空入口不会因尚无 UART 而链接失败。
- `lib/virtio/gpu/` 提供驱动与统一GPU会话管理。我们实现`oslab_gpu_mmio`和DMA回调，直接调用已提供的`oslab_gpu_open/close`、`oslab_display_start/stop`与S态帧提交`oslab_display_present`；用户范围检查、复制和图形系统调用仍由自己的内核完成。
- `tools/` 与 `config/` 是工程自身的构建、启动和调试支持。固定布局、本地接口声明和 QEMU 参数已经随工程提供；普通构建不要求先执行工程外的生成器。

`include/oslab/` 按用途保存公开声明：`framework.h` 集中入口、堆、SBI、内存与串口接口，`lab_api.h` 集中实验辅助接口，`abi.h` 和 `platform.h` 保存公开类型与平台常量。`memory.h`、`user-entry.h`和`core-services.h`声明各章功能接口，`graphics.h`区分内核需要实现的设备接缝与框架提供的会话函数，`judge.h`声明测试入口。我们从 `src/main.c` 实现内核，并按自己的设计增加源码，不把声明头当成待填的模块文件。

启动链在 `boot/start.S` 中自上而下排列：OpenSBI 进入 `_start`，安装临时物理栈；`oslab_boot_after_entry` 建立 Sv39 页表、写 `satp` 并跳至高位；`oslab_boot_after_paging` 换正式栈，设置 `gp/tp/stvec`、关闭中断、清 BSS、保存 DTB 物理地址、初始化堆，最后调用 `oslab_main`。文件末尾放启动页表存储和固定资源段。`build/page_table_map.S` 是构建器从真实 ELF 生成的映射描述符，不是另一段手写启动流程。

启动描述符由首次链接 ELF 的实际 PT_LOAD 范围生成；两次链接使用等长描述符存储。高位映射覆盖必需段、正式栈、固定堆、启动页表和实际装载资源；低地址别名只覆盖内核段、栈、堆、页表及已有 ramdisk 的真实装载范围。测试 API/ELF 输入只增加高位映射，不扩张低地址 RAM 别名。代码 RX、数据 RW/NX，U 位关闭；guard 保持未映射，堆对齐内部使用安全的 2 MiB leaf，两端回退到 4 KiB。启动映射不替代我们要实现的运行期页表。

## 主动调用与检测

我们实现固定语义的功能 API，完成本实验正常初始化，再在 `oslab_main` 调用课程入口。C 声明在 `include/oslab/judge.h`。

```c
#include <oslab/judge.h>
/* 已完成本实验所需的正常初始化，放在 oslab_main 中。 */
oslab_judge_lab_1_testcase();
/* 普通入口已返回，由我们决定后续运行或正常关机。 */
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
