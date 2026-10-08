"""为消息队列与应用完成通知生产共同的正常U角色。"""
from pathlib import Path
import sys
ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(ROOT/'labs/tools'), str(ROOT)]
from course_catalog import catalog
from workload_build import image
from actor_inputs import c_actor, rust_actor, rust_libraries, corpus
from json_output import save

def build(group, out, prefix):
    group = Path(group).resolve()
    rows = catalog(group)
    out.mkdir(parents=True,exist_ok=True);src=HERE/'input'
    c=c_actor(src/'c_actor.c','actor-c',out/'c',prefix,start=src/'start.S',anchor=src/'anchor.c')
    rust=rust_actor(src/'rust_actor.rs','actor-rust',out/'rust',prefix,start=src/'rust_start.S',
                    anchor=src/'anchor.c',libraries=rust_libraries(out/'rust-libraries'))
    roles={}
    images={lang:image(out/('mq-'+lang.lower()+'.img'),{'actor-'+lang.lower():path}) for lang,path in [('C',c),('Rust',rust)]}
    obj=corpus({'c_actor':c,'rust_actor':rust},rows,out/'corpus',prefix,'completion_matrix' if group.name == 'completion' else 'mq_matrix')
    # ELF数据区定位依据实际PT_LOAD与符号，不猜测file offset。
    import struct,subprocess
    def input_offset(path):
        data=path.read_bytes()
        output=subprocess.check_output([prefix+'nm','--defined-only',str(path)],text=True)
        address=next(int(parts[0],16)for line in output.splitlines()if len(parts:=line.split())==3 and parts[2]=='oslab_mq_actor_input')
        header=struct.unpack_from('<16sHHIQQQIHHHHHH',data)
        for i in range(header[10]):
            kind,flags,offset,va,pa,filesz,memsz,align=struct.unpack_from('<II6Q',data,header[5]+i*header[9])
            if kind==1 and va<=address and address+64<=va+filesz:
                return offset+address-va
        raise ValueError('课程role数据不在真实ELF文件载荷内')
    (out/'actor-layout.h').write_text('#define C_ACTOR_INPUT_OFFSET '+str(input_offset(c))+'ULL\n#define RUST_ACTOR_INPUT_OFFSET '+str(input_offset(rust))+'ULL\n')
    driver=out/'mq-driver.o'
    subprocess.run([prefix+'gcc','-std=c11','-O2','-ffreestanding','-fno-builtin','-fno-pic','-fno-pie','-ffunction-sections','-fdata-sections','-march=rv64imac_zicsr','-mabi=lp64','-mcmodel=medany','-mno-relax','-Wall','-Wextra','-Werror','-I'+str(ROOT/'kernel/c-kernel/include'),'-I'+str(ROOT/'labs/lab9-minifs/minifs/include'),'-I'+str(out),'-c',str(group/'driver.c'),'-o',str(driver)],check=True)
    save(out/'inputs.json',{'runtime':'NOT_RUN','images':{k:str(v) for k,v in images.items()},
                          'role_inputs':{k:str(v) for k,v in roles.items()},'public_object':str(obj),'support_objects':[str(driver)], 'entry_symbols':[('oslab_judge_lab_10_group_completion_testcase' if group.name == 'completion' else 'oslab_judge_lab_8_testcase')]})
    return images
