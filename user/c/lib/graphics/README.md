# 图形与输入用户包装（C）

本文件所在目录为 `user/c/lib/graphics`，以下命令从该目录执行。

本库已提供 RV64 用户调用包装和完整本地声明，默认关闭。仅当内核运行环境精确启用 `oslab.ext.graphics` epoch 1、revision 0、version 1.0.0 时使用；包装不实现内核功能。

编译调用者和本库源码时定义 `OSLAB_ENABLE_GRAPHICS_V1`，并加入本目录 `include`。例如：

```sh
mkdir -p build
riscv64-unknown-elf-gcc -std=c11 -O2 -ffreestanding -fno-builtin \
  -march=rv64imac -mabi=lp64 -DOSLAB_ENABLE_GRAPHICS_V1 -Iinclude \
  -c src/graphics.c -o build/graphics.o
```

产物是可与用户程序链接的对象；输入为本目录源码和头文件，不需要先运行维护生成器或检查器。失败调用返回 `-1` 并设置本库正值 errno，成功保留上次 errno。

`display_submit` 成功值严格为零；`input_read` 返回完整事件条数，空队列返回零，返回条数不能超过请求容量或协议上限。事件布局为16字节、4字节对齐、小端；显示 BGRA8888 参数和可访问缓冲区仍由内核验证。调用者负责所传指针和缓冲区的有效性。
