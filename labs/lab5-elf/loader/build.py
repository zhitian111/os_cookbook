from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[3]
GROUP=ROOT/"labs/lab5-elf/loader"
sys.path.insert(0,str(GROUP))
sys.path.insert(0,str(ROOT/"labs/support/judge/host"))
sys.path.insert(0,str(ROOT/"labs/tools"))
sys.path.insert(0,str(ROOT))
from pathlib import Path

from course_catalog import catalog

from workload_build import image

from elf_inputs import positive, permissions

from variants import mutate, sectionless, section_poisoned, assert_program_image_unchanged

from json_output import save

HERE=Path(__file__).resolve().parent

def build(out,prefix):
    import json,re,subprocess
    out.mkdir(parents=True,exist_ok=True)
    programs=positive(out/'positive',prefix)
    probes=permissions(out/'probes',prefix)
    seed=programs['c'].read_bytes(); images={}
    rows=catalog(GROUP)
    for row in rows:
        cid=row['id']; language='rust' if cid=='elf.load-rust' else 'c'
        raw=programs[language].read_bytes()
        if cid=='elf.sectionless':raw=sectionless(seed);assert_program_image_unchanged(seed,raw)
        elif cid=='elf.section-poisoned':raw=section_poisoned(seed);assert_program_image_unchanged(seed,raw)
        elif cid.startswith('elf.reject.'):raw=mutate(seed,row['mutation'])
        path=out/(cid+'.elf');path.write_bytes(raw);images[cid]=path
    table='struct elf_case {const char *id,*name,*path;uint64_t bytes;unsigned rejected,rust;};\nstatic const struct elf_case cases[]={\n'
    for row in rows:
        cid=row['id'];values=[cid,row['name'],'lab5-elf/loader/inputs/'+cid+'.elf']
        table+='  {'+','.join(json.dumps(v,ensure_ascii=False) for v in values)+','+str(images[cid].stat().st_size)+'ULL,'+str(int(cid.startswith('elf.reject.')))+','+str(int(cid=='elf.load-rust'))+'},\n'
    table+='};\nstatic const char *const probe_paths[]={'+','.join(json.dumps('lab5-elf/loader/inputs/probes/probe-'+n+'.elf') for n in probes)+'};\n'
    table+='\n#define OSLAB_ELF_ENTRIES(X) '+' '.join('X('+str(i)+','+re.sub(r'[^A-Za-z0-9_]','_',row['id'])+')' for i,row in enumerate(rows))+'\n'
    (out/'cases.h').write_text(table)
    objects=[]
    for name,source in [('elf-loader',HERE/'driver.c'),('elf-judge',HERE.parent/'judge.c')]:
        obj=out/(name+'.o')
        subprocess.run([prefix+'gcc','-std=c11','-O2','-ffreestanding','-fno-builtin','-fno-pic','-fno-pie','-ffunction-sections','-fdata-sections','-march=rv64imac_zicsr','-mabi=lp64','-mcmodel=medany','-mno-relax','-Wall','-Wextra','-Werror','-I'+str(ROOT/'kernel/c-kernel/include'),'-I'+str(out),'-c',str(source),'-o',str(obj)],check=True)
        objects.append(str(obj))
    save(out/'inputs.json',{'runtime':'NOT_RUN','images':{k:str(v) for k,v in images.items()},'support_objects':objects,'probes':{k:str(v) for k,v in probes.items()},'entry_symbols':['oslab_judge_lab_5_group_loader_testcase']})
    return images
