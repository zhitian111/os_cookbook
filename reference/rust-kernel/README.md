# Rust 参考内核

解压课程包后，可打开本工程的[离线源码文档](docs/index.html)，查阅完整内核、各实验阶段及依赖库。

本版本基于课程提供的Rust工程框架，与[C参考内核](../c-kernel/README.md)使用相同公开ABI、固定平台和测试入口。以下命令从完整课程目录（安装位置为`~/oslab`）执行。`boot/`、`lib/`、`config/`、链接脚本和工具完整保存在本工程；`src/`实现UART、陷阱、页与地址空间、ELF、任务、用户堆、MQ、MiniFS、spawn与图形接入。学生工程与公开测试编译不依赖本参考源码。

```sh
cd reference/rust-kernel
make build
make run
make judge
```

构建使用本工程源码，链接课程包预装的完整公开测试与普通输入，成功后更新`/tmp/oslab/kernel.elf`。本工程可整体移到其他持久目录，工具自动使用`~/oslab`中保留的完整课程资源，无需设置路径变量。run与judge运行同一已有ELF、平台、设备和输入；改源码后先build。`make debug`暂停CPU并提供GDB连接方式。`make clean`只清本工程build目录。

完整版本的`src/course_run.rs::run()`先完成正常前置，再主动调用实验一至十一的可返回公开入口；实验十二的图形选做入口随后执行。早期设备发现只缓存MMIO，不提前占用物理页库存；各组通过正常join、destroy和unmount释放自己的资源。测试返回后重新挂载生产MiniFS，初始化真实显示服务并进入shell。

在shell中可执行`cat`、`rm`及编辑器等真实ELF。执行`mgba`或`mgba pokemon.gba`从同一个MiniFS读取游戏ROM；方向键、Z/X、Enter、Backspace对应游戏操作，Esc退出回shell。预置`pokemon.sav`保存于本次QEMU的RAM镜像中；重新启动会重新加载初始镜像。有限演示可执行`mgba pokemon.gba --frames N`。

judge的`all → 实验 → 用例`菜单只过滤评判范围；非TTY默认全部，不读管道选择。公开登记148个测试用例，阶段与变体不重复计入测试用例总数。摘要分别展示130项基础与18项选做用例；基础全部PASS即可完成基础范围，选做未执行项仍保持`NOT_RUN`。显式选做范围按所选项单独判定，构建成功不等于功能通过。UART发送测试用例返回后继续启动；真实shutdown仍供正常shell退出使用。

`make run`没有自动结束期限。`make judge`按已开始的所选用例的catalog时限评判，等待测试输出时采用180秒等待期限；必做范围完成后的生产shell可持续交互。显式`--timeout N`是额外的整次期限，`--timeout 0`取消额外期限。

`build/launch-*`保存本次原始UART、实际平台、输入、QMP及测试用例结果。菜单取消不启动内核，Esc或Ctrl-C恢复终端。维护者可给工具显式`--kernel`和`--build-dir`保留独立持久产物；学生仍只用固定make命令。

## 运行当前实验的阶段版本

`src/`是完整内核，`stages/`保存逐章增加功能的源码。[参考路线表](../README.md#只看当前实验怎样完成)列出全部节点。比如本次正在实现实验五，可以运行：

```sh
cd ~/oslab/reference/rust-kernel/stages/lab5
make build
make run
make judge
```

本阶段只调用实验五测试，judge菜单选择实验五即可。`build/kernel.elf`与运行记录保存在当前目录。先读本阶段README中的新增、沿用和替换说明，再看`src/`；需要理解一次改动时，对照前一个阶段的同名文件。阶段共用本Rust工程的框架、库和完整课程资源，命令仍然相同。

实验六至九分别提供用户堆、调度、消息队列和MiniFS的独立章节版本。实验四先在`lab4`完成内核侧页与地址空间测试，实验七实现输入等待后再用`lab4-abi`补齐用户坏指针ABI验收。章节内核只执行当前实验测试；完整内核执行全部实验。

## 从自己正在做的实验读完整实现

先沿指导书实现自己的内核，遇到一个具体机制时再来查对应函数。只熟悉C时，可以先读[C版逐章导引](../c-kernel/README.md#按实验阅读完整实现)；若继续对照Rust版，下节列出了会用到的语言写法。下面的文件表指向根目录`src/`中的完整实现，帮助我们找到当前阶段在最终系统里的位置。阅读早期实验时先看对应的`stages/`源码，再逐步追入后续服务；每次先认清“谁调用、传入什么、成功改变什么、失败归还什么”。

框架已提供的是启动与链接、固定平台、对象堆、SBI与用户库、设备支持库及完整课程输入。它们在本工程的`boot/`、`lib/`、`config/`和工具目录中；C工程也有自己的对应副本。我们要实现的UART、trap、普通页/空间、ELF、任务和文件等功能在这里由`src/`演示。`lib/lab_api.rs`只声明正常API与课程入口，不能从一条声明得到其功能；例如`oslab_user_run`的实现应到`src/user_entry.rs`找。参考源码采用的结构与算法是阅读例子，公开头文件和`docs/spec.pdf`规定我们自己的实现须满足的行为。

| 实验 | 从哪个文件、函数读起 | 这次只追踪什么 |
| --- | --- | --- |
| 零：运行工程 | [main.rs](src/main.rs)的`oslab_main` → [course_run.rs](src/course_run.rs)的`run`；[boot/start.S](boot/start.S) | 进入高级语言入口，正常初始化后主动调用测试，再继续运行。 |
| 一：UART | [uart.rs](src/uart.rs)的`put`、`flush`、`try_get`及[main.rs](src/main.rs)的三个导出 | MMIO字节操作，以及`None`与-1怎样表达暂无输入。 |
| 二：接口与平台 | [lab_api.rs](lib/lab_api.rs)、[SBI库](lib/sbi/src/lib.rs)、[堆库](lib/heap/src/lib.rs)、[platform.rs](config/platform.rs) | 提供组件怎样经C ABI使用；对象堆、普通物理页和保留区怎样区分。 |
| 三：陷阱 | [trap.S](src/trap.S) → [trap.rs](src/trap.rs)；[user_entry.rs](src/user_entry.rs)与[raw_user.S](src/raw_user.S) | U完整帧与S同步返回保存区；未知ecall怎样继续U，exit怎样回到原S调用点。 |
| 四：页与空间 | [physical_pages.rs](src/physical_pages.rs)、[sv39.rs](src/sv39.rs)、[user_copy.rs](src/user_copy.rs) | 一页由谁持有，缺表失败怎样撤回，用户范围怎样检查。参考的临时scratch映射与指导书的静态管理映射满足相同公开语义。 |
| 五：ELF | [kernel_api.rs](src/kernel_api.rs)的`oslab_task_create` → [elf_validate.rs](src/elf_validate.rs) → [elf_loader.rs](src/elf_loader.rs) | 文件字节怎样变成`LoadedProgram`并交给任务；先跟无参Hello的write/exit。 |
| 六：用户堆 | [user_brk.rs](src/user_brk.rs)的`UserHeap::change` | break变化如何对应页增减，清零和回滚怎样完成。 |
| 七：调度 | [task.rs](src/task.rs)的`run_mode`与`switch_current`、[task_switch.S](src/task_switch.S)、[sleep.rs](src/sleep.rs) | 一次让出、抢占、睡眠或输入等待，另一个任务怎样继续。 |
| 八：消息队列 | [接收者怎样等到一条消息](stages/lab8/README.md) | 从一次空队列接收追到登记、切换、发送唤醒和读回。 |
| 九：MiniFS | [minifs.rs](src/minifs.rs)的`MiniFs`与[minifs_user.rs](src/minifs_user.rs)的`dispatch` | 镜像目录怎样变成文件操作，受检缓冲怎样进入内核。 |
| 十：应用启动 | [spawn.rs](src/spawn.rs)的`arguments`、`spawn`、`read_stdin`；[task.rs](src/task.rs)的`create_transaction`；[mq.rs](src/mq.rs) | 参数复制、私有准备、完成队列预留、任务发布和前台交接的次序。 |
| 十一：综合系统 | [resources.rs](src/resources.rs) → [spawn.rs](src/spawn.rs)的`run`；用户侧[shell](../../user/c/apps/shell/main.c)和[cat](../../user/c/apps/cat/main.c) | 一次shell启动cat：文件 → ELF → 用户调用 → exit → 完成通知 → shell重新取得前台。 |
| 十二：图形（选做） | [dma.rs](src/dma.rs)、[graphics_hal.rs](src/graphics_hal.rs)、[display_submit.rs](src/display_submit.rs)、[input.rs](src/input.rs) | 用户复制、DMA和MMIO怎样接到框架GPU与输入支持库；`main.rs`用`kernel_session!`接入已提供的会话管理，`graphics_api.rs`只交付MMIO端点和DMA回调。 |

表里的`RuntimeSpace`与其他文件导入的`runtime_space::RuntimeSpace`是同一个类型：[main.rs](src/main.rs)用`use sv39 as runtime_space`给模块取了别名。`crate::`表示从本工程模块根开始找，`mod task`通常对应`src/task.rs`，并没有第二份隐藏任务实现。

## 先把这些Rust写法译成C里熟悉的动作

我们只解释上面阅读会碰到的写法，不必先学完Rust语言。

| Rust写法 | 用C的经验怎样理解 | 在本工程中看哪里 |
| --- | --- | --- |
| `struct`、`impl T`、`fn f(&mut self, ...)` | `struct`仍是字段集合；`impl`把操作该结构的函数写在一起，`self`类似指向当前对象的参数。`&T`只读借用，`&mut T`独占可写借用；它们不复制或新建对象。 | `RuntimeSpace`及其`map_user_page`。 |
| `usize`、`u64`、`[usize; 32]` | 本RV64目标中`usize`是指针宽度无符号整数，`u64`固定64位；方括号中的32表示固定数组长度。 | `TrapFrame.x[10]`是保存的a0，`x[17]`是a7。 |
| `Option<T>`：`Some(value)` / `None` | 一个“有值”或“无值”的带标记结果；不能把所有`None`一律当成某个errno。 | `uart::try_get()`没有字符时是`None`；页分配没有空闲页也可返回`None`。 |
| `Result<T, E>`：`Ok(value)` / `Err(error)` | 像返回状态码并另外传成功输出，但成功值和错误被放在两种明确分支里。`Result<Option<usize>, Error>`还区分“有页”“耗尽”“管理出错”。 | `physical_pages::allocate`与`kernel_api.rs`的边界转换。 |
| `?`、`map_err`、`match` | `?`遇到错误立即向本层调用者返回，成功才取值继续；`map_err`只转换错误类别；`match`逐种分支处理。返回错误并不自动撤销已写入的PTE。 | `map_leaf`外层检查`result.is_err()`后显式反序归还新表。 |
| `&[u8]`、`&mut [u8]` | 类似“指针＋精确字节数”的视图，前者只读，后者可写；不是以NUL结尾的字符串，也不取得backing所有权。 | `elf_validate::parse(file)`及`user_copy::copy_in/out`。 |
| `Vec<T>`、`Box<T>`与移动 | `Vec`拥有可增长数组，`Box`拥有堆上的一个对象；把拥有的值交给另一个对象时，原位置不再负责释放它。 | `LoadedProgram.space`用`Box`保持空间地址稳定，任务随后持有整个`LoadedProgram`。 |
| `Owner`、`transfer`、`rollback(self)` | 这里既有Rust值的归属，也有OS对物理页的所有权记录。`Owner::User(id)`是内核自己记录的归属，不能靠Rust自动推断；`rollback(self)`接过程序对象，显式撤映射、归还物理页。 | `physical_pages::Owner`、`transfer`与`LoadedProgram::rollback`。 |
| `|page| { ... }` | 临时匿名函数，类似把“对这张页做什么”交给辅助函数执行。辅助函数在映射有效期间执行它，返回后撤掉临时窗口。 | `pages::with_owned(pa, owner, |page| ...)`；不能把窗口内指针保存到之后使用。 |
| `extern "C"`、`#[unsafe(no_mangle)]`、`#[repr(C)]` | 分别约定C调用方式、保留导出符号名、采用C结构布局；只有真正跨边界的结构才按公开ABI解释。`unsafe`表示调用者或实现须保证指针、映射等条件，不能代替实际检查。 | `oslab_task_create`、`lab_api.rs`中的声明及`TrapFrame`与汇编的对应布局。 |

例如`let child = alloc_table()?;`可按下面的C式伪代码阅读。这里的`allocate_table`只是解释内部辅助操作，不是新增课程API：

```c
uint64_t child;
int rc = allocate_table(&child);
if (rc != 0) return rc;
/* 只有成功后，child才是这次取得、需要管理的表页。 */
```

不过，错误返回到哪里也要跟清楚：参考`map_leaf`把准备动作放在一个临时函数体`(|| { ... })()`里；其中的`?`只让该准备过程返回错误，外层随后执行显式回滚。它在动作上相当于：

```text
result = 尝试建立新路径，并记下本次新表及父槽
若 result 是错误：
    按相反顺序撤掉本次父项，失效转换，再归还新表
返回 result
```

普通页不会因为一个Rust变量离开作用域就自动归还。阅读资源失败路径时，我们仍逐项找到`release`、`unmap`或`rollback`。`expect`/`unwrap`表示实现者认为这里必须有值，条件不成立就panic；它们不是用户非法参数的正常errno返回机制。

## 沿一次用户write读完一条动作

假设实验五的Hello已经装入，正在U态调用`write(1, buffer, count)`。我们只跟这一条调用：

1. 用户侧[syscall.h](../../user/c/lib/syscall/include/oslab/syscall.h)把调用号64放a7，参数放a0–a2，再ecall。buffer是用户VA，不能在S态当作可信指针直接读。
2. [trap.S](src/trap.S)的`oslab_trap_entry`换到本任务的内核栈，保存完整`TrapFrame`。这份帧保存的是U寄存器，不是普通C函数返回时只需保留的少数寄存器。
3. [trap.rs](src/trap.rs)的`oslab_trap_dispatch`识别来源；ELF任务走正常[syscall.rs](src/syscall.rs)的`dispatch`。实验三的同步`user_entry::handle`是另一条受控路径，处理早期未知号与exit，不能认为所有U调用都会在那里完成。
4. `dispatch`读取保存的a7和a0–a2；可返回ecall的sepc前进4字节一次，然后到[spawn.rs](src/spawn.rs)的`write`。这里先检查fd，再让[user_copy.rs](src/user_copy.rs)的`validate`完整检查用户范围，随后逐块`copy_in`到内核缓冲，交给`uart::write`。
5. 子系统的`Result`在系统调用边界变成字节数或负errno，写回`frame.x[10]`。函数的普通返回先回陷阱汇编；汇编恢复帧中的用户寄存器，最后sret才让U从ecall之后继续。

如果这次是exit，我们在`task::exit`处停止追踪旧U返回：它记下终态，切离任务栈与根，再由`reap_exited`/join完成回收。同步`oslab_user_run`则使用`user_entry::finish → oslab_raw_user_resume → ret`接回原S调用。这两条参考路径使用相同的保存/恢复原理，接续的内核调用链不同。

读完后，我们回到自己的C或Rust工程实现同一个动作。私有结构不必逐字段照搬；公开结果、边界检查、失败时的旧状态和资源归属仍按任务书与规范完成。

## 用GDB观察一次执行

在当前完整工程或阶段目录先`make build`，再`make debug`。保留启动终端，另开终端进入同一目录执行`make gdb`；工具加载本次ELF并连接本次QEMU，在`oslab_main`停下。可用`info registers pc sp`、`x/6i $pc`与`si`观察指令，或结合源码行号使用`list`、`next`。结束时在GDB中`detach`、`quit`，再回启动终端按Ctrl-C关闭QEMU。完整的短教程在`docs/lab-manual.pdf`“实验零”的“可选调试：用GDB停住内核，再走几步”。

各阶段的`changes.patch`可直接阅读前后源码变化；[从实验十二到完整参考](stages/to-complete.patch)展示最后怎样组织全量调用。阶段源码已经齐备，直接进入目录构建，无需应用补丁。
