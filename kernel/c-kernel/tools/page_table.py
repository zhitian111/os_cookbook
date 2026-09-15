#!/usr/bin/env python3
"""从本工程实际链接 ELF 生成启动映射描述符；保留区和权限由链接结果决定。"""
from __future__ import annotations
from dataclasses import dataclass
from pathlib import Path
import struct
import tomllib
from types import SimpleNamespace
from typing import Any

# 基本页单位为字节；页表固定保留 64 KiB，描述符区固定 1280 字节。
PAGE_SIZE = 4096
TABLE_BYTES = 65536
DESCRIPTOR_STORAGE_BYTES = 1280
# 叶子 PTE：只读/读执行/读写；V/A 预置，可写项同时预置 D。
PTE_R_ONLY, PTE_RX, PTE_RW = 0x043, 0x04b, 0x0c7

class PageTableError(ValueError):
    """携带明确错误码的映射校验异常，阻止不合法布局进入最终页表。"""
    def __init__(self, code: str, message: str):
        super().__init__(f"{code}: {message}")

@dataclass(frozen=True)
class Mapping:
    """一个半开映射区间；地址以字节计，flags 是 PTE 位，max_leaf_shift 为 12 或 21。"""
    name: str
    vstart: int
    pstart: int
    vend: int
    flags: int
    max_leaf_shift: int

def _symbol(elf: Any, name: str) -> int:
    """读取链接脚本导出的地址；缺失符号直接失败，不能用猜测的默认布局代替。"""
    try:
        return elf.symbols[name]
    except KeyError as error:
        raise PageTableError("E_SYMBOL", f"missing linker symbol {name}") from error


def _image_pt_load_range(
    virtual: int, physical: int, memory_size: int,
    image_virtual: tuple[int, int], image_physical: tuple[int, int], direct_offset: int,
) -> tuple[int, int]:
    """将实际 PT_LOAD 扩展到 4 KiB 页边界，检查高位偏移和物理/虚拟镜像边界。"""
    virtual_end = virtual + memory_size
    physical_start = physical & -PAGE_SIZE
    physical_end = (physical + memory_size + PAGE_SIZE - 1) & -PAGE_SIZE
    if (
        virtual - physical != direct_offset
        or virtual < image_virtual[0]
        or virtual_end > image_virtual[1]
        or physical_start < image_physical[0]
        or physical_end > image_physical[1]
    ):
        raise PageTableError("E_IMAGE_LOAD", "image PT_LOAD or its rounded 4 KiB coverage escapes the kernel image reservation")
    return physical_start, physical_end


def read_elf(path: Path) -> Any:
    """读取小端 ELF64 的段、符号和 PT_LOAD；只取生成启动映射所需的链接信息。"""
    raw = path.read_bytes()
    if raw[:6] != b"\x7fELF\x02\x01":
        raise PageTableError("E_ELF", "expected little-endian ELF64 input")
    header = struct.unpack_from("<HHIQQQIHHHHHH", raw, 16)
    e_phoff, e_shoff = header[4], header[5]
    e_phentsize, e_phnum = header[8], header[9]
    e_shentsize, e_shnum, e_shstrndx = header[10], header[11], header[12]
    raw_sections = [
        struct.unpack_from("<IIQQQQIIQQ", raw, e_shoff + index * e_shentsize)
        for index in range(e_shnum)
    ]
    names_section = raw_sections[e_shstrndx]
    names_blob = raw[names_section[4] : names_section[4] + names_section[5]]

    def string(blob: bytes, offset: int) -> str:
        """从 ELF 字符串表读取以零结束的名称，拒绝没有终止符的输入。"""
        end = blob.find(b"\0", offset)
        if end < 0:
            raise PageTableError("E_ELF", "unterminated ELF string")
        return blob[offset:end].decode("utf-8", errors="strict")

    sections: dict[str, Any] = {}
    for item in raw_sections:
        name = string(names_blob, item[0]) if item[0] else ""
        sections[name] = SimpleNamespace(
            address=item[3], size=item[5], offset=item[4], data=raw[item[4] : item[4] + item[5]],
            type=item[1], link=item[6], entsize=item[9],
        )
    symbols: dict[str, int] = {}
    for item in raw_sections:
        if item[1] != 2 or not item[9]:
            continue
        strings = raw_sections[item[6]]
        string_blob = raw[strings[4] : strings[4] + strings[5]]
        for offset in range(item[4], item[4] + item[5], item[9]):
            name_offset, _info, _other, _shndx, value, _size = struct.unpack_from("<IBBHQQ", raw, offset)
            if name_offset:
                symbols[string(string_blob, name_offset)] = value
    loads = []
    for index in range(e_phnum):
        p_type, p_flags, _p_offset, vaddr, paddr, file_size, memory_size, _align = struct.unpack_from(
            "<IIQQQQQQ", raw, e_phoff + index * e_phentsize
        )
        if p_type == 1:
            loads.append({"virtual": vaddr, "physical": paddr, "file_size": file_size, "memory_size": memory_size, "flags": p_flags})
    return SimpleNamespace(data=raw, sections=sections, symbols=symbols, loads=loads)



def mappings(elf: Any, layout: dict) -> list[Mapping]:
    """由真实 ELF 和固定平台范围构造映射，返回给汇编启动器的描述符。

    内核段按各自 RX/R/RW 权限建立高位与限定 identity 别名；实际 PT_LOAD、堆和资源段允许安全的 2 MiB 叶子。
    资源只映射实际装入的范围，测试槽仅有高位映射；不映射固件、保护页或全部空闲 RAM。
    """
    offset = layout['direct_offset']
    image_v = (_symbol(elf, '__kernel_image_start'), _symbol(elf, '__kernel_image_end'))
    image_p = (_symbol(elf, '__kernel_image_phys_start'), _symbol(elf, '__kernel_image_phys_end'))
    result: list[Mapping] = []

    def add_pair(name, vstart, pstart, vend, flags, shift=12, identity=True):
        """先添加高位映射，再按需添加 identity 别名；先后顺序供启动器共享镜像 L0 表。"""
        if (vstart | pstart | vend) & (PAGE_SIZE - 1) or vend <= vstart or vstart-pstart != offset:
            raise PageTableError('E_MAPPING_RANGE', f'invalid {name} range')
        if not layout['ram_start'] <= pstart < pstart+vend-vstart <= layout['ram_end']:
            raise PageTableError('E_RAM_RANGE', f'{name} escapes course RAM')
        result.append(Mapping(name+'-high', vstart, pstart, vend, flags, shift))
        if identity:
            result.append(Mapping(name+'-identity', pstart, pstart, pstart+vend-vstart, flags, shift))

    for name in ('rtc', 'uart'):
        start, end = layout[name+'_start'] & -PAGE_SIZE, (layout[name+'_end']+PAGE_SIZE-1) & -PAGE_SIZE
        result.append(Mapping(name+'-mmio', start, start, end, PTE_RW, 12))
    image_loads = [p for p in elf.loads if p['memory_size'] and image_p[0] <= p['physical'] < image_p[1]]
    if not any(p['physical']==image_p[0] and p['flags']&7==5 for p in image_loads):
        raise PageTableError('E_TEXT_LOAD', 'physical kernel entry must have an executable PT_LOAD')
    for i, p in enumerate(image_loads):
        start, end = _image_pt_load_range(p['virtual'], p['physical'], p['memory_size'], image_v, image_p, offset)
        try:
            flags = {5: PTE_RX, 4: PTE_R_ONLY, 6: PTE_RW}[p['flags']&7]
        except KeyError:
            raise PageTableError('E_PERMISSIONS', 'kernel PT_LOAD must be RX, R or RW') from None
        add_pair(f'image-{i}', start+offset, start, end+offset, flags, shift=21)
    for name, end_symbol, shift in (('kernel_stack', '__kernel_stack_end', 12), ('kernel_heap', '__kernel_heap_reserved_end', 21), ('boot_page_tables', '__boot_page_tables_end', 12)):
        vstart = _symbol(elf, '__'+name+'_start')
        vend = _symbol(elf, end_symbol)
        pstart = _symbol(elf, '__'+name+'_phys_start')
        if name=='boot_page_tables' and (pstart, pstart+vend-vstart) != (layout['table_start'], layout['table_end']):
            raise PageTableError('E_TABLE_RESERVATION', 'boot tables disagree with the fixed layout')
        add_pair(name, vstart, pstart, vend, PTE_RW, shift)

    # 空槽保留地址和容量但没有文件内容；有内容时只映射实际 PT_LOAD 页边界，
    # 不能因预留最大容量就把槽中其余范围都映射。
    for name, flags in (('ramdisk', 6), ('testcase_api', 5), ('testcase_elf', 4)):
        vstart = _symbol(elf, '__'+name+'_start')
        pstart = _symbol(elf, '__'+name+'_phys_start')
        limit = _symbol(elf, '__'+name+'_end')
        loads = [p for p in elf.loads if p['virtual']==vstart and p['physical']==pstart and p['file_size']]
        if not loads:
            continue
        if len(loads)!=1:
            raise PageTableError('E_RESOURCE_LOAD', f'expected one {name} PT_LOAD')
        p=loads[0]
        end = (vstart+p['memory_size']+PAGE_SIZE-1) & -PAGE_SIZE
        if p['flags']&7!=flags or end>limit or p['file_size']>p['memory_size']:
            raise PageTableError('E_RESOURCE_LOAD', f'{name} exceeds its slot or has wrong permissions')
        # ramdisk 保留既定 identity 别名；API 与测试目录只需高位映射，
        # 不为它们扩大低地址可访问的 RAM 范围。
        # 大文件镜像的中间完整2MiB可直接用L1叶子；边缘仍用4KiB。
        # 只覆盖同一真实段及其权限，不因36MiB容器容量而扩大映射。
        add_pair(name, vstart, pstart, end, {6:PTE_RW,5:PTE_RX,4:PTE_R_ONLY}[flags],
                 shift=21, identity=name=='ramdisk')

    # 所有 RAM 描述符都来自实际镜像/明确保留区；不覆盖固件、保护页或空闲页。
    # 虚拟范围不得互相重叠，避免启动汇编覆盖已建立的 PTE。
    intervals=sorted((m.vstart,m.vend) for m in result)
    if any(a[1]>b[0] for a,b in zip(intervals,intervals[1:])):
        raise PageTableError('E_OVERLAP', 'boot mapping ranges overlap')
    return result


def generate_placeholder(output: Path) -> None:
    """生成 probe 专用的等长描述符存储；固定大小与正式描述符尾部补齐一致。"""
    lines = [
        '/* 构建产物：探测链接用等长占位；正式链接使用 page_table_map.S。 */',
        '    .section .text.physical_entry,"ax",@progbits',
        '    .balign 8',
        '    .globl __oslab_boot_map_begin',
        '__oslab_boot_map_begin:',
        f'    .space {DESCRIPTOR_STORAGE_BYTES}',
        '    .globl __oslab_boot_map_end',
        '__oslab_boot_map_end:',
        '    .section .note.GNU-stack,"",@progbits',
        '',
    ]
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text('\n'.join(lines))


def generate(elf_path: Path, layout_path: Path, output: Path) -> None:
    """把真实映射输出为五个 64 位字段的描述符，并补齐固定存储以保持两次链接布局。"""
    result=mappings(read_elf(elf_path),tomllib.loads(layout_path.read_text()))
    used=len(result)*40
    if used>DESCRIPTOR_STORAGE_BYTES:
        raise PageTableError('E_DESCRIPTOR_STORAGE', 'too many boot descriptors')
    lines=['    .section .text.physical_entry,"ax",@progbits','    .balign 8','    .globl __oslab_boot_map_begin','__oslab_boot_map_begin:']
    for m in result:
        lines.append(f'    .quad 0x{m.vstart:016x}, 0x{m.pstart:016x}, 0x{m.vend:016x}, 0x{m.flags:03x}, {m.max_leaf_shift}')
    lines += ['    .globl __oslab_boot_map_end','__oslab_boot_map_end:',f'    .space {DESCRIPTOR_STORAGE_BYTES-used}','    .section .note.GNU-stack,"",@progbits','']
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text('\n'.join(lines))
