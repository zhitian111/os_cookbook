# 参考内核怎么用

做实验时，如果卡在“这一步到底该发生什么”，可以先运行同一阶段的参考内核。比如 `yield` 之后只看到内核的打印，用户程序再也没出声。先看参考程序的四行输出，找出自己少了哪一行，再去查那次切换。

手工路线可以查阅参考，报告里写明借鉴了什么。全自动路线的工作区和模型输入须排除本目录、离线文档、补丁和由它们整理出的材料。两条路线的具体要求见[实验任务书](../docs/lab-requirements.pdf)。

| 用哪种语言读 | 看各阶段源码、查符号和比较改动 | 看完整内核的一次系统调用 |
| --- | --- | --- |
| C | [C 离线文档](c-kernel/docs/index.html) | [跟着 write 走一次](c-kernel/README.md) |
| Rust | [Rust 离线文档](rust-kernel/docs/index.html) | [从 C 读到 Rust](rust-kernel/README.md) |

离线文档解压后就能打开。查一个函数时，可以先挑它最早出现的阶段。同一页能看源文件和它相对上一阶段的变化。若要查完整签名和类型说明，再进 Doxygen 或 rustdoc。

## 只看当前实验怎样完成

以实验六为例，在虚拟机的终端执行下面三行。Rust 版把路径中的 `c-kernel` 换成 `rust-kernel` 即可。

```sh
cd ~/oslab/reference/c-kernel/stages/lab6
make build
make run
```

每个阶段都有一份可以直接构建的 `src/` 和一篇短导读。启动代码和库用上两级工程里的那一份，ELF 和运行记录放在本阶段的 `build/` 里。`changes.patch` 只供对照，无需应用。

要检查结果，执行 `make judge`，通常选当前实验即可。碰到跨章节的练习，可以选已经做到的部分。

- `lab0` 和 `lab3-s` 只观察运行现象，用 `make run`。
- `lab4-pages` 展开实验四，移到“物理页 4 项”再回车。
- `lab4-map` 多了一次跨页复制。展开实验四的 `Sv39` 组，再展开 `SV39-06`，选 `main`。
- `lab4` 选整章时还差两条记录。等到 `lab4-abi`，再看这次运行的 16 条记录是否到齐。
- `lab9-mount` 展开实验九，选“挂载、换根和卸载”。这时只测内核里的三个函数。

菜单决定哪些记录参加判定。想改变实际运行的程序，要改 `oslab_main` 里的调用，再构建。

两种语言各有 18 个阶段。在实验三上篇接到三次时钟中断，再从页池拿两张页，建立两个地址空间，然后才进用户态。实验五以后先做实验九，这样实验七就有现成的文件能交给 `cat` 读。

| 读到哪一步 | C | Rust | 运行时留意什么 |
| --- | --- | --- | --- |
| 启动 | [lab0](c-kernel/stages/lab0/README.md) | [lab0](rust-kernel/stages/lab0/README.md) | 打印完最后一行启动消息，为什么会自动关机？ |
| 串口 | [lab1](c-kernel/stages/lab1/README.md) | [lab1](rust-kernel/stages/lab1/README.md) | 可以写下一个字节时，上一个字节发完了吗？ |
| 外部调用 | [lab2](c-kernel/stages/lab2/README.md) | [lab2](rust-kernel/stages/lab2/README.md) | 传入 7，回调实际拿到了几？ |
| S 态中断 | [lab3-s](c-kernel/stages/lab3-s/README.md) | [lab3-s](rust-kernel/stages/lab3-s/README.md) | 主函数没有改计数，谁把 0 变成了 3？ |
| 两张物理页 | [lab4-pages](c-kernel/stages/lab4-pages/README.md) | [lab4-pages](rust-kernel/stages/lab4-pages/README.md) | 归还 A 后，B 还在吗？ |
| 第一次换页表 | [lab4-map](c-kernel/stages/lab4-map/README.md) | [lab4-map](rust-kernel/stages/lab4-map/README.md) | 跨页写失败，前两个字节还能读到什么？ |
| U 态返回 | [lab3](c-kernel/stages/lab3/README.md) | [lab3](rust-kernel/stages/lab3/README.md) | `exit` 后的第一条指令在哪里？ |
| 页和地址空间 | [lab4](c-kernel/stages/lab4/README.md) | [lab4](rust-kernel/stages/lab4/README.md) | 先验页池和 Sv39，此时应有 14/16 条记录。 |
| 装入 ELF | [lab5](c-kernel/stages/lab5/README.md) | [lab5](rust-kernel/stages/lab5/README.md) | 为什么 `cat` 的退出值是 2？ |
| 找到文件 | [lab9-mount](c-kernel/stages/lab9-mount/README.md) | [lab9-mount](rust-kernel/stages/lab9-mount/README.md) | 卸载以后，镜像还在，能找到 `seed` 吗？ |
| 读写文件 | [lab9](c-kernel/stages/lab9/README.md) | [lab9](rust-kernel/stages/lab9/README.md) | 删掉 `notes` 后再读，错误码是多少？ |
| 用户堆和暂停 | [lab6](c-kernel/stages/lab6/README.md) | [lab6](rust-kernel/stages/lab6/README.md) | 让出处理器后，能读回先前写的 90 吗？ |
| 调度和参数 | [lab7](c-kernel/stages/lab7/README.md) | [lab7](rust-kernel/stages/lab7/README.md) | A 不让出处理器，B 还能运行吗？ |
| 补验用户指针 | [lab4-abi](c-kernel/stages/lab4-abi/README.md) | [lab4-abi](rust-kernel/stages/lab4-abi/README.md) | 读到非法地址时会不会丢掉一个字符？这里补齐 16/16。 |
| 消息队列 | [lab8](c-kernel/stages/lab8/README.md) | [lab8](rust-kernel/stages/lab8/README.md) | 用一条队列收发，谁可能收到自己发的消息？ |
| 启动应用 | [lab10](c-kernel/stages/lab10/README.md) | [lab10](rust-kernel/stages/lab10/README.md) | `cat notes` 和 `notes` 分别做了什么？ |
| 连续使用 | [lab11](c-kernel/stages/lab11/README.md) | [lab11](rust-kernel/stages/lab11/README.md) | 两千多次启动后，空闲页还剩多少？ |
| 图形与按键（选做） | [lab12](c-kernel/stages/lab12/README.md) | [lab12](rust-kernel/stages/lab12/README.md) | 只提交一个像素时，屏幕上有多大一块颜色？ |

## 运行完整内核

回到 `~/oslab/reference/c-kernel` 或 `~/oslab/reference/rust-kernel`，重新执行 `make build`，再用 `make judge` 选全部。完整内核会依次调用实验一至十二的测试，包括 131 个基础用例和 18 个选做用例。测试返回后才进入交互用的 shell。等 `OSLAB_INITIAL_TASK_READY` 后面的 `oslab> ` 出现再打字。

实验十一、实验十二和完整参考内核都会在测试结束后，给这次开机的镜像装上 [play](../labs/support/teaching/playground/README.md)。输入 `play note hello kernel` 写一张便签，再用 `cat play-note` 读出来。输入 `exit` 关机。下次启动还能读到这行字吗？

两套完整参考和两个学生工程共用 `/tmp/oslab/kernel.elf`。换工程要重新构建，构建失败时上一次的文件可能还在。别同时在两个终端里构建或覆盖它。四个工程都使用课程附带的 [OpenSBI](../firmware/opensbi/README.md)。

维护源码时，在仓库根目录执行 `make kernel-docs` 可重建两份离线文档。需要 Doxygen、工程指定的 Rust 工具链、RV64 编译目标及 Cargo.lock 对应的依赖。
