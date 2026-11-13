#!/usr/bin/env python3
"""Self-test of tools/host/eeinterp.py (the EE interpreter draftcheck.py runs drafts in): hand-assembled
words, no game data.  Checks the EE's float rules, the unaligned loads and stores, 64-bit shifts,
branch-likely delay slots, the three-operand mult, and that a call leaves the function through on_call."""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "host"))
import eeinterp as E  # noqa: E402


def R(fn, rs=0, rt=0, rd=0, sa=0):
    return (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | fn


def I(op, rs, rt, imm):
    return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF)


JR_RA = R(0x08, rs=31)
NOP = 0


def run(words, regs=None, mem=None, on_call=None):
    ram = bytearray(0x10000)
    for k, w in enumerate(words):
        struct.pack_into("<I", ram, 0x1000 + 4 * k, w)
    for a, b in (mem or {}).items():
        ram[a:a + len(b)] = b
    c = E.Cpu(ram)
    c.on_call = on_call
    for k, v in (regs or {}).items():
        c.r[k] = v & E.M64
    c.r[29] = 0x8000
    c.call(0x1000, 0x1000, 0x1000 + 4 * len(words), 0x8)
    return c


def main():
    fails = []

    def check(what, got, want):
        if got != want:
            fails.append(f"{what}: {got:#x} != {want:#x}" if isinstance(got, int) else f"{what}: {got} != {want}")

    # floats: round toward zero, saturate instead of infinity, exponent 255 is a number, denormals are zero
    check("fenc(1/3)", E.fenc(1.0 / 3.0), 0x3EAAAAAA)          # IEEE nearest would be 0x3EAAAAAB
    check("fenc(-1/3)", E.fenc(-1.0 / 3.0), 0xBEAAAAAA)
    check("fenc(1e39)", E.fenc(1e39), 0x7F7FFFFF)
    check("fenc(1e-40)", E.fenc(1e-40), 0)
    check("fdec(0x7F800000)", E.fdec(0x7F800000), 2.0 ** 128)
    check("fdec(0x00000001)", E.fdec(1), 0.0)

    # lwl/lwr pair at an unaligned address, swl/swr back 3 bytes further on
    data = {0x2000: bytes(range(0x10, 0x20))}
    c = run([I(0x22, 4, 2, 4), I(0x26, 4, 2, 1), I(0x2A, 4, 2, 0xC), I(0x2E, 4, 2, 0x9), JR_RA, NOP],
            regs={4: 0x2000}, mem=data)
    check("lwl/lwr", c.r[2], 0x14131211)
    check("swl/swr", bytes(c.mem[0x2008:0x200E]), bytes([0x18, 0x11, 0x12, 0x13, 0x14, 0x1D]))

    # dsll32 + dsra32, and the 32-bit sll's sign extension
    c = run([R(0x3C, rt=4, rd=2, sa=0), R(0x3F, rt=2, rd=3, sa=0), R(0x00, rt=4, rd=5, sa=31), JR_RA, NOP],
            regs={4: 1})
    check("dsll32", c.r[2], 1 << 32)
    check("dsra32", c.r[3], 1)
    check("sll sign", c.r[5], 0xFFFFFFFF80000000)

    # beql not taken skips its delay slot; bnel taken runs it
    c = run([I(0x14, 0, 4, 2), I(0x09, 0, 2, 7), I(0x09, 0, 3, 9), I(0x15, 0, 4, 2), I(0x09, 0, 6, 5), NOP,
             JR_RA, NOP], regs={4: 1})
    check("beql slot", c.r[2], 0)
    check("after beql", c.r[3], 9)
    check("bnel slot", c.r[6], 5)

    # the EE's mult writes rd too
    c = run([R(0x18, rs=4, rt=5, rd=2), JR_RA, NOP], regs={4: 6, 5: (-7) & E.M64})
    check("mult rd", E.s64(c.r[2]), -42)
    check("mult lo", E.s64(c.lo), -42)

    # trunc.w.s of -2.75 and a call out of the function
    calls = []
    words = [I(0x0F, 0, 1, 0xC030), (0x11 << 26) | (4 << 21) | (1 << 16) | (0 << 11),  # lui at; mtc1 at,f0
             (0x11 << 26) | (0x10 << 21) | (0 << 11) | (1 << 6) | 0x24,                 # cvt.w.s f1,f0
             (0x11 << 26) | (0 << 21) | (2 << 16) | (1 << 11),                          # mfc1 v0,f1
             (3 << 26) | (0x4000 >> 2), NOP, JR_RA, NOP]                                # jal 0x4000
    def callee(cpu, t, ret):
        calls.append((t, ret))
        cpu.r[31] = 0x8  # what a real function's saved $ra would give back
    c = run(words, on_call=callee)
    check("trunc.w.s(-2.75)", E.s64(c.r[2]), -2)
    check("call", calls, [(0x4000, 0x1018)])

    if fails:
        print("eeinterp_test: FAIL\n  " + "\n  ".join(fails))
        return 1
    print("eeinterp_test: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
