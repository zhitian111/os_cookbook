# C cat

工作目录为 `user/c/apps/cat`，执行 `make all` 生成 `build/cat.elf`；工具链、`RISCV_PREFIX`、`BUILD_DIR` 和 ELF 加载前置见 [C 工程说明](../../README.md)。

用法为 `cat NAME`，argc 必须为 2，argv0 是内核提供的程序名，NAME 是公开 MiniFS 平坦文件名。程序一次把整个文件读入 102400 字节固定 BSS 缓冲区，再写 fd 1，对正数的部分写入继续重试；空文件没有输出。缓冲区大小直接使用公开 `OSLAB_MINIFS_SLOT_SIZE`，不使用 allocator、brk、libc 或 POSIX 文件描述符操作。

参数错误、非法名称、缺失文件、读取失败或输出失败返回非零状态，并在可用时输出有界 stdout 诊断；不假设 fd 2 可用。实际执行依赖内核完成用户 ELF 加载、argc/argv、whole-file read、stdout write 和 exit，构建成功不代表这些功能已实现。
