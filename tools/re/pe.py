"""Minimal PE64 reader over mmap (no full-file copies), for Minecraft.Windows.exe analysis.

    from pe import PE
    pe = PE(r"C:\\XboxGames\\Minecraft for Windows\\Content\\Minecraft.Windows.exe")
    pe.text      -> (rva, size) of .text
    pe.func_at(rva) -> (begin, end) from .pdata, or None
"""
import bisect
import mmap
import struct


class Section:
    def __init__(self, name, va, vsize, raw, rsize):
        self.name, self.va, self.vsize, self.raw, self.rsize = name, va, vsize, raw, rsize

    def __repr__(self):
        return f"{self.name} va=0x{self.va:X} vsize=0x{self.vsize:X}"


class PE:
    def __init__(self, path):
        self.path = path
        self._f = open(path, 'rb')
        self.m = mmap.mmap(self._f.fileno(), 0, access=mmap.ACCESS_READ)
        m = self.m
        pe = struct.unpack_from('<I', m, 0x3C)[0]
        self.timestamp = struct.unpack_from('<I', m, pe + 8)[0]
        nsec = struct.unpack_from('<H', m, pe + 6)[0]
        optsz = struct.unpack_from('<H', m, pe + 20)[0]
        opt = pe + 24
        self.image_base = struct.unpack_from('<Q', m, opt + 24)[0]
        self.dirs = [struct.unpack_from('<II', m, opt + 112 + 8 * i) for i in range(16)]
        self.sections = []
        for i in range(nsec):
            name, vsize, va, rsize, raw = struct.unpack_from('<8sIIII', m, opt + optsz + i * 40)
            self.sections.append(Section(name.rstrip(b'\0').decode(errors='replace'), va, vsize, raw, rsize))
        self._funcs = None

    # ---- addressing
    def section(self, name):
        for s in self.sections:
            if s.name == name:
                return s
        return None

    def rva2off(self, rva):
        for s in self.sections:
            if s.va <= rva < s.va + max(s.vsize, s.rsize):
                return rva - s.va + s.raw
        return None

    def off2rva(self, off):
        for s in self.sections:
            if s.raw <= off < s.raw + s.rsize:
                return off - s.raw + s.va
        return None

    def section_of(self, rva):
        for s in self.sections:
            if s.va <= rva < s.va + max(s.vsize, s.rsize):
                return s.name
        return None

    def read(self, rva, n):
        o = self.rva2off(rva)
        return bytes(self.m[o:o + n])

    def u32(self, rva):
        return struct.unpack('<I', self.read(rva, 4))[0]

    def u64(self, rva):
        return struct.unpack('<Q', self.read(rva, 8))[0]

    def cstr(self, rva, maxlen=512):
        o = self.rva2off(rva)
        e = self.m.find(b'\0', o, o + maxlen)
        return bytes(self.m[o:e if e != -1 else o + maxlen]).decode('latin1')

    @property
    def text(self):
        s = self.section('.text')
        return s.va, s.vsize

    def text_view(self):
        """memoryview of .text raw bytes (zero-copy) plus its RVA."""
        s = self.section('.text')
        return memoryview(self.m)[s.raw:s.raw + s.rsize], s.va

    # ---- functions from the exception directory
    def functions(self):
        if self._funcs is None:
            rva, size = self.dirs[3]
            o = self.rva2off(rva)
            n = size // 12
            raw = self.m[o:o + n * 12]
            begins, ends = [], []
            for i in range(n):
                b, e, _ = struct.unpack_from('<III', raw, i * 12)
                begins.append(b)
                ends.append(e)
            self._funcs = (begins, ends)
        return self._funcs

    def func_at(self, rva):
        """(begin, end) of the .pdata entry containing rva. Chained (unwind) entries are separate pieces of
        one function, so this can return a fragment; func_start() follows chains back to the primary entry."""
        begins, ends = self.functions()
        i = bisect.bisect_right(begins, rva) - 1
        if i >= 0 and begins[i] <= rva < ends[i]:
            return begins[i], ends[i]
        return None

    def unwind_info_rva(self, begin):
        begins, ends = self.functions()
        i = bisect.bisect_left(begins, begin)
        if i < len(begins) and begins[i] == begin:
            rva, _ = self.dirs[3]
            return self.u32(rva + i * 12 + 8)
        return None

    def func_start(self, rva):
        """Primary function start for rva (follows UNW_FLAG_CHAININFO chains)."""
        f = self.func_at(rva)
        if not f:
            return None
        begin = f[0]
        for _ in range(16):
            ui = self.unwind_info_rva(begin)
            if ui is None:
                break
            ui &= ~1
            hdr = self.read(ui, 4)
            flags = hdr[0] >> 3
            count = hdr[2]
            if not (flags & 0x4):  # UNW_FLAG_CHAININFO
                break
            chain_off = ui + 4 + ((count + 1) & ~1) * 2
            pb, pe_, _ = struct.unpack('<III', self.read(chain_off, 12))
            begin = pb
        return begin

    def is_func_start(self, rva):
        begins, _ = self.functions()
        i = bisect.bisect_left(begins, rva)
        return i < len(begins) and begins[i] == rva

    # ---- strings
    def find_all(self, needle: bytes, section=None, limit=10000):
        """File-offset search; returns RVAs."""
        out = []
        lo, hi = 0, len(self.m)
        if section:
            s = self.section(section)
            lo, hi = s.raw, s.raw + s.rsize
        i = self.m.find(needle, lo, hi)
        while i != -1 and len(out) < limit:
            out.append(self.off2rva(i))
            i = self.m.find(needle, i + 1, hi)
        return out

    def find_cstring(self, text: str, section='.rdata'):
        """RVAs of NUL-terminated strings exactly equal to text (preceded by NUL)."""
        b = text.encode('latin1')
        out = []
        for r in self.find_all(b + b'\0', section):
            if self.read(r - 1, 1) == b'\0':
                out.append(r)
        return out
