"""RIP-relative reference index and call index for a PE (numpy, cached).

    python xrefs.py <exe> --string "ServerInstance::initializeServer"
    python xrefs.py <exe> --rva 0x10848066
    python xrefs.py <exe> --calls-to 0x1234560

The index is built once per exe timestamp and cached in %TEMP%\\parasite_re_cache (or $RE_CACHE).
Candidates are found by opcode patterns, so a few false positives are possible (check with disasm.py).
"""
import argparse
import os
import re
import sys
import tempfile

import numpy as np

from pe import PE

MODRM = rb'[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]'
REX = rb'[\x40-\x4f]'

# (regex, extra bytes after the disp32) -- disp32 starts right after the match
GROUPS = [
    (REX + rb'[\x03\x0b\x13\x1b\x23\x2b\x33\x3b\x63\x85\x87\x89\x8b\x8d]' + MODRM, 0),
    (rb'[\x03\x0b\x13\x1b\x23\x2b\x33\x3b\x85\x89\x8b\x8d\xff]' + MODRM, 0),
    (rb'[\xf2\xf3\x66]' + REX + rb'?\x0f[\x10\x11\x28\x29\x2e\x2f\x51\x54\x55\x56\x57\x58\x59\x5a\x5c\x5d\x5e\x5f\x6e\x6f\x7e\x7f\xd6\xef\xdb\xeb\xfe\xfa\xd4]' + MODRM, 0),
    (REX + rb'?\x0f[\x10\x11\x28\x29\x2e\x2f\x54\x57\x58\x59\x5c\x5e\xb6\xb7\xbe\xbf]' + MODRM, 0),
    (REX + rb'?[\x80\x83\xc6]' + MODRM, 1),
    (REX + rb'?[\x81\xc7]' + MODRM, 4),
    (rb'\x66' + REX + rb'?[\x89\x8b\x3b\x39]' + MODRM, 0),
]


def cache_dir():
    d = os.environ.get('RE_CACHE') or os.path.join(tempfile.gettempdir(), 'parasite_re_cache')
    os.makedirs(d, exist_ok=True)
    return d


class Index:
    def __init__(self, pe: PE, verbose=True):
        self.pe = pe
        key = f"{pe.timestamp:08x}"
        path = os.path.join(cache_dir(), f"xrefs_{key}.npz")
        if os.path.exists(path):
            z = np.load(path)
            self.ref_src, self.ref_tgt = z['ref_src'], z['ref_tgt']
            self.call_src, self.call_tgt = z['call_src'], z['call_tgt']
            return
        if verbose:
            print("building xref index (one time, ~1-3 min)...", file=sys.stderr)
        text, base = pe.text_view()
        raw = np.frombuffer(text, dtype=np.uint8)
        srcs, tgts = [], []
        n = len(raw)
        for pat, extra in GROUPS:
            starts, ends = [], []
            for mt in re.finditer(pat, text):
                starts.append(mt.start())
                ends.append(mt.end())
            if not starts:
                continue
            s = np.array(starts, dtype=np.int64)
            e = np.array(ends, dtype=np.int64)
            ok = e + 4 <= n
            s, e = s[ok], e[ok]
            disp = (raw[e].astype(np.int64) | (raw[e + 1].astype(np.int64) << 8) |
                    (raw[e + 2].astype(np.int64) << 16) | (raw[e + 3].astype(np.int64) << 24))
            disp = np.where(disp >= 2**31, disp - 2**32, disp)
            tgt = base + e + 4 + extra + disp
            srcs.append(base + s)
            tgts.append(tgt)
            if verbose:
                print(f"  group {pat[:20]!r}: {len(s)}", file=sys.stderr)
        src = np.concatenate(srcs)
        tgt = np.concatenate(tgts)
        img = max(s.va + s.vsize for s in pe.sections)
        keep = (tgt > 0) & (tgt < img)
        src, tgt = src[keep], tgt[keep]
        order = np.argsort(tgt, kind='stable')
        self.ref_src, self.ref_tgt = src[order].astype(np.uint32), tgt[order].astype(np.uint32)

        # direct calls / jumps to known function starts
        begins = np.array(pe.functions()[0], dtype=np.int64)
        cs, ct = [], []
        for op in (0xE8, 0xE9):
            pos = np.flatnonzero(raw[:-5] == op)
            rel = (raw[pos + 1].astype(np.int64) | (raw[pos + 2].astype(np.int64) << 8) |
                   (raw[pos + 3].astype(np.int64) << 16) | (raw[pos + 4].astype(np.int64) << 24))
            rel = np.where(rel >= 2**31, rel - 2**32, rel)
            t = base + pos + 5 + rel
            idx = np.searchsorted(begins, t)
            idx = np.clip(idx, 0, len(begins) - 1)
            hit = begins[idx] == t
            cs.append(base + pos[hit])
            ct.append(t[hit])
        csrc, ctgt = np.concatenate(cs), np.concatenate(ct)
        order = np.argsort(ctgt, kind='stable')
        self.call_src, self.call_tgt = csrc[order].astype(np.uint32), ctgt[order].astype(np.uint32)
        np.savez(path, ref_src=self.ref_src, ref_tgt=self.ref_tgt, call_src=self.call_src, call_tgt=self.call_tgt)
        if verbose:
            print(f"index: {len(self.ref_src)} rip refs, {len(self.call_src)} calls -> {path}", file=sys.stderr)

    def refs_to(self, rva):
        lo = np.searchsorted(self.ref_tgt, rva, 'left')
        hi = np.searchsorted(self.ref_tgt, rva, 'right')
        return [int(x) for x in self.ref_src[lo:hi]]

    def refs_to_range(self, lo_rva, hi_rva):
        lo = np.searchsorted(self.ref_tgt, lo_rva, 'left')
        hi = np.searchsorted(self.ref_tgt, hi_rva, 'left')
        return [(int(s), int(t)) for s, t in zip(self.ref_src[lo:hi], self.ref_tgt[lo:hi])]

    def calls_to(self, rva):
        lo = np.searchsorted(self.call_tgt, rva, 'left')
        hi = np.searchsorted(self.call_tgt, rva, 'right')
        return [int(x) for x in self.call_src[lo:hi]]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('exe')
    ap.add_argument('--string')
    ap.add_argument('--substring', help='any string containing this text')
    ap.add_argument('--rva', type=lambda x: int(x, 0))
    ap.add_argument('--calls-to', type=lambda x: int(x, 0))
    a = ap.parse_args()
    pe = PE(a.exe)
    ix = Index(pe)
    targets = []
    if a.string:
        targets = pe.find_cstring(a.string)
    if a.substring:
        for r in pe.find_all(a.substring.encode('latin1'), '.rdata', 50):
            # walk back to the string start
            s = r
            while pe.read(s - 1, 1) != b'\0':
                s -= 1
            targets.append(s)
    if a.rva is not None:
        targets.append(a.rva)
    for t in sorted(set(targets)):
        print(f"target 0x{t:X} {pe.cstr(t, 120)!r}" if pe.section_of(t) == '.rdata' else f"target 0x{t:X}")
        for s in ix.refs_to(t):
            fs = pe.func_start(s)
            print(f"   ref at 0x{s:X}  in func 0x{fs:X}" if fs else f"   ref at 0x{s:X}")
    if a.calls_to is not None:
        for s in ix.calls_to(a.calls_to):
            fs = pe.func_start(s)
            print(f"   call at 0x{s:X}  in func 0x{(fs or 0):X}")


if __name__ == '__main__':
    main()
