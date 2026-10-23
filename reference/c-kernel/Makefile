# 固定课程环境：构建自身代码，run/judge读取同一已有ELF和完整课程资源。
.DEFAULT_GOAL := all
.PHONY: all build run debug gdb judge clean help
all: build

build run debug gdb judge:
	python3 -B tools/$@.py

clean:
	rm -rf -- build

help:
	@echo 'make build：编译当前工程；成功后更新 /tmp/oslab/kernel.elf。'
	@echo 'make run：直接运行已有内核；修改代码后先重新 build。'
	@echo 'make judge：选择 all → 实验 → 用例的评判范围；实际调用由内核决定。'
	@echo 'run/judge 使用相同平台、完整资源和输入；未调用的所选用例为 NOT_RUN。'
	@echo 'make debug：暂停QEMU；另开终端make gdb连接调试；make clean：清理本地build目录。'
