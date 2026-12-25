"""Read a crash dump written by `ParasiteLauncher.exe --gametest` (data\\selftest\\crash-*.dmp) and show who crashed.

    python crashstack.py <dump> [--all-threads] [--disasm N] [--symbols DIR]

Prints the exception (code, address, fail-fast reason), the crashing thread's registers, and its call stack, found
by scanning the stack for return addresses that follow a call instruction. Each frame is shown as module+RVA; for
Minecraft.Windows.exe also the start of the function it's in (from .pdata) and its name when one of our signature
files for that build of the game knows it (addresses differ between builds, so the PE timestamp must match); for ParasiteClient and Windows DLLs the symbol from dbghelp when a matching PDB is found.
--disasm N disassembles N instructions before each game call site (default 6).
Release builds name only the PDB's file, not its folder, so PDBs are looked for next to the DLL, in this repository's
bin\\Release and bin\\Debug, and in each --symbols DIR (for example an unzipped ParasiteClient-x.y.z-symbols.zip).
No third-party tools besides capstone (already used by disasm.py).
"""
import argparse
import bisect
import ctypes
import glob
import json
import os
import re
import struct
import sys

import capstone

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
GAME_FALLBACK = r"C:\XboxGames\Minecraft for Windows\Content\Minecraft.Windows.exe"
FAILFAST = {2: "stack cookie (buffer overrun)", 3: "corrupt list entry", 5: "invalid argument", 7: "fatal app exit",
            10: "Control Flow Guard: an indirect call to an address that isn't a function (corrupt object or freed memory)",
            14: "invalid reference count", 38: "heap corruption"}


class Dump:
    def __init__(self, path):
        self.b = open(path, 'rb').read()
        sig, ver, n, rva = struct.unpack_from('<4sIII', self.b, 0)
        if sig != b'MDMP':
            raise SystemExit("not a minidump")
        self.streams = {}
        for i in range(n):
            t, size, r = struct.unpack_from('<III', self.b, rva + i * 12)
            self.streams.setdefault(t, (r, size))
        self.modules = self._modules()
        self.mem = self._memory()
        self.threads = self._threads()

    def _str(self, rva):
        n = struct.unpack_from('<I', self.b, rva)[0]
        return self.b[rva + 4:rva + 4 + n].decode('utf-16-le', errors='replace')

    def _modules(self):
        out = []
        if 4 not in self.streams:
            return out
        r, _ = self.streams[4]
        n = struct.unpack_from('<I', self.b, r)[0]
        for i in range(n):
            o = r + 4 + i * 108
            base, size, _, ts, name = struct.unpack_from('<QIIII', self.b, o)
            out.append((base, size, self._str(name), ts))
        out.sort()
        return out

    def _memory(self):
        ranges = []
        if 5 in self.streams:
            r, _ = self.streams[5]
            n = struct.unpack_from('<I', self.b, r)[0]
            for i in range(n):
                start, size, rva = struct.unpack_from('<QII', self.b, r + 4 + i * 16)
                ranges.append((start, size, rva))
        if 9 in self.streams:
            r, _ = self.streams[9]
            n, base = struct.unpack_from('<QQ', self.b, r)
            off = base
            for i in range(n):
                start, size = struct.unpack_from('<QQ', self.b, r + 16 + i * 16)
                ranges.append((start, size, off))
                off += size
        ranges.sort()
        return ranges

    def _threads(self):
        out = {}
        if 3 not in self.streams:
            return out
        r, _ = self.streams[3]
        n = struct.unpack_from('<I', self.b, r)[0]
        for i in range(n):
            o = r + 4 + i * 48
            tid = struct.unpack_from('<I', self.b, o)[0]
            stack_start, _, _ = struct.unpack_from('<QII', self.b, o + 24)
            csize, crva = struct.unpack_from('<II', self.b, o + 40)
            out[tid] = (stack_start, self.b[crva:crva + csize])
        return out

    def read(self, addr, n):
        starts = [m[0] for m in self.mem]
        i = bisect.bisect_right(starts, addr) - 1
        if i >= 0:
            start, size, rva = self.mem[i]
            if start <= addr and addr + n <= start + size:
                return self.b[rva + addr - start:rva + addr - start + n]
        return None

    def module_of(self, addr):
        for base, size, name, ts in self.modules:
            if base <= addr < base + size:
                return base, size, name, ts
        return None

    def exception(self):
        if 6 not in self.streams:
            return None
        r, _ = self.streams[6]
        tid = struct.unpack_from('<I', self.b, r)[0]
        code, flags, _, addr, nparams = struct.unpack_from('<IIQQI', self.b, r + 8)
        params = struct.unpack_from('<15Q', self.b, r + 8 + 32)[:nparams]
        csize, crva = struct.unpack_from('<II', self.b, r + 8 + 152)
        return tid, code, addr, params, self.b[crva:crva + csize]


REGS = ['rax', 'rcx', 'rdx', 'rbx', 'rsp', 'rbp', 'rsi', 'rdi', 'r8', 'r9', 'r10', 'r11', 'r12', 'r13', 'r14', 'r15']


def regs(ctx):
    if len(ctx) < 0x100:
        return {}
    v = struct.unpack_from('<16Q', ctx, 0x78)
    d = dict(zip(REGS, v))
    d['rip'] = struct.unpack_from('<Q', ctx, 0xF8)[0]
    return d


class Symbols:
    """dbghelp, for our DLL (PDB) and Windows DLLs (exports). Best effort."""
    class SYMBOL_INFOW(ctypes.Structure):
        _fields_ = [('SizeOfStruct', ctypes.c_ulong), ('TypeIndex', ctypes.c_ulong), ('Reserved', ctypes.c_uint64 * 2),
                    ('Index', ctypes.c_ulong), ('Size', ctypes.c_ulong), ('ModBase', ctypes.c_uint64), ('Flags', ctypes.c_ulong),
                    ('Value', ctypes.c_uint64), ('Address', ctypes.c_uint64), ('Register', ctypes.c_ulong), ('Scope', ctypes.c_ulong),
                    ('Tag', ctypes.c_ulong), ('NameLen', ctypes.c_ulong), ('MaxNameLen', ctypes.c_ulong), ('Name', ctypes.c_wchar * 512)]

    def __init__(self, search=None):
        self.ok = False
        try:
            self.d = ctypes.WinDLL('dbghelp')
            self.h = ctypes.c_void_p(0x5043)   # any unique value: no live process
            self.d.SymSetOptions(0x2 | 0x10)   # undecorate names, load line info
            self.ok = bool(self.d.SymInitializeW(self.h, ctypes.c_wchar_p(search) if search else None, False))
            self.d.SymLoadModuleExW.restype = ctypes.c_uint64
        except OSError:
            pass

    def load(self, path, base, size):
        if self.ok and os.path.exists(path):
            self.d.SymLoadModuleExW(self.h, None, ctypes.c_wchar_p(path), None, ctypes.c_uint64(base), ctypes.c_ulong(size), None, 0)

    def name(self, addr):
        if not self.ok:
            return None
        s = self.SYMBOL_INFOW()
        s.SizeOfStruct = 88
        s.MaxNameLen = 511
        disp = ctypes.c_uint64(0)
        if self.d.SymFromAddrW(self.h, ctypes.c_uint64(addr), ctypes.byref(disp), ctypes.byref(s)):
            return f"{s.Name}+0x{disp.value:X}"
        return None


def known_game_functions(timestamp):
    """Function start -> name, from the signature files made for the game build with this PE timestamp."""
    names = {}
    for f in glob.glob(os.path.join(HERE, 'sigs-*.json')):
        try:
            d = json.load(open(f, encoding='utf-8'))
        except Exception:
            continue
        built = re.search(r'PE timestamp 0x([0-9A-Fa-f]{8})', d.get('notes', ''))
        if not built or int(built[1], 16) != timestamp:
            continue

        def walk(o):
            if isinstance(o, dict):
                for k, v in o.items():
                    if isinstance(v, dict) and 'rva' in v:
                        if v.get('kind', 'function') == 'function':
                            try:
                                names.setdefault(int(str(v['rva']), 16), k)
                            except ValueError:
                                pass
                    else:
                        walk(v)
            elif isinstance(o, list):
                for x in o:
                    walk(x)
        walk(d)
    return names


def pe_timestamp(p):
    return struct.unpack_from('<I', p.m, struct.unpack_from('<I', p.m, 0x3C)[0] + 8)[0]


def is_call_before(code, ret):
    """code = the bytes ending at the return address. True if they end with a call instruction."""
    n = len(code)
    if n >= 5 and code[n - 5] == 0xE8:
        return True
    if n >= 6 and code[n - 6] == 0xFF and code[n - 5] == 0x15:
        return True
    for k in (2, 3, 4, 6, 7):   # call reg / [reg+disp8] / [reg+disp32], with or without REX
        if n >= k:
            c = code[n - k:]
            i = 1 if c[0] in range(0x40, 0x50) else 0
            if len(c) > i + 1 and c[i] == 0xFF and (c[i + 1] >> 3) & 7 == 2:
                return True
    return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dump')
    ap.add_argument('--all-threads', action='store_true')
    ap.add_argument('--disasm', type=int, default=6)
    ap.add_argument('--symbols', action='append', default=[], metavar='DIR', help='another folder with PDBs (repeatable)')
    a = ap.parse_args()
    d = Dump(a.dump)
    repo = os.path.normpath(os.path.join(HERE, '..', '..'))
    search = [os.path.abspath(x) for x in a.symbols] + [os.path.join(repo, 'bin', c) for c in ('Release', 'Debug')]
    syms = Symbols(';'.join(x for x in search if os.path.isdir(x)))
    pes = {}
    game_ts = next((ts for _, _, name, ts in d.modules if name.lower().endswith('minecraft.windows.exe')), 0)
    game_names = known_game_functions(game_ts)
    if game_ts and not game_names:
        print(f"No signature file for this build of the game (PE timestamp 0x{game_ts:08X}): its functions won't be named.")
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

    def pe_for(name):
        if name in pes:
            return pes[name]
        p = None
        game = name.lower().endswith('minecraft.windows.exe')
        for cand in (name, GAME_FALLBACK if game else None):
            if cand and os.path.exists(cand):
                try:
                    p = PE(cand)
                except OSError:
                    continue
                if game and pe_timestamp(p) != game_ts:
                    print("The installed game isn't the build that crashed, so most game frames can't be checked and are left out.")
                    p = None
                break
        pes[name] = p
        return p

    for base, size, name, ts in d.modules:
        low = name.lower()
        if 'parasiteclient' in low or low.endswith(('ntdll.dll', 'kernelbase.dll', 'kernel32.dll', 'ucrtbase.dll', 'vcruntime140.dll', 'msvcp140.dll')):
            syms.load(name, base, size)

    def where(addr):
        m = d.module_of(addr)
        if not m:
            return f"0x{addr:X} (no module)"
        base, size, name, ts = m
        short = os.path.basename(name)
        rva = addr - base
        s = f"{short}+0x{rva:X}"
        if short.lower() == 'minecraft.windows.exe':
            p = pe_for(name)
            if p:
                f = p.func_start(rva - 1)
                if f is not None:
                    s += f"  in sub_{f:X}+0x{rva - f:X}"
                    if f in game_names:
                        s += f" = {game_names[f]}"
        else:
            n = syms.name(addr)
            if n:
                s += f"  {n}"
        return s

    exc = d.exception()
    if not exc:
        print("No exception record in this dump.")
        return
    tid, code, addr, params, ctx = exc
    print(f"Exception 0x{code:08X} at {where(addr)}  (thread {tid})")
    if code == 0xC0000409 and params:
        print(f"  fail-fast code {params[0]}: {FAILFAST.get(params[0], 'see FAST_FAIL_* in winnt.h')}")
    if params:
        print("  parameters: " + ", ".join(f"0x{p:X}" for p in params))
    r = regs(ctx) or regs(d.threads.get(tid, (0, b''))[1])
    if r:
        print("Registers: " + "  ".join(f"{k}={v:X}" for k, v in r.items()))
        for k in ('rax', 'rcx', 'rdx', 'r8', 'r9'):
            m = d.module_of(r[k])
            if m:
                print(f"  {k} points into {where(r[k])}")

    def stack(t_id, rsp):
        mem_end = None
        for start, size, _ in d.mem:
            if start <= rsp < start + size:
                mem_end = start + size
        if mem_end is None:
            print("  (stack memory not in the dump)")
            return
        shown = 0
        for p in range(rsp & ~7, min(mem_end, rsp + 0x10000) - 7, 8):
            raw = d.read(p, 8)
            if raw is None:
                break
            v = struct.unpack('<Q', raw)[0]
            m = d.module_of(v)
            if not m:
                continue
            base, size, name, ts = m
            before = d.read(v - 8, 8)
            if before is None:
                pe = pe_for(name)
                if pe:
                    try:
                        before = pe.read(v - base - 8, 8)
                    except Exception:
                        before = None
            if before is None or not is_call_before(before, v):
                continue
            print(f"  [rsp+0x{p - rsp:04X}] {where(v)}")
            if a.disasm and os.path.basename(name).lower() == 'minecraft.windows.exe' and shown < 6:
                pe = pe_for(name)
                if pe:
                    rva = v - base
                    f = pe.func_at(rva - 1)
                    lo = max(f[0] if f else rva - 64, rva - 64)
                    code = pe.read(lo, rva - lo)
                    ins = list(md.disasm(code, lo))
                    for i in ins[-a.disasm:]:
                        print(f"        {i.address:09X}  {i.mnemonic} {i.op_str}")
                shown += 1

    print(f"\nCall stack of the crashing thread {tid} (return addresses after a call; may include a few stale ones):")
    stack(tid, r.get('rsp', 0) if r else 0)
    if a.all_threads:
        for t_id, (_, c) in d.threads.items():
            if t_id == tid:
                continue
            rr = regs(c)
            if rr:
                print(f"\nThread {t_id}: rip {where(rr['rip'])}")
                stack(t_id, rr['rsp'])
    print("\nModules: " + ", ".join(f"{os.path.basename(n)}@{b:X}" for b, s, n, t in d.modules if 'parasite' in n.lower() or 'minecraft' in n.lower()))


if __name__ == '__main__':
    main()
