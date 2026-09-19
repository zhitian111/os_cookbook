# C 用户程序工程

工作目录为 `user/c`。这里提供 shell、cat 的独立 C 实现、用户态调用库、公开 ABI 声明，以及 argc/argv 启动和静态链接脚本。可以把整个 `user/c` 移到其他目录；构建只读取本工程源码，不读取仓库级生成目录或环境配置。

课程 VM 和完整课程包已提供正常 ramdisk 中的应用，以及 hello/files 普通体验 ELF。我们先在选定内核工程实现所需功能，使用 `make build`、`make run`；公开验收使用 `make judge`。初次学习不需要构建本目录。普通体验程序与装载路径见[用户程序入口](../README.md)。

## 维护和扩展

修改用户应用或新增程序时，才使用下面的源码构建命令；参数只属于这个用户源码工程，不是学生内核构建步骤。

```sh
make all
make cat BUILD_DIR=build-custom
make clean
```

需要 GNU make 和 RV64 GNU 裸机工具链，默认 `riscv64-unknown-elf-gcc`；可通过 `RISCV_PREFIX` 指定等价工具链前缀。目标为 RV64IMAC、Zicsr、Zifencei、LP64，不链接 libc、动态库或宿主运行库。`all` 与 `build` 构建两个程序，默认产物为 `build/shell/shell.elf` 和 `build/cat/cat.elf`；`BUILD_DIR` 指定本地对象和 ELF 目录，`clean` 清除此目录。

也可以在 `apps/shell` 或 `apps/cat` 工作目录执行 `make all`，默认产物分别为 `build/shell.elf` 或 `build/cat.elf`。新增程序可按这两个 Makefile 登记自身源文件和实际需要的库源文件，再包含 `../../app.mk`。

`start.S` 接收内核传入的 a0=argc、a1=argv，调用 `main`，再把返回状态交给 exit。`linker.ld` 生成入口为 `0x10000` 的静态 RV64 ET_EXEC，RX、R、RW 段位于分开的 4 KiB 页面；BSS 由加载器清零，固定用户栈与 argv 由内核创建。新段需要在链接脚本中明确归属。

公共 wire 类型和常量来自本地 `<oslab/abi.h>`（包装完整 `<oslab_abi.h>`），头文件包含大小、对齐和字段偏移断言。调用声明按职责位于 `lib`，见 [库说明](lib/README.md)。MiniFS 正式槽容量为 102400 字节，cat 使用公开 `OSLAB_MINIFS_SLOT_SIZE` 声明固定 BSS 缓冲区。

构建成功只证明工具链与静态 ELF 接口可用。实际执行需要内核实现用户态切换、ELF 加载、syscall 与各程序所需的 MiniFS、spawn、消息队列。程序应作为 MiniFS 文件输入交给 ramdisk 工具，不能作为内核直接用 QEMU 启动。公开行为验收由`labs`中按实验组织的公开模块提供；本工程不把内部验证脚本作为构建前置。
