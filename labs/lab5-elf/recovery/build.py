from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[3]
GROUP=ROOT/"labs/lab5-elf/recovery"
sys.path.insert(0,str(GROUP))
sys.path.insert(0,str(ROOT/"labs/support/judge/host"))
sys.path.insert(0,str(ROOT/"labs/tools"))
sys.path.insert(0,str(ROOT))
from pathlib import Path

from workload_build import image, run, ARCH

from elf_inputs import positive, recovery

from json_output import save

HERE=Path(__file__).resolve().parent

def build(out,prefix):
    import json,re,subprocess
    out.mkdir(parents=True,exist_ok=True)
    programs=positive(out/'positive',prefix)
    variants=recovery(out/'variants',prefix)
    rows=__import__('course_catalog').catalog(GROUP)
    table='struct recovery_case {const char *id,*name;};\nstatic const struct recovery_case cases[]={\n'
    for row in rows:table+='  {'+json.dumps(row['id'])+','+json.dumps(row['name'],ensure_ascii=False)+'},\n'
    table+='};\n#define OSLAB_RECOVERY_ENTRIES(X) '+' '.join('X('+str(i)+','+re.sub(r'[^A-Za-z0-9_]','_',row['id'])+')' for i,row in enumerate(rows))+'\n'
    (out/'cases.h').write_text(table)
    c=out/'elf-recovery.o';rust=out/'elf-recycle-rust.o'
    run([prefix+'gcc',*ARCH,'-std=c11','-O2','-ffreestanding','-fno-builtin','-fno-pic','-fno-pie','-fno-stack-protector','-ffunction-sections','-fdata-sections','-mcmodel=medany','-Wall','-Wextra','-Werror','-I'+str(ROOT/'kernel/c-kernel/include'),'-I'+str(out),'-c',HERE/'driver.c','-o',c],out)
    platform=__import__('course_catalog').load()['platform']
    pages=(platform['ram_end']-platform['free_start'])//platform['page_size']
    layout=out/'recycle-layout.rs';layout.write_text('const INVENTORY_PAGES: usize = '+str(pages)+';\n')
    env={**__import__('os').environ,'OSLAB_RECYCLE_LAYOUT_RS':str(layout.resolve())}
    run(['rustup','run','nightly-2026-09-01','rustc','--edition=2024','--crate-type=lib','--emit=obj','--target=riscv64imac-unknown-none-elf','-Copt-level=2','-Cpanic=abort','-Crelocation-model=static','-Ccode-model=medium',HERE/'input/recycle.rs','-o',rust],out,env=env)
    save(out/'inputs.json',{'runtime':'NOT_RUN','files':{k:str(v) for k,v in programs.items()},'elves':{k:str(v) for k,v in variants.items()},'support_objects':[str(c),str(rust)],'entry_symbols':['oslab_judge_lab_5_group_recovery_testcase']})
    return programs
