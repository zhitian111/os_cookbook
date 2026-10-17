# 课程 mGBA 图形与输入应用

本目录把固定的 mGBA 0.10.5 组件编成 RV64 用户 ELF。课程包已提供预编译ELF及正常镜像，完成选做图形功能后即可从生产shell运行。程序本身不内嵌 ROM；在 shell 输入 `mgba` 会读取正常 MiniFS 的 `pokemon.gba`，也可输入 `mgba pokemon.gba`。测试用原创 ROM 可用 `mgba course-test.gba --frames 50` 在独立 MiniFS 测试镜像上有限运行。修改本应用时，维护者从完整课程目录执行：

```sh
make -C user/mgba all
```

程序使用公开文件调用读入 ROM。原始 Pokemon ROM 长 33,554,188 字节，用户缓冲区预留 32 MiB 并填 `0xff`，向 mGBA 暴露填充后的 32 MiB 大小，避免上游非二次幂路径再复制一份。mGBA ELF 小于 1 MiB；内核无需为 ROM 分配 32 MiB 堆缓冲。`--frames N` 限制运行帧数，普通交互用 Esc 正常退出并回到 shell。

方向键对应方向，A/Z 对应 GBA A，B/X 对应 B，Enter 对应 Start，Backspace 对应 Select，Q/E 对应 L/R。程序逐帧提交 240×160 BGRA8888 画面。真实 BIOS SWI、FLASH1M 与 RTC 的组件路径已接入；RTC 从固定的 2026-01-01 UTC 起按模拟帧推进。

生产镜像预置 `pokemon.sav` 128 KiB 全 `0xff`，mGBA 通过同名 MiniFS 文件保存 Flash。存档在当前 QEMU 内存会话可重新读取；重启 QEMU 后镜像会恢复初始内容。画面、按键、存档继续游戏的结论以实际 QEMU 交互验证为准。

构建输入包括固定 `sources.txt`、本目录 runtime 和用户代码、`user/c` 启动及公开 syscall、文件、brk、图形包装器。默认 `BUILD_DIR` 是本目录 `build`；`TEXT_ORIGIN` 可覆盖用户 ELF 的 `0x200000` 文本基址。上游版本与许可见 [UPSTREAM.md](UPSTREAM.md)。
