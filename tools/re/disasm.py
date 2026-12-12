"""Disassemble code with capstone.

    python disasm.py <exe> 0xRVA            # the .pdata function containing RVA
    python disasm.py <exe> 0xRVA --around 40  # 40 instructions before/after RVA (approximate start)
    python disasm.py <exe> 0xRVA --count 80   # linear from RVA
Annotates RIP-relative operands with the target RVA and any string found there.
"""
import argparse

import capstone
from capstone import x86

from pe import PE

_md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
_md.detail = True


def rip_target(insn):
    for op in insn.operands:
        if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
            return insn.address + insn.size + op.mem.disp
    return None


def branch_target(insn):
    if insn.group(capstone.CS_GRP_JUMP) or insn.group(capstone.CS_GRP_CALL):
        if insn.operands and insn.operands[0].type == x86.X86_OP_IMM:
            return insn.operands[0].imm
    return None


def annotate(pe, insn):
    t = rip_target(insn)
    note = ''
    if t is not None:
        sec = pe.section_of(t)
        note = f"  ; -> 0x{t:X} {sec}"
        if sec == '.rdata':
            s = pe.cstr(t, 80)
            if len(s) >= 3 and all(32 <= ord(c) < 127 for c in s):
                note += f" {s!r}"
    return note


def disasm_range(pe, start, end):
    code = pe.read(start, end - start)
    return list(_md.disasm(code, start))


def disasm_count(pe, start, count):
    code = pe.read(start, count * 15)
    out = []
    for i in _md.disasm(code, start):
        out.append(i)
        if len(out) >= count:
            break
    return out


def func_insns(pe, rva):
    f = pe.func_at(rva)
    if not f:
        return []
    return disasm_range(pe, f[0], f[1])


def fmt(pe, i):
    return f"{i.address:09X}  {i.bytes.hex(' '):32s} {i.mnemonic} {i.op_str}{annotate(pe, i)}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('exe')
    ap.add_argument('rva', type=lambda x: int(x, 0))
    ap.add_argument('--around', type=int)
    ap.add_argument('--count', type=int)
    a = ap.parse_args()
    pe = PE(a.exe)
    if a.count:
        insns = disasm_count(pe, a.rva, a.count)
    elif a.around:
        f = pe.func_at(a.rva)
        start = f[0] if f else a.rva - 8 * a.around
        insns = [i for i in disasm_range(pe, start, a.rva + 15 * a.around)]
        idx = next((k for k, i in enumerate(insns) if i.address >= a.rva), 0)
        insns = insns[max(0, idx - a.around): idx + a.around]
    else:
        f = pe.func_at(a.rva)
        print(f"; function 0x{f[0]:X}-0x{f[1]:X} (primary start 0x{pe.func_start(a.rva):X})" if f else "; no pdata entry")
        insns = func_insns(pe, a.rva)
    for i in insns:
        print(('>> ' if i.address == a.rva else '   ') + fmt(pe, i))


if __name__ == '__main__':
    main()
