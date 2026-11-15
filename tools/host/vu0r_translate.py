#!/usr/bin/env python3
"""Translate the hand-written VU0 packet builders (src/asm/vu0_render_1.s / vu0_render_2.s) to C at build time.

  python3 -I tools/host/vu0r_translate.py OUT.c [--root DIR] [--stats]

docs/vita-port-plan.md 5.1b: seven routines build effect and model packets with VU0 in the loop, written by hand
inside a gcc shell, ~13,000 instructions with no C (session 7).  The port had them as stubs that drew nothing
(host/port/asm_c.c, session 62): the magic and particle effects, the trails.  This writes each one as C from its
disassembly, instruction by instruction, so it behaves as the original does and writes exactly its packets:

  * the general registers are 128 bits, two u64 locals each (an instruction that is not MMI writes only the low
    half, as on the EE); LO / HI too (pdivw writes both halves);
  * VU0 macro instructions run on include/platform/vu.h's register file PlatVu0 through host/port/vu0r_ops.h
    (the MAC / status flags kept only in the functions that read them with cfc2);
  * the delay slots in place: a branch's slot runs before the jump (a likely branch's only when it is taken);
  * `jr $v1` through a jump table becomes a switch over the table's targets (read from src/data/data_0048.s,
    whose words name them as func_X+offset);
  * %hi / %lo of a data symbol become the port's address of that symbol; of the EE's DMA registers
    (D_1000A000, D_1000D000), the address itself;
  * a load or store whose base can hold a hardware address (0x1000xxxx: the builders that kick the GIF channel
    themselves, by register) goes through kh1_vu0r_hw_rd / _wr (host/port/vu0r.c);
  * `jal` to a C function is a C call (the arguments in $a0-$a3, $t0-$t3), printf / exit (the routines' "packet
    full" error path) report and return the packet pointer unchanged;
  * the constant 0x0FFFFFC0 (a packet pointer rounded up to 64 bytes and masked to the EE's 256 MiB) keeps the
    high bits: a host pointer has them set (the Vita's are 0x8xxxxxxx).

It is derived from src/asm/*.s (the decomp's own export of the user's ELF) at build time into out/gen/: never
commit the output.  An instruction it does not know stops it with the instruction, so the output is never
silently partial.
"""
from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path

# the builders: name, file, C signature (return the packet end)
FUNCS = [
    ("func_001ab0e0", "vu0_render_2.s", 2),
    ("func_001ae010", "vu0_render_2.s", 2),
    ("func_001afac0", "vu0_render_1.s", 2),
    ("func_001b1ab8", "vu0_render_1.s", 2),
    ("func_001b3870", "vu0_render_2.s", 2),
    ("func_001b6910", "vu0_render_1.s", 2),
    ("func_001b8198", "vu0_render_1.s", 3),
]

REGS = ["zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
        "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "s8", "ra"]
RNUM = {n: i for i, n in enumerate(REGS)}
RNUM["fp"] = 30
FIELD = {"x": 8, "y": 4, "z": 2, "w": 1}
BC = {"x": 0, "y": 1, "z": 2, "w": 3}
FMAC = {"add": "ADD", "sub": "SUB", "mul": "MUL", "madd": "MADD", "msub": "MSUB", "max": "MAX", "mini": "MINI"}
HWSYMS = {"D_1000A000": 0x1000A000, "D_1000D000": 0x1000D000}
# calls to functions the port has as C: how many argument registers each takes
CALLS = {"func_001b99b8": 3}
FAIL_CALLS = {"printf", "exit"}
# vdiv / vsqrt in macro mode: Q takes the result ~7 cycles later, and an instruction that reads Q before (with no
# vwaitq) reads the old one.  func_001b8198 relies on it: `vdiv Q, vf0w, vf24w; vmaddq.w vf4w, vf4w, Q` (0x001B83B4)
# is the fog of the vertex before, whose 1 / w the vdiv before that left in Q; elsewhere the reads are 9 or more
# instructions after their vdiv.  An instruction is counted as a cycle.
QLAT = 7
COVER_POINTS = [(int(i), int(pc, 16)) for i, pc in re.findall(
    r"VU0R_COVER\((\d+), 0x([0-9A-Fa-f]+)u\)",
    (Path(__file__).resolve().parents[2] / "host/port/vu0r_cover.def").read_text())]


def add_coverage(body):
    points = {f"L_{pc:08X}:;": i for i, pc in COVER_POINTS[1:]}
    result = ["if(kh1_vu0r_cover)kh1_vu0r_cover_hits[0]++;"]
    for line in body:
        result.append(line)
        if line in points:
            result.append(f"if(kh1_vu0r_cover)kh1_vu0r_cover_hits[{points[line]}]++;")
    if sum("kh1_vu0r_cover_hits[" in x for x in result) != len(COVER_POINTS):
        raise Unsupported("b3870 coverage anchor missing or duplicated")
    return result


def fuse_matrices(body):
    """Adjacent full-lane FMACs; only the final four-column MADD may set flags.

    Keep all column IDs and the broadcast register, even when they alias the
    destination. Four-column groups take precedence over three-column groups.
    """
    text = "\n".join(body)
    for n in (4, 3):
        pattern = r"vu_fmac\(PLAT_VU0_MUL, -1, 15, (?P<a>\d+), (?P<x>\d+), 0, 0\);\n"
        pattern += r"vu_fmac\(PLAT_VU0_MADD, -1, 15, (?P<b>\d+), (?P=x), 1, 0\);\n"
        pattern += r"vu_fmac\(PLAT_VU0_MADD, " + ("-1" if n == 4 else r"(?P<d>\d+)")
        pattern += r", 15, (?P<c>\d+), (?P=x), 2, 0\);"
        if n == 4:
            pattern += r"\nvu_fmac\(PLAT_VU0_MADD, (?P<d>\d+), 15, (?P<e>\d+), (?P=x), 3, (?P<flags>[01])\);"
        def replace(m):
            g = m.groupdict()
            if g.get("flags") == "1":
                return "vu_mat_mac(%s, %s, %s, %s, %s, %s);" % (
                    g["d"],g["x"],g["a"],g["b"],g["c"],g["e"])
            return "vu_mat(%d, %s, %s, %s, %s, %s, %s);" % (
                n, g["d"], g["x"], g["a"], g["b"], g["c"], g.get("e", "0"))
        text = re.sub(pattern, replace, text)
    return text.split("\n")


STORES = {"sb", "sh", "sw", "sd", "sq", "sqc2", "swc1", "sdc1", "swl", "swr", "sdl", "sdr"}
COVER_POINTS = [(int(i), int(pc, 16)) for i, pc in re.findall(
    r"VU0R_COVER\((\d+), 0x([0-9A-Fa-f]+)u\)",
    (Path(__file__).resolve().parents[2] / "host/port/vu0r_cover.def").read_text())]


def add_coverage(body):
    points = {f"L_{pc:08X}:;": i for i, pc in COVER_POINTS[1:]}
    result = ["if(kh1_vu0r_cover)kh1_vu0r_cover_hits[0]++;"]
    for line in body:
        result.append(line)
        if line in points:
            result.append(f"if(kh1_vu0r_cover)kh1_vu0r_cover_hits[{points[line]}]++;")
    if sum("kh1_vu0r_cover_hits[" in x for x in result) != len(COVER_POINTS):
        raise Unsupported("b3870 coverage anchor missing or duplicated")
    return result


def fuse_matrices(body):
    """Adjacent full-lane FMACs; only the final four-column MADD may set flags.

    Keep all column IDs and the broadcast register, even when they alias the
    destination. Four-column groups take precedence over three-column groups.
    """
    text = "\n".join(body)
    for n in (4, 3):
        pattern = r"vu_fmac\(PLAT_VU0_MUL, -1, 15, (?P<a>\d+), (?P<x>\d+), 0, 0\);\n"
        pattern += r"vu_fmac\(PLAT_VU0_MADD, -1, 15, (?P<b>\d+), (?P=x), 1, 0\);\n"
        pattern += r"vu_fmac\(PLAT_VU0_MADD, " + ("-1" if n == 4 else r"(?P<d>\d+)")
        pattern += r", 15, (?P<c>\d+), (?P=x), 2, 0\);"
        if n == 4:
            pattern += r"\nvu_fmac\(PLAT_VU0_MADD, (?P<d>\d+), 15, (?P<e>\d+), (?P=x), 3, (?P<flags>[01])\);"
        def replace(m):
            g = m.groupdict()
            if g.get("flags") == "1":
                return "vu_mat_mac(%s, %s, %s, %s, %s, %s);" % (
                    g["d"],g["x"],g["a"],g["b"],g["c"],g["e"])
            return "vu_mat(%d, %s, %s, %s, %s, %s, %s);" % (
                n, g["d"], g["x"], g["a"], g["b"], g["c"], g.get("e", "0"))
        text = re.sub(pattern, replace, text)
    return text.split("\n")


class Unsupported(Exception):
    pass


class Insn:
    __slots__ = ("addr", "word", "op", "args", "reloc", "text")

    def __init__(self, addr, word, text):
        self.addr = addr
        self.word = word
        self.text = text
        op, _, rest = text.partition(" ")
        self.op = op
        self.args = [a.strip() for a in split_args(rest)] if rest.strip() else []
        self.reloc = None


def split_args(s):
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur)
            cur = ""
        else:
            cur += ch
    out.append(cur)
    return out


WORD_RE = re.compile(r"\s*\.word\s+0x([0-9A-Fa-f]{8})\s*/\*\s*([0-9A-Fa-f]{8})\s+(.*?)\s*\*/")
RELOC_RE = re.compile(r"\s*\.reloc\s+\.-4,\s*(R_MIPS_\w+),\s*([\w.]+)(?:\+(0x[0-9a-fA-F]+|\d+))?")


def load_func(path, name):
    lines = open(path).read().split("\n")
    insns = []
    on = False
    for ln in lines:
        if ln.startswith(name + ":"):
            on = True
            continue
        if not on:
            continue
        if re.match(r"\s*\.end\s", ln) or (re.match(r"func_[0-9a-f]+:", ln)):
            break
        m = WORD_RE.match(ln)
        if m:
            insns.append(Insn(int(m.group(2), 16), int(m.group(1), 16), m.group(3)))
            continue
        m = RELOC_RE.match(ln)
        if m:
            off = m.group(3)
            insns[-1].reloc = (m.group(1), m.group(2), int(off, 0) if off else 0)
    if not insns:
        raise SystemExit("vu0r_translate: %s not found in %s" % (name, path))
    # the DMA registers' %hi / %lo are in the words themselves (no reloc): take them from the text
    for x in insns:
        if x.reloc is None:
            m = re.search(r"%(hi|lo)\((D_1000[0-9A-F]{4})\)", x.text)
            if m:
                x.reloc = ("R_MIPS_HI16" if m.group(1) == "hi" else "R_MIPS_LO16", m.group(2), 0)
    return insns


def load_jtables(path):
    """{symbol: [target address]} for the data_0048.s pieces made only of func_X+off words"""
    tabs = {}
    cur = None
    for ln in open(path):
        m = re.match(r"\s*PIECE_BEGIN\s+(\w+),", ln)
        if m:
            cur = (m.group(1), [])
            continue
        if cur is None:
            continue
        m = re.match(r"\s*\.word\s+func_([0-9a-f]+)\+0x([0-9a-f]+)", ln)
        if m:
            cur[1].append(int(m.group(1), 16) + int(m.group(2), 16))
            continue
        if re.match(r"\s*PIECE_BYTES", ln) and cur[1]:
            continue  # data after the table (D_0048FF60: 33 entries, then 12 bytes)
        if re.match(r"\s*PIECE_END", ln):
            if cur[1]:
                tabs[cur[0]] = cur[1]
            cur = None
            continue
        cur = None
    return tabs


def greg(r):
    """a general register's number, or None for anything else (a VU register, an immediate, an address)"""
    try:
        return reg(r)
    except Unsupported:
        return None


def reg(r):
    r = r.strip()
    if not r.startswith("$"):
        raise Unsupported("register " + r)
    n = r[1:]
    if n.isdigit():
        return int(n)
    if n not in RNUM:
        raise Unsupported("register " + r)
    return RNUM[n]


def vf(r):
    m = re.fullmatch(r"\$vf(\d+)([xyzw]*)", r.strip())
    if not m:
        raise Unsupported("VU register " + r)
    return int(m.group(1)), m.group(2)


def imm(s):
    return int(s.strip(), 0)


class Fn:
    def __init__(self, name, insns, nargs, jtabs, syms):
        self.name = name
        self.insns = insns
        self.nargs = nargs
        self.jtabs = jtabs
        self.syms = syms  # data symbols referenced (extern declarations)
        self.byaddr = {x.addr: i for i, x in enumerate(insns)}
        self.labels = set()
        self.used_jt = []
        self.flags = any(x.op == "cfc2" and x.args[1] in ("$vi16", "$vi17") for x in insns)
        # registers that can hold a hardware address (lui 0x1000 / %hi of a DMA register)
        self.hwregs = set()
        for x in insns:
            if x.op == "lui":
                if x.reloc and x.reloc[1] in HWSYMS:
                    self.hwregs.add(reg(x.args[0]))
                elif not x.reloc and imm(x.args[1]) == 0x1000:
                    self.hwregs.add(reg(x.args[0]))
        self.out = []
        self.nhw = 0
        self.flagset = None
        self.qwait = 0
        self.qdivs = 0
        self.masks = 0
        self.uncached = 0

    def uncached_reg(self, x):
        """the operand register of `or` x that the last few instructions set to 0x20000000 by lui (or None)"""
        k = self.byaddr[x.addr]
        for rn in (reg(x.args[2]), reg(x.args[1])):
            for y in reversed(self.insns[max(0, k - 4):k]):
                if y.args and y.op == "lui" and reg(y.args[0]) == rn:
                    if not y.reloc and imm(y.args[1]) == 0x2000:
                        return rn
                    break
                if y.args and y.op not in STORES and greg(y.args[0]) == rn:
                    break
        return None

    def uncached_or(self, x):
        """`or $d, $s, $t` with $t just set to 0x20000000 and $d the base of a load / store before it changes"""
        if self.uncached_reg(x) is None:
            return False
        d = x.args[0]
        k = self.byaddr[x.addr]
        for y in self.insns[k + 1:k + 8]:
            if any(re.search(r"\(\%s\)" % d, b) for b in y.args):
                return True
            if y.args and y.op not in STORES and y.args[0] == d:
                return False
        return False

    # ---- operands ----
    def r(self, n):
        return "0" if n == 0 else "r%d" % n

    def h(self, n):
        return "0" if n == 0 else "h%d" % n

    def g(self, s):
        return self.r(reg(s))

    def set(self, n, expr):
        if n == 0:
            return "(void)(%s);" % expr
        return "r%d = %s;" % (n, expr)

    def symaddr(self, sym, off):
        if sym in HWSYMS:
            return "0x%08Xu" % (HWSYMS[sym] + off)
        if sym in self.jtabs:
            if sym not in self.used_jt:
                self.used_jt.append(sym)
            return "((u32)(kh1_uptr)jt_%s_%s + %d)" % (self.name, sym, off)
        self.syms.add(sym)
        return "((u32)(kh1_uptr)&%s + %d)" % (sym, off)

    def immval(self, x, s):
        """an immediate operand, the reloc's when there is one"""
        if x.reloc:
            typ, sym, off = x.reloc
            a = self.symaddr(sym, off)
            if typ == "R_MIPS_HI16":
                return "(s32)(VR_HI(%s) << 16)" % a
            if typ == "R_MIPS_LO16":
                return "VR_LO(%s)" % a
            raise Unsupported("reloc %s" % typ)
        return str(imm(s))

    def mem(self, x, s):
        """(address expression, base register) of an off(base) operand"""
        m = re.fullmatch(r"(.*)\((\$\w+)\)", s.strip())
        if not m:
            raise Unsupported("address " + s)
        base = reg(m.group(2))
        o = m.group(1).strip()
        if x.reloc:
            off = self.immval(x, o)
        else:
            off = str(imm(o)) if o else "0"
        return "(u32)(%s + %s)" % (self.r(base), off), base

    def lab(self, a):
        self.labels.add(a)
        return "L_%08X" % a

    def target(self, s):
        m = re.fullmatch(r"\.L([0-9A-F]{8})", s.strip())
        if not m:
            raise Unsupported("branch target " + s)
        return int(m.group(1), 16)

    # ---- one instruction (not a branch) as C statements ----
    def insn(self, x):
        op, a = x.op, x.args
        r, g, h = self.r, self.g, self.h
        if op in ("nop", "vnop", "vwaitq"):
            return []
        if op == "break":
            return []  # the divide-by-zero / overflow traps gcc puts after div: not reached by valid data
        # ---- integer ----
        if op in ("addu", "addiu", "add", "addi"):
            d = reg(a[0])
            t = self.immval(x, a[2]) if op.endswith("i") or op == "addiu" else g(a[2])
            return [self.set(d, "SE32((u32)%s + (u32)(%s))" % (g(a[1]), t))]
        if op in ("subu", "sub"):
            return [self.set(reg(a[0]), "SE32((u32)%s - (u32)%s)" % (g(a[1]), g(a[2])))]
        if op in ("daddu", "dadd", "daddiu", "daddi"):
            t = str(imm(a[2])) if op.endswith("i") or op.endswith("iu") else g(a[2])
            return [self.set(reg(a[0]), "%s + (u64)(s64)(%s)" % (g(a[1]), t))]
        if op in ("dsubu", "dsub"):
            return [self.set(reg(a[0]), "%s - %s" % (g(a[1]), g(a[2])))]
        if op == "move":
            return [self.set(reg(a[0]), g(a[1]))]
        if op == "li":
            return [self.set(reg(a[0]), "(u64)(s64)%d" % imm(a[1]))]
        if op == "lui":
            if x.reloc:
                return [self.set(reg(a[0]), "SE32(%s)" % self.immval(x, a[1]))]
            v = (imm(a[1]) << 16) & 0xffffffff
            if v == 0x0FFF0000:
                # `lui 0xfff; ori 0xffc0`: a packet pointer rounded up to 64 bytes and cut to the EE's 256 MiB;
                # a host pointer keeps its high bits (0xFFFFFFC0)
                k = self.byaddr[x.addr]
                nxt = [y.text for y in self.insns[k + 1:k + 4]]
                if not any(re.fullmatch(r"ori \$%s,\$%s,0xffc0" % (a[0][1:], a[0][1:]), t) for t in nxt):
                    raise Unsupported("lui 0xfff without its ori 0xffc0 at %08X" % x.addr)
                self.masks += 1
                return [self.set(reg(a[0]), "SE32(0xFFFF0000u) /* EE: 0x0FFF0000 */")]
            return [self.set(reg(a[0]), "SE32(0x%08Xu)" % v)]
        if op == "or" and self.uncached_or(x):
            # `lui $t, 0x2000; or $d, $s, $t` with $d then a load / store base: the EE's uncached mirror of the
            # same RAM (afac0 / b1ab8's `lw +820; or; sq`).  VR_UNC: the bit on the Vita (VR_P takes it off again,
            # 0.0.68), nothing on the host, whose game memory can sit at any address (the host's di_start stopped
            # in vr_sd64 at ~26,200 on the address with the bit)
            s_, t_ = (a[1], a[2]) if self.uncached_reg(x) == reg(a[2]) else (a[2], a[1])
            self.uncached += 1
            return [self.set(reg(a[0]), "%s | VR_UNC(%s)" % (g(s_), g(t_)))]
        if op in ("and", "or", "xor", "nor"):
            e = {"and": "%s & %s", "or": "%s | %s", "xor": "%s ^ %s", "nor": "~(%s | %s)"}[op] % (g(a[1]), g(a[2]))
            return [self.set(reg(a[0]), e)]
        if op in ("andi", "ori", "xori"):
            v = imm(a[2]) if not x.reloc else None
            if v is None:
                raise Unsupported("reloc on " + x.text)
            c = {"andi": "&", "ori": "|", "xori": "^"}[op]
            return [self.set(reg(a[0]), "%s %s 0x%Xu" % (g(a[1]), c, v))]
        if op in ("sll", "srl", "sra"):
            s = imm(a[2])
            e = {"sll": "(u32)%s << %d", "srl": "(u32)%s >> %d", "sra": "(u32)((s32)%s >> %d)"}[op] % (g(a[1]), s)
            return [self.set(reg(a[0]), "SE32(%s)" % e)]
        if op in ("sllv", "srlv", "srav"):
            e = {"sllv": "(u32)%s << (%s & 31)", "srlv": "(u32)%s >> (%s & 31)",
                 "srav": "(u32)((s32)%s >> (%s & 31))"}[op] % (g(a[1]), g(a[2]))
            return [self.set(reg(a[0]), "SE32(%s)" % e)]
        if op in ("dsll", "dsrl", "dsra", "dsll32", "dsrl32", "dsra32"):
            s = imm(a[2]) + (32 if op.endswith("32") else 0)
            base = op[:4]
            e = {"dsll": "%s << %d", "dsrl": "%s >> %d", "dsra": "(u64)((s64)%s >> %d)"}[base] % (g(a[1]), s)
            return [self.set(reg(a[0]), e)]
        if op in ("slt", "sltu"):
            c = "(s64)%s < (s64)%s" if op == "slt" else "%s < %s"
            return [self.set(reg(a[0]), "(u64)(%s)" % (c % (g(a[1]), g(a[2]))))]
        if op in ("slti", "sltiu"):
            v = imm(a[2])
            if op == "slti":
                return [self.set(reg(a[0]), "(u64)((s64)%s < (s64)%d)" % (g(a[1]), v))]
            return [self.set(reg(a[0]), "(u64)(%s < (u64)(s64)%d)" % (g(a[1]), v))]
        if op in ("movz", "movn"):
            c = "==" if op == "movz" else "!="
            d = reg(a[0])
            if d == 0:
                return []
            return ["if (%s %s 0) r%d = %s;" % (g(a[2]), c, d, g(a[1]))]
        if op in ("mult", "multu"):
            s_, t_ = (a[0], a[1]) if len(a) == 2 else (a[1], a[2])
            if op == "mult":
                p = "(u64)((s64)(s32)%s * (s64)(s32)%s)" % (g(s_), g(t_))
            else:
                p = "((u64)(u32)%s * (u64)(u32)%s)" % (g(s_), g(t_))
            out = ["{ u64 p_ = %s; lo0 = SE32(p_); hi0 = SE32(p_ >> 32); }" % p]
            if len(a) == 3:
                out.append(self.set(reg(a[0]), "lo0"))
            return out
        if op in ("div", "divu"):
            if len(a) == 3:
                if reg(a[0]) != 0:
                    raise Unsupported(x.text)
                a = a[1:]
            return ["vr_%s(&lo0, &hi0, (u32)%s, (u32)%s);" % (op, g(a[0]), g(a[1]))]
        if op == "mflo":
            return [self.set(reg(a[0]), "lo0")]
        if op == "mfhi":
            return [self.set(reg(a[0]), "hi0")]
        # ---- loads / stores ----
        if op in ("lb", "lbu", "lh", "lhu", "lw", "lwu", "ld", "lq", "sb", "sh", "sw", "sd", "sq"):
            addr, base = self.mem(x, a[1])
            hw = base in self.hwregs
            t = reg(a[0])
            if op in ("lw", "sw") and hw:
                self.nhw += 1
                if op == "lw":
                    return [self.set(t, "SE32(vr_hlw(%s))" % addr)]
                return ["vr_hsw(%s, (u32)%s);" % (addr, r(t))]
            if op == "lb":
                return [self.set(t, "(u64)(s64)*(s8 *)VR_P(%s)" % addr)]
            if op == "lbu":
                return [self.set(t, "(u64)*(u8 *)VR_P(%s)" % addr)]
            if op == "lh":
                return [self.set(t, "(u64)(s64)*(s16 *)VR_P(%s)" % addr)]
            if op == "lhu":
                return [self.set(t, "(u64)*(u16 *)VR_P(%s)" % addr)]
            if op == "lw":
                return [self.set(t, "SE32(vr_lw(%s))" % addr)]
            if op == "lwu":
                return [self.set(t, "(u64)vr_lw(%s)" % addr)]
            if op == "ld":
                return [self.set(t, "vr_ld64(%s)" % addr)]
            if op == "lq":
                if t == 0:
                    return []
                return ["{ u32 a_ = %s & ~15u; r%d = vr_ld64(a_); h%d = vr_ld64(a_ + 8); }" % (addr, t, t)]
            if op == "sb":
                return ["*(u8 *)VR_P(%s) = (u8)%s;" % (addr, r(t))]
            if op == "sh":
                return ["*(u16 *)VR_P(%s) = (u16)%s;" % (addr, r(t))]
            if op == "sw":
                return ["vr_sw(%s, (u32)%s);" % (addr, r(t))]
            if op == "sd":
                return ["vr_sd64(%s, %s);" % (addr, r(t))]
            if op == "sq":
                return ["{ u32 a_ = %s & ~15u; vr_sd64(a_, %s); vr_sd64(a_ + 8, %s); }" % (addr, r(t), h(t))]
        # ---- MMI (128 bits) ----
        if op in ("paddw", "psubw"):
            d, s_, t_ = reg(a[0]), reg(a[1]), reg(a[2])
            c = "+" if op == "paddw" else "-"
            if d == 0:
                return []
            return ["{ u64 l_ = WQ(W0(%s) %s W0(%s), W1(%s) %s W1(%s)), u_ = WQ(W0(%s) %s W0(%s), W1(%s) %s W1(%s)); "
                    "r%d = l_; h%d = u_; }" % (r(s_), c, r(t_), r(s_), c, r(t_), h(s_), c, h(t_), h(s_), c, h(t_), d, d)]
        if op in ("pand", "por", "pxor", "pnor"):
            d, s_, t_ = reg(a[0]), reg(a[1]), reg(a[2])
            if d == 0:
                return []
            f = {"pand": "(%s & %s)", "por": "(%s | %s)", "pxor": "(%s ^ %s)", "pnor": "~(%s | %s)"}[op]
            return ["{ u64 l_ = %s, u_ = %s; r%d = l_; h%d = u_; }" % (f % (r(s_), r(t_)), f % (h(s_), h(t_)), d, d)]
        if op in ("pextlw", "pextuw", "pcpyld", "pcpyud", "ppacw"):
            d, s_, t_ = reg(a[0]), reg(a[1]), reg(a[2])
            if d == 0:
                return []
            if op == "pextlw":
                lo, hi = "WQ(W0(%s), W0(%s))" % (r(t_), r(s_)), "WQ(W1(%s), W1(%s))" % (r(t_), r(s_))
            elif op == "pextuw":
                lo, hi = "WQ(W0(%s), W0(%s))" % (h(t_), h(s_)), "WQ(W1(%s), W1(%s))" % (h(t_), h(s_))
            elif op == "pcpyld":
                lo, hi = r(t_), r(s_)
            elif op == "pcpyud":
                lo, hi = h(s_), h(t_)
            else:  # ppacw
                lo, hi = "WQ(W0(%s), W0(%s))" % (r(t_), h(t_)), "WQ(W0(%s), W0(%s))" % (r(s_), h(s_))
            return ["{ u64 l_ = %s, u_ = %s; r%d = l_; h%d = u_; }" % (lo, hi, d, d)]
        if op in ("pextlb", "pextlh"):
            d, s_, t_ = reg(a[0]), reg(a[1]), reg(a[2])
            if d == 0:
                return []
            return ["vr_%s(&r%d, &h%d, %s, %s);" % (op, d, d, r(s_), r(t_))]
        if op in ("prot3w", "pexew"):
            d, t_ = reg(a[0]), reg(a[1])
            if d == 0:
                return []
            if op == "prot3w":
                lo, hi = "WQ(W1(%s), W0(%s))" % (r(t_), h(t_)), "WQ(W0(%s), W1(%s))" % (r(t_), h(t_))
            else:
                lo, hi = "WQ(W0(%s), W1(%s))" % (h(t_), r(t_)), "WQ(W0(%s), W1(%s))" % (r(t_), h(t_))
            return ["{ u64 l_ = %s, u_ = %s; r%d = l_; h%d = u_; }" % (lo, hi, d, d)]
        if op == "pdivw":
            s_, t_ = reg(a[0]), reg(a[1])
            return ["vr_div(&lo0, &hi0, W0(%s), W0(%s));" % (r(s_), r(t_)),
                    "vr_div(&lo1, &hi1, W0(%s), W0(%s));" % (h(s_), h(t_))]
        if op == "pmflo":
            d = reg(a[0])
            return [] if d == 0 else ["r%d = lo0; h%d = lo1;" % (d, d)]
        if op == "pmfhi":
            d = reg(a[0])
            return [] if d == 0 else ["r%d = hi0; h%d = hi1;" % (d, d)]
        # ---- COP2 transfers ----
        if op in ("lqc2", "sqc2"):
            n = vf(a[0])[0]
            addr, _ = self.mem(x, a[1])
            return ["vu_%s(%d, %s);" % (op[:2], n, addr)]
        if op in ("qmtc2", "qmtc2.ni", "qmtc2.i"):
            t = reg(a[0])
            return ["vu_qmtc2(%d, %s, %s);" % (vf(a[1])[0], r(t), h(t))]
        if op in ("qmfc2", "qmfc2.ni", "qmfc2.i"):
            t = reg(a[0])
            if t == 0:
                return []
            return ["vu_qmfc2(&r%d, &h%d, %d);" % (t, t, vf(a[1])[0])]
        if op == "cfc2":
            src = {"$vi16": "PlatVu0.stat", "$vi17": "PlatVu0.mac", "$vi18": "PlatVu0.clip",
                   "$vi22": "PlatVu0Bits(PlatVu0.q)"}.get(a[1])
            if src is None:
                raise Unsupported(x.text)
            return [self.set(reg(a[0]), "SE32(%s)" % src)]
        if op == "ctc2":
            if a[1] == "$vi16":
                return ["PlatVu0.stat = (u32)%s;" % g(a[0])]
            if a[1] == "$vi18":
                return ["PlatVu0.clip = (u32)%s & 0xffffff;" % g(a[0])]
            raise Unsupported(x.text)
        if op == "c2":
            w = x.word
            if (w & 0x7ff) == 0x1ff:  # vclipw (special2 0x1f): fs bits 11-15, ft bits 16-20
                return ["vu_clipw(%d, %d);" % ((w >> 11) & 31, (w >> 16) & 31)]
            raise Unsupported("c2 word %08X" % w)
        if op.startswith("v"):
            return [self.vu(x, op, a)]
        raise Unsupported(x.text)

    def setsflags(self, x):
        return bool(re.fullmatch(r"v(add|sub|madd|msub|mul)a?[xyzwqi]?\.[xyzw]+|vopmula\.xyz|vopmsub\.xyz", x.op))

    def flag_users(self):
        """the FMACs whose MAC flags a cfc2 $vi17 reads: the last one before it in straight-line code (None: all,
        when a label comes between, so another path's FMAC could be the one read)"""
        need = set()
        for i, x in enumerate(self.insns):
            if not (x.op == "cfc2" and x.args[1] == "$vi17"):
                continue
            j = i - 1
            while j >= 0 and not self.setsflags(self.insns[j]):
                if self.insns[j + 1].addr in self.labels:
                    return None
                j -= 1
            if j < 0 or self.insns[j + 1].addr in self.labels:
                return None
            need.add(self.insns[j].addr)
        return need

    def vu(self, x, op, a):
        fl = 1 if self.flags and (self.flagset is None or x.addr in self.flagset) else 0
        m = re.fullmatch(r"v(add|sub|madd|msub|mul|max|mini)(a?)([xyzwqi]?)\.([xyzw]+)", op)
        if m:
            base, acc, bc, dest = m.groups()
            mask = sum(FIELD[c] for c in dest)
            d = "-1" if acc else str(vf(a[0])[0])
            s = vf(a[1])[0]
            if bc == "q":
                t, b = 0, 4
            elif bc == "i":
                raise Unsupported(x.text)
            elif bc:
                t, b = vf(a[2])[0], BC[bc]
            else:
                t, b = vf(a[2])[0], -1
            return "vu_fmac(PLAT_VU0_%s, %s, %d, %d, %d, %d, %d);" % (FMAC[base], d, mask, s, t, b, fl)
        m = re.fullmatch(r"v(move|mr32)\.([xyzw]+)", op)
        if m:
            mask = sum(FIELD[c] for c in m.group(2))
            return "vu_move(%d, %d, %d, %d);" % (vf(a[0])[0], mask, vf(a[1])[0], 1 if m.group(1) == "mr32" else 0)
        m = re.fullmatch(r"v(ftoi|itof)(0|4|12|15)\.([xyzw]+)", op)
        if m:
            mask = sum(FIELD[c] for c in m.group(3))
            return "vu_%s(%d, %d, %d, %s);" % (m.group(1), vf(a[0])[0], mask, vf(a[1])[0], m.group(2))
        if op == "vdiv":
            s, sf = vf(a[1])
            t, tf = vf(a[2])
            return "qp_ = vu_div(%d, %d, %d, %d);" % (s, BC[sf], t, BC[tf])
        if op == "vsqrt":
            t, tf = vf(a[1])
            return "qp_ = vu_sqrt(%d, %d);" % (t, BC[tf])
        if op == "vopmula.xyz":
            return "vu_opmula(%d, %d, %d);" % (vf(a[1])[0], vf(a[2])[0], fl)
        if op == "vopmsub.xyz":
            return "vu_opmsub(%d, %d, %d, %d);" % (vf(a[0])[0], vf(a[1])[0], vf(a[2])[0], fl)
        if op.startswith("vclipw"):
            return "vu_clipw(%d, %d);" % (vf(a[0])[0], vf(a[1])[0])
        raise Unsupported(x.text)

    # ---- branches ----
    def branch(self, x):
        """(condition, target, likely) or None"""
        op, a, g = x.op, x.args, self.g
        if op in ("b", "j"):
            return "1", self.target(a[0]), False
        likely = op.endswith("l") and op not in ("bnel_",)
        base = op[:-1] if likely else op
        if base in ("beqz", "bnez"):
            return "%s %s 0" % (g(a[0]), "==" if base == "beqz" else "!="), self.target(a[1]), likely
        if base in ("beq", "bne"):
            return "%s %s %s" % (g(a[0]), "==" if base == "beq" else "!=", g(a[1])), self.target(a[2]), likely
        if base in ("blez", "bgtz", "bltz", "bgez"):
            c = {"blez": "<=", "bgtz": ">", "bltz": "<", "bgez": ">="}[base]
            return "(s64)%s %s 0" % (g(a[0]), c), self.target(a[1]), likely
        return None

    def ret_expr(self):
        return "(u32)r2"

    def translate(self):
        ins = self.insns
        # labels: branch targets and jump table targets
        for x in ins:
            br = self.branch(x) if x.op not in ("jal", "jr", "jalr") else None
            if br:
                self.labels.add(br[1])
        for x in ins:
            if x.reloc and x.reloc[1] in self.jtabs:
                for t in self.jtabs[x.reloc[1]]:
                    self.labels.add(t)
        self.flagset = self.flag_users()
        body = []
        i = 0
        n = len(ins)
        while i < n:
            x = ins[i]
            if x.addr in self.labels:
                self.qcommit(body)
                body.append("L_%08X:;" % x.addr)
            br = None
            if x.op not in ("jal", "jr", "jalr"):
                br = self.branch(x)
            if br or x.op in ("jal", "jr", "jalr"):
                if i + 1 >= n:
                    raise Unsupported("branch at the end")
                slot = ins[i + 1]
                if self.branch(slot) or slot.op in ("jal", "jr", "jalr"):
                    raise Unsupported("branch in a delay slot at %08X" % slot.addr)
                if slot.op in ("vdiv", "vsqrt"):
                    raise Unsupported("a divide in a delay slot at %08X" % slot.addr)
                self.qcommit(body)
                sc = self.insn(slot)
                slot_is_target = slot.addr in self.labels
                if x.op == "jal":
                    fn = x.args[0]
                    if fn in FAIL_CALLS:
                        body.append("kh1_vu0r_fail(\"%s\", 0x%08X);" % (self.name, x.addr))
                        body.append("return (u32)(kh1_uptr)D_00616224;")
                    elif fn in CALLS:
                        body += sc
                        args = ", ".join("(s32)r%d" % (4 + k) for k in range(CALLS[fn]))
                        body.append("r2 = SE32(%s(%s));" % (fn, args))
                        self.syms.add("@" + fn)
                    else:
                        raise Unsupported("call " + x.text)
                elif x.op == "jr":
                    rr = reg(x.args[0])
                    body += sc
                    if rr == 31:
                        body.append("return %s;" % self.ret_expr())
                    else:
                        body += self.jtswitch(x, rr)
                elif x.op == "jalr":
                    raise Unsupported(x.text)
                else:
                    cond, tgt, likely = br
                    if tgt not in self.byaddr:
                        raise Unsupported("branch out of the function at %08X" % x.addr)
                    if cond == "1":
                        body += sc
                        body.append("goto L_%08X;" % tgt)
                    elif likely:
                        body.append("if (%s) {" % cond)
                        body += ["    " + s for s in sc]
                        body.append("    goto L_%08X;" % tgt)
                        body.append("}")
                    elif sc:
                        body.append("{")
                        body.append("    int c_ = %s;" % cond)
                        body += ["    " + s for s in sc]
                        body.append("    if (c_) goto L_%08X;" % tgt)
                        body.append("}")
                    else:
                        body.append("if (%s) goto L_%08X;" % (cond, tgt))
                # the slot already ran (or a likely branch's was skipped): fall past it, unless it is a target
                if slot_is_target:
                    nxt = ins[i + 2].addr if i + 2 < n else None
                    if nxt is None:
                        raise Unsupported("slot target at the end")
                    self.labels.add(nxt)
                    body.append("goto L_%08X;" % nxt)
                    body.append("L_%08X:;" % slot.addr)
                    body += self.insn(slot)
                i += 2
                continue
            if x.op in ("vdiv", "vsqrt"):
                self.qcommit(body)
                body += self.insn(x)
                self.qwait = QLAT
            elif x.op == "vwaitq":
                self.qcommit(body)
            else:
                body += self.insn(x)
                if self.qwait:
                    self.qwait -= 1
                    if not self.qwait:
                        self.qcommit(body, 1)
            i += 1
        self.qcommit(body)
        # labels added late (after a slot that is a target) need their definition: they are the next address,
        # emitted in the loop above only if already known; add the missing ones by re-emitting
        return body

    def qcommit(self, body, waited=0):
        """the divider's result reaches Q: at vwaitq, QLAT instructions after the vdiv / vsqrt, or before a branch
        or a label (so every path into a label has it)"""
        if self.qwait or waited:
            body.append("PlatVu0.q = qp_;")
            self.qwait = 0
            self.qdivs += 1

    def jtswitch(self, x, rr):
        # the jump table this register was loaded from: the nearest earlier %lo of a table
        k = self.byaddr[x.addr]
        sym = None
        for j in range(k - 1, max(k - 8, 0) - 1, -1):
            y = self.insns[j]
            if y.reloc and y.reloc[1] in self.jtabs and y.reloc[0] == "R_MIPS_LO16":
                sym = y.reloc[1]
                break
        if sym is None:
            raise Unsupported("jr without a table at %08X" % x.addr)
        out = ["switch ((u32)r%d) {" % rr]
        for t in sorted(set(self.jtabs[sym])):
            if t not in self.byaddr:
                raise Unsupported("table target %08X outside" % t)
            out.append("case 0x%08Xu: goto L_%08X;" % (t, t))
        out.append("default: kh1_vu0r_fail(\"%s\", 0x%08X); return (u32)(kh1_uptr)D_00616224;" % (self.name, x.addr))
        out.append("}")
        return out

    def emit(self):
        body = self.translate()
        # labels referenced but not defined (a fall-past target after a slot): define them before their insn
        defined = set(int(l[2:10], 16) for l in body if re.fullmatch(r"L_[0-9A-F]{8}:;", l))
        missing = self.labels - defined
        if missing:
            # re-run with the labels known from the start so they are emitted in order
            self.out = []
            body = self.translate()
            defined = set(int(l[2:10], 16) for l in body if re.fullmatch(r"L_[0-9A-F]{8}:;", l))
            missing = self.labels - defined
            if missing:
                raise Unsupported("labels without a place: %s" % ", ".join("%08X" % m for m in sorted(missing)))
        if self.name == "func_001b3870":
            body = fuse_matrices(body)
            body = add_coverage(body)
        body = fuse_clips(body)
        # jump tables: the original's target addresses
        pre = []
        for sym in self.used_jt:
            pre.append("static const u32 jt_%s_%s[] = {%s};" % (
                self.name, sym, ", ".join("0x%08Xu" % t for t in self.jtabs[sym])))
        params = ", ".join("u32 a%d_" % k for k in range(self.nargs))
        out = pre + ["u32 kh1_vu0r_%s(%s) {" % (self.name, params)]
        out.append("    u64 %s;" % ", ".join("r%d = 0, h%d = 0" % (k, k) for k in range(1, 32)))
        out.append("    u64 lo0 = 0, hi0 = 0, lo1 = 0, hi1 = 0;")
        out.append("    f32 qp_ = 0.0f; /* the divider's result until it reaches Q */")
        out.append("    u8 stack_[0x400] __attribute__((aligned(16)));")
        out.append("    r29 = (u32)(kh1_uptr)(stack_ + sizeof stack_);")
        for k in range(self.nargs):
            out.append("    r%d = SE32(a%d_);" % (4 + k, k))
        out.append("    (void)lo1; (void)hi1; (void)h1;")
        for l in body:
            out.append(l if l.endswith(":;") else "    " + l)
        out.append("}")
        return out


CLIPW = re.compile(r"^vu_clipw\((\d+), (\d+)\);$")


def fuse_clips(body):
    """2026-11-13 (busy-profile, docs/native-plan.md "Busier scenes"): a run of 2-4 consecutive vclipw (nothing between,
    no label) becomes one vu_clipw2 / 3 / 4 (vu0r_ops.h): the NEON form judges the whole run and moves it to the
    clip register once (each vclipw moved its judgment out of NEON and rewrote the register; ab0e0's triangles test
    six a time).  The scalar form is the same vclipw one after another.  Longer runs go four at a time."""
    out, run = [], []

    def flush():
        while run:
            k = run[:4]
            del run[:4]
            if len(k) == 1:
                out.append("vu_clipw(%s, %s);" % k[0])
            else:
                out.append("vu_clipw%d(%s);" % (len(k), ", ".join("%s, %s" % st for st in k)))

    for l in body:
        m = CLIPW.match(l.strip())
        if m:
            run.append((m.group(1), m.group(2)))
            continue
        flush()
        out.append(l)
    flush()
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("out")
    ap.add_argument("--root", default=".")
    ap.add_argument("--stats", action="store_true")
    ap.add_argument("--func", nargs=4, metavar=("NAME", "ASM", "NARGS", "DATA"),
                    help="translate this one function instead (tests/host/vu0r_test.c's fixture)")
    a = ap.parse_args()
    asm = os.path.join(a.root, "src", "asm")
    jtabs = load_jtables(os.path.join(a.root, "src", "data", "data_0048.s") if not a.func else a.func[3])
    funcs = FUNCS if not a.func else [(a.func[0], os.path.abspath(a.func[1]), int(a.func[2]))]
    syms = set()
    parts = []
    total = 0
    for name, f, nargs in funcs:
        insns = load_func(os.path.join(asm, f), name)
        fn = Fn(name, insns, nargs, jtabs, syms)
        try:
            parts.append(fn.emit())
        except Unsupported as e:
            sys.exit("vu0r_translate: %s: %s" % (name, e))
        total += len(insns)
        if a.stats:
            print("vu0r_translate: %s: %d instructions, %d labels, %d hardware accesses, %d address masks, %d uncached ORs, MAC flags %s" % (
                name, len(insns), len(fn.labels), fn.nhw, fn.masks, fn.uncached, "not read" if not fn.flags else
                "kept by every FMAC" if fn.flagset is None else "kept by the %d FMACs read" % len(fn.flagset)))
    hdr = ["/* Generated by tools/host/vu0r_translate.py from src/asm/vu0_render_*.s: never commit (README). */",
           "#include \"vu0r_ops.h\"",
           "extern u8 *D_00616224;"]
    for s in sorted(syms):
        if s.startswith("@"):
            hdr.append("s32 %s(s32, s32, s32);" % s[1:])
        elif s != "D_00616224":
            hdr.append("extern u8 %s[];" % s)
    text = "\n".join(hdr + [""] + ["\n".join(p) + "\n" for p in parts])
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    open(a.out, "w").write(text)
    print("vu0r_translate: %d functions, %d instructions -> %s" % (len(funcs), total, a.out))


if __name__ == "__main__":
    main()
