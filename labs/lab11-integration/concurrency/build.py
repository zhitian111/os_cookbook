from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[3]
GROUP=ROOT/"labs/lab11-integration/concurrency"
sys.path.insert(0,str(GROUP))
sys.path.insert(0,str(ROOT/"labs/support/judge/host"))
sys.path.insert(0,str(ROOT/"labs/tools"))
sys.path.insert(0,str(ROOT))
from pathlib import Path

import subprocess,importlib.util

from workload_build import c_input, rust_inputs, applications, image

from course_catalog import scenario
def load_scenario(group): return scenario(group)

from input_checks import symbol_address, absolute_symbol_value, disassembly_has_loop_bound

from json_output import save

HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location("course_concurrent_build",HERE.parent/"common/build.py")
common=importlib.util.module_from_spec(spec);spec.loader.exec_module(common)

def build(out,prefix):
    out.mkdir(parents=True,exist_ok=True)
    scenario=load_scenario(GROUP);iterations=scenario['workload']['compute_iterations']
    apps=applications(out/"apps",prefix)
    apps["shell"],address=common.shell(out/"shell",prefix)
    c=c_input(HERE/'coordinator.c','concurrent-run',out/'c',prefix,defines=[f'-DCONCURRENT_COMPUTE_ITERATIONS={iterations}'],linker=HERE/'concurrent-linker.ld')
    rust=rust_inputs(HERE/'rust/Cargo.toml',['concurrent-actor'],out/'rust',prefix,linker=HERE/'concurrent-linker.ld')
    for elf in [c,rust['concurrent-actor']]:
        symbols=subprocess.check_output([prefix+'nm','-g','--defined-only',elf],text=True)
        if symbol_address(symbols,'CONCURRENT_ISOLATION_PROBE')!=0x40000:raise ValueError('两程序probe必须同VA0x40000')
        if elf==c:
            if absolute_symbol_value(symbols,'CONCURRENT_COMPUTE_ITERATIONS_CONFIG')!=iterations:raise ValueError('编译迭代数不同')
            raw=subprocess.check_output([prefix+'objdump','-d',elf],text=True)
            start=raw.index('<concurrent_pure_compute>:');end=raw.find('\n\n',start);function=raw[start:] if end<0 else raw[start:end]
            if 'ecall' in function or 'jal' in function or not disassembly_has_loop_bound(function,iterations):raise ValueError('计算循环必须实际无syscall、有限原迭代数')
    path=image(out/'ramdisk.img',{**apps,'concurrent-run':c,'concurrent-actor':rust['concurrent-actor']})
    (out/'scenario.h').write_text('#define IMAGE_BYTES '+str(path.stat().st_size)+'\n#define SHELL_RESULT_VA '+str(address)+'ULL\n')
    obj=common.driver(HERE/'driver.c',out,prefix)
    save(out/'inputs.json',{'runtime':'NOT_RUN','image':str(path),'compute_iterations':iterations,'probe_va':'0x40000',
      'support_objects':[str(obj)],'entry_symbols':['oslab_judge_lab_11_group_concurrency_testcase','oslab_judge_lab_11_case_scheduler_concurrent_isolation_testcase']})
    return path
