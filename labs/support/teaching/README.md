# 普通运行体验的预编译输入

这些程序调用正常用户 ABI，没有评分协议。课程 VM 与完整课程包已提供成品；我们完成相应内核功能后直接运行它们，观察自己的实现。日常无需在这里编译。

| 输入的稳定逻辑名 | 用途与正常观察 | 前置 |
| --- | --- | --- |
| `teaching/hello-c.elf` | `teaching_run("hello")` 运行 C 用户程序，write 输出 `Hello, world! 来自 C 用户程序`，随后 exit(0) | 最小 ELF、用户进入、任务 create/run/join、write/exit |
| `teaching/hello-rust.elf` | `unsafe { teaching::run("hello") }` 运行 Rust 用户程序，打印问候并 exit(0) | 同上 |
| `teaching/files.elf` | 传入 `files readback` 时写入并读回就退出；无参数时创建 notes，写入并实际读回19字节 `Hello from MiniFS!\n`；删除后读取返回 ENOENT，再建并留下同样内容 | 已挂载正常 MiniFS、正常用户 file_create/write/read/delete 及上面的用户执行功能 |
| `teaching/services.elf` | 同一普通C程序按参数体验heap/yield/timer/sleep/mq-fifo/mq-recv/mq-send，所有模式有限结束 | 只需所选模式的正常功能，见下表 |
| `teaching/graphics.elf` | 提交64×64蓝帧后修改源缓冲，观察私有副本；实际打印空读和A按下/释放的完整更新，Esc可退出 | 显示/输入服务、1033/1034、sleep及正常无参ELF执行 |
| `teaching/install-play.elf`、`teaching/play.elf` | 安装器在本次挂载的镜像中创建可执行文件 `play`。从 shell 启动倒数、答题或便签，实验十二还可移动方块。操作见[游乐场](playground/README.md) | 正常用户态文件读写与前台启动；移动方块另需显示与输入 |
| 正常生产 ramdisk（链接符号访问） | 11槽混合容量镜像，含shell/editor/cat/rm、四个普通空槽、mgba、pokemon.gba与pokemon.sav | MiniFS；执行应用另需ELF、任务和argv/spawn；图形应用还需实验十二功能 |

逻辑名用于已提供的 `oslab_course_input_count/name/size/copy`，不是宿主文件路径。这些程序的成品在本模块`artifacts/`；教学ELF收入整套只读输入索引，正常大ramdisk单独链接。先查询实际字节数，再申请足够的正常可写缓冲并 copy；它只提供字节，内核自己实现装载和执行。不要把资源槽的预留容量当文件长度。

正常 ramdisk 也通过 `__ramdisk_start` 与 `__ramdisk_used_end` 链接符号直接使用，其半开区间给出实际长度35,557,376字节。文件查询返回短期借用的镜像字节，修改文件或结束挂载前应结束借用；用于稍后装载的文件先复制到自己的缓冲。

普通MiniFS修改只保存在当前QEMU的RAM镜像中，重新启动会加载初始镜像。

在 files 程序完成后，我们可以运行普通 `cat notes` 读回内容，再 `rm notes` 删除，并确认后续查询为 ENOENT。应用运行与这些结果通过正常 Task/MiniFS 和用户 ABI 得到，不需要 judge。

C/Rust 操作与前置的完整解释见实验指导书的 ELF、用户堆、调度、消息队列、MiniFS与应用章节；固定实验任务见[实验任务书](../../../docs/lab-requirements.pdf)。

## 实验六至九的运行体验

源码为[services.c](services.c)，用户调用库来自已给的`user/c/lib/{syscall,brk,mq,app}`；不使用judge记录或私有内核接口。无参数任务默认运行heap，其余模式通过正常`task_create_args`传完整argv，包含argv0：

| 完整argv | 普通现象与前置 |
| --- | --- |
| 无参，或`services heap` | sbrk增长8192B、扫描零字节、写读90/165、收缩、重新增长与恢复；需要brk、ELF、write/exit，不需要调度或argv |
| `services yield A`与`services yield B` | 两任务各做六段计算并主动yield，输出各自0至5的step；需带参任务、调度、yield、write/exit |
| `services timer A`与`services timer B` | 同样的有限计算去掉主动yield，段内无syscall；需真实TIME抢占，不规定固定AB输出序列 |
| `services sleep A`，同伴为`services timer B` | A请求200ms后输出实际tick差，B在等待期间推进；需TIME/sleep，不需要stdin |
| `services mq-fifo` | 同一个任务先发 A、B，再打印实际读回的两个字节；队列始终有数据可读 |
| `services mq-recv REQUEST REPLY`与`services mq-send REQUEST REPLY` | 接收者等request、发送者发ping并等reply、接收者回pong；需普通MQ、阻塞/唤醒和用户复制，不需要spawn或stdin |

S侧完整装载示例附在[kernel-c.h](kernel-c.h)与[kernel-rust.rs](kernel-rust.rs)，两者按同一流程：枚举实际长度→内核堆暂存ELF→正常create/create_args→释放暂存→run_once/run或直接join→分别join回收。它们只组织正常调用，学生仍实现ELF、任务、系统调用等实际功能。

工程 `src/` 中已备好装载入口。C 在 `main.c` 包含 `"teaching.h"`，Rust 在 `main.rs` 声明 `mod teaching;`。完成相应模块初始化后，C 调用 `teaching_run("heap")`，Rust 调用 `unsafe { teaching::run("heap") }`，然后在同一工程执行 `make build`、`make run`。把模式换成 `yield`、`timer`、`sleep`、`mq-fifo` 或 `mq`，即可观察刚接通的功能。实验四的整页读写独立使用 `teaching_pages.h` / `teaching_pages.rs`，调用时只需要页池与内核访问物理页的映射。

MQ示例明确由S先以owner=0建立两个队列。辅助将实际64位ID转十进制字符串，填入四项完整argv，参数描述符及字符串保持到create_args返回（此时已复制进用户栈）。先创建接收者并运行一回合，再创建发送者，run至双方结束、分别join，最后S以owner=0销毁两队列。准备失败时先删已建队列唤醒等待者，再join已建任务。S队列不会随某个U任务退出而误删，也没有假定编号或隐藏的用户地址写入。时间片可能先于recv产生一回合边界，返回本身不代表已经阻塞，后续调度继续到真实recv。

刚完成创建、写入和读取时用 `files-rw` 模式，保留实际读回的 `notes`；完成删除后，完整文件体验可调用`teaching_run("files")`或Rust的同名模式；调用前用`__ramdisk_start..__ramdisk_used_end`挂载正常镜像，用户任务join后再卸载。链接镜像不交给heap_free。完整C/Rust接入位置、命令、前置与现象在指导书的用户堆、调度、MQ、MiniFS单元。

## 维护和扩展

修改这些源码后，从课程根执行`make assets`更新完整固定输入。单独重编services可从课程根执行`make -C labs/support/teaching all`，或用`BUILD_DIR=/持久目录`保留独立产物；这只编译一个普通用户ELF，不启动内核。`build.py`将其与Hello/files一起发布到本目录`artifacts/`，输入目录始终装入全部文件，不按所选体验删减。正常应用、授权ROM、存档及ramdisk由 `tools/minifs/build_base_ramdisk.py`生产。全课程producer更新所有模块成品并重新装配完整固定集合；学生 `make build`只消费发布前已完成的这些产物。
