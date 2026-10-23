#!/usr/bin/env python3
"""本工程 RV64 构建入口：完整固定资源 → 探测链接 → 真实页表描述符 → 正式链接。"""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from page_table import generate, generate_placeholder, mappings, read_elf
import tomllib

from course_paths_bootstrap import paths

PROJECT = Path(__file__).resolve().parents[1]
RESOURCE_DIR = paths.resources



def load_course_resources(args, language: str) -> None:
    """读取完整课程产物的实际对象与输入，核对固定槽容量；评判范围不筛选链接对象。"""
    directory = RESOURCE_DIR
    manifest = directory / 'link.json'
    if not manifest.is_file():
        raise ValueError(f'课程预编译资源缺失：{manifest}')
    data = json.loads(manifest.read_text())
    if data.get('schema_version') != 1 or data.get('kind') != 'complete-course-resources':
        raise ValueError('expected complete fixed course resource manifest')
    args.public_test_objects = [(directory / value).resolve(strict=True) for value in data['objects'][language]]
    # 只替换辅助TX对象，不从Rust工程取实现，也不改变任何被测UART符号。
    args.public_test_objects = [
        (PROJECT / 'lib/judge/diagnostic-uart.o').resolve(strict=True)
        if value.name.endswith('diagnostic-uart.o') else value
        for value in args.public_test_objects
    ]
    args.public_test_include_dirs = [(directory / 'include').resolve(strict=True)]
    args.ramdisk = (directory / data['ramdisk']).resolve(strict=True)
    args.testcase_elf = (directory / data['input_index']).resolve(strict=True)
    if args.ramdisk.stat().st_size > 36*1024*1024 or args.testcase_elf.stat().st_size > 8*1024*1024:
        raise ValueError('complete resources exceed fixed slots')
    print(f'Using complete fixed course resources: {manifest}', flush=True)

def command(argv: list[str]) -> None:
    """在本工程目录执行并打印构建命令；非零退出码立即终止，避免发布半成品。"""
    print('+ ' + ' '.join(argv), flush=True)
    subprocess.run(argv, check=True, cwd=PROJECT)


def build(args) -> None:
    """编译本工程代码并直接链接全部课程资源。

    probe 先使用等长占位描述符；读取其真实 PT_LOAD 后生成正式映射，再链接一次。
    两次映射必须一致，验证和反汇编成功后才原子更新 BUILD_DIR/kernel.elf 与 KERNEL。
    这只证明构建成功，空框架仍由学生在 oslab_main 实现内核功能。
    """
    build_dir = args.build_dir.resolve()
    kernel = args.kernel.resolve()
    obj = build_dir / 'obj'
    obj.mkdir(parents=True, exist_ok=True)
    cc, ld, ar, objdump = (args.riscv_prefix+s for s in ('gcc', 'ld', 'ar', 'objdump'))
    architecture = ['-march=rv64imac_zicsr_zifencei', '-mabi=lp64', '-mcmodel=medany', '-mno-relax']
    # 允许暂未接入的static练习函数保留警告；其余诊断仍作为错误。
    cflags = [*architecture, '-std=c11', '-O2', '-g', '-ffreestanding', '-fno-builtin', '-fno-common', '-fno-pic', '-fno-pie', '-fno-stack-protector', '-fno-asynchronous-unwind-tables', '-fno-unwind-tables', '-fno-ident', '-ffunction-sections', '-fdata-sections', '-Wall', '-Wextra', '-Werror', '-Wno-error=unused-function', '-Wconversion', '-Wshadow', '-Wstrict-prototypes', '-Wmissing-prototypes', '-pedantic', '-I'+str(PROJECT/'include')]
    cflags += ['-I' + str(PROJECT/'lib/virtio'/name/'include') for name in ('gpu', 'input')]
    cflags += ['-I' + str(path) for path in args.public_test_include_dirs]
    cflags += ['-I' + str(paths.teaching)]
    # freestanding 禁止宿主运行时假设；medany 允许启动期 PC 相对寻址，no-relax 固定交接序列。
    asflags = [*architecture, '-g', '-fno-pic', '-fno-pie', '-x', 'assembler-with-cpp']
    objects = []

    def compile_source(source: Path, flags: list[str]) -> Path:
        """将工程内源文件编译到对应相对目录的对象文件，避免同名源文件互相覆盖。"""
        target=obj/source.relative_to(PROJECT).with_suffix(source.suffix+'.o')
        target.parent.mkdir(parents=True,exist_ok=True)
        command([cc,*flags,'-c',str(source),'-o',str(target)])
        return target

    resource_flags=list(asflags)
    for name in ('ramdisk','testcase_elf'):
        value=getattr(args,name)
        if value is not None:
            resource=value.resolve(strict=True)
            resource_flags.append('-DOSLAB_'+name.upper()+'_PATH='+json.dumps(str(resource)))
    objects.append(compile_source(PROJECT/'boot/start.S',resource_flags))
    # 阶段版本只替换内核源码；启动、库与整套课程输入仍来自同一工程。
    sources = [args.source_dir.resolve(), *[PROJECT / name for name in ('lib/heap', 'lib/sbi', 'lib/runtime')]]
    for directory in sources:
        for source in sorted(directory.rglob('*')):
            if source.suffix in ('.c','.S'):
                objects.append(compile_source(source,cflags if source.suffix=='.c' else asflags))

    # UART 格式化/行输入库按需从 archive 提取；空入口不调用它们时，
    # 不会因为格式化库而强迫学生先实现 UART。测试固定资源中的弱接口另有未实现诊断。
    uart=[compile_source(p,cflags) for p in sorted((PROJECT/'lib/uart').glob('*.c'))]
    archive=build_dir/'liboslab_uart.a'
    if archive.exists(): archive.unlink()
    command([ar,'rcs',str(archive),*[str(p) for p in uart]])
    # 会话管理强链接，确保公开弱桩不会替代框架已经提供的实现。
    objects.append(compile_source(PROJECT/'lib/virtio/gpu/src/session.c', cflags))
    # 普通 GPU/Input 库按需提取，仍要求内核接入真实 HAL。
    # 图形用例调用同一套正常HAL与驱动接口，不依赖私有监控适配器。
    virtio = [compile_source(PROJECT/'lib/virtio'/name/'src'/('virtio_'+name+'.c'), cflags)
              for name in ('gpu', 'input')]
    virtio_archive = build_dir/'liboslab_virtio.a'
    if virtio_archive.exists(): virtio_archive.unlink()
    command([ar, 'rcs', str(virtio_archive), *[str(p) for p in virtio]])
    # 第一次链接只放等长占位；再从 probe 的实际 PT_LOAD 生成正式描述符。
    placeholder_source=build_dir/'page_table_placeholder.S'
    generate_placeholder(placeholder_source)
    placeholder=obj/'page_table_placeholder.o'
    command([cc,*asflags,'-c',str(placeholder_source),'-o',str(placeholder)])
    lflags=['-m','elf64lriscv','--no-relax','--build-id=none','-z','max-page-size=0x1000','-T',str(PROJECT/'kernel.ld')]
    probe=build_dir/'kernel-probe.elf'
    # 所有公开 API 对象固定链接；学生仍需实现接口或提供自己的功能回调。
    common=[str(p) for p in objects]+[str(path.resolve(strict=True)) for path in args.public_test_objects]+[str(archive), str(virtio_archive)]
    command([ld,*lflags,'-Map='+str(build_dir/'kernel-probe.map'),'-o',str(probe),str(placeholder),*common])
    descriptors=build_dir/'page_table_map.S'
    generate(probe,PROJECT/'config/boot_layout.toml',descriptors)
    descriptor_obj=obj/'page_table_map.o'
    command([cc,*asflags,'-c',str(descriptors),'-o',str(descriptor_obj)])
    elf=build_dir/'kernel-link.elf'
    command([ld,*lflags,'-Map='+str(build_dir/'kernel.map'),'-o',str(elf),str(descriptor_obj),*common])
    # probe/final 使用等长描述符，保证镜像布局稳定；仍比较两次真实映射，
    # 防止源码/输入改变后沿用过期边界。这里比较的是映射语义，不是构建成功标记。
    layout=tomllib.loads((PROJECT/'config/boot_layout.toml').read_text())
    if mappings(read_elf(probe),layout)!=mappings(read_elf(elf),layout):
        raise ValueError('probe and final boot mappings disagree')
    with (build_dir/'kernel.dis').open('w') as output:
        subprocess.run([objdump,'-d','-M','no-aliases,numeric',str(elf)],stdout=output,check=True)
    # 所有步骤成功后再原子替换产物；KERNEL 与本地 kernel.elf 相同时只发布一次。
    # 临时文件放在目标同目录，失败时保留之前可用的 ELF。
    destinations = {build_dir/'kernel.elf', kernel}
    for destination in sorted(destinations):
        destination.parent.mkdir(parents=True,exist_ok=True)
        descriptor, temporary=tempfile.mkstemp(prefix='.kernel-',suffix='.elf',dir=destination.parent)
        os.close(descriptor)
        try:
            shutil.copyfile(elf,temporary)
            os.replace(temporary,destination)
        finally:
            Path(temporary).unlink(missing_ok=True)
    elf.unlink()
    print(f'BUILD OK kernel={kernel} map={build_dir / "kernel.map"} core=C_REFERENCE',flush=True)


def main() -> int:
    """解析构建位置和工具参数，先读取完整资源，再执行构建并如实返回失败。"""
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel',type=Path,default=Path('/tmp/oslab/kernel.elf'))
    parser.add_argument('--build-dir',type=Path,default=Path('build'))
    parser.add_argument('--source-dir',type=Path,default=PROJECT/'src')
    parser.add_argument('--riscv-prefix',default='riscv64-unknown-elf-')
    try:
        args = parser.parse_args()
        load_course_resources(args, 'c')
        build(args)
    except (OSError,ValueError,subprocess.SubprocessError) as error:
        print(f'BUILD ERROR {error}')
        return 2
    return 0

if __name__=='__main__':
    raise SystemExit(main())
