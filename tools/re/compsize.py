"""Infers EnTT component element sizes from get-component code: after `and reg, 0x7f`, the payload index is
scaled by sizeof(T) (imul/lea/shl). Prints candidate sizes per component.
    python compsize.py <exe> TypeName [TypeName...]"""
import struct, sys, collections
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from pe import PE
from entt_hash import fnv1a32

def main():
    pe = PE(sys.argv[1]); s = pe.section('.text')
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    for name in sys.argv[2:]:
        tid = fnv1a32(name); needle = struct.pack('<I', tid)
        sizes = collections.Counter(); sites = 0
        i = pe.m.find(needle, s.raw, s.raw + s.rsize)
        while i != -1 and sites < 400:
            sites += 1
            start = i - 16
            code = pe.m[start:start + 700]
            ins = list(md.disasm(code, 0))
            seen7f = False
            for k, x in enumerate(ins):
                t = x.mnemonic + ' ' + x.op_str
                if x.mnemonic == 'and' and x.op_str.endswith('0x7f'): seen7f = True; continue
                if seen7f:
                    if x.mnemonic == 'imul' and x.op_str.count(',') == 2:
                        sizes[int(x.op_str.split(',')[-1], 16)] += 1; break
                    if x.mnemonic == 'shl' and ', ' in x.op_str:
                        try: sizes[1 << int(x.op_str.split(',')[-1], 16)] += 1
                        except ValueError: pass
                        break
                    if x.mnemonic == 'lea' and '*' in x.op_str:
                        sizes['lea:' + x.op_str] += 1; break
            i = pe.m.find(needle, i + 1, s.raw + s.rsize)
        print(f'{name} id=0x{tid:08X} sites={sites} sizes={sizes.most_common(6)}')

if __name__ == '__main__':
    main()
