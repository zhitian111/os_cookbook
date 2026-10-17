# 原创图形与输入 ROM

工作目录：`labs/lab12-graphics/rom`。`course-test.S` 是课程原创 ARM7TDMI 汇编，使用仓库 [MIT 许可](../../../LICENSE)，不包含第三方游戏数据、Nintendo logo、外部 BIOS 或商业 ROM。入口分支与零填充头部组成 mGBA 0.10.5 能识别的 unfixed ROM；它面向课程模拟器，不用于实体 GBA。

课程包已经包含此 ROM，有限帧自动检测直接使用预编译成品；正常生产shell的mGBA还可加载课程另行提供的pokemon.gba。

## 维护和扩展

修改原创 ROM 时才在本目录运行：

```sh
make all BUILD_DIR="$PWD/build"
```

输入为本目录汇编、Clang 集成 ARM 汇编器和 `llvm-objcopy`；可用 `CLANG`、`OBJCOPY` 覆盖工具。默认产物是本目录 `build/course-test.o` 和 `build/course-test.gba`，`BUILD_DIR` 可改为持久目录，`make clean` 只删该目录的这两个产物。已提供的生产资源位于`../graphics-workloads/artifacts/rom/course-test.gba`；本目录单独构建不会改写它。重建后可用`cmp ../graphics-workloads/artifacts/rom/course-test.gba build/course-test.gba`对照来源。

ROM 在 240×160 mode-3 区域显示纯蓝色；按住 A 后下一帧变红，释放后变蓝。它轮询 GBA KEYINPUT 寄存器，无音频、存档或 BIOS 依赖，不承诺帧率。汇编与许可是来源依据。本目录保存原创自动测试输入。生产游戏的授权压缩输入在 `user/mgba/assets/pokemon-phantom.gba.xz`，按已获授权随课程包分发，并由统一生产流程装入生产ramdisk；它不按本目录原创ROM的MIT许可重新授权。
