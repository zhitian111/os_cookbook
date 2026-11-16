# C 用户程序

在 `oslab> ` 后键入 `cat notes`，先有一个 C 程序读入这行字，再由另一个 C 程序读文件。可以顺着下面几处看内核和应用怎样配合。

1. [shell](apps/shell/README.md) 把 `cat` 和 `notes` 分开，给 `spawn` 传程序名和一项参数描述符。
2. 内核装入 `cat`，把 2 放进 `a0`，`argv` 放进 `a1`。[start.S](start.S) 用这两个寄存器直接调用 `main`。
3. [cat](apps/cat/README.md) 从 `argv[1]` 取得文件名，调用 `file_read` 和 `write`。函数返回后，`start.S` 把 `a0` 里的退出值交给 `exit`。
4. shell 从队列取出完成记录，再读下一行。

查看 [C 用户库](lib/README.md) 可以追到每次 `ecall`。常量和结构偏移在 [oslab_abi.h](include/oslab_abi.h) 中，应用也能从 `<oslab/abi.h>` 引入它。

## 维护和扩展

课程镜像里已有两个程序。修改它们时，在本目录运行以下命令。单独重新编译不会替换已装进镜像的那一份。

```sh
make all
riscv64-unknown-elf-readelf -h -l build/cat/cat.elf
```

需要 GNU make 和 RV64 裸机工具链。默认用 `riscv64-unknown-elf-gcc`，前缀由 `RISCV_PREFIX` 指定。目标指令集为 RV64IMAC 加 Zicsr、Zifencei，ABI 为 LP64。编译只用本工程源码，不链接 libc。整个 `user/c` 可以单独移动。

| 执行位置和命令 | 文件 |
| --- | --- |
| 本目录 `make all` 或 `make build` | `build/shell/shell.elf`、`build/cat/cat.elf` |
| 本目录 `make cat BUILD_DIR=build-custom` | `build-custom/cat/cat.elf` |
| `apps/shell` 或 `apps/cat` 下 `make all` | 当前目录的 `build/shell.elf` 或 `build/cat.elf` |

`make clean` 清理当前 `BUILD_DIR`。新程序可参照 [cat 的 Makefile](apps/cat/Makefile)，列出源文件和用到的库，再引入 [app.mk](app.mk)。

在 `readelf` 的输出里，先找入口 `0x10000`，再找带有执行、只读和读写权限的 `LOAD` 段。[linker.ld](linker.ld) 让它们各占不同的 4 KiB 页面。`cat` 的大缓冲区在 `.bss`，观察读写段的 `FileSiz` 和 `MemSiz` 就能看出差别。装载器负责把多出来的部分清零，再准备用户栈和参数。
