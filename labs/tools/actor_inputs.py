"""Compile public U actors with the supplied ABI libraries, never a kernel.

Each payload keeps its original entry/anchor and syscall sequence. The optional
corpus object contains ELF bytes and catalog-derived IDs only; it cannot run a
case or replace the KERNEL selected by judge.
"""
import json
from pathlib import Path
from workload_build import ROOT,ARCH,run,audit
from json_output import save


def c_actor(source,name,out,prefix,*,start,anchor,common=None):
    out.mkdir(parents=True,exist_ok=True)
    lib=ROOT/'user/c/lib'
    sources=[start,anchor,source,lib/'syscall/src/syscall.c',lib/'mq/src/mq.c']
    if common:sources.append(common)
    objects=[]
    includes=['-I'+str(ROOT/'user/c/include'),*['-I'+str(p) for p in lib.glob('*/include')]]
    for index,item in enumerate(sources):
        obj=out/f'{name}-{index}.o'
        run([prefix+'gcc',*ARCH,'-O2','-ffreestanding','-fno-builtin','-fno-pic','-fno-pie',
             '-fno-stack-protector','-fno-asynchronous-unwind-tables','-fno-unwind-tables',
             '-ffunction-sections','-fdata-sections','-fno-ident','-g0','-Wall','-Wextra','-Werror',
             *includes,'-c',item,'-o',obj],out)
        objects.append(obj)
    return link(name,out,prefix,objects)


def rust_libraries(out):
    out.mkdir(parents=True,exist_ok=True)
    compiler=['rustup','run','nightly-2026-09-01','rustc','--edition=2024',
              '--target','riscv64imac-unknown-none-elf','-C','opt-level=2','-C','panic=abort',
              '-C','relocation-model=static']
    lib=ROOT/'user/rust/lib';abi=out/'liboslab_abi.rlib'
    run([*compiler,'--crate-type=rlib','--crate-name','oslab_abi',lib/'abi/src/lib.rs','-o',abi],out)
    objects=[]
    for name in ['syscall','mq']:
        obj=out/(name+'.o')
        run([*compiler,'--crate-type=lib','--emit=obj','--crate-name','oslab_'+name,
             '--extern','oslab_abi='+str(abi),lib/name/'src/lib.rs','-o',obj],out)
        objects.append(obj)
    return compiler,abi,objects


def rust_actor(source,name,out,prefix,*,start,anchor,libraries,cfg=()):
    out.mkdir(parents=True,exist_ok=True);compiler,abi,wrappers=libraries
    actor=out/(name+'.o')
    run([*compiler,'--crate-type=lib','--emit=obj','--crate-name','public_user_actor',
         '--extern','oslab_abi='+str(abi),*cfg,source,'-o',actor],out)
    objects=[actor,*wrappers]
    for source,label in [(start,'start'),(anchor,'anchor')]:
        obj=out/(label+'.o')
        run([prefix+'gcc',*ARCH,'-O2','-ffreestanding','-fno-builtin','-ffunction-sections',
             '-fdata-sections','-c',source,'-o',obj],out);objects.append(obj)
    return link(name,out,prefix,objects)


def link(name,out,prefix,objects):
    elf=out/(name+'.elf')
    run([prefix+'gcc',*ARCH,'-nostdlib','-nostartfiles','-nodefaultlibs','-static','-no-pie',
         '-Wl,-T,'+str(ROOT/'labs/tools/user-input.ld'),'-Wl,--build-id=none','-Wl,--no-relax',
         '-Wl,--gc-sections','-Wl,--fatal-warnings','-o',elf,*objects],out)
    audit(elf);return elf


def corpus(files,rows,out,prefix,group):
    """Preserve the original optional PUBLIC_TEST_OBJECTS data-only ability.
    Paths enter assembler strings, not shell interpolation. Case IDs are
    generated from the group's sole catalog; no independent scoring roster.
    """
    out.mkdir(parents=True,exist_ok=True)
    lines=[f'.section .rodata.{group}_inputs,"a",@progbits','.balign 8']
    for name,path in files.items():
        symbol='oslab_'+group+'_'+name.replace('-','_')
        lines += [f'.global {symbol}_start',f'{symbol}_start:',
                  '.incbin '+json.dumps(str(path.resolve(strict=True))),
                  f'.global {symbol}_end',f'{symbol}_end:','.balign 8']
    ids=b'\0'.join(row['id'].encode('ascii') for row in rows)+b'\0\0'
    symbol='oslab_'+group+'_public_case_ids'
    lines += [f'.global {symbol}_start',f'{symbol}_start:',
              '.byte '+','.join(map(str,ids)),f'.global {symbol}_end',f'{symbol}_end:','']
    source=out/'corpus.S';source.write_text('\n'.join(lines));obj=out/'corpus.o'
    run([prefix+'gcc',*ARCH,'-c',source,'-o',obj],out)
    save(out/'inputs.json',{'runtime':'NOT_RUN','object':str(obj),
                          'files':{k:str(v) for k,v in files.items()},'case_ids':[r['id'] for r in rows]})
    return obj
