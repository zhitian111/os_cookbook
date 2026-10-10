from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[3]
GROUP=ROOT/"labs/lab9-minifs/minifs"
sys.path.insert(0,str(GROUP))
sys.path.insert(0,str(ROOT/"labs/support/judge/host"))
sys.path.insert(0,str(ROOT/"labs/tools"))
sys.path.insert(0,str(ROOT))
from pathlib import Path

from course_catalog import catalog

from workload_build import c_input, image

from json_output import save

from tools.minifs import Capacity, MiniFSError, parse_image

HERE=Path(__file__).resolve().parent

def corrupted(base: bytes, change: dict) -> bytes:
    result = bytearray(base)
    kind = change["kind"]
    if kind == "byte":
        result[change["offset"]] = change["value"]
    elif kind == "u32":
        result[change["offset"]:change["offset"] + 4] = change["value"].to_bytes(4, "little")
    elif kind == "copy-entry":
        source, target = change["source"], change["target"]
        result[target:target + 56] = base[source:source + 56]
    elif kind == "truncate":
        result = result[: -change["length_delta"]]
    elif kind == "append":
        result.append(change["value"])
    else:
        raise ValueError(f"unsupported corruption kind: {kind}")
    if bytes(result) == base:
        raise ValueError(f"mutation did not change image: {change.get('id', 'mutation')}")
    return bytes(result)

def build(out: Path,prefix: str):
    out.mkdir(parents=True,exist_ok=True)
    elf=c_input(HERE/"workload.c","workload",out,prefix)
    base=image(out/"baseline.img",{"seed":b"abc","workload.elf":elf}).read_bytes()
    rows=catalog(GROUP);result={};stages={}
    for row in rows:
        path=out/(row['id']+".img")
        change={k.removeprefix('mutation_'):v for k,v in row.items() if k.startswith('mutation_')}
        if change: path.write_bytes(corrupted(base,change))
        else:
            selected=c_input(HERE/"workload.c","workload-"+row["id"],out/row["id"],prefix,defines=['-DOSLAB_MINIFS_CASE="'+row["id"]+'"'])
            image(path,{"seed":b"abc","workload.elf":selected})
            stages[row["id"]]=selected
        if change:
            try:parse_image(path.read_bytes())
            except MiniFSError:pass
            else:raise ValueError(f"坏镜像输入未触发原格式拒绝：{row['id']}")
        result[row['id']]=path
    if len({path.stat().st_ino for path in result.values()}) != len(rows):raise ValueError("每个测试用例镜像须独立，不得hardlink")
    # 公开driver的case表由唯一登记生成，不在学生实现中藏预期。
    import json,subprocess,struct,re
    def stage_offset(path):
        data=path.read_bytes()
        symbols=subprocess.check_output([prefix+'nm','--defined-only',str(path)],text=True)
        address=next(int(parts[0],16) for line in symbols.splitlines()
                     if len(parts:=line.split())==3 and parts[2]=='oslab_minifs_case_stage')
        header=struct.unpack_from('<16sHHIQQQIHHHHHH',data)
        for i in range(header[10]):
            kind,flags,offset,va,pa,filesz,memsz,align=struct.unpack_from('<II6Q',data,header[5]+i*header[9])
            if kind==1 and va<=address and address+8<=va+filesz:
                return offset+address-va
        raise ValueError('课程MiniFS阶段输入不在真实ELF载荷内')
    table='struct core_case {const char *id,*name,*path;unsigned rejected;uint64_t bytes,stage_offset;};\nstatic const struct core_case cases[]={\n'
    for row in rows:
        offset=stage_offset(stages[row['id']]) if row['id'] in stages else 0
        values=(row['id'],row['name'],'lab9-minifs/minifs/inputs/'+row['id']+'.img')
        table+='    {'+','.join(json.dumps(x,ensure_ascii=False)for x in values)+','+str(int(row['expect']!='user-exit-0'))+','+str(result[row['id']].stat().st_size)+'ULL,'+str(offset)+'ULL},\n'
    entries='\n#define OSLAB_MINIFS_ENTRIES(X) '+ ' '.join('X('+str(i)+','+re.sub(r'[^A-Za-z0-9_]','_',row['id'])+')'for i,row in enumerate(rows))+'\n'
    (out/'cases.h').write_text(table+'};\n'+entries)
    objects=[]
    for name,source in [('minifs-driver',HERE/'driver.c'),('core-judge',HERE.parent/'judge.c')]:
        obj=out/(name+'.o')
        subprocess.run([prefix+'gcc','-std=c11','-O2','-ffreestanding','-fno-builtin','-fno-pic','-fno-pie','-ffunction-sections','-fdata-sections','-march=rv64imac_zicsr','-mabi=lp64','-mcmodel=medany','-mno-relax','-Wall','-Wextra','-Werror','-I'+str(ROOT/'kernel/c-kernel/include'),'-I'+str(HERE/'include'),'-I'+str(out),'-I'+str(ROOT/'labs/support/course-resources'),'-c',str(source),'-o',str(obj)],check=True)
        objects.append(str(obj))
    save(out/"inputs.json",{"runtime":"NOT_RUN","images":{k:str(v) for k,v in result.items()},"support_objects":objects})
    return result
