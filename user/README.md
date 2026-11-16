# 内核跑起来以后，能用它做什么

实验五写好装载和任务回收以后，可以先让一个用户程序说声你好。进自己的内核工程，用[指导书里的辅助函数](../labs/support/teaching/README.md)运行 `hello`，再试一次不带文件名的 `cat`。两次都能回到内核，退出值却一个是 0，一个是 2。

实验九开始，我们会用到同一个小文件 `notes`。

| 现在做到哪里 | 可以试什么 |
| --- | --- |
| 会挂载 MiniFS，能按名字读写 | 运行 `files`。它把 `Hello from MiniFS!` 和一个换行写进 `notes`，删除以后还会重建它 |
| 能给新任务准备参数栈 | 在同一次挂载中运行 `files-rw`，再运行 `cat-notes`，从另一个程序读回这 19 个字节 |
| 能从文件启动程序，并交接标准输入 | 进入 [shell](c/apps/shell/README.md)，键入 `cat notes`。两个词都是参数，第一个词还决定装入哪一个 ELF |
| 能连续执行几条命令 | 用 [editor](rust/apps/editor/README.md) 改文件，[cat](c/apps/cat/README.md) 读回来，[rm](rust/apps/rm/README.md) 删除 |

文件改动留在本次 QEMU 的内存里。关机再启动会重新装入初始镜像。刚进 shell 时没有 `notes`，可以用 `editor notes` 建一个。实验十的示例在进 shell 前特意运行了 `files`。

## 从哪份源码看起

[C 工程](c/README.md) 提供 shell 和 cat，[Rust 工程](rust/README.md) 提供 editor 和 rm。无论内核用哪种语言写，运行的都是这四个应用。选做实验另有 [mGBA](mgba/README.md)。

课程包已经备好程序和镜像。一般在自己的内核工程执行 `make build` 和 `make run`，检查[公开用例](../labs/README.md)时再用 `make judge`。修改用户程序时才需要单独构建这里的 ELF。它们由你的内核装入用户地址空间，不能作为宿主命令执行，也不能当作 QEMU 启动的内核。

查文件时留意两个位置。`teaching/hello-c.elf`、`teaching/hello-rust.elf` 和 `teaching/files.elf` 是课程资源目录里的名字，成品在 [teaching/artifacts](../labs/support/teaching/artifacts/)。在 shell 输入的 `cat`、`editor` 等名字，则要去当前挂载的 MiniFS 镜像里找。
