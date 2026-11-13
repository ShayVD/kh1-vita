#!/usr/bin/env python3
"""A small EE (R5900) interpreter for differential checks of single game functions (draftcheck.py).

It runs one function at a time over a flat 32 MB RAM image: the integer ISA with the EE's 64-bit
registers (and the 128-bit lq/sq moves), the three-operand mult, the second multiplier pipeline
(mult1/div1/mflo1/mfhi1), the FPU in single precision with the EE's rules (no NaN or infinity:
exponent 255 is an ordinary number, overflow saturates to +-max, denormals flush to zero, results
round toward zero), and the few COP2 moves game code uses (lqc2/sqc2/qmfc2/qmtc2 and $vf0).
A call (jal/jalr) to code outside the function goes to `on_call`, which the caller provides: the
checks model every callee as an uninterpreted function of its inputs.

Unknown instructions raise Unsupported; a check that meets one fails loudly rather than guessing.
Exactness against the real EE matters less than determinism: draftcheck runs the original and the
draft in this same interpreter and compares them with each other.
"""
from __future__ import annotations

import math
import struct

RAM = 0x00C00000  # the part of the EE's 32 MB the checks use
M64 = (1 << 64) - 1
M32 = 0xFFFFFFFF
FMAX = 0x7F7FFFFF


class Unsupported(Exception):
    pass


class Fault(Exception):
    pass


def sx32(v: int) -> int:
    v &= M32
    return (v | ~M32) & M64 if v & 0x80000000 else v


def s64(v: int) -> int:
    v &= M64
    return v - (1 << 64) if v >> 63 else v


def s32(v: int) -> int:
    v &= M32
    return v - (1 << 32) if v >> 31 else v


def fdec(b: int) -> float:
    """EE single: exponent 255 is a normal number, denormals are zero."""
    s = -1.0 if b >> 31 else 1.0
    e = (b >> 23) & 0xFF
    m = b & 0x7FFFFF
    if e == 0:
        return s * 0.0
    return s * math.ldexp(1.0 + m / 8388608.0, e - 127)


def fenc(x: float) -> int:
    """Round toward zero to the EE's single, saturating; zero keeps its sign."""
    if x == 0.0 or math.isnan(x):
        return 0x80000000 if math.copysign(1.0, x) < 0 else 0
    s = 0x80000000 if x < 0 else 0
    a = abs(x)
    if math.isinf(a):
        return s | FMAX
    m, e = math.frexp(a)          # a = m * 2^e, 0.5 <= m < 1
    e -= 1                        # a = (2m) * 2^e
    be = e + 127
    if be <= 0:
        return s                  # flush to zero
    if be > 255:
        return s | FMAX
    frac = int((2.0 * m - 1.0) * 8388608.0)  # truncation toward zero
    return s | (be << 23) | frac


class Cpu:
    def __init__(self, mem: bytearray):
        self.mem = mem
        self.r = [0] * 32          # low 64 bits
        self.hi64 = [0] * 32       # upper 64 bits (lq/sq, pcpyld...)
        self.f = [0] * 32          # FPU registers as bit patterns
        self.acc = 0               # FPU accumulator (bits)
        self.fcc = False
        self.lo = self.hi = self.lo1 = self.hi1 = 0
        self.vf = [[0, 0, 0, 0] for _ in range(32)]
        self.pc = 0
        self.on_call = None        # fn(cpu, target, ret) -> None
        self.on_store = None       # fn(addr, size)
        self.lo_code = self.hi_code = 0
        self.steps = 0
        self.max_steps = 2_000_000
        self.visited: set[int] = set()
        self.edges: set[tuple[int, bool]] = set()

    # ---- memory
    def chk(self, a: int, n: int) -> int:
        a &= M32
        if a >= 0x20000000:
            a &= 0x1FFFFFFF  # kseg / uncached mirrors
        if a + n > len(self.mem) or a % n:
            raise Fault(f"bad {n}-byte access at {a:#x} (pc {self.pc:#x})")
        return a

    def rd(self, a: int, n: int) -> int:
        a = self.chk(a, n)
        return int.from_bytes(self.mem[a:a + n], "little")

    def wr(self, a: int, n: int, v: int) -> None:
        a = self.chk(a, n)
        self.mem[a:a + n] = (v & ((1 << (8 * n)) - 1)).to_bytes(n, "little")
        if self.on_store:
            self.on_store(a, n)

    # ---- registers
    def setr(self, i: int, v: int) -> None:
        if i:
            self.r[i] = v & M64

    def ff(self, i: int) -> float:
        return fdec(self.f[i])

    # ---- run
    def call(self, entry: int, lo: int, hi: int, ret: int = 0x00000008) -> None:
        """Run the function at `entry` (code in [lo, hi)) until it returns to `ret`."""
        self.lo_code, self.hi_code = lo, hi
        self.r[31] = ret
        self.pc = entry
        while self.pc != ret:
            self.steps += 1
            if self.steps > self.max_steps:
                raise Fault("step limit")
            self.exec_at(self.pc)

    def fetch(self, pc: int) -> int:
        if not (self.lo_code <= pc < self.hi_code):
            raise Fault(f"pc {pc:#x} left the function")
        return struct.unpack_from("<I", self.mem, pc)[0]

    def exec_at(self, pc: int) -> None:
        w = self.fetch(pc)
        self.visited.add(pc)
        tgt = self.step(w, pc)
        if tgt is None:
            self.pc = pc + 4
            return
        kind, dest, likely, taken = tgt
        if kind == "b":
            self.edges.add((pc, taken))
            if not taken:
                if likely:
                    self.pc = pc + 8
                    return
                self.exec_slot(pc + 4)
                self.pc = pc + 8
                return
            self.exec_slot(pc + 4)
            self.pc = dest
            return
        if kind == "j":
            self.exec_slot(pc + 4)
            if not (self.lo_code <= dest < self.hi_code) and dest != self.r[31] & M32 and (self.fetch(pc) >> 26) == 2:
                ret = self.r[31] & M32  # a tail call: `j` out of the function
                self.on_call(self, dest, ret)
                self.pc = ret
                return
            self.pc = dest
            return
        if kind == "call":
            self.exec_slot(pc + 4)
            ret = pc + 8
            if self.lo_code <= dest < self.hi_code:
                self.pc = dest
                return
            self.on_call(self, dest, ret)
            self.pc = ret
            return
        raise AssertionError(kind)

    def exec_slot(self, pc: int) -> None:
        w = self.fetch(pc)
        self.visited.add(pc)
        if self.step(w, pc) is not None:
            raise Unsupported(f"branch in a delay slot at {pc:#x}")

    # ---- decode
    def step(self, w: int, pc: int):
        op = w >> 26
        rs = (w >> 21) & 31
        rt = (w >> 16) & 31
        rd = (w >> 11) & 31
        sa = (w >> 6) & 31
        fn = w & 63
        imm = w & 0xFFFF
        simm = imm - 0x10000 if imm & 0x8000 else imm
        R = self.r
        if op == 0:
            if fn == 0x00:
                self.setr(rd, sx32(R[rt] << sa))
            elif fn == 0x02:
                self.setr(rd, sx32((R[rt] & M32) >> sa))
            elif fn == 0x03:
                self.setr(rd, sx32(s32(R[rt]) >> sa))
            elif fn == 0x04:
                self.setr(rd, sx32(R[rt] << (R[rs] & 31)))
            elif fn == 0x06:
                self.setr(rd, sx32((R[rt] & M32) >> (R[rs] & 31)))
            elif fn == 0x07:
                self.setr(rd, sx32(s32(R[rt]) >> (R[rs] & 31)))
            elif fn == 0x08:  # jr
                return ("j", R[rs] & M32, False, True)
            elif fn == 0x09:  # jalr
                dest = R[rs] & M32
                self.setr(rd, pc + 8)
                return ("call", dest, False, True)
            elif fn == 0x0A:  # movz
                if R[rt] == 0:
                    self.setr(rd, R[rs])
            elif fn == 0x0B:  # movn
                if R[rt] != 0:
                    self.setr(rd, R[rs])
            elif fn == 0x0D:  # break
                raise Fault(f"break at {pc:#x}")
            elif fn == 0x0F:  # sync
                pass
            elif fn == 0x10:
                self.setr(rd, self.hi)
            elif fn == 0x11:
                self.hi = R[rs]
            elif fn == 0x12:
                self.setr(rd, self.lo)
            elif fn == 0x13:
                self.lo = R[rs]
            elif fn == 0x14:
                self.setr(rd, R[rt] << (R[rs] & 63))
            elif fn == 0x16:
                self.setr(rd, (R[rt] & M64) >> (R[rs] & 63))
            elif fn == 0x17:
                self.setr(rd, s64(R[rt]) >> (R[rs] & 63))
            elif fn in (0x18, 0x19):  # mult / multu (EE: also rd)
                a, b = (s32(R[rs]), s32(R[rt])) if fn == 0x18 else (R[rs] & M32, R[rt] & M32)
                p = a * b
                self.lo, self.hi = sx32(p), sx32(p >> 32)
                self.setr(rd, self.lo)
            elif fn in (0x1A, 0x1B):  # div / divu
                self.lo, self.hi = self._div(R[rs], R[rt], fn == 0x1A)
            elif fn == 0x20 or fn == 0x21:
                self.setr(rd, sx32(R[rs] + R[rt]))
            elif fn == 0x22 or fn == 0x23:
                self.setr(rd, sx32(R[rs] - R[rt]))
            elif fn == 0x24:
                self.setr(rd, R[rs] & R[rt])
            elif fn == 0x25:
                self.setr(rd, R[rs] | R[rt])
            elif fn == 0x26:
                self.setr(rd, R[rs] ^ R[rt])
            elif fn == 0x27:
                self.setr(rd, ~(R[rs] | R[rt]))
            elif fn == 0x2A:
                self.setr(rd, int(s64(R[rs]) < s64(R[rt])))
            elif fn == 0x2B:
                self.setr(rd, int(R[rs] < R[rt]))
            elif fn == 0x2C or fn == 0x2D:
                self.setr(rd, R[rs] + R[rt])
            elif fn == 0x2E or fn == 0x2F:
                self.setr(rd, R[rs] - R[rt])
            elif fn == 0x34:  # teq
                if R[rs] == R[rt]:
                    raise Fault(f"teq trap at {pc:#x}")
            elif fn == 0x38:
                self.setr(rd, R[rt] << sa)
            elif fn == 0x3A:
                self.setr(rd, R[rt] >> sa)
            elif fn == 0x3B:
                self.setr(rd, s64(R[rt]) >> sa)
            elif fn == 0x3C:
                self.setr(rd, R[rt] << (sa + 32))
            elif fn == 0x3E:
                self.setr(rd, R[rt] >> (sa + 32))
            elif fn == 0x3F:
                self.setr(rd, s64(R[rt]) >> (sa + 32))
            else:
                raise Unsupported(f"special {fn:#x} at {pc:#x}")
            return None
        if op == 1:  # regimm
            v = s64(R[rs])
            cond = {0: v < 0, 1: v >= 0, 2: v < 0, 3: v >= 0}.get(rt)
            if cond is None:
                raise Unsupported(f"regimm {rt} at {pc:#x}")
            return ("b", pc + 4 + (simm << 2), rt in (2, 3), cond)
        if op == 2:
            return ("j", ((pc + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2), False, True)
        if op == 3:
            self.setr(31, pc + 8)
            return ("call", ((pc + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2), False, True)
        if op in (4, 5, 6, 7, 0x14, 0x15, 0x16, 0x17):
            a, b = s64(R[rs]), s64(R[rt])
            k = op & 3
            cond = (a == b, a != b, a <= 0, a > 0)[k]
            return ("b", pc + 4 + (simm << 2), op >= 0x14, cond)
        if op in (8, 9):
            self.setr(rt, sx32(R[rs] + simm))
        elif op == 0x0A:
            self.setr(rt, int(s64(R[rs]) < simm))
        elif op == 0x0B:
            self.setr(rt, int(R[rs] < (simm & M64)))
        elif op == 0x0C:
            self.setr(rt, R[rs] & imm)
        elif op == 0x0D:
            self.setr(rt, R[rs] | imm)
        elif op == 0x0E:
            self.setr(rt, R[rs] ^ imm)
        elif op == 0x0F:
            self.setr(rt, sx32(imm << 16))
        elif op == 0x11:
            return self.cop1(w, pc)
        elif op == 0x12:
            self.cop2(w, pc)
        elif op in (0x18, 0x19):
            self.setr(rt, R[rs] + simm)
        elif op == 0x1C:
            self.mmi(w, pc)
        elif op == 0x1E:  # lq
            a = (R[rs] + simm) & ~15
            v = self.rd(a, 16)
            if rt:
                self.r[rt], self.hi64[rt] = v & M64, v >> 64
        elif op == 0x1F:  # sq
            a = (R[rs] + simm) & ~15
            self.wr(a, 16, (self.hi64[rt] << 64) | R[rt] if rt else 0)
        elif op == 0x20:
            v = self.rd(R[rs] + simm, 1)
            self.setr(rt, v - 256 if v & 0x80 else v)
        elif op == 0x21:
            v = self.rd(R[rs] + simm, 2)
            self.setr(rt, v - 65536 if v & 0x8000 else v)
        elif op == 0x23:
            self.setr(rt, sx32(self.rd(R[rs] + simm, 4)))
        elif op == 0x24:
            self.setr(rt, self.rd(R[rs] + simm, 1))
        elif op == 0x25:
            self.setr(rt, self.rd(R[rs] + simm, 2))
        elif op == 0x27:
            self.setr(rt, self.rd(R[rs] + simm, 4))
        elif op == 0x28:
            self.wr(R[rs] + simm, 1, R[rt])
        elif op == 0x29:
            self.wr(R[rs] + simm, 2, R[rt])
        elif op == 0x2B:
            self.wr(R[rs] + simm, 4, R[rt])
        elif op == 0x37:
            self.setr(rt, self.rd(R[rs] + simm, 8))
        elif op == 0x3F:
            self.wr(R[rs] + simm, 8, R[rt])
        elif op == 0x31:
            self.f[rt] = self.rd(R[rs] + simm, 4)
        elif op == 0x39:
            self.wr(R[rs] + simm, 4, self.f[rt])
        elif op == 0x36:  # lqc2
            v = self.rd((R[rs] + simm) & ~15, 16)
            self.vf[rt] = [(v >> (32 * k)) & M32 for k in range(4)]
        elif op == 0x3E:  # sqc2
            v = self.vfget(rt)
            self.wr((R[rs] + simm) & ~15, 16, sum(x << (32 * k) for k, x in enumerate(v)))
        elif op in (0x22, 0x26, 0x2A, 0x2E):  # lwl lwr swl swr (little-endian, as PCSX2)
            a = (R[rs] + simm) & M32
            sh = a & 3
            mem = self.rd(a & ~3, 4)
            cur = R[rt] & M32
            if op == 0x22:
                v = (cur & (0x00FFFFFF >> (8 * sh))) | ((mem << (24 - 8 * sh)) & M32)
                self.setr(rt, sx32(v))
            elif op == 0x26:
                if sh == 0:
                    self.setr(rt, sx32(mem))
                else:
                    v = (cur & ((0xFFFFFF00 << (24 - 8 * sh)) & M32)) | (mem >> (8 * sh))
                    self.setr(rt, (R[rt] & ~M32) | v)
            elif op == 0x2A:
                self.wr(a & ~3, 4, (cur >> (24 - 8 * sh)) | (mem & ((0xFFFFFF00 << (8 * sh)) & M32)))
            else:
                self.wr(a & ~3, 4, ((cur << (8 * sh)) & M32) | (mem & ((1 << (8 * sh)) - 1)))
        elif op in (0x1A, 0x1B, 0x2C, 0x2D):  # ldl ldr sdl sdr
            a = (R[rs] + simm) & M32
            sh = a & 7
            mem = self.rd(a & ~7, 8)
            cur = R[rt] & M64
            if op == 0x1A:
                self.setr(rt, (cur & (0x00FFFFFFFFFFFFFF >> (8 * sh))) | ((mem << (56 - 8 * sh)) & M64))
            elif op == 0x1B:
                mask = 0 if sh == 0 else (M64 << (64 - 8 * sh)) & M64
                self.setr(rt, (cur & mask) | (mem >> (8 * sh)))
            elif op == 0x2C:
                self.wr(a & ~7, 8, (cur >> (56 - 8 * sh)) | (mem & ((0xFFFFFFFFFFFFFF00 << (8 * sh)) & M64)))
            else:
                self.wr(a & ~7, 8, ((cur << (8 * sh)) & M64) | (mem & ((1 << (8 * sh)) - 1)))
        elif op == 0x2F:  # cache
            pass
        else:
            raise Unsupported(f"opcode {op:#x} at {pc:#x}")
        return None

    def _div(self, a: int, b: int, signed: bool) -> tuple[int, int]:
        if signed:
            a, b = s32(a), s32(b)
            if b == 0:
                return sx32(1 if a < 0 else -1), sx32(a)
            if a == -0x80000000 and b == -1:
                return sx32(a), 0
            q = abs(a) // abs(b)
            if (a < 0) != (b < 0):
                q = -q
            return sx32(q), sx32(a - q * b)
        a, b = a & M32, b & M32
        if b == 0:
            return sx32(M32), sx32(a)
        return sx32(a // b), sx32(a % b)

    def vfget(self, i: int) -> list[int]:
        return [0, 0, 0, 0x3F800000] if i == 0 else self.vf[i]

    def mmi(self, w: int, pc: int) -> None:
        rs, rt, rd = (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31
        fn = w & 63
        sa = (w >> 6) & 31
        R = self.r
        if fn in (0x18, 0x19):  # mult1 / multu1
            a, b = (s32(R[rs]), s32(R[rt])) if fn == 0x18 else (R[rs] & M32, R[rt] & M32)
            p = a * b
            self.lo1, self.hi1 = sx32(p), sx32(p >> 32)
            self.setr(rd, self.lo1)
        elif fn in (0x1A, 0x1B):
            self.lo1, self.hi1 = self._div(R[rs], R[rt], fn == 0x1A)
        elif fn == 0x10:
            self.setr(rd, self.hi1)
        elif fn == 0x12:
            self.setr(rd, self.lo1)
        elif fn == 0x11:
            self.hi1 = R[rs]
        elif fn == 0x13:
            self.lo1 = R[rs]
        elif fn in (0x00, 0x01):  # madd / maddu
            a, b = (s32(R[rs]), s32(R[rt])) if fn == 0 else (R[rs] & M32, R[rt] & M32)
            acc = ((self.hi & M32) << 32) | (self.lo & M32)
            acc = (acc + a * b) & M64
            self.lo, self.hi = sx32(acc), sx32(acc >> 32)
            self.setr(rd, self.lo)
        elif fn == 0x29 and sa == 0x12:  # por
            self.setr(rd, R[rs] | R[rt])
            if rd:
                self.hi64[rd] = self.hi64[rs] | self.hi64[rt]
        elif fn == 0x09 and sa == 0x0E:  # pcpyld
            if rd:
                lo, hi = R[rt], R[rs]
                self.r[rd], self.hi64[rd] = lo, hi
        elif fn == 0x29 and sa == 0x0E:  # pcpyud
            if rd:
                self.r[rd], self.hi64[rd] = self.hi64[rs], self.hi64[rt]
        else:
            raise Unsupported(f"mmi fn {fn:#x} sa {sa:#x} at {pc:#x}")

    def cop2(self, w: int, pc: int) -> None:
        fmt = (w >> 21) & 31
        rt, rd = (w >> 16) & 31, (w >> 11) & 31
        if fmt == 1:  # qmfc2
            v = self.vfget(rd)
            if rt:
                self.r[rt] = v[0] | (v[1] << 32)
                self.hi64[rt] = v[2] | (v[3] << 32)
        elif fmt == 5:  # qmtc2
            lo, hi = self.r[rt], self.hi64[rt]
            if rd:
                self.vf[rd] = [lo & M32, lo >> 32, hi & M32, hi >> 32]
        else:
            raise Unsupported(f"COP2 {w:#010x} at {pc:#x}")

    def cop1(self, w: int, pc: int):
        fmt = (w >> 21) & 31
        ft, fs, fd = (w >> 16) & 31, (w >> 11) & 31, (w >> 6) & 31
        fn = w & 63
        if fmt == 0:  # mfc1
            self.setr(ft, sx32(self.f[fs]))
            return None
        if fmt == 4:  # mtc1
            self.f[fs] = self.r[ft] & M32
            return None
        if fmt == 2 or fmt == 6:  # cfc1 / ctc1
            if fmt == 2:
                self.setr(ft, sx32(0x00800000 if self.fcc else 0) if fs == 31 else 0)
            return None
        if fmt == 8:  # bc1
            nd_tf = (w >> 16) & 3
            likely = bool(nd_tf & 2)
            cond = self.fcc if nd_tf & 1 else not self.fcc
            imm = w & 0xFFFF
            simm = imm - 0x10000 if imm & 0x8000 else imm
            return ("b", pc + 4 + (simm << 2), likely, cond)
        if fmt == 0x10:  # S
            a, b = self.ff(fs), self.ff(ft)
            if fn == 0x00:
                self.f[fd] = fenc(a + b)
            elif fn == 0x01:
                self.f[fd] = fenc(a - b)
            elif fn == 0x02:
                self.f[fd] = fenc(a * b)
            elif fn == 0x03:
                if b == 0.0:
                    sgn = (self.f[fs] ^ self.f[ft]) & 0x80000000
                    self.f[fd] = sgn | FMAX
                else:
                    self.f[fd] = fenc(a / b)
            elif fn == 0x04:
                self.f[fd] = fenc(math.sqrt(abs(b)))
            elif fn == 0x05:
                self.f[fd] = self.f[fs] & 0x7FFFFFFF
            elif fn == 0x06:
                self.f[fd] = self.f[fs]
            elif fn == 0x07:
                self.f[fd] = self.f[fs] ^ 0x80000000
            elif fn == 0x16:  # rsqrt
                d = math.sqrt(abs(b))
                self.f[fd] = (self.f[fs] & 0x80000000) | FMAX if d == 0 else fenc(a / d)
            elif fn == 0x18:  # adda
                self.acc = fenc(a + b)
            elif fn == 0x1A:  # mula
                self.acc = fenc(a * b)
            elif fn == 0x1C:  # madd
                self.f[fd] = fenc(fdec(self.acc) + a * b)
            elif fn == 0x1D:  # msub
                self.f[fd] = fenc(fdec(self.acc) - a * b)
            elif fn == 0x1E:  # madda
                self.acc = fenc(fdec(self.acc) + a * b)
            elif fn == 0x1F:  # msuba
                self.acc = fenc(fdec(self.acc) - a * b)
            elif fn == 0x24:  # cvt.w.s
                if math.isnan(a) or abs(a) >= 2147483648.0:
                    self.f[fd] = 0x7FFFFFFF if a > 0 else 0x80000000
                else:
                    self.f[fd] = int(a) & M32
            elif fn == 0x28:
                self.f[fd] = fenc(max(a, b))
            elif fn == 0x29:
                self.f[fd] = fenc(min(a, b))
            elif fn == 0x30:
                self.fcc = False
            elif fn == 0x32:
                self.fcc = a == b
            elif fn == 0x34:
                self.fcc = a < b
            elif fn == 0x36:
                self.fcc = a <= b
            else:
                raise Unsupported(f"cop1.s fn {fn:#x} at {pc:#x}")
            return None
        if fmt == 0x14 and fn == 0x20:  # cvt.s.w
            self.f[fd] = fenc(float(s32(self.f[fs])))
            return None
        raise Unsupported(f"cop1 fmt {fmt:#x} fn {fn:#x} at {pc:#x}")
