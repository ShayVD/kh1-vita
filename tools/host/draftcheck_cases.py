"""draftcheck.py's harnesses: for each draft, the callees' specs and an input generator.

Inputs are built in the harness heap (HEAP_LO..) of a fresh RAM image per case, from a seeded RNG,
so the original and the draft see the same bytes.  Generators aim at every branch direction of the
original; draftcheck fails if one is left untried (except the ones listed as unreachable)."""
from __future__ import annotations

import struct

import eeinterp as E
from draftcheck import HEAP_LO, Spec, h64, hfloat


def addr(name: str) -> int:
    return int(name[-8:], 16)


class Heap:
    """The harness's own objects, below Run.heap."""

    def __init__(self, run):
        self.run = run
        self.p = HEAP_LO

    def alloc(self, n: int, align: int = 16) -> int:
        self.p = (self.p + align - 1) & ~(align - 1)
        a = self.p
        self.p += n
        return a

    def w(self, a: int, fmt: str, *v) -> None:
        struct.pack_into("<" + fmt, self.run.mem, a, *v)


def fbits(x: float) -> int:
    return E.fenc(x)


def rf(rng, lo=-4.0, hi=4.0) -> int:
    return fbits(rng.uniform(lo, hi))


class Harness:
    layout_name = None
    unreachable: tuple = ()
    unreachable_why = ""
    en = True  # also run against the English patch's ELF (--en-elf), the draft built with KH1_EN_TARGET


# ---------------------------------------------------------------- func_00200e28: a 2D window frame packet
class H00200e28(Harness):
    def __init__(self):
        def getbuf(run, cpu, v, key):
            return run.alloc(v[0], max(16, v[1]))
        self.specs = {
            addr("func_00266c08"): Spec("sceDmaGetChan", ["i"], "i"),
            addr("func_00266f38"): Spec("sceDmaSend", ["i", ("p", 0)]),
            addr("func_00122048"): Spec("func_00122048", ["i", "i"], getbuf),
            0x00265BC0: Spec("sceGsSyncPath", ["i", "i"], "i"),
            addr("func_001220b8"): Spec("func_001220b8", [("p", 0)]),
        }

    def setup(self, run, rng, k):
        hp = Heap(run)
        typ = rng.randrange(0, 8)
        row = 0x003F2BD8 + 32 * typ
        for j in range(16):
            struct.pack_into("<H", run.mem, row + 2 * j, rng.getrandbits(16))
        C = hp.alloc(16)
        hp.w(C, "4I", *[rng.getrandbits(32) for _ in range(4)])
        x = rng.randrange(-200, 700)
        y = rng.randrange(-200, 500)
        w = rng.choice([rng.randrange(-10, 60), rng.randrange(40, 700), 52, 51])
        return {4: typ, 5: x, 6: y, 7: w, 8: C}, {}


# ---------------------------------------------------------------- func_001c62a0: camera path load
class H001c62a0(Harness):
    def __init__(self):
        def memcpy(run, cpu, v, key):
            d, s, n = v
            run.mem[d:d + n] = run.mem[s:s + n]
            run.on_store(d, n)
            return d
        self.specs = {
            addr("func_0011ef10"): Spec("func_0011ef10", ["i", "i"], "i"),
            0x0024FFA4: Spec("memcpy", ["i", "i", "i"], memcpy, transparent=True),
        }

    def setup(self, run, rng, k):
        hp = Heap(run)
        n = rng.choice([0, -1, 1, 1, 2, 3, 5])
        if k < 4:
            n = [0, 1, 2, -3][k]
        words = [n & 0xFFFFFFFF]
        for _ in range(max(n, 0)):
            words += [rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(32)]
            words += [rf(rng) for _ in range(44)]           # 11 vectors
            words += [rf(rng) for _ in range(6)]            # f[4], lk.f4, lk.f5
        p = hp.alloc(4 * len(words) + 64)
        hp.w(p, f"{len(words)}I", *words)
        add = hp.alloc(16)
        hp.w(add, "4I", *[rf(rng) for _ in range(4)])
        st = hp.alloc(16)
        hp.w(st, "4I", *[rf(rng) for _ in range(4)])
        # the camera block (D_0037A380): random floats where the loop adds into it
        for o in range(0, 0x100 + 224 * 6, 4):
            struct.pack_into("<I", run.mem, 0x0037A380 + o, rf(rng))
        return {4: p, 5: add, 6: st}, {}


# ---------------------------------------------------------------- func_0010d470: field text layout
SUBS = [0, 1, 2, 3, 4, 5, 6, 7, 16, 17, 19, 23, 32, 33, 35, 8, 15, 36, 200]


class H0010d470(Harness):
    unreachable = ((0x10D690, False), (0x10D848, False), (0x10DE20, False), (0x10DF40, False), (0x10E2F0, False),
                   (0x10DAB4, True), (0x10E0FC, True), (0x10DD48, True), (0x10E008, False), (0x10E22C, False))
    unreachable_why = ("the >= 2^31 half of five float-to-unsigned conversions (glyph x is a 16-bit position plus "
                       "a few hundred glyph widths), two divide-by-zero traps (128 / 0 in a 13-0 code would stop "
                       "the original too; / 10 is a constant), the 25..31 range check after c < 32 and c >= 25, "
                       "c2 < 0 of an lbu, and c == 32 after c -= 25 of a 25..31 code")

    def __init__(self):
        def getstr(run, key):
            """A sub-string for case 14: glyphs and the control codes the copy loop knows."""
            import random
            rng = random.Random(h64(key, run.case, "s"))  # same in both runs of a case, varied across cases
            out = bytearray()
            for _ in range(rng.randrange(0, 6)):
                c = rng.choice([0x20, 0x41, 0x7F, 0xC0, 1, 1, 24, 25, 28, 31, 16, 2])
                out.append(c)
                if c in (24, 25, 28, 31):
                    out.append(rng.choice([57, rng.randrange(25, 256)]) if c == 24 else rng.randrange(1, 256))
            out.append(0)
            a = run.alloc(len(out) + 16)
            run.mem[a:a + len(out)] = out
            return a

        def strret(run, cpu, v, key):
            return getstr(run, key)

        def s4(run, cpu, v, key):
            a = run.alloc(16)
            struct.pack_into("<II", run.mem, a, 0, getstr(run, key))
            return a

        def u16p(run, cpu, v, key):
            a = run.alloc(16)
            struct.pack_into("<H", run.mem, a, h64(key, run.case) & 0xFFFF)
            return a

        def getnum(run, cpu, v, key):
            pa, buf = v
            i = struct.unpack_from("<i", run.mem, pa)[0]
            lo = run.mem[buf + i + 1]
            hi = run.mem[buf + i + 2]
            cpu.wr(pa, 4, i + 2)
            r = (lo + (hi << 8)) & 0xFFFF
            return r - 0x10000 if r & 0x8000 else r

        def sprintf(run, cpu, v, key):
            buf, fmt, val = v
            f = bytes(run.mem[fmt:fmt + 8]).split(b"\0")[0]
            assert f == b"%d", f
            s = str(E.s32(val)).encode()
            s = bytes(1 if c == 0x20 else (c - 15) & 0xFF for c in s) + b"\0"
            for j, c in enumerate(s):
                cpu.wr(buf + j, 1, c)
            return len(s) - 1

        def strlen(run, cpu, v, key):
            return bytes(run.mem[v[0]:v[0] + 4096]).index(b"\0")

        self.specs = {
            addr("func_0010d438"): Spec("func_0010d438", [("io", 4), ("p", 0)], getnum),
            addr("func_0010d388"): Spec("func_0010d388", [("p", 0), "str", "i"], sprintf),
            addr("func_0010d350"): Spec("func_0010d350", ["str"], strlen),
            addr("func_001ef7a0"): Spec("func_001ef7a0", [], "i"),
            addr("func_00147840"): Spec("func_00147840", ["i"], u16p),
            addr("func_00147808"): Spec("func_00147808", ["i"], strret),
            addr("func_001ba228"): Spec("func_001ba228", ["i"], strret),
            addr("func_001eafd8"): Spec("func_001eafd8", [], strret),
            addr("func_001478a0"): Spec("func_001478a0", ["i"], s4),
            addr("func_00132f60"): Spec("func_00132f60", ["i", "i"], strret),
            addr("func_00132f48"): Spec("func_00132f48", ["i"], strret),
            addr("func_00147760"): Spec("func_00147760", ["i"], strret),
            addr("func_0010d138"): Spec("func_0010d138", [("p", 0), ("p", 0)]),
            addr("func_0010d230"): Spec("func_0010d230", [("p", 0), ("p", 0)]),
        }

    def setup(self, run, rng, k):
        hp = Heap(run)
        s = bytearray()
        lks = 0
        lines = 0
        for _ in range(rng.randrange(0, 24)):
            c = rng.choice([0x20, 0x21, 0x41, 0x80, 0xFF, 1, 2, 3, 5, 6, 7, 8, 9, 10, 10, 11, 12, 13, 14, 14, 14, 15,
                            16, 19, 23, 24, 25, 27, 31])
            if c in (3, 5, 6) or (c == 13 and lks < 14):
                if lks >= 14:
                    continue
                lks += 1
            if c == 2:
                if lines >= 6:
                    continue
                lines += 1
            s.append(c)
            two = bytes([rng.getrandbits(8), rng.choice([0, 0, 1, 255])])
            if c in (5, 6, 7):
                s += two
            elif c in (11, 13):
                sub = rng.choice([0, 1, 2])
                s.append(sub)
                if sub < 2:
                    v = bytearray(two)
                    if c == 13 and v == b"\0\0":
                        v[0] = 3
                    s += v
            elif c == 14:
                s.append(rng.choice(SUBS))
            elif c == 12:
                s.append(rng.choice([255, 3, 0x80]))
            elif c == 15:
                s.append(rng.choice([0, 1, 2, 3, 9]))
            elif c == 9:
                s.append(rng.getrandbits(8))
            elif c == 10:
                if rng.random() < 0.6:
                    s.append(0)
                    s.append(rng.choice([0, 5, 25, 99, 255]))
                    s.append(rng.choice([0, 0, 1, 3]))
                else:
                    s.append(rng.randrange(1, 256))
            elif c == 24:
                s.append(rng.choice([57, rng.randrange(25, 32), rng.getrandbits(8)]))
            elif c in (25, 27, 31):
                s.append(rng.getrandbits(8))
        s.append(rng.choice([0, 4]))
        st = hp.alloc(len(s) + 16)
        run.mem[st:st + len(s)] = s
        o = hp.alloc(32)
        x14 = rng.choice([0.0, 1.0, 0.5, 1.25])
        hp.w(o, "IIHHIBBBBfff", 0, st, rng.randrange(0, 600), rng.randrange(0, 400), 0, rng.getrandbits(8), 0, 0,
             rng.getrandbits(4), x14, 0.0, 0.0)
        b = hp.alloc(16 + 16 * 384 + 128 + 64)
        # the glyph-width table D_00495280.w (s8, indexed by glyph code) and the inline-icon widths
        for j in range(0x800):
            run.mem[0x004D5300 + j] = rng.getrandbits(5)
        for j in range(8):
            struct.pack_into("<i", run.mem, 0x003C5830 + 4 * (16 + j), rng.randrange(-5000, 100000))
        return {4: o, 5: b}, {}


# ---------------------------------------------------------------- func_001636d0: two-bone IK and skeleton update
class H001636d0(Harness):
    unreachable = ((0x16389C, True), (0x164350, False))
    unreachable_why = "the default arms of two switches on a value & 3 (gcc's range checks for >= 4 and < 0)"
    def __init__(self):
        def ray(run, cpu, v, key):
            r = v[0]
            for j in range(4):
                cpu.wr(r + 0x20 + 4 * j, 4, hfloat(key, run.case, "hit", j))
            cpu.wr(r + 0x30, 2, 0xFFFF if h64(key, run.case, "id") % 3 == 0 else h64(key, run.case, "id2") & 0x7FFF)
            return None
        M = 64
        V = 16
        self.specs = {
            addr("func_00118590"): Spec("func_00118590", [("in", 0x30), "i"], ray),
            addr("func_001625c8"): Spec("func_001625c8", [("in", M), ("out", M)]),
            addr("func_001627d0"): Spec("func_001627d0", [("out", 12), ("in", V), ("in", V)]),
            addr("func_00162848"): Spec("func_00162848", [("out", V), ("in", M), ("in", V)]),
            addr("func_001628a0"): Spec("func_001628a0", [("out", M), ("in", M), ("out", 12)]),
            addr("func_00162c5c"): Spec("func_00162c5c", [("out", M), ("in", M), ("in", M)]),
            addr("func_00162cd0"): Spec("func_00162cd0", [("in", V), ("in", V), ("out", M)]),
            addr("func_00162d00"): Spec("func_00162d00", [("in", V), "i", ("io", M), ("io", M), ("in", V),
                                                          "f", "f", "f", "f"]),
            addr("func_00163150"): Spec("func_00163150", [("p", 0), "i"]),
            addr("func_00267370"): Spec("sceVu0OuterProduct", [("out", V), ("in", V), ("in", V)]),
            addr("func_002673b8"): Spec("sceVu0Normalize", [("out", V), ("in", V)]),
            addr("func_00267530"): Spec("sceVu0SubVector", [("out", V), ("in", V), ("in", V)]),
            addr("func_002675a8"): Spec("sceVu0CopyVector", [("out", V), ("in", V)]),
            addr("func_00267768"): Spec("sceVu0RotMatrixX", [("out", M), ("in", M), "f"]),
            addr("func_00267e90"): Spec("sceVu0ScaleVectorXYZ", [("out", V), ("in", V), "f"]),
            0x00267620: Spec("sceVu0UnitMatrix", [("out", M)]),
        }

    def setup(self, run, rng, k):
        hp = Heap(run)
        n = 0 if k % 50 == 7 else rng.randrange(1, 7)
        cap = n + 4
        mode = rng.choice([None, 0, 1, 2, 3])
        bones = hp.alloc(48 * cap)
        for i in range(cap):
            for j in range(11):
                hp.w(bones + 48 * i + 4 * j, "I", rf(rng, 0.1, 3.0))
            par = 0x3FF if i == 0 or rng.random() < 0.3 else rng.randrange(0, i)
            hp.w(bones + 48 * i + 44, "I", par | (rng.getrandbits(22) << 10))
        h = hp.alloc(0xA0)
        for j in range(4):
            hp.w(h + 4 * j, "I", rf(rng, 0.0, 2.0))
            hp.w(h + 0x90 + 4 * j, "i", rng.randrange(0, n + 2))
        hp.w(h + 0x10, "i", rng.choice([1, rng.randrange(1, n + 2)]))
        hp.w(h + 0x20, "i", rng.choice([-1, -1, rng.randrange(1, n + 2)]))
        mdl = hp.alloc(16)
        hp.w(mdl, "hhII", n, 0, bones, h)
        pmdl = hp.alloc(16)
        hp.w(pmdl, "I", mdl)
        x150 = hp.alloc(64 * cap)
        for o in range(0, 64 * cap, 4):
            hp.w(x150 + o, "I", rf(rng, 0.2, 2.0))
        x154 = hp.alloc(64 * 1024)
        x158 = hp.alloc(64 * cap)
        for o in range(0, 64 * cap, 4):
            hp.w(x154 + o, "I", rf(rng))
            hp.w(x158 + o, "I", rf(rng))
        o = hp.alloc(0x160)
        hp.w(o, "I", pmdl)
        hp.w(o + 0xC, "I", rng.getrandbits(5))
        hp.w(o + 0x150, "III", x150, x154, x158)
        fl = hp.alloc(4 * cap)
        for i in range(cap):
            f = rng.getrandbits(32)
            f &= ~(1 << 26) if rng.random() < 0.85 else ~0
            m = mode if mode is not None else rng.randrange(4)
            f = (f & ~(3 << 21)) | (m << 21)
            if rng.random() < 0.3:
                f &= ~((0x1FF << 11) | (1 << 28))   # s0 = 0
            if rng.random() < 0.5:
                f &= ~(1 << 23)
            if rng.random() < 0.5:
                f &= ~0x01000003
            hp.w(fl + 4 * i, "I", f)
        an = hp.alloc(0x20)
        hp.w(an + 0x14, "I", fl)
        # the matrices the indices reach (D_00351E10, D_00573F10): sane floats
        for j in range(0, 64 * 1024, 4):
            struct.pack_into("<I", run.mem, 0x00573F10 - 64 + j, rf(rng))
        return {4: o, 5: an}, {}


HARNESSES = {
    "func_00200e28": H00200e28(),
    "func_001c62a0": H001c62a0(),
    "func_0010d470": H0010d470(),
    "func_001636d0": H001636d0(),
}
