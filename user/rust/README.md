# Rust 用户程序工程

工作目录为 `user/rust`。这里提供 rm、editor 的独立 Rust `no_std` 实现、本地用户库、完整公开 ABI 声明和静态链接脚本。整个目录可以独立移动，构建不读取其他工程源码或环境 manifest。

课程 VM 和完整课程包已提供正常 ramdisk 中的应用，以及 hello/files 普通体验 ELF。我们先在选定内核工程实现所需功能，使用 `make build`、`make run`；公开验收使用 `make judge`。初次学习不需要构建本目录。普通体验程序与装载路径见[用户程序入口](../README.md)。

## 维护和扩展

修改用户应用或新增程序时，才使用下面的源码构建命令；参数只属于这个用户源码工程，不是学生内核构建步骤。

```sh
make all
make editor BUILD_DIR=build-custom
make clean
```

需要 GNU make、Python 3、rustup，以及已安装 `riscv64imac-unknown-none-elf` 目标的 `nightly-2026-09-01` Rust 工具链和随工具链提供的 rust-lld。`TOOLCHAIN`、`TARGET` 可显式覆盖；课程 ABI 要求 RV64、64 位指针和小端目标。Cargo.lock 和所有 crate 均在本工程中，正常构建使用 `--locked --offline`，无需联网或先生成绑定。

`all` 与 `build` 实际构建 rm、editor，默认输出 `build/rm.elf`、`build/editor.elf`，Cargo 中间产物保存在 `build/target`，release 去除非加载调试信息与 `.L` 临时链接标签，保留函数和对象的静态符号，以满足 MiniFS 槽容量。`BUILD_DIR` 覆盖全部本地产物目录；`clean` 清除此目录。也可以在 `apps/rm` 或 `apps/editor` 执行 `make all`，输出所在工作目录的 `build/rm.elf` 或 `build/editor.elf`。`tools/build.py` 提供同一构建入口及 `--app`、`--build-dir`、`--toolchain`、`--target` 参数。

`oslab_app::rust_app_entry!` 是实际入口：接收内核传入的 argc/argv，调用程序函数，再经 exit 结束。`linker.ld` 生成从 `0x10000` 开始、RX/R/RW 页面分离的静态 RV64 ELF；BSS 清零、固定栈和 argv 构造由加载器负责。两个程序不使用 `alloc`、brk 或 sbrk；editor 的 BSS 固定缓冲区容量来自 `oslab_app::abi::MINIFS_SLOT_SIZE`，为 102400 字节。

库职责和错误语义见 [库说明](lib/README.md)。实际运行依赖内核完成用户态切换、ELF 加载、syscall、MiniFS 和 spawn；editor 还需要 stdin。ELF 应作为 MiniFS 文件交给外部 ramdisk 工具。构建结果不代表内核功能通过；公开行为验收由`labs`中按实验组织的公开模块提供，内部 host 测试不是正常构建入口。
