# C 参考内核

解压课程包后，可打开本工程的[离线源码文档](docs/index.html)，查阅完整内核、各实验阶段及依赖库。

这是用课程提供的 [C 工程框架](../../kernel/c-kernel/README.md)完成的参考实现。启动汇编、链接脚本、固定堆、SBI封装、控制台库和设备支持库仍由工程框架提供；`src/`实现本课程要求的内核功能。另一份 [Rust 参考内核](../rust-kernel/README.md)与它使用相同公开API、用户ABI、课程输入和测试入口。我们可以选择熟悉的语言，按自己正在做的实验查阅实现。

从完整课程目录运行（默认位置为`~/oslab`）：

```sh
cd ~/oslab/reference/c-kernel
make build
make run
```

查看公开测试的判定结果时执行：

```sh
make judge
```

`build`编译本工程源码，链接整套预编译课程资源，成功后更新共用的`/tmp/oslab/kernel.elf`。`run`与`judge`运行这个已有ELF，修改代码或切换到另一份内核后，先重新`make build`。两个参考版本及学生工程不能同时构建、覆盖这个共用ELF。整个C参考工程也可移动到其他目录；保留`~/oslab`中的完整课程资料即可继续构建和运行。

## 运行当前实验的阶段版本

`src/`是完整内核，`stages/`保存逐章增加功能的版本。[参考路线表](../README.md#只看当前实验怎样完成)列出全部节点。比如本次正在实现实验五，可以运行：

```sh
cd ~/oslab/reference/c-kernel/stages/lab5
make build
make run
make judge
```

本阶段只调用实验五测试，judge菜单选择实验五即可。`build/kernel.elf`与运行记录保存在当前目录。先读本阶段README中的新增、沿用和替换说明，再看`src/`；需要理解一次改动时，对照前一个阶段的同名文件。每个阶段使用本C工程的框架、库和完整课程资源，命令仍然相同。

实验六至九分别提供用户堆、调度、消息队列和MiniFS的独立章节版本。实验四先在`lab4`完成内核侧页与地址空间测试，实验七实现输入等待后再用`lab4-abi`补齐用户坏指针ABI验收。章节内核只执行当前实验测试；完整内核执行全部实验。

## 完整内核：从公开测试继续进入自己的系统

[main.c](src/main.c)的`oslab_main`先安装陷阱、准备设备窗口映射并发现设备；这一阶段尚未启动占用普通页的输入服务。内核依次调用实验一至十一的公开入口，再初始化键盘输入并运行实验十二的图形选做入口。各组测试通过正常API归还资源、返回调用处；内核继续启动显示服务，重新挂载生产MiniFS并装载`shell`。这个安排让前面的完整页池检查不受常驻设备占页影响；学生也可以在检查前安全停止相应服务，自行组织初始化与调用时机。`judge`菜单的`all → 实验 → 用例`只选择观察哪些输出，实际调用顺序由这段内核代码决定。

串口会出现`OSLAB_REFERENCE_KERNEL_READY`、`OSLAB_INITIAL_TASK_READY`等启动标记，随后是shell提示符。我们可以在shell中运行`cat`、`rm`和`editor`，也可以执行：

```text
mgba pokemon.gba
```

图形窗口中的方向键、Z/X、Enter、Backspace用于游戏操作，Esc退出回shell。`pokemon.sav`保存在本次QEMU运行的RAM镜像中；重启会重新载入初始文件。有限帧运行可用`mgba pokemon.gba --frames N`。输入`exit`结束shell并正常关闭QEMU。

`make run`默认不限时。`make judge`对已开始的所选用例采用catalog中的期限，等待测试输出时默认180秒；取得所选范围的完整结果后，shell仍可持续使用。`build/launch-*/`保存原始串口、平台与输入信息、QMP记录和测试用例结果。C版本的功能验收以实际运行产生的这些结果为准，构建成功只说明源码和资源能够链接。

按当时的实验编排，2026-10-17在开发宿主的RV64 QEMU 11.1.1上，在线`judge all`通过148项语义用例、198个阶段/变体，随后完成shell文件编辑、读取、删除和32MiB Pokémon ROM运行60帧，返回shell并正常关机。本轮结果来自开发宿主；课程VM及下载包尚未更新。

## 按实验阅读完整实现

先看自己当前要完成的动作，再沿调用追踪状态与资源变化。下表指向根目录`src/`中的完整实现，可以用来查阅当前阶段在最终系统里的位置。只看本章的实现时，先进入对应`stages/`目录，避免一开始就追进后续服务。公开头文件与[功能规范](../../docs/spec.pdf)规定应当满足的语义，参考实现展示其中一种组织方式。

| 实验 | 从哪里读起 | 这次追踪什么 |
| --- | --- | --- |
| 零：启动工程 | [main.c](src/main.c)的`oslab_main`、[boot/start.S](boot/start.S) | 框架怎样准备栈、BSS、启动页表和固定堆，再进入C入口。 |
| 一：UART | [main.c](src/main.c)的三个`oslab_uart_*`函数 | 一个字节怎样通过MMIO发送、接收；无输入时返回-1。 |
| 二：接口与平台 | [framework.h](include/oslab/framework.h)、[platform.h](include/oslab/platform.h)、[lib/sbi](lib/sbi)、[lib/heap](lib/heap) | 正常C接口怎样调用提供组件；固定堆、普通页与设备窗口怎样区分。 |
| 三：陷阱 | [trap.S](src/trap.S)、[trap.c](src/trap.c)、[user_entry.c](src/user_entry.c)、[raw_user.S](src/raw_user.S) | U寄存器帧与S续执行保存区各留住什么；exit怎样回到原S调用处。 |
| 四：页与空间 | [memory.c](src/memory.c)的`physical_alloc`、`map_leaf`、`space_destroy`、`user_validate` | 页归属、映射失败回滚和受检用户访问。 |
| 五：ELF | [elf.c](src/elf.c)的`elf_load` → [task.c](src/task.c)的`task_create_program`与`task_entry` | ELF段和BSS怎样进入新空间；先跟Hello的write/exit。 |
| 六：用户堆 | [memory.c](src/memory.c)的`oslab_space_brk` | break按字节变化，映射按页增减；失败后撤回本次分配。 |
| 七：调度 | [task.c](src/task.c)、[task_switch.S](src/task_switch.S)、[services.c](src/services.c)的`read_input` | 一次让出、抢占、睡眠或输入阻塞；另一个任务怎样继续。 |
| 八：消息队列 | [接收者怎样等到一条消息](stages/lab8/README.md) | 从一次空队列接收追到登记、切换、发送唤醒和读回。 |
| 九：MiniFS | [minifs.c](src/minifs.c)与[services.c](src/services.c)的文件调用 | 镜像怎样挂载，文件怎样整写、短读、删除与卸载。 |
| 十：应用启动 | [services.c](src/services.c)的`spawn`、`commit_foreground`、`services_task_exit`；[mq.c](src/mq.c)的完成绑定 | 用户参数先完整复制，私有装载后预约完成通知并转交stdin；子任务退出时归还输入并通知父任务。 |
| 十一：综合系统 | [services.c](src/services.c)的`services_run_shell`，以及用户侧[shell](../../user/c/apps/shell/main.c)、[cat](../../user/c/apps/cat/main.c) | MiniFS内容 → ELF装载 → 用户文件调用 → 退出与完成通知 → shell继续接受命令。 |
| 十二：图形与输入（选做） | [dma.c](src/dma.c)、[graphics.c](src/graphics.c) | 普通页怎样交给DMA，用户像素和设备事件怎样接到框架驱动库；GPU会话状态由`lib/virtio/gpu/src/session.c`统一维护。 |

### 先认清这些对象的关系

- `Space`拥有一个用户地址空间的页表和用户页；高位框架映射由所有空间共享。`memory.c`中的页归属记录保证一张页只由当前持有者释放。
- `loaded_program`保存`Space`、入口、用户栈和argc。`elf_load`先完整准备它，`task_create_program`提交成功后再交给一个任务。
- `task`拥有装载结果和独立内核栈。就绪队列只存任务槽号；阻塞、唤醒和退出改变任务状态，实际切换由`task_switch.S`保存或恢复S态续执行位置。
- MQ的`queue`持有消息、FIFO等待者和可选完成绑定。记录完整复制给用户后才出队；绑定保留一个完成通知的位置。
- MiniFS的`root`借用调用者镜像。目录项对应固定数据槽，文件写入最后提交长度；卸载只解除借用。测试根卸载后，`services_run_shell`显式重新挂载链接的生产镜像。

### 沿一次用户write追踪调用

1. 用户库把64放入a7，fd、用户地址、字节数放a0–a2，再执行ecall。
2. `trap.S`切到任务内核栈并保存完整陷阱帧；`trap.c`识别用户调用，返回PC前进一次。
3. `services_syscall`进入`write_output`，先检查fd和完整用户范围，再逐块复制到内核缓冲，交给`uart_write`。
4. 字节数或负errno写入保存的a0；汇编恢复用户寄存器并sret，程序从ecall之后继续。

exit会在记录终态后切离旧任务的栈和页表。调度器在安全位置回收用户资源；需要由S调用者读取退出结果的任务保留到join。我们阅读失败路径时，也逐项确认本次取得的页、表、完成关联和输入归属有没有归还或保持原样。

图形接入只在`graphics.c`实现`oslab_gpu_mmio`、用户帧检查/复制与Input事件处理。`oslab_gpu_open/close`和`oslab_display_start/stop`已经由框架提供，完整版与实验十二阶段都复用同一实现，不另维护会话标志。

## 用GDB观察一次执行

在当前完整工程或阶段目录先`make build`，再`make debug`。保留启动终端，另开终端进入同一目录执行`make gdb`；工具加载本次ELF并连接本次QEMU，在`oslab_main`停下。可用`info registers pc sp`、`x/6i $pc`与`si`观察指令，或结合源码行号使用`list`、`next`。结束时在GDB中`detach`、`quit`，再回启动终端按Ctrl-C关闭QEMU。完整的短教程在`docs/lab-manual.pdf`“实验零”的“可选调试：用GDB停住内核，再走几步”。

各阶段的`changes.patch`可直接阅读前后源码变化；[从实验十二到完整参考](stages/to-complete.patch)展示最后怎样组织全量调用。阶段源码已经齐备，直接进入目录构建，无需应用补丁。
