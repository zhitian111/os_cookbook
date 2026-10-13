"""公开输入的同VA、固定计算量和无syscall循环检查。"""
import re


def symbol_address(output: str, name: str) -> int:
    for line in output.splitlines():
        fields = line.split()
        if fields and fields[-1] == name and len(fields) >= 2:
            try:
                return int(fields[0], 16)
            except ValueError:
                pass
    raise RuntimeError(f"ELF symbol {name} is missing")


def absolute_symbol_value(output: str, name: str) -> int:
    for line in output.splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[1] == "A" and fields[2] == name:
            return int(fields[0], 16)
    raise RuntimeError(f"ELF absolute configuration symbol {name} is missing")


def disassembly_has_loop_bound(function: str, expected: int) -> bool:
    current_register = None
    upper_value = None
    for line in function.splitlines():
        fields = line.split("\t")
        if len(fields) < 3:
            continue
        instruction = " ".join(field.strip() for field in fields[2:] if field.strip())
        lui = re.fullmatch(r"lui\s+([a-z0-9]+),0x([0-9a-f]+)", instruction)
        if lui:
            current_register = lui.group(1)
            upper_value = int(lui.group(2), 16) << 12
            if upper_value == expected:
                return True
            continue
        addi = re.fullmatch(r"addi\s+([a-z0-9]+),\s*([a-z0-9]+),\s*(-?[0-9]+)", instruction)
        if addi and current_register == addi.group(1) == addi.group(2):
            if upper_value + int(addi.group(3)) == expected:
                return True
            current_register = None
            upper_value = None
    return False
