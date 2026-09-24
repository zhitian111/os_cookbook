# C shell

工作目录为 `user/c/apps/shell`，执行 `make all` 生成 `build/shell.elf`；工具链、`RISCV_PREFIX`、`BUILD_DIR` 和 ELF 加载前置见 [C 工程说明](../../README.md)。shell 是独立 C 实现，使用本地 syscall、mq、app 库，不调用宿主 libc。

解析器使用固定行缓冲区和固定 spawn 参数描述符数组，边界由公开 ABI 定义。接受用 ASCII 空白分隔的平坦程序名和字面参数、空行，以及唯一内建命令 `exit`；拒绝引号、转义、展开、脚本控制、多命令、路径、管道、重定向和后台执行。

在 `oslab> ` 后输入命令，字符会立即显示；按 Enter 后才执行。Backspace 可以删除末尾字符，空行按 Enter 会重新显示提示符。例如，输入 `cat notes` 并按 Enter 后，会读出文件内容，再回到提示符：

```text
oslab> cat notes
Hello from OSLab!
oslab>
```

这里假设 `notes` 已保存了 `Hello from OSLab!` 和一个换行。输入 `exit` 并按 Enter 结束 shell。

shell 创建一个私有完成队列，从 fd 0 逐字节读取、回显并编辑有界行，CR 或 LF 提交一行；连续由 shell 读取的 CRLF 只提交一次。Tab、垂直制表和换页作为一个空格显示和存储。超长行在读到行末后整行报错，随后可以输入新命令。输入结束前没有提交的内容不执行。

它用 spawn 启动非内建程序，并确认匹配的 completion 记录后再读下一行。spawn 失败会输出诊断并回到提示符；队列或输入的不可恢复错误会结束 shell。运行需要内核实现 stdin/stdout、spawn、消息队列与任务完成通知，子程序还需自身的 syscall 前置。提供的子程序为 C cat 和 Rust rm/editor；它们对应的 ELF 必须在 MiniFS 中按同名登记。行编辑由 shell 自己完成，内核 read 保留原始字节，editor 等前台程序可以使用各自的按键处理方式。

维护时可直接运行交互自测，不作为构建前置：

```sh
python3 -B -m unittest discover -s tests -v
```
