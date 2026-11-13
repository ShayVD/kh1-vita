#!/usr/bin/env python3
"""The main ELF's near-miss drafts against the original code, run side by side (elf-drafts, 2026-11-12).

    python3 -I tools/host/draftcheck.py [--elf decomp/SLPS_251.98] [--en-elf PATH] [--cases N]
                                        [--only NAME] [-v]

The port compiles four of the main ELF's functions from C drafts that never byte-matched
(shift/drafts.tsv; func_00110618 uses host/port/view.c, checked by viewcheck.py, and sceGsDefDispEnv
is the platform's PlatGsDefDispEnv, a no-op off the PS2).  A byte match proves a draft by
construction; for these four this check does the next best thing.  Each draft is compiled with the
original compiler and flags (tools/shift/drafts.py's rule), linked away from the original, and both
are run in the same EE interpreter (eeinterp.py) on the same generated inputs, from the same RAM
image (the user's own ELF loaded at its address).  They must agree on:

  - every call to another function, in order: its target, its arguments (values; the bytes behind
    pointers into the stack or into a string), and the state of all RAM outside the stack at that
    moment (so a store moved across a call is caught);
  - all RAM outside the stack when the function returns;
  - the callee-saved registers ($s0-$s8, $sp, $gp, $f20-$f31) on return.

Callees are not run: each one is modelled as a function of its inputs (a hash of them gives its
return value and whatever it writes through the pointers its spec marks as outputs), so the
agreement holds for any behaviour of the callees, not just for one.  What a callee might do beyond
its spec (write other memory) is not modelled.  The check also measures how much of the original's
code the generated inputs reach (instructions and both directions of every branch) and fails if a
reachable branch direction is left untried, so "agree" means "agree on every path".

Reads the ELFs at run time and prints results; nothing from them is written to the repository.
Needs the decomp toolchain (ee-gcc, mips-linux-gnu-ld): run it where `make` in decomp/ runs.
"""
from __future__ import annotations

import argparse
import hashlib
import os
import random
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DECOMP = ROOT / "decomp"
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(DECOMP / "tools"))
sys.path.insert(0, str(DECOMP / "tools" / "shift"))
import eeinterp as E  # noqa: E402

# RAM above the ELF's .bss end (0x675018): harness objects, the draft, the stack
HEAP_LO = 0x00700000
DRAFT = 0x00A00000
DRAFT_RO = 0x00A80000
STK_LO, STK_HI = 0x00B00000, 0x00C00000
SP0 = 0x00BFFF00
RET = 0x00000008
F_ORIG, F_DRAFT = "orig", "draft"


# ---------------------------------------------------------------- the draft, compiled and linked
def build_draft(name: str, en: bool, work: Path) -> tuple[bytes, int, bytes, int]:
    """(code, address, rodata, address) of the draft of `name`, linked at DRAFT (cached in
    decomp/out/draftcheck/, rebuilt when the draft is newer)."""
    tag = f".{Path(OVERRIDE[name]).stem}" if name in OVERRIDE else ""
    out = work / f"{name}{tag}{'.en' if en else ''}.elf"
    if not (out.exists() and out.stat().st_mtime > draft_src(name).stat().st_mtime):
        link_draft(name, en, work, out)
    from elf32 import Elf
    linked = Elf.load(out)
    code = linked.section_bytes(linked.section(".f"))
    rs = linked.section(".r")
    ro = linked.section_bytes(rs) if rs is not None and rs.size else b""
    return code, DRAFT, ro, DRAFT_RO


OVERRIDE: dict[str, str] = {}  # --draft NAME=FILE (a mutant, for checking the check)


def draft_row(name: str) -> dict:
    import drafts as D
    row = dict(next(r for r in D.load(D.TABLE) if r["name"] == name))
    if name in OVERRIDE:
        row["draft"] = OVERRIDE[name]
    return row


def draft_src(name: str) -> Path:
    return DECOMP / draft_row(name)["draft"]


def link_draft(name: str, en: bool, work: Path, out: Path) -> None:  # noqa: C901
    import kh1tool as K
    import drafts as D
    cfg = K.load_config()
    row = draft_row(name)
    obj = out.with_suffix(".o")
    cmd = D.compile_cmd(cfg, row["draft"], row["mode"], obj)
    if en:
        cmd = cmd.replace(" -S -x c ", " -S -x c -DKH1_EN_TARGET ", 1)
    p = subprocess.run(cmd, shell=True, cwd=DECOMP, capture_output=True, text=True)
    if p.returncode:
        sys.exit(f"draftcheck: {name}: compile failed\n{p.stdout}{p.stderr}")
    from elf32 import Elf
    registry = K.load_registry()
    elf = Elf.load(obj)
    defs = []
    for s in elf.symbols():
        if s.shndx == 0 and s.name:
            a = registry.get(s.name)
            if a is None:
                import re
                m = re.match(r"^(?:func|D)_([0-9a-fA-F]{8})$", s.name)
                if not m:
                    sys.exit(f"draftcheck: {name}: unresolved {s.name}")
                a = int(m.group(1), 16)
            defs += ["--defsym", f"{s.name}=0x{a:08x}"]
    ld = out.with_suffix(".ld")
    ld.write_text(f"SECTIONS {{ .f 0x{DRAFT:08x} : {{ *(.text.{name}) }}\n"
                  f"  .r 0x{DRAFT_RO:08x} : {{ *(.rodata .rodata.*) }}\n"
                  "  /DISCARD/ : { *(.reginfo) *(.mdebug*) *(.pdr) *(.comment) *(.text) *(.data) *(.bss) } }\n")
    p = subprocess.run([f"{K.BINUTILS}ld", "-EL", "--no-warn-mismatch", "-e", "0", "-o", str(out), "-T", str(ld),
                        *defs, str(obj)], capture_output=True, text=True)
    if p.returncode:
        sys.exit(f"draftcheck: {name}: link failed\n{p.stderr}")


def func_range(name: str) -> tuple[int, int]:
    for line in (DECOMP / "layout.tsv").read_text().splitlines():
        f = line.split("\t")
        if len(f) >= 4 and f[3] == name or (name == "sceGsDefDispEnv" and f[3:4] == ["func_00265608"]):
            return int(f[0], 16), int(f[1], 16)
    sys.exit(f"draftcheck: {name} not in layout.tsv")


def load_ram(elf_path: Path) -> bytearray:
    data = elf_path.read_bytes()
    ram = bytearray(E.RAM)
    phnum, phoff = struct.unpack_from("<H", data, 0x2C)[0], struct.unpack_from("<I", data, 0x1C)[0]
    for k in range(phnum):
        typ, off, va, _pa, fsz, _msz = struct.unpack_from("<6I", data, phoff + 32 * k)
        if typ == 1:
            ram[va:va + fsz] = data[off:off + fsz]
    return ram


# ---------------------------------------------------------------- one run
class Spec:
    """A callee: args are kinds in register order: "i" (a value), "f" (a float register),
    "str" (a C string, compared by content), ("in"|"out"|"io"|"p", n) (a pointer and the n bytes
    behind it: compared for in/io, and written with hashed floats for out/io; pointers into the
    stack compare by content, any other by value too).  ret: None, "i", "f" or a function
    (run, cpu, values, key) -> v0 that models the callee itself (its memory effects included)."""

    def __init__(self, name, args=(), ret=None, transparent=False):
        self.name, self.args, self.ret, self.transparent = name, list(args), ret, transparent


def h64(*key) -> int:
    return int.from_bytes(hashlib.blake2b(repr(key).encode(), digest_size=8).digest(), "little")


def hfloat(*key) -> int:
    """A sane float (EE single bits) from a hash: [-4, 4), a quarter of them small integers."""
    v = h64(*key)
    if v & 3 == 0:
        return E.fenc(float((v >> 2) % 9 - 4))
    return E.fenc(((v >> 8) % 800000) / 100000.0 - 4.0)


class Run:
    def __init__(self, base: bytearray, harness, case, which: str):
        self.base = base
        self.mem = bytearray(base)
        self.cpu = E.Cpu(self.mem)
        self.cpu.on_call = self.on_call
        self.cpu.on_store = self.on_store
        self.dirty: set[int] = set()
        self.calls: list = []
        self.harness = harness
        self.case = case
        self.which = which
        self.heap = HEAP_LO + 0x200000  # the harness's own objects sit below this

    def on_store(self, a: int, n: int) -> None:
        if not (STK_LO <= a < STK_HI):
            self.dirty.update(range(a, a + n))

    def state(self) -> str:
        m, b = self.mem, self.base
        d = sorted(a for a in self.dirty if m[a] != b[a])
        return hashlib.blake2b(bytes(str([(a, m[a]) for a in d]), "ascii"), digest_size=8).hexdigest()

    def alloc(self, n: int, align: int = 16) -> int:
        self.heap = (self.heap + align - 1) & ~(align - 1)
        a = self.heap
        self.heap += n
        return a

    def on_call(self, cpu: E.Cpu, target: int, ret: int) -> None:
        spec = self.harness.specs.get(target)
        if spec is None:
            raise E.Fault(f"call to {target:#x} has no spec")
        ints = [cpu.r[k] & E.M32 for k in range(4, 12)]
        flts = [cpu.f[k] for k in range(12, 20)]
        ii = fi = 0
        key = [spec.name]
        vals = []
        outs = []
        for a in spec.args:
            kind, n = (a if isinstance(a, tuple) else (a, 0))
            if kind == "f":
                key.append(("f", flts[fi]))
                vals.append(flts[fi])
                fi += 1
                continue
            v = ints[ii]
            ii += 1
            vals.append(v)
            if kind == "i":
                key.append(("i", v))
            elif kind == "str":
                key.append(("s", bytes(self.mem[v:v + 256]).split(b"\0")[0]))
            elif kind in ("p", "in", "out", "io"):
                if STK_LO <= v < STK_HI:
                    key.append(("stk", bytes(self.mem[v:v + n]) if kind != "out" else n))
                else:
                    key.append(("p", v, bytes(self.mem[v:v + n]) if kind in ("in", "io") else b""))
                if kind in ("out", "io") and v:
                    outs.append((v, n, len(key)))
            else:
                raise AssertionError(kind)
        key = tuple(key)
        hkey = (key, self.case)  # outputs: a function of the inputs, varied across cases
        if not spec.transparent:
            self.calls.append((key, self.state()))
        for v, n, k in ([] if callable(spec.ret) else outs):  # a modelled callee writes its own outputs
            for o in range(0, n, 4):
                cpu.wr(v + o, 4, hfloat(hkey, k, o))
        r = None
        if callable(spec.ret):
            r = spec.ret(self, cpu, vals, key)
        elif spec.ret == "i":
            r = h64(hkey) & 0xFFFF
        if spec.transparent:
            cpu.r[2] = E.sx32(r or 0)
            return  # a builtin the compiler may inline (memcpy): only its effect counts
        # a callee clobbers the caller-saved registers: give them values both runs share
        for k in list(range(1, 16)) + [24, 25]:
            cpu.r[k] = h64(hkey, "r", k) & E.M64
        for k in range(0, 20):
            cpu.f[k] = hfloat(hkey, "f", k)
        cpu.hi = cpu.lo = cpu.hi1 = cpu.lo1 = 0
        if r is not None:
            cpu.r[2] = E.sx32(r)
        if spec.ret == "f":
            cpu.f[0] = hfloat(hkey)

    def go(self, entry: int, lo: int, hi: int, regs: dict[int, int], fregs: dict[int, int]) -> None:
        c = self.cpu
        for k in range(32):
            c.r[k] = h64("entry", k) & E.M64
            c.f[k] = hfloat("entry", k)
        c.r[0] = 0
        c.r[29] = SP0
        for k, v in regs.items():
            c.r[k] = E.sx32(v)
        for k, v in fregs.items():
            c.f[k] = v
        self.saved = [c.r[k] for k in (16, 17, 18, 19, 20, 21, 22, 23, 28, 29, 30)] + c.f[20:32]
        c.call(entry, lo, hi, RET)
        self.end_saved = [c.r[k] for k in (16, 17, 18, 19, 20, 21, 22, 23, 28, 29, 30)] + c.f[20:32]


def compare(a: Run, b: Run) -> str | None:
    if len(a.calls) != len(b.calls) or any(x[0] != y[0] for x, y in zip(a.calls, b.calls)):
        for k, (x, y) in enumerate(zip(a.calls, b.calls)):
            if x[0] != y[0]:
                return f"call {k} differs:\n  orig  {x[0]}\n  draft {y[0]}"
        return f"call count {len(a.calls)} vs {len(b.calls)}"
    for k, (x, y) in enumerate(zip(a.calls, b.calls)):
        if x[1] != y[1]:
            return f"RAM outside the stack differs at call {k} ({x[0][0]})"
    if a.mem[:STK_LO] != b.mem[:STK_LO] or a.mem[STK_HI:] != b.mem[STK_HI:]:
        diffs = [i for i in range(0, len(a.mem)) if not (STK_LO <= i < STK_HI) and a.mem[i] != b.mem[i]]
        return f"RAM differs on return: {len(diffs)} bytes, first {diffs[0]:#x}: {a.mem[diffs[0]]:#x} vs {b.mem[diffs[0]]:#x}"
    if a.saved != a.end_saved:
        return "the original does not restore its callee-saved registers (harness bug?)"
    if b.saved != b.end_saved:
        return "the draft does not restore its callee-saved registers"
    return None


# ---------------------------------------------------------------- driver
def run_func(name: str, harness, base: bytearray, cases: int, en: bool, work: Path, verbose: bool) -> bool:
    lo, hi = func_range(harness.layout_name or name)
    code, dlo, ro, roa = build_draft(name, en, work)
    base = bytearray(base)
    base[dlo:dlo + len(code)] = code
    base[roa:roa + len(ro)] = ro
    dhi = dlo + len(code)
    visited: set[int] = set()
    edges: set[tuple[int, bool]] = set()
    faults = 0
    ncalls = 0
    for k in range(cases):
        seed = h64(name, k, en)
        results = []
        for which, (entry, l, h) in ((F_ORIG, (lo, lo, hi)), (F_DRAFT, (dlo, dlo, dhi))):
            r = Run(base, harness, k, which)
            regs, fregs = harness.setup(r, random.Random(seed), k)
            err = None
            try:
                r.go(entry, l, h, regs, fregs)
            except E.Fault as e:
                err = str(e)
            except E.Unsupported as e:
                print(f"{name}: unsupported instruction in the {which}: {e}")
                return False
            results.append((r, err))
            if which == F_ORIG:
                visited |= r.cpu.visited
                edges |= r.cpu.edges
        (ra, ea), (rb, eb) = results
        if ea or eb:
            if (ea is None) != (eb is None) or (ea and "step limit" in ea):
                print(f"{name}: case {k}: orig {ea or 'returned'}, draft {eb or 'returned'}")
                return False
            faults += 1
            if verbose:
                print(f"  case {k}: both fault (orig: {ea}; draft: {eb})")
            continue
        why = compare(ra, rb)
        if why:
            print(f"{name}{' (English)' if en else ''}: case {k}: {why}")
            return False
        ncalls += len(ra.calls)
    # coverage of the original
    n = (hi - lo) // 4
    words = struct.unpack_from(f"<{n}I", base, lo)
    branches = [lo + 4 * i for i, w in enumerate(words) if is_cond_branch(w)]
    missing_e = [(pc, t) for pc in branches for t in (False, True) if (pc, t) not in edges]
    unvisited = sorted(set(lo + 4 * i for i in range(n)) - visited)
    expected = set(harness.unreachable)
    missing = [m for m in missing_e if m not in expected]
    ran = sorted(expected & edges)
    if ran:
        print(f"{name}: listed as unreachable but run: " + " ".join(f"{pc:#x}:{'T' if t else 'F'}" for pc, t in ran))
        return False
    tag = f"{name}{' (English)' if en else ''}"
    print(f"{tag}: {cases} cases agree ({faults} faulted identically, {ncalls} calls compared); "
          f"original: {n - len(unvisited)}/{n} instructions, {2 * len(branches) - len(missing_e)}/{2 * len(branches)} "
          f"branch directions run")
    if unvisited and verbose:
        print("  unvisited: " + " ".join(f"{a:#x}" for a in unvisited))
    if missing_e:
        print("  branch directions not run: " + " ".join(f"{pc:#x}:{'T' if t else 'F'}" for pc, t in missing_e) +
              (f" ({len(missing_e) - len(missing)} expected: {harness.unreachable_why})" if expected else ""))
    if missing:
        print(f"{tag}: FAIL, {len(missing)} branch directions untested")
        return False
    return True


def is_cond_branch(w: int) -> bool:
    op = w >> 26
    if op in (4, 5, 6, 7, 0x14, 0x15, 0x16, 0x17):
        return not (op in (4, 0x14) and (w >> 16) & 0x3FF == 0)  # b / beq zero,zero: unconditional
    if op == 1:
        return ((w >> 16) & 31) in (0, 1, 2, 3)
    if op == 0x11 and (w >> 21) & 31 == 8:
        return True
    return False


def main() -> int:
    import draftcheck_cases as C
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--elf", default=str(DECOMP / "SLPS_251.98"))
    ap.add_argument("--en-elf", help="the English patch's SLPS_251.98 (kh1.toml [english]): also check the drafts' KH1_EN side")
    ap.add_argument("--cases", type=int, default=400)
    ap.add_argument("--only")
    ap.add_argument("--build-only", action="store_true", help="compile and link the drafts (needs the toolchain), no check")
    ap.add_argument("--draft", action="append", default=[], metavar="NAME=FILE",
                    help="check FILE (under decomp/) as NAME's draft instead of shift/drafts.tsv's")
    ap.add_argument("-v", action="store_true")
    a = ap.parse_args()
    for d in a.draft:
        n, f = d.split("=", 1)
        OVERRIDE[n] = f
    base = load_ram(Path(a.elf)) if not a.build_only else None
    en_base = load_ram(Path(a.en_elf)) if a.en_elf and not a.build_only else None
    ok = True
    work = DECOMP / "out" / "draftcheck"
    work.mkdir(parents=True, exist_ok=True)
    if True:
        for name, harness in C.HARNESSES.items():
            if a.only and a.only != name:
                continue
            if a.build_only:
                build_draft(name, False, work)
                if harness.en:
                    build_draft(name, True, work)
                continue
            ok &= run_func(name, harness, base, a.cases, False, work, a.v)
            if en_base is not None and harness.en:
                ok &= run_func(name, harness, en_base, a.cases, True, work, a.v)
    print("draftcheck: " + ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
