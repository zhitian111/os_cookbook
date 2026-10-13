#!/usr/bin/env python3
"""维护者预编译普通教学输入；学生make build只消费既有成品。"""
from pathlib import Path
import argparse
import json
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT/'labs/support/judge/host'))
sys.path.insert(0, str(ROOT/'labs/tools'))
from workload_build import audit, c_input, rust_inputs


def build(output, prefix):
    output.mkdir(parents=True, exist_ok=True)
    stage = output.parent/'build'
    c = c_input(HERE/'hello.c', 'hello-c', stage/'c', prefix)
    rust = rust_inputs(HERE/'rust/Cargo.toml', ['hello-rust'], stage/'rust', prefix)['hello-rust']
    files = c_input(HERE/'files.c', 'files', stage/'files', prefix)
    services = stage/'services/services.elf'
    subprocess.run(['make', '-C', str(HERE), 'all',
                    'BUILD_DIR='+str(services.parent), 'RISCV_PREFIX='+prefix], check=True)
    audit(services)
    graphics = stage/'graphics-demo/graphics.elf'
    subprocess.run(['make', '-C', str(HERE), 'all', 'APP_NAME=graphics',
                    'BUILD_DIR='+str(graphics.parent), 'RISCV_PREFIX='+prefix], check=True)
    audit(graphics)
    programs = [c, rust, files, services, graphics]
    play = stage/'play/play.elf'
    for name in ('play', 'install-play'):
        elf = stage/name/(name+'.elf')
        subprocess.run(['make', '-C', str(HERE/'playground'), 'all', 'APP_NAME='+name,
                        'BUILD_DIR='+str(elf.parent), 'PLAY_ELF='+str(play),
                        'RISCV_PREFIX='+prefix], check=True)
        audit(elf)
        programs.append(elf)
    for path in programs:
        shutil.copyfile(path, output/path.name)
    data = {'schema_version': 1, 'kind': 'normal-teaching-inputs',
            'elves': {path.name: path.name for path in programs},
            'output': {'hello-c.elf': 'Hello, world! 来自 C 用户程序\n',
                       'hello-rust.elf': 'Hello, world! 来自 Rust 用户程序\n'},
            'services_modes': ['heap', 'yield', 'timer', 'sleep', 'mq-fifo', 'mq-recv', 'mq-send'],
            'files_created': {'notes': 'Hello from MiniFS!\n'},
            'exit_status': 0}
    (output/'hello.json').write_text(json.dumps(data, ensure_ascii=False, indent=2)+'\n')
    print('普通教学ELF已编译；实际运行需内核提供write/exit和ELF装载。')
    return data


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=HERE/'artifacts')
    parser.add_argument('--riscv-prefix', default='riscv64-unknown-elf-')
    args = parser.parse_args()
    build(args.output.resolve(), args.riscv_prefix)
