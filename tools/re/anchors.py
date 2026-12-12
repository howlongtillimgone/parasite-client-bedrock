"""Find functions by the text anchors the game leaves in its binary.

Bedrock keeps __FUNCSIG__-style strings ("virtual void __cdecl ServerLevel::_subTick(void)") in assert/error
descriptors {file*, funcsig*, line...} in .rdata/.data, and profiler labels ("ServerInstance::initializeServer")
referenced straight from code. Both survive updates far better than byte patterns.

    python anchors.py <exe> "virtual void __cdecl ServerLevel::_subTick(void)" ...
    python anchors.py <exe> --grep "MinecraftGame::"          # list matching function-signature strings
"""
import argparse
import re
import struct

from pe import PE
from xrefs import Index


def string_starts(pe, text):
    """RVAs of NUL-delimited strings in .rdata that equal text."""
    out = []
    for h in pe.find_all(text.encode('latin1') + b'\0', '.rdata', 20):
        if pe.read(h - 1, 1) == b'\0':
            out.append(h)
    return out


def functions_for_anchor(pe, ix, text):
    """[(function_start, how)] for code that references the string directly or via a descriptor."""
    found = []
    for st in string_starts(pe, text):
        for r in ix.refs_to(st):
            f = pe.func_start(r)
            if f:
                found.append((f, f"direct ref at 0x{r:X}"))
        ptr = struct.pack('<Q', pe.image_base + st)
        for sec in ('.rdata', '.data'):
            for slot in pe.find_all(ptr, sec, 50):
                # descriptors are {file*, funcsig*, ...}: the funcsig sits at +0x8
                for back in (8,):
                    for r in ix.refs_to(slot - back):
                        f = pe.func_start(r)
                        if f:
                            found.append((f, f"descriptor 0x{slot - back:X} (+0x{back:X}) ref at 0x{r:X}"))
    uniq = {}
    for f, how in found:
        uniq.setdefault(f, how)
    return sorted(uniq.items())


def vtable_slots(pe, func):
    return pe.find_all(struct.pack('<Q', pe.image_base + func), '.rdata', 20)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('exe')
    ap.add_argument('anchors', nargs='*')
    ap.add_argument('--grep')
    a = ap.parse_args()
    pe = PE(a.exe)
    if a.grep:
        for s in sorted(set(x.decode('latin1') for x in re.findall(rb'[ -~]{0,120}__cdecl [ -~]{3,200}', pe.m))):
            if a.grep in s:
                print(s)
        return
    ix = Index(pe)
    for text in a.anchors:
        res = functions_for_anchor(pe, ix, text)
        print(text)
        if not res:
            print("   (no code reference found)")
        for f, how in res:
            print(f"   func 0x{f:X}  via {how}; vtable slots {[hex(s) for s in vtable_slots(pe, f)[:3]]}; callers {len(ix.calls_to(f))}")


if __name__ == '__main__':
    main()
