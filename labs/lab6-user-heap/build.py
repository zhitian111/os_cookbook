"""编译正常brk U负载与公开课程driver；不启动被测内核。"""
from pathlib import Path
import json, re, subprocess, sys
ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / 'labs/support/judge/host'))
sys.path.insert(0, str(ROOT / 'labs/tools'))
from course_catalog import catalog
from workload_build import ARCH, audit, run
from json_output import save
# 与workload.S中FACT顺序一一对应；负errno按用户u64存储比较。
# byte-page分别保留页内数据与撤销完整页；guard边界使用正常MAX_BREAK。

def build(out: Path, prefix: str):
    out.mkdir(parents=True, exist_ok=True)
    rows = catalog(ROOT / 'labs/lab6-user-heap')
    images = {}
    for index, row in enumerate(rows):
        # A/B角色固定到公开构建输入，不借用学生argv来选择测试角色。
        roles = (1, 2) if index == 4 else (1,)
        for role in roles:
            name = row['id'] + ('-b' if role == 2 else '')
            obj = out / (name + '.o')
            elf = out / (name + '.elf')
            run([prefix + 'gcc', *ARCH, '-c', '-x', 'assembler-with-cpp', f'-DBRK_CASE={index}', f'-DBRK_ROLE={role}', HERE / 'workload.S', '-o', obj], out)
            run([prefix + 'ld', '-m', 'elf64lriscv', '--no-relax', '--build-id=none', '-z', 'max-page-size=0x1000', '-T', ROOT / 'labs/tools/user-input.ld', obj, '-o', elf], out)
            audit(elf)
            images[name] = elf
    table = 'struct brk_case {const char *id,*name,*path;unsigned count;uint64_t expected[10];};\nstatic const struct brk_case cases[]={\n'
    for i, row in enumerate(rows):
        strings = [row['id'], row['name'], 'lab6-user-heap/inputs/' + row['id'] + '.elf']
        table += '  {' + ','.join((json.dumps(x, ensure_ascii=False) for x in strings)) + ',' + str(len(row['user_expected'])) + ', {' + ','.join((str(v) + 'ULL' for v in row['user_expected'])) + '}},\n'
    table += '};\n#define OSLAB_BRK_ENTRIES(X) ' + ' '.join(('X(' + str(i) + ',' + re.sub('[^A-Za-z0-9_]', '_', row['id']) + ')' for i, row in enumerate(rows))) + '\n'
    (out / 'cases.h').write_text(table)
    driver = out / 'brk-driver.o'
    run([prefix + 'gcc', *ARCH, '-std=c11', '-O2', '-ffreestanding', '-fno-builtin', '-fno-pic', '-fno-pie', '-fno-stack-protector', '-ffunction-sections', '-fdata-sections', '-Wall', '-Wextra', '-Werror', '-I' + str(ROOT / 'kernel/c-kernel/include'), '-I' + str(out), '-c', HERE / 'driver.c', '-o', driver], out)
    save(out / 'inputs.json', {'runtime': 'NOT_RUN', 'images': {k: str(v) for k, v in images.items()}, 'support_objects': [str(driver)], 'entry_symbols': ['oslab_judge_lab_6_testcase', 'oslab_judge_lab_6_group_brk_testcase']})
    return images
