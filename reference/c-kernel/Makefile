# 编译和运行分开。切换工程后要重新构建，才能更新共用的运行文件。
.DEFAULT_GOAL := all
.PHONY: all build run debug gdb judge help
all: build

build run debug gdb judge:
	python3 -B tools/$@.py

include tools/clean.mk

help:
	@echo 'make build    构建当前工程，成功后更新 /tmp/oslab/kernel.elf'
	@echo 'make run      运行上次构建的内核。修改代码后先执行 make build'
	@echo 'make judge    运行同一内核。菜单选择评判范围，内核决定调用哪些测试'
	@echo 'make debug    暂停 QEMU，另开终端在同一目录执行 make gdb'
	@echo 'make clean    清理编译产物，保留 build/launch-* 下的运行记录'
	@echo '加 V=1 可显示详细命令，make judge V=1 还会显示原始串口输出'
