#!/usr/bin/env python3
"""Rank the decomp's data objects by the risk that code reads past their end (issue 338, docs/decomp-overreads.md).

  python3 -I tools/host/overreads.py --port build/symbols/<version>/kh1.elf --ps2 SLPS_251.98
                                     [--reviewed docs/decomp-overreads.md] [--tsv out/host/overreads.tsv]

On the PS2 every data name sits at the address in it, so a read one past an array's end gives the next name's
first word. In the port each object is placed by the linker, so the same read gives something else: script
library entry 763 (issue 332) was the word after `D_003D9FE0[763]`, a function address on the PS2 and padding (0)
in the port. This lists every object whose PS2 neighbour is not its neighbour in the port, and puts the ones that
code reads with a variable index first.

What it reads: the port's linked ELF with symbols (a D_ name holds its PS2 address, the symbol its port address
and size), decomp/data_relocs.tsv (which words of the PS2's data are pointers, and to what), decomp/src (the lines
that index a name), and the user's own PS2 ELF, whose code tools/shift/reach_check.py analyses (which object each
load indexes, and whether the index has a visible bound). Without --ps2 only the names and the C text are used.
It prints names, addresses and sizes, never a byte of the game.  For an index that comes from the disc's data,
tools/host/idxmax.py reads the largest one there is.

A run is a group of objects whose distances in the port are the PS2's: a read past an object that is not the last of
its run still gets the PS2's bytes, so what counts is the run's end. One row per object, the riskiest class first:
  fixed    an access at a known offset that lands outside the run
  bound    an index whose visible bound lets it end outside the run
  ftab+    a table of function pointers, index with no visible bound, and the PS2's word after the run is one more
           function pointer: the shape of issue 332
  ftab     the same, the word after the run is something else
  one      the run ends within one element of the indexed access: the name is only a base that the index counts from
           1, or the table is cut.  Such a name also cuts the object before it on the PS2 (D_003DABCC did)
  part     the object is no whole number of the elements its index counts: its last element is cut, or its name is a
           field inside the first one
  ptab+    a table of data pointers, no visible bound, one more data pointer after the run
  ptab     the same, the word after the run is something else
  data+    other initialised data, no visible bound, and the PS2's element after the run looks like the table's own
           (each word of it a kind the table has in that column)
  data     the same, it does not (or the element is no whole number of words: not judged)
  bss      an array the game fills at run time, no visible bound
  kept     any other table whose next element in the PS2 is still next in the port (the run goes on)
  passed   the address goes to a function that indexes it, or into memory: no index here to judge
The other objects (every index bounded inside the run, or none) are only counted.  "+n" after the element count is the
room to the run's end in elements.  "word" is what the PS2 has right after the run: f or d (a pointer to a function or to
data), 0, F (a float), i (a small number), x (anything else), - (.bss).  A pointer table whose next word is no pointer
cannot have been read past its end on the PS2 either.

Also printed:
  cut?       an object followed by a name that code indexes, at an address that is no multiple of 8: ee-gcc aligns every
             array to 8, so that name is no array but the base of an index that starts at 1 (or a field), and the
             element it stands on may be the last one of the object before it.  D_003DABCC after D_003D9FE0 is one
  k - 1      the C lines that index with `k - 1`: they read before the start when k is 0
  uncovered  bytes of the PS2's .data, not all 0, that no port object holds and that game code names"""
from __future__ import annotations

import argparse
import bisect
import contextlib
import io
import re
import struct
import sys
import tempfile
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DECOMP = ROOT / "decomp"
sys.path.insert(0, str(DECOMP / "tools"))
sys.path.insert(0, str(DECOMP / "tools" / "shift"))
sys.path.insert(0, str(ROOT / "tools" / "host"))
DATA_START, BSS_START, DATA_END = 0x00272C70, 0x00494080, 0x006A0000
RODATA_START = 0x0048CC38  # from here on mostly the strings and switch tables of the PS2's compiler
OVL_START, OVL_END = 0x00F20000, 0x01000000
SDK_START = 0x0024F2E0  # src/sdk is not in the port (layoutcheck.py)
CLASSES = ("fixed", "bound", "ftab+", "ftab", "one", "part", "ptab+", "ptab", "data+", "data", "bss", "kept", "passed")
STRIDE_MAX = 0x1000  # a larger "stride" is a shift of something that is no index
NAME = re.compile(r"D_[0-9A-F]{8}")


# ---- the port's layout -------------------------------------------------------------------------------------------

def port_objects(symbols):
    """(objects [(ps2, size, name, port)], overlay names [(name, ps2, port)]) of the port's symbols."""
    objs, ovl = {}, []
    for name, value, size, kind in symbols:
        m = re.fullmatch(r"(?:[a-z][a-z0-9_]*_)?(D_[0-9A-F]{8})", name)
        if not m or kind not in (0, 1):
            continue
        a = int(m.group(1)[2:], 16)
        if OVL_START <= a < OVL_END:
            ovl.append((name, a, value))
        elif name == m.group(1) and size and DATA_START <= a < DATA_END:
            objs[name] = (a, size, name, value)
    return sorted(objs.values()), ovl


def port_runs(objs):
    """The objects grouped in runs that keep their PS2 distances in the port: [[object, ...], ...]."""
    out = []
    for o in objs:
        if out:
            p = out[-1][-1]
            if o[3] - p[3] == o[0] - p[0] and o[0] - (p[0] + p[1]) < 0x1000:
                out[-1].append(o)
                continue
        out.append([o])
    return out


# ---- the PS2's data: pointers and coverage -----------------------------------------------------------------------

def pointer_words(path):
    """PS2 address -> "f" (a function) or "d" (data), from decomp/data_relocs.tsv's accepted rows."""
    out = {}
    for ln in Path(path).read_text().splitlines():
        f = ln.split("\t")
        if ln.startswith("#") or len(f) < 6 or not re.fullmatch(r"[0-9a-f]{6}", f[0]) or f[4] == "x":
            continue
        out[DATA_START + int(f[0], 16)] = "f" if f[2].startswith("func_") else "d"
    return out


def shape(obj, ptrs):
    """"f", "d" or None: whether at least half of an object's words are function / data pointers."""
    a, size = obj[0], obj[1]
    if size < 4 or a >= BSS_START:
        return None
    n = Counter(ptrs.get(x) for x in range(a, a + size - 3, 4))
    for k in "fd":
        if 2 * n[k] >= size // 4:
            return k
    return None


def uncovered(objs, read):
    """Runs [start, end) of the PS2's initialised data with a non-zero byte that no port object holds."""
    out, at = [], DATA_START
    for a, size, _n, _p in list(objs) + [(BSS_START, 0, "", 0)]:
        if a > at and a <= BSS_START:
            b = read(at, a - at)
            if b and any(b):
                out.append((at, a))
        at = max(at, a + size)
    return out


# ---- the PS2's code ----------------------------------------------------------------------------------------------

def scale(insns, i, reg, depth=0):
    """(root, multiplier) of register reg before instruction i: how often the loop counter or index `root` is
    counted in it, following shifts, adds and moves back in a straight line; None when it is an address part."""
    import mips
    for j in range(i - 1, max(-1, i - 400), -1):
        w = insns[j].word
        o, fn = mips.op(w), mips.funct(w)
        if o == 0 and mips.rd(w) == reg and fn not in (0x08, 0x18, 0x19, 0x1A, 0x1B):
            if depth > 8:
                return (("reg", reg, j), 1)
            if fn in (0x00, 0x38):  # sll, dsll
                r = scale(insns, j, mips.rt(w), depth + 1)
                return r and (r[0], r[1] << ((w >> 6) & 31))
            if fn in (0x21, 0x2D, 0x23, 0x2F, 0x25):  # addu daddu subu dsubu or
                x, y = mips.rs(w), mips.rt(w)
                if 0 in (x, y):
                    return scale(insns, j, x or y, depth + 1)
                x, y = scale(insns, j, x, depth + 1), scale(insns, j, y, depth + 1)
                if x and y and x[0] == y[0]:
                    return (x[0], x[1] + (y[1] if fn in (0x21, 0x2D, 0x25) else -y[1]))
                if x and y:  # two unknowns: the one that is scaled is the index
                    return max((x, y), key=lambda v: abs(v[1]))
                return x or y
            return (("reg", reg, j), 1)
        if o == 0x0F and mips.rt(w) == reg:  # lui: the table's address
            return None
        if o in (0x09, 0x19) and mips.rt(w) == reg:  # addiu
            if mips.rs(w) == reg:
                r = scale(insns, j, reg, depth + 1)
                return r if r else (("walk", reg, j), abs(mips.imm(w))) if abs(mips.imm(w)) < 0x1000 else None
            return None if mips.rs(w) == 0 else scale(insns, j, mips.rs(w), depth + 1)
        if (o in mips.OP_LOADS or 0x08 <= o <= 0x0E) and mips.rt(w) == reg:
            return (("reg", reg, j), 1)
        if insns[j].is_jal and reg in (2, 3):
            return (("reg", reg, j), 1)
    return (("reg", reg, -1), 1)


def used_as(insns, i):
    """What becomes of the word the load at i reads in the next few instructions: "call" (jalr), "case" (the jr of a
    switch: the compiler's own table, which the port's compiler makes again) or ""."""
    import mips
    regs = {mips.rt(insns[i].word)}
    for x in insns[i + 1:i + 17]:
        w = x.word
        if x.is_jalr or (x.is_jr and not x.is_jr_ra):
            return "" if mips.rs(w) not in regs else "call" if x.is_jalr else "case"
        if x.is_jal:
            return ""
        if mips.op(w) == 0 and mips.funct(w) in (0x21, 0x2D, 0x25) and 0 in (mips.rs(w), mips.rt(w)) \
                and (mips.rs(w) or mips.rt(w)) in regs:
            regs.add(mips.rd(w))
        elif mips.op(w) == 0:
            regs.discard(mips.rd(w))
        elif x.is_load or 0x08 <= mips.op(w) <= 0x0F:
            regs.discard(mips.rt(w))
    return ""


def built_addresses(insns, out):
    """Add every address a function builds from lui + a 16-bit part (loads and stores included) to out."""
    import mips
    hi = {}
    for x in insns:
        w = x.word
        o = mips.op(w)
        if o == 0x0F:
            hi[mips.rt(w)] = (w & 0xFFFF) << 16
        elif o in (0x09, 0x19, 0x0D) or x.is_load or x.is_store or o in (0x1E, 0x1F, 0x36, 0x3E):
            if mips.rs(w) in hi:
                out.add((hi[mips.rs(w)] + mips.imm(w)) & 0xFFFFFFFF)
            if o in (0x09, 0x19, 0x0D) and mips.rt(w) != mips.rs(w):
                hi.pop(mips.rt(w), None)
        elif o == 0:
            r = hi.get(mips.rs(w), hi.get(mips.rt(w)))
            if mips.funct(w) in (0x21, 0x2D) and r is not None:  # lui + index, the low part in the load
                hi[mips.rd(w)] = r
            else:
                hi.pop(mips.rd(w), None)


def machine(ps2, runs, names):
    """What the PS2's code does with each object: (rows of reach_check.py [(base, target, kind, functions)],
    {base: {(function, pc): (kind, stride, use)}} of the accesses with no visible bound, addresses the code builds)."""
    import reach_check as rc
    acc, built, plain = defaultdict(dict), {}, rc.analyse

    def recorded(insns, *a, **k):
        tight, f = k.get("tight"), insns[0].addr
        at = {x.addr: j for j, x in enumerate(insns)}
        if not tight:
            built_addresses(insns, built.setdefault(f, set()))
        for e in plain(insns, *a, **k):
            if tight:
                pass
            elif isinstance(e[0], int) and e[4] == "idx" and e[2] is None:
                i = at[e[0]]
                s = scale(insns, i, (insns[i].word >> 21) & 31)
                acc[e[1]][f, e[0]] = ("idx", abs(s[1]) if s and abs(s[1]) >= e[3] else 0,  # (e[3]: the load's width)
                                      used_as(insns, i) if insns[i].is_load else "")
            elif e[0] == "argidx":  # D[argument * m + a]
                i = at[e[1]]
                acc[e[2]][f, e[1]] = ("idx", abs(e[4]), used_as(insns, i) if insns[i].is_load else "")
            elif e[0] == "passidx" and e[4] is None:
                acc[e[3]].setdefault((f, e[5]), ("passed", 0, ""))
            yield e

    rc.analyse, rc.anchor_addrs = recorded, lambda _p: set(names)
    argv, text, err = sys.argv, io.StringIO(), io.StringIO()
    with tempfile.TemporaryDirectory() as td:
        tsv = Path(td) / "runs.tsv"
        tsv.write_text("addr\tsymbol\tobject\tsize\tregion\n" + "".join(
            "%08x\t%s\tport\t%x\t-\n" % (r[0][0], r[0][2], r[-1][0] + r[-1][1] - r[0][0]) for r in runs))
        sys.argv = ["reach_check.py", "--elf", str(ps2), "--overlays", td + "/none", "--data-tsv", str(tsv)]
        try:
            with contextlib.redirect_stdout(text), contextlib.redirect_stderr(err):
                rc.main()
        finally:
            sys.argv, rc.analyse = argv, plain
    rows = []
    for ln in text.getvalue().splitlines():
        m = re.match(r"([0-9a-f]{8}) \(.*?\) -> ([0-9a-f]{8}) \(.*?\)\t(\S+)\t(.*)", ln)
        if m:
            rows.append((int(m.group(1), 16), int(m.group(2), 16), m.group(3), m.group(4)))
    return rows, acc, built


# ---- the C text --------------------------------------------------------------------------------------------------

def strip_comments(text):
    """The text with comments blanked, every line kept."""
    return re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: re.sub(r"[^\n]", " ", m.group(0)), text, flags=re.S)


def subscript(text, at):
    """The index expression of the `[` at text[at], brackets matched."""
    depth = 0
    for j in range(at, min(len(text), at + 400)):
        depth += {"[": 1, "]": -1}.get(text[j], 0)
        if not depth:
            return text[at + 1:j]
    return ""


CONSTANT = re.compile(r"[\s()+\-*/|&<>~]*(?:(?:0[xX][0-9a-fA-F]+|\d+)[uUlL]*[\s()+\-*/|&<>~]*)*")


def c_scan(files):
    """(uses {name: [(file, line, function, index)]} of D_ names with a subscript that is not a number,
    {function: "file:line" of its definition})."""
    uses, defs = defaultdict(list), {}
    for path, text in files:
        t, fn, pos, line = strip_comments(text), None, 0, 1
        for m in re.finditer(r"^[A-Za-z_][^;{}()=\n]*?\b(\w+)\s*\([^;{}]*\)[^;{}()]*\{|\b(D_[0-9A-F]{8})\s*(\[)", t, re.M):
            line, pos = line + t.count("\n", pos, m.start()), m.start()
            if m.group(1):
                fn = m.group(1)
                defs.setdefault(fn, "%s:%d" % (path, line))
                continue
            start = t.rfind("\n", 0, m.start()) + 1
            if re.match(r"(extern\b|[A-Za-z_][\w\s*]*$)", t[start:m.start()]) and not t[start].isspace():
                continue  # a declaration or the definition
            k = subscript(t, m.start(3))
            if not CONSTANT.fullmatch(k):
                uses[m.group(2)].append((path, line, fn, " ".join(k.split())))
    return uses, defs


def c_files():
    for d in ("src", "nonmatchings", "ovl"):
        for p in sorted((DECOMP / d).rglob("*.c")):
            yield str(p.relative_to(DECOMP)), p.read_text(errors="replace")


# ---- the classes -------------------------------------------------------------------------------------------------

UNBOUNDED = re.compile(r"(idx|stored|arg:\w+|via-ptr:\w+)$")


def word_kind(addr, read, ptrs):
    """The kind of the PS2's word at addr: f / d (a pointer), 0, F (a float), i (a small number) or x."""
    if ptrs.get(addr):
        return ptrs[addr]
    b = read(addr, 4)
    if b is None:
        return "?"
    v, s = struct.unpack("<I", b)[0], struct.unpack("<i", b)[0]
    if not v:
        return "0"
    return "i" if -0x8000 <= s < 0x10000 else "F" if 1e-5 < abs(struct.unpack("<f", b)[0]) < 1e7 else "x"


def goes_on(base, end, stride, read, ptrs):
    """Whether the PS2's element at end looks like one more of the table [base, end): each of its words of a kind the
    table has in that column, and not all 0. Only for elements of whole words, from three elements on."""
    if not stride or stride % 4 or (end - base) // stride < 3 or end + stride > BSS_START:
        return False
    k = [word_kind(end + c, read, ptrs) for c in range(0, stride, 4)]
    return set(k) != {"0"} and all(
        k[c // 4] in {word_kind(x, read, ptrs) for x in range(base + c, end, stride)} for c in range(0, stride, 4))


def classify(kinds, reads, obj, end, read, ptrs):
    """The class of one object. kinds: reach_check's words for its accesses that leave the run; reads: the accesses with
    no visible bound [(address, kind, stride, use)]; end: its run's end."""
    base, sh = obj[0], shape(obj, ptrs)
    words = {w for k in kinds for w in re.findall(r"[\w:-]+", k.split("[", 1)[1] if "[" in k else "")}
    if any(not k.startswith("idx-") for k in kinds):
        return "fixed"
    if not any(UNBOUNDED.match(w) for w in words):
        return "bound"
    direct = [r for r in reads if r[1] == "idx"]
    if not direct or "idx" not in words:
        return "passed"
    if sh == "f" or any(r[3] == "call" for r in direct):
        return "ftab+" if ptrs.get(end) == "f" else "ftab"
    if any(r[2] and end - r[0] <= r[2] for r in direct):
        return "one"
    if any(r[2] > 4 and r[2] <= STRIDE_MAX and (base + obj[1] - r[0]) % r[2] for r in direct):
        return "part"
    if sh == "d":
        return "ptab+" if ptrs.get(end) == "d" else "ptab"
    if end - (base + obj[1]) >= max([4] + [r[2] for r in direct if r[2] <= STRIDE_MAX]):
        return "kept"
    if base >= BSS_START:
        return "bss"
    return "data+" if any(goes_on(r[0], end, r[2], read, ptrs) for r in direct) else "data"


def reviewed_names(path):
    """The names in the first cell of a review document's table rows (`| D_XXXXXXXX, ... | verdict |`): name -> verdict."""
    out = {}
    for ln in Path(path).read_text().splitlines():
        f = [x.strip() for x in ln.strip().strip("|").split("|")]
        if ln.startswith("|") and len(f) > 1:
            out.update(dict.fromkeys(NAME.findall(f[0]), f[1]))
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", type=Path, required=True, help="the port's linked ELF with symbols (kh1.elf)")
    ap.add_argument("--ps2", type=Path, help="the user's own SLPS_251.98")
    ap.add_argument("--reviewed", type=Path, help="mark the rows this document classifies (docs/decomp-overreads.md)")
    ap.add_argument("--tsv", type=Path, help="write every row, all classes")
    ap.add_argument("--show", default="fixed,bound,ftab+,ftab,one,part,ptab+,ptab,data+,data",
                    help="classes to print (default %(default)s)")
    a = ap.parse_args(argv)
    from elf32 import Elf
    objs, ovl = port_objects((s.name, s.value, s.size, s.type) for s in Elf.load(a.port).symbols() if s.shndx)
    runs = port_runs(objs)
    apart = [(r[-1], n[0]) for r, n in zip(runs, runs[1:])]
    base = {v - p for _n, p, v in ovl}
    print("%d data objects in the port, %d runs that keep their PS2 distances, %d neighbours apart" %
          (len(objs), len(runs), len(apart)))
    print("%d overlay data names: %s" % (len(ovl), "one block, every distance kept" if len(base) == 1 else
                                         "%d different offsets (NOT one block)" % len(base)))
    ptrs = pointer_words(DECOMP / "data_relocs.tsv")
    uses, defs = c_scan(c_files())
    starts = [o[0] for o in objs]

    def at(addr):
        i = bisect.bisect_right(starts, addr) - 1
        return objs[i] if i >= 0 and addr < objs[i][0] + objs[i][1] else None

    if not a.ps2:
        cand = [(x, n) for x, n in apart if uses.get(x[2])]
        print("no --ps2: the %d of them the C text indexes with a variable, function-pointer tables first" % len(cand))
        for x, n in sorted(cand, key=lambda c: (shape(c[0], ptrs) != "f", shape(c[0], ptrs) != "d", c[0][0])):
            print("%s\t0x%x\t%s\t-> %s\t%s" % (x[2], x[1], shape(x, ptrs) or "-", n[2],
                                               " ".join("%s:%d" % u[:2] for u in uses[x[2]][:4])))
        return 0
    import layoutcheck  # its string functions and its rows read by hand
    ps2 = Elf.load(a.ps2)
    names = {int(n[2:], 16) for _p, t in c_files() for n in NAME.findall(t)} | set(starts)
    rows, acc, built = machine(a.ps2, runs, {n for n in names if DATA_START <= n < 0x00675018})
    fname = {int(f[5:], 16): f for f in defs if re.fullmatch(r"func_[0-9a-f]{8}", f)}
    run_end = {o[2]: r[-1][0] + r[-1][1] for r in runs for o in r}
    out, found = Counter(), {}
    for b, t, kind, fs in rows:
        o, nxt = at(b), at(t)
        funcs = [int(x[5:], 16) for x in re.findall(r"func_[0-9a-f]{8}", fs)]
        key = (o[2] if o else "%08x" % b, nxt[2] if nxt else "%08x" % t)
        why = ("sdk" if funcs and min(funcs) >= SDK_START else
               "no port object (strings and switch tables of the PS2's compiler)" if o is None else
               "string" if kind.startswith("arg") and kind.split(":")[1] in layoutcheck.LIBC_STR else
               "layoutcheck's REVIEWED" if key in layoutcheck.REVIEWED else
               "end pointer or DMA alias" if kind.startswith(("end-ptr", "uncached")) else None)
        if why:
            out[why] += 1
            continue
        f = found.setdefault(o[2], [o, set(), {}, set(), nxt or (t, 0, "%08x" % t, 0)])
        f[1].add(kind)
        f[2].update({k: (b,) + v for k, v in acc.get(b, {}).items() if v[2] != "case"})
        f[3].update(funcs)
    known, seen, table = reviewed_names(a.reviewed) if a.reviewed else {}, Counter(), []
    for name, (o, kinds, reads, funcs, nxt) in found.items():
        end = run_end[name]
        c = classify(kinds, list(reads.values()), o, end, ps2.read, ptrs)
        seen[c] += 1
        stride = min((r[2] for r in reads.values() if r[1] == "idx" and 0 < r[2] <= STRIDE_MAX), default=0)
        size = ("%d%s x 0x%x" % (o[1] // stride, "+%d" % n if (n := (end - o[0]) // stride - o[1] // stride) else "",
                                 stride)) if stride else "0x%x%s" % (o[1], "+0x%x" % n if (n := end - o[0] - o[1]) else "")
        nk = "-" if end >= BSS_START else word_kind(end, ps2.read, ptrs)
        who = sorted({f for (f, _pc), r in reads.items() if r[1] == "idx"}) or sorted(funcs)
        who = ["%s=%s" % (n, defs.get(n, "?")) for n in (fname.get(f, "func_%08x" % f) for f in who)]
        table.append((CLASSES.index(c), o[0], c, "\t".join((
            c, known.get(name, "-"), name, size, nxt[2], nk, ",".join(sorted(kinds)),
            " ".join(who[:4]) + (" +%d" % (len(who) - 4) if len(who) > 4 else ""))), name))
    table.sort()
    show = a.show.split(",")
    print("class\treviewed\tobject\telements\tnext apart\tword\twhy\treaders")
    for _k, _a, c, ln, _n in table:
        if c in show:
            print(ln)
    print("objects by class: " + ", ".join("%s %d" % (c, seen[c]) for c in CLASSES))
    print("rows left out: " + ", ".join("%s %d" % kv for kv in sorted(out.items())))
    last = {x[2] for x, _n in apart}
    print("%d of the %d objects with a neighbour apart have an access that may leave their run; the other %d have none" %
          (len(last & set(found)), len(last), len(last - set(found))))
    if a.reviewed:
        left = [r[4] for r in table if r[2] in show and r[4] not in known]
        print("%d of the printed objects are not in %s: %s" % (len(left), a.reviewed, " ".join(left) or "-"))
    classes = {r[4]: r[2] for r in table}
    for x, n in apart:
        who = sorted({f for (f, _pc), r in acc.get(n[0], {}).items() if r[0] == "idx" and r[2] != "case" and f < SDK_START})
        if n[0] % 8 and n[0] - (x[0] + x[1]) < 8 and who:
            print("cut?\t%s (0x%x, %s)\t-> %s, indexed by %s" % (x[2], x[1], classes.get(x[2], "no access past its end"), n[2],
                  " ".join("%s=%s" % (fname.get(f, "func_%08x" % f), defs.get(fname.get(f), "?")) for f in who[:3])))
    for name in sorted(uses):
        for f, ln, fn, k in uses[name]:
            if re.search(r"-\s*\d+$", k) and not f.startswith("nonmatchings"):
                print("k - 1\t%s[%s]\t%s:%d %s" % (name, k, f, ln, fn))
    game = sorted({x for f, xs in built.items() if f < SDK_START for x in xs})
    for x, y in uncovered(objs, ps2.read):
        i = bisect.bisect_left(game, x)
        if x < RODATA_START and i < len(game) and game[i] < y:
            print("uncovered\t%08x..%08x\tafter %s" % (x, y, objs[bisect.bisect_right(starts, x) - 1][2]))
    if a.tsv:
        a.tsv.parent.mkdir(parents=True, exist_ok=True)
        a.tsv.write_text("class\treviewed\tobject\telements\tnext\tword\twhy\treaders\n" + "".join(r[3] + "\n" for r in table))
    return 0


if __name__ == "__main__":
    sys.exit(main())
