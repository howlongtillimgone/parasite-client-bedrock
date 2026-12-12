"""Check a signature file against a game exe.

    python sigcheck.py <exe> sigs-1.26.70.json

Kinds:
  function | instruction : "pattern" must match exactly once in .text (RVA printed, plus "offset" applied)
  entt_assure            : "type" (EnTT component name). The pool getter assure<T>(registry*, id) is the
                           call target after `mov edx, fnv1a32(type)`; all call sites must agree.
Exit code 1 if anything fails.
"""
import collections
import json
import struct
import sys

from entt_hash import fnv1a32
from pe import PE
from sigmaker import count_matches, parse_pattern


def resolve_assure(pe, type_name):
    h = fnv1a32(type_name)
    s = pe.section('.text')
    needle = b'\xba' + struct.pack('<I', h)
    targets = collections.Counter()
    i = pe.m.find(needle, s.raw, s.raw + s.rsize)
    while i != -1:
        nxt = pe.m[i + 5:i + 10]
        if nxt[0] == 0xE8:
            rel = struct.unpack('<i', nxt[1:5])[0]
            targets[pe.off2rva(i) + 10 + rel] += 1
        i = pe.m.find(needle, i + 1, s.raw + s.rsize)
    return h, targets


def main():
    exe, path = sys.argv[1], sys.argv[2]
    pe = PE(exe)
    data = json.load(open(path, encoding='utf-8'))
    ok_all = True
    for name, e in data['sigs'].items():
        kind = e.get('kind')
        if kind == 'entt_assure':
            h, t = resolve_assure(pe, e['type'])
            if len(t) == 1:
                (rva, n), = t.items()
                note = '' if 'rva' not in e or int(e['rva'], 16) == rva else f"  (file says {e['rva']} - update it)"
                print(f"OK    {name:40s} 0x{rva:X}  ({n} call sites, id 0x{h:08X}){note}")
            else:
                ok_all = False
                print(f"FAIL  {name:40s} {len(t)} distinct call targets for id 0x{h:08X}: {dict(t.most_common(4))}")
            continue
        pat = parse_pattern(e['pattern'])
        hits = count_matches(pe, pat, limit=3)
        if len(hits) == 1:
            rva = hits[0] + int(str(e.get('offset', 0)), 0)
            note = '' if 'rva' not in e or int(e['rva'], 16) == rva else f"  (file says {e['rva']} - update it)"
            print(f"OK    {name:40s} 0x{rva:X}{note}")
        else:
            ok_all = False
            print(f"FAIL  {name:40s} {len(hits)} matches")
    sys.exit(0 if ok_all else 1)


if __name__ == '__main__':
    main()
