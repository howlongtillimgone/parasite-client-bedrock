"""EnTT type-id helpers: FNV-1a 32 of the stripped type name, plus a check of which variant the binary uses.

    python entt_hash.py <exe> StateVectorComponent AbilitiesComponent ...
"""
import struct
import sys

from pe import PE


def fnv1a32(s: str) -> int:
    h = 2166136261
    for c in s.encode():
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return h


def fnv1a64(s: str) -> int:
    h = 14695981039346656037
    for c in s.encode():
        h = ((h ^ c) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


VARIANTS = {
    'fnv1a32(name)': lambda n: (fnv1a32(n), 4),
    'fnv1a32("struct "+name)': lambda n: (fnv1a32('struct ' + n), 4),
    'fnv1a32("class "+name)': lambda n: (fnv1a32('class ' + n), 4),
    'fnv1a64(name)': lambda n: (fnv1a64(n), 8),
}


def count_in_text(pe, value, size):
    s = pe.section('.text')
    needle = struct.pack('<I' if size == 4 else '<Q', value)
    n = 0
    i = pe.m.find(needle, s.raw, s.raw + s.rsize)
    first = []
    while i != -1:
        n += 1
        if len(first) < 6:
            first.append(pe.off2rva(i))
        i = pe.m.find(needle, i + 1, s.raw + s.rsize)
    return n, first


if __name__ == '__main__':
    pe = PE(sys.argv[1])
    for name in sys.argv[2:]:
        print(name)
        for vname, fn in VARIANTS.items():
            v, size = fn(name)
            n, first = count_in_text(pe, v, size)
            print(f"   {vname:28s} 0x{v:0{size*2}X}  in .text: {n:5d}  first: {[hex(x) for x in first]}")
