# Rust mini-vi editor

工作目录为 `user/rust/apps/editor`，执行 `make all` 生成 `build/editor.elf`。工具链、`TOOLCHAIN`、`TARGET`、`BUILD_DIR` 和静态 ELF 前置见 [Rust 工程说明](../../README.md)。程序使用本地 app 库独立构建，采用 Rust `no_std`，不使用 alloc 或 brk/sbrk。

用法为 `editor NAME`，NAME 为 MiniFS 平坦 ASCII 文件名。程序读入已有文件；新文件名立即创建空文件。文件缓冲放在全局 BSS，容量为公开 `MINIFS_SLOT_SIZE` 的 102400 字节。正文按文件字节编辑，保存使用一次 whole-file write。

默认终端为 GNOME Terminal，运行前将窗口扩大到至少30列、30行。界面固定为 **30列×30行**：前28行显示正文，第29行显示模式、修改标记和文件名，第30行显示命令或提示。`*` 表示自上次成功保存以来发生过修改，`-` 表示干净。长文件和长行分别垂直、水平滚动；Tab保留原文件字节，显示到下一个4列制表位。已有的控制字节和非ASCII字节显示为 `?`，保存时保留原字节。运行进入备用屏幕，退出恢复主屏幕与光标。

| 模式 | 输入 | 操作 |
| --- | --- | --- |
| NORMAL（打开时的模式） | `h/j/k/l` 或方向键 | 左/下/上/右移动；不越过行边界 |
| NORMAL | `0`、`$` | 当前行首、最后一个正文字符（空行停在行首） |
| NORMAL | `i`、`a` | 在当前位置、当前字符之后进入INSERT |
| NORMAL | `o` | 在当前行下方新建空行并进入INSERT |
| NORMAL | `x`、`dd` | 删除当前正文字符、删除当前行；`x`不删除行末换行 |
| NORMAL | `:` | 进入COMMAND |
| INSERT | 可打印ASCII、Tab、CR或LF | 在光标处插入；连续CRLF只产生一次换行 |
| INSERT | BS (`08`) 或 DEL (`7f`) | 向前删除一个文件字节，可跨行 |
| INSERT | 方向键 | 移动光标并保留INSERT |
| INSERT或COMMAND | Esc | 立即返回NORMAL；COMMAND取消当前命令 |
| COMMAND | Enter、BS或DEL | 执行命令、删除命令末字节 |

COMMAND支持 `:w` 保存、`:q` 在干净时退出、`:q!` 放弃改动退出、`:wq` 保存成功后退出。有改动时 `:q` 显示 `editor: unsaved; use :w/:q!`，继续编辑；保存失败显示 `editor: save failed`，保留缓冲和修改标记。容量满时拒绝插入并显示 `editor: full`，原缓冲不变。普通模式删除行尾字符后，光标移到前一字符；此时 `a` 可以在行末补写新字符。

方向键支持终端常见CSI（`Esc [ A/B/C/D`）和SS3（`Esc O A/B/C/D`）序列。课程stdin使用阻塞read：收到Esc当下切回NORMAL，完整方向键后续字节到达后才恢复原模式和光标并移动。未知CSI/SS3序列整段忽略；Esc紧邻的 `[`、`O` 保留给终端前缀，不提供Alt键映射。旧版Ctrl-R/L/S/Q编辑协议已由三模式界面替换。

例如创建两行文字：`editor note`，按 `i` 输入第一行，按Enter输入第二行，按Esc，再输入 `:wq` 并按Enter。shell随后可用 `cat note` 读取保存的实际字节。

读取、创建、输入与输出失败返回非零状态；未保存改动时输入EOF也返回非零状态。运行需要内核实现用户加载、argc/argv、MiniFS whole-file操作、stdin/stdout和exit。实际终端交互、保存与返回shell的测试要求见[实验任务书](../../../../docs/lab-requirements.pdf)。
