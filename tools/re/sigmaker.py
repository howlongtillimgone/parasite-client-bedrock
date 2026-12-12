"""Make the shortest unique byte signature for a function start or an instruction.

    python sigmaker.py <exe> 0xRVA [--max 96]

Relative operands (call/jmp rel32, RIP-relative disp32) are wildcarded, so the pattern survives
code moving around. The pattern is verified to match exactly once in .text.
"""
import argparse
import re

import capstone
from capstone import x86

from pe import PE

_md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
_md.detail = True


def insn_mask(i):
    """Per-byte True = keep, False = wildcard."""
    keep = [True] * i.size
    # RIP-relative displacement
    for op in i.operands:
        if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
            off = i.disp_offset
            for k in range(off, min(off + 4, i.size)):
                keep[k] = False
    # rel32 branches / calls
    if (i.group(capstone.CS_GRP_JUMP) or i.group(capstone.CS_GRP_CALL)) and i.imm_size == 4 and i.imm_offset:
        for k in range(i.imm_offset, i.imm_offset + 4):
            keep[k] = False
    return keep


def to_regex(pattern):
    out = b''
    for b in pattern:
        out += b'.' if b is None else re.escape(bytes([b]))
    return re.compile(out, re.DOTALL)


def count_matches(pe, pattern, limit=2):
    text, base = pe.text_view()
    rx = to_regex(pattern)
    hits = []
    for m in rx.finditer(text):
        hits.append(base + m.start())
        if len(hits) >= limit:
            break
    return hits


def fmt_pattern(pattern):
    return ' '.join('??' if b is None else f'{b:02X}' for b in pattern)


def parse_pattern(text):
    return [None if t in ('?', '??') else int(t, 16) for t in text.split()]


def make(pe, rva, max_len=96, min_len=8):
    code = pe.read(rva, max_len + 16)
    pattern = []
    for i in _md.disasm(code, rva):
        keep = insn_mask(i)
        for k, b in enumerate(i.bytes):
            pattern.append(b if keep[k] else None)
        if len(pattern) >= min_len and any(b is not None for b in pattern):
            hits = count_matches(pe, pattern)
            if len(hits) == 1 and hits[0] == rva:
                # trim trailing wildcards
                while pattern and pattern[-1] is None:
                    pattern.pop()
                return pattern
        if len(pattern) >= max_len:
            break
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('exe')
    ap.add_argument('rva', type=lambda x: int(x, 0))
    ap.add_argument('--max', type=int, default=96)
    a = ap.parse_args()
    pe = PE(a.exe)
    p = make(pe, a.rva, a.max)
    if p is None:
        print(f"0x{a.rva:X}: no unique signature within {a.max} bytes")
    else:
        print(f"0x{a.rva:X}: {fmt_pattern(p)}   ({len(p)} bytes)")


if __name__ == '__main__':
    main()
