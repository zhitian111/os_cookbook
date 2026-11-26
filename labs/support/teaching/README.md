# 在内核里单独跑一个程序

刚写好 ELF 装载，先让一个用户程序打印一句话。进自己的内核工程，选对应的写法。调用之前要能创建一个任务，进入用户态，处理 `write`、`exit`，并回收这个任务。

- C 在 `src/main.c` 包含 `"teaching.h"`，在 `oslab_main` 里调用 `int32_t rc = teaching_run("hello");`。
- Rust 在 `src/main.rs` 声明 `mod teaching;`，在 `oslab_main` 里调用 `let result = unsafe { teaching::run("hello") };`。

调用时应当没有别的活动任务。保留后面的关机代码，执行 `make build` 和 `make run`。下面是 C 内核的输出。

```text
Hello, world! 来自 C 用户程序
[hello] join=0 reason=1 status=0
```

第一行来自 [用户程序](hello.c)。第二行是内核取回结果后写的。`join=0` 表示回收成功，`reason=1` 表示用户主动退出，`status=0` 是这个程序给出的退出码。换成 `"cat"` 再运行一次，最后一个数就会变成 2。没有给文件名，`cat` 应该打印用法。

这些程序可以反复用来试自己的实现。它们都不计分。要跑用例，在内核里调用《实验任务书》列出的入口。

## 把 hello 换成什么

| 实验 | 传给辅助函数的名字 | 看哪里 |
| --- | --- | --- |
| 五 | `hello`、`cat` | 自己选的语言编写的问候程序退出 0。两边都用同一个 C 版 `cat`，无参数退出 2。 |
| 九 | `files` | 先挂载课程镜像。程序创建 `notes`，写入并读回 19 字节，删除后再读一次，最后重建文件。无须参数栈。 |
| 六 | `heap` | 用户堆增加两页，首尾写入 90 和 165。收缩后再申请，应读到 8192 个零。 |
| 七 | `files-rw`，接着 `cat-notes` | 从一份没有 `notes` 的镜像开始。前者写入并读回，后者按参数 `cat notes` 读取。两次调用之间保留同一份挂载。 |
| 七 | `yield` | A、B 各运行六段，每段结束主动让出。 |
| 七 | `timer` | 去掉主动让出。比较开启时钟抢占前后各段的先后次序。 |
| 七 | `sleep` | A 请求睡眠 200 毫秒。B 能在这段时间里继续计算。 |
| 七 | `read` | A 等串口，B 反复让出四秒。按小写 `q`，看看 A 在哪一行收到字节 113。 |
| 八 | `mq-fifo` | 同一个任务先后发送 A、B，再把实际收到的两个字节打印出来。 |
| 八 | `mq` | 两个任务用两条队列收发 `ping` 和 `pong`。 |
| 十一 | `install-play` | 挂载后、启动 shell 前安装 `play`。用法见[游乐场](playground/README.md)。 |
| 十二 | `frame` | 开启显示后交一幅蓝色图，再把用户数组改红。用户程序退出了，屏幕上还应是蓝色。 |
| 十二 | `graphics` | 启动键盘和显示，保留时钟与 `sleep`。在图形窗口轻按 A 再松开，串口打印按下、同步、松开、同步四条记录。 |

`read` 要求已经能设置前台、按时钟检查串口并唤醒等输入的任务。单独执行 `make run`，看到 B 开始就按键，不用回车。再启动一次，等 B 结束才按键。两次都能读到同一个字节，但输出的顺序不同。若一直没人按键，A 就一直等。改用自动输入的用例以前，先取掉这个调用。

如果 `files` 和 `files-rw` 都要试，分两次启动。它们都会创建 `notes`。在同一份镜像上接着创建同名文件，第二次会返回 `-17`。

## 暂停在两个系统调用之间

实验六还会直接装入 [`teaching/pause.elf`](pause.c)。它申请一个字节，写入 90，调用 `yield`。我们想在让出和恢复之间看一眼内核，因而这次自己调 `oslab_task_run_once`，随后再 `join`。完整示例在指导书的“让程序停在两次申请之间”一节。辅助函数不接受 `"pause"` 这个名字。

## 顺着调用找源码

- [kernel-c.h](kernel-c.h) 和 [kernel-rust.rs](kernel-rust.rs) 负责查找课程输入、创建任务、运行和回收。创建成功后，内核就得能放开暂存 ELF 的那块内存。`mq` 用到的两条队列由 S 态创建，队列号以十进制字符串传到用户栈里。
- [services.c](services.c) 里有用户堆、调度和消息的例子。[files.c](files.c) 操作文件。[graphics-demo.c](graphics-demo.c) 提交画面、读回按键。
- [pages-c.h](pages-c.h) 和 [pages-rust.rs](pages-rust.rs) 供实验四单独使用，帮助内核访问页池。哪些页空闲、哪些已经分配，仍由自己的页分配器记录。

`teaching/hello-c.elf` 这样的名字用在 `oslab_course_input_copy` 里。无参数的 `cat` 取自 `lab11-integration/assets/cat.elf`，因此实验五还没挂载文件系统就可以试它。

挂载时用链接符号 `__ramdisk_start` 到 `__ramdisk_used_end` 的半开区间。它指向能写入的 MiniFS 镜像。`lookup` 返回的文件内容借自这份镜像，写文件、删除或卸载之前要结束借用。下次运行内核会重新载入初始镜像。

课程包已经备好程序。维护者修改源码后，在维护仓库根目录执行 `make assets` 更新内核将要用到的输入。
