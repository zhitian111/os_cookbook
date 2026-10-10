# MiniFS 镜像工具

MiniFS 的每个 64 字节目录项保留独立的预分配槽偏移与容量。创建普通文件时只使用与头部 `slot_size` 相同容量的空槽；删除文件时保留槽几何。镜像在挂载前完整校验，数据只在本次运行的内存中保存。格式见[文件系统规范](../../docs/spec.pdf)，生产配置见[公开镜像清单](manifests/base-production.toml)。

课程包已经提供正常镜像，学生构建与运行内核直接使用预编译成品。以下是维护者修改输入或制作自定义镜像时使用的命令。

## 构建正常 ramdisk

从仓库根执行：

```sh
PYTHONPATH=. python3 -B -m tools.minifs.build_base_ramdisk --output build/base-ramdisk
```

需要固定 RV64 GNU 工具链、Rust `nightly-2026-09-01` 与裸机 target。构建器编译 C/Rust 四个普通应用和用户态 mGBA，解压 `user/mgba/assets/pokemon-phantom.gba.xz` 到构建目录，将 ROM 与初始全 `0xff` 的 128 KiB Flash 存档写进专用槽。原始压缩包只读，构建过程不修改它。

生产镜像为 11 项：前四项 `shell`、`editor`、`cat`、`rm`，后四项为普通 100 KiB 空槽，接着是 1 MiB 的 `mgba`、32 MiB 的 `pokemon.gba`、128 KiB 的 `pokemon.sav`。镜像总长 35,557,376 字节。构建器直接按该清单计算槽偏移和镜像长度，`mkfs` 校验格式后原子替换输出。构建、校验不构成 QEMU 运行证据。

以上命令的输出为`build/base-ramdisk/ramdisk.img`。维护仓根的`make assets`在自己的构建目录生产同一镜像，并发布到`labs/support/teaching/artifacts/ramdisk.img`，完整课程资源由`link.json`引用该发布成品；正常内核按镜像实际长度链接。通用测试输入索引不收录这份大镜像。内核堆仍为 16 MiB，ROM 由用户态 mGBA 通过文件调用读取到用户页。

## 制作和检查自定义镜像

清单显式列出容量及输入；省略 `slot_sizes` 表示所有槽使用 `slot_size`。文件可用可选的 `slot` 选择专用槽。

```toml
schema_version = 1
format = "oslab.minifs.mkfs-input.v2"
entry_count = 3
slot_size = 4096
slot_sizes = [4096, 8192, 4096]

[[files]]
name = "demo"
source = "inputs/demo.elf"
slot = 1
```

`source` 相对于清单目录。保存为 `inputs.toml` 并准备输入文件后，在仓库根运行：

```sh
PYTHONPATH=. python3 -B -m tools.minifs.mkfs --manifest inputs.toml --output image.img
PYTHONPATH=. python3 -B -m tools.minifs.fsck --image image.img --entry-count 3 --slot-size 4096 --slot-sizes 4096,8192,4096
```

`view`使用同样的容量参数，提供`list`、`stat`、`extract`。例如从课程根执行：

```sh
PYTHONPATH=. python3 -B -m tools.minifs.view --image image.img --entry-count 3 --slot-size 4096 --slot-sizes 4096,8192,4096 list
```

`stat NAME`查看一个文件，`extract NAME --output PATH`提取文件；完整参数可运行`python3 -B -m tools.minifs.view --help`查看。`mkfs` 写出前检查名称、槽位和文件大小；`fsck` 只读检查格式与容量，错误中给出字节位置。小型原创课程 ROM 的自动测试使用独立测试镜像，不占生产镜像的普通空槽。

