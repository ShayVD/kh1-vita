#!/usr/bin/env python3
"""The overlays' near-miss drafts run by PCSX2 in place of the original functions (overlay-verify, 2026-11-12).

    # in the x86 container (ee-gcc is a 32-bit Linux binary), from decomp/:
    KH1_OVL=wm python3 ../tools/host/draftab.py build --base 0x00080000 --out ../build/ov/wm.json
    # anywhere:
    python3 -I tools/host/draftab.py pnach build/ov/wm.json [build/ov/gb.json ...] > CHEATS.pnach
    python3 -I tools/host/draftab.py counts build/ov/wm.json [...] --sock PATH | --state P2S   # each draft's calls
    python3 -I tools/host/draftab.py cmp RUN_A RUN_B [--json J ...] [--ignore LO-HI ...]   # the runs' dumps / states
    python3 -I tools/host/draftab.py report J... --route NAME=RUN_A:RUN_B ... [--notes TSV] --out TSV   # the list
    python3 -I tools/host/draftab.py scan J... [--stores]                     # the static scans

The draft check of docs/native-overlays.md ("The drafts against the originals in PCSX2"). A port runs a draft
(nonmatchings/.../func_X.c, listed in ovl/NAME/drafts.tsv) where the PS2 runs the original function. Here the
draft is compiled by the game's compiler (ee-gcc 2.96 -O2 -G0, the flags `make ovl` and tools/ovl/hand.py use, with the
port's -fno-strict-aliasing and its meaning of KH1_V0),
linked at a free address below the main ELF with its own rodata, and PCSX2 runs it in place of the original:

- `build` compiles every draft of ovl/$KH1_OVL/drafts.tsv, links each one at the next free address from --base
  (calls and data by their PS2 addresses: kh1tool's registry, then func_X / D_X names; CONTEXT_ONLY copies too),
  and writes the bytes, the original's address and the draft's to a JSON file.
- `pnach` prints a PCSX2 cheat (append it to pcsx2pad.py's own): the drafts' code and one 6-word stub per draft
  that counts the draft's calls in a table (0x000E7000 + 4 x index: lui t9 / lw t8 / addiu / sw / j draft / nop;
  t8 and t9 are dead at a call) are written always; the original's first two words become `j stub; nop` only
  while that overlay is the one loaded (an extended E-type compare of a halfword that tells the 12 overlays apart).
  The cheat applies once a vsync, so a call made in the frame that loads the overlay still runs the original.
- `counts` reads the call table over PINE.

Two runs of the same pad script (pcsx2pad.py run, --state, --dumpwhen on an overlay's own frame counter), one
with this cheat and one without, give the drafts' effect on memory: any difference beyond the run-to-run noise
of two plain runs is a draft that does not do what the original does. Not part of any build.
"""
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CNT = 0x000E7000  # the call counts: 4 bytes a draft (a positive %lo), in RAM the game leaves zero
STUBW = 6
OVL_LO, OVL_HI = 0x00F20000, 0x00FE0000


def build(args):
    sys.path.insert(0, "tools")
    ovl = os.environ["KH1_OVL"]
    import kh1tool as K  # noqa: E402  (reads KH1_OVL at import)
    import autodecomp as A  # noqa: E402
    A._init()
    reg = K.load_registry()
    rows = [l.rstrip("\n").split("\t") for l in open(f"ovl/{ovl}/drafts.tsv")
            if l.strip() and not l.startswith(("#", "func\t"))]
    lay = {}
    for l in open(f"ovl/{ovl}/layout.tsv"):
        if not l.startswith(("#", "addr")):
            p = l.rstrip("\n").split("\t")
            lay[p[3]] = (int(p[0], 16), int(p[2]))
    base = int(args.base, 0)
    out = []
    into = {d["name"]: d for d in json.loads(Path(args.into).read_text())["drafts"]} if args.into else {}
    if args.only:
        rows = [r for r in rows if r[0] in args.only.split(",")]
    for name, path, *rest in rows:
        if into:
            base = into[name]["addr"]
        draft = Path(path)
        mode = draft.suffixes[-2][1:] if len(draft.suffixes) > 1 else ""
        os.environ["KH1_MODE"] = mode
        fl = K.flags_for(A._cfg, A._flag_path())
        cc = K.TOOLCHAIN_DIR / fl.compiler / "bin" / "ee-gcc"
        acc = K.TOOLCHAIN_DIR / (fl.as_compiler or fl.compiler) / "bin" / "ee-gcc"
        # KH1_V0 (portability rule 10): a port returns the value; the PS2 build is void and leaves whatever its own
        # code has in v0, which a draft's code need not have (func_00f66b38 left the packet pointer: the hang)
        code = ('#include "ovl.h"\n#undef KH1_V0\n#undef KH1_V0_RETURN\n#define KH1_V0(type) type\n'
                '#define KH1_V0_RETURN(x) return (x)\n' + draft.read_text())
        pre = "" if re.search(r"\bM2C_UNK;", code) else '#include "m2c.h"\n\n'
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            src, asm, obj, elf, binf, ld = (td / n for n in ("c.c", "c.s", "c.o", "c.elf", "c.bin", "c.ld"))
            src.write_text(pre + code)
            for attempt in range(3):  # ee-gcc under qemu-user crashes now and then
                # -fno-strict-aliasing: the host and Vita builds compile the drafts so (census.py, tools/vita/build.py);
                # at -O2 ee-gcc reorders a float store and a u64 reload of it (func_00f54050's ST values)
                r = subprocess.run([str(cc), "-S", "-x", "c", *fl.cflags.split(), *fl.ccflags.split(),
                                    "-fno-strict-aliasing", "-ffunction-sections", "-Iinclude", f"-I{draft.parent}", f"-Iovl/{ovl}",
                                    "-o", str(asm), str(src)], capture_output=True, text=True)
                if not r.returncode:
                    break
            if r.returncode:
                sys.exit(f"{name}: compile error: {r.stderr.strip()[-400:]}")
            text = K.split_rodata(asm.read_text())
            asm.write_text(K.no_fill(text) if fl.no_fill else text)
            for attempt in range(3):
                r = subprocess.run([str(acc), "-c", "-x", "assembler", *fl.cflags.split(), "-o", str(obj), str(asm)],
                                   capture_output=True, text=True)
                if not r.returncode:
                    break
            if r.returncode:
                sys.exit(f"{name}: assemble error: {r.stderr.strip()[-400:]}")
            K.fix_object(obj)
            nm = subprocess.run([f"{K.BINUTILS}nm", str(obj)], capture_output=True, text=True).stdout
            assigns, unres = [], []
            for line in nm.splitlines():
                p = line.split()
                sym, kind = p[-1], p[-2]
                if sym == name or kind in ("t", "r", "b", "d") and sym.startswith("."):
                    continue
                # undefined symbols, and CONTEXT_ONLY copies (weak, .ctx): the PS2 address of the name
                if kind in ("U", "V", "W", "v", "w") or (kind in ("D", "B", "R", "d", "b") and sym.startswith(("D_", "func_"))):
                    a = A.resolve(sym, reg)
                    if a is None:
                        unres.append(sym)
                    else:
                        assigns.append(f"{sym} = 0x{a:08x};")
            if unres:
                sys.exit(f"{name}: unresolved {unres}")
            ld.write_text("\n".join(assigns) + "\nSECTIONS {\n"
                          f"  .text 0x{base:08x} : {{ *(.text.{name}) *(.text .text.*) }}\n"
                          "  .rodata : { *(.rodata .rodata.* .rdata) }\n"
                          "  .data : { *(.data .data.* .sdata .bss .sbss COMMON) }\n"
                          "  .ctx 0x0f000000 : { *(.ctx .ctx.*) }\n"
                          "  /DISCARD/ : { *(.reginfo) *(.mdebug*) *(.pdr) *(.comment) *(.gnu.attributes) } }\n")
            r = subprocess.run([f"{K.BINUTILS}ld", "-EL", "--no-warn-mismatch", "-e", "0", "-o", str(elf), "-T", str(ld),
                                str(obj)], capture_output=True, text=True)
            if r.returncode:
                sys.exit(f"{name}: link error: {r.stderr.strip()[-400:]}")
            hdr = subprocess.run([f"{K.BINUTILS}objdump", "-h", str(elf)], capture_output=True, text=True).stdout
            data = [l for l in hdr.splitlines() if re.match(r"\s*\d+ \.data\s", l) and int(l.split()[2], 16)]
            if data:
                sys.exit(f"{name}: has writable data, not supported: {data}")
            subprocess.run([f"{K.BINUTILS}objcopy", "-O", "binary", "-j", ".text", "-j", ".rodata", str(elf), str(binf)],
                           check=True)
            blob = binf.read_bytes()
        blob += b"\0" * (-len(blob) % 16)
        oaddr, osize = lay[name]
        out.append(dict(name=name, ovl=ovl, orig=oaddr, orig_size=osize, addr=base, size=len(blob),
                        words=rest[0] if rest else None, path=path, hex=blob.hex()))
        print(f"{name}: {osize} -> {len(blob)} bytes at 0x{base:08x}", flush=True)
        base += len(blob)
    if into:  # rebuilt in place: each must fit where it was
        whole = json.loads(Path(args.into).read_text())
        for d in out:
            old = into[d["name"]]
            nxt = min([x["addr"] for x in whole["drafts"] if x["addr"] > old["addr"]] + [whole["end"]])
            if old["addr"] + d["size"] > nxt:
                sys.exit(f"{d['name']}: {d['size']} bytes do not fit at 0x{old['addr']:08x}")
            whole["drafts"] = [d if x["name"] == d["name"] else x for x in whole["drafts"]]
        Path(args.out).write_text(json.dumps(whole, indent=1))
        print(f"{ovl}: {len(out)} drafts rebuilt in place")
        return
    Path(args.out).write_text(json.dumps(dict(ovl=ovl, end=base, drafts=out), indent=1))
    print(f"{ovl}: {len(out)} drafts, 0x{int(args.base, 0):08x}-0x{base:08x}")


def signature(ovls, root):
    """Per overlay, four halfwords (offsets 0x100-0x20000 of its file, spread over it) whose values no other
    overlay file has there: the condition, so a `j stub` never lands in another overlay or in what the area holds
    between them."""
    files = {n: (root / f"{n}.x").read_bytes() for n in
             [l.split("\t")[0] for l in (ROOT / "decomp" / "ovl" / "overlays.tsv").read_text().splitlines()
              if l and not l.startswith(("#", "name"))]}
    sig = {}
    for o in ovls:
        me = files[o]
        sig[o] = []
        off = 0x100
        while off < min(len(me), 0x20000) - 1 and len(sig[o]) < 4:
            v = me[off:off + 2]
            if v not in (b"\0\0", b"\xff\xff") and \
                    all(len(f) < off + 2 or f[off:off + 2] != v for n, f in files.items() if n != o):
                sig[o].append((OVL_LO + off, struct.unpack("<H", v)[0]))
                off += max(0x40, min(0x1000, len(me) // 8)) & ~1
            else:
                off += 2
        if not sig[o]:
            sys.exit(f"{o}: no halfword tells it apart")
    return sig


def load(paths):
    ds = []
    for p in paths:
        ds += json.loads(Path(p).read_text())["drafts"]
    return ds


def pnach(args):
    ds = load(args.json)
    root = Path(args.overlays)
    only = set(args.only.split(",")) if args.only else set(os.environ.get("DRAFTAB_ONLY", "").split(",")) - {""}
    if os.environ.get("DRAFTAB_SKIP"):
        only = {d["name"] for d in ds} - set(os.environ["DRAFTAB_SKIP"].split(","))
    if args.identity or os.environ.get("DRAFTAB_IDENTITY"):
        # the control: each original function copied verbatim (its branches are PC-relative inside it, its calls and
        # data absolute), so the run differs from a plain one only by the stubs' and the jumps' cost
        a = min(d["addr"] for d in ds)
        real = set(os.environ.get("DRAFTAB_REAL", "").split(",")) - {""}  # these keep their draft code (bisecting)
        a = max(d["addr"] + d["size"] for d in ds) if real else a
        for d in ds:
            if d["name"] in real or (only and d["name"] not in only):
                continue
            blob = (root / f"{d['ovl']}.x").read_bytes()[d["orig"] - OVL_LO:d["orig"] - OVL_LO + d["orig_size"]]
            blob += b"\0" * (-len(blob) % 16)
            d["addr"], d["size"], d["hex"] = a, len(blob), blob.hex()
            a += len(blob)
    sig = signature(sorted({d["ovl"] for d in ds}), root)
    stub_base = max(d["addr"] + d["size"] for d in ds)
    stub_base = (stub_base + 15) & ~15
    if stub_base + STUBW * 4 * len(ds) > CNT or len(ds) * 4 > 0x1000:
        sys.exit("drafts do not fit below the count table")
    out = [f"// draftab.py: {len(ds)} drafts, code 0x{min(d['addr'] for d in ds):08x}-0x{stub_base:08x}, "
           f"stubs to 0x{stub_base + STUBW * 4 * len(ds):08x}, counts at 0x{CNT:08x}"]
    for d in ds:
        b = bytes.fromhex(d["hex"])
        for i in range(0, len(b), 4):
            out.append("patch=1,EE,%08X,word,%08X" % (d["addr"] + i, struct.unpack_from("<I", b, i)[0]))
    groups = {}
    for i, d in enumerate(ds):
        s = stub_base + STUBW * 4 * i
        c = CNT + 4 * i
        words = [0x3C190000 | (c >> 16), 0x8F380000 | (c & 0xFFFF), 0x27180001, 0xAF380000 | (c & 0xFFFF),
                 0x08000000 | (d["addr"] >> 2), 0]
        assert c & 0x8000 == 0
        for k, w in enumerate(words):
            out.append("patch=1,EE,%08X,word,%08X" % (s + 4 * k, w))
        if only and d["name"] not in only:
            continue
        groups.setdefault(d["ovl"], []).append((d["orig"], 0x08000000 | (s >> 2)))
        groups[d["ovl"]].append((d["orig"] + 4, 0))
    for o, ws in groups.items():
        conds = sig[o]
        out.append(f"// {o}: only while " + ", ".join(f"[0x{a:08x}] == 0x{v:04x}" for a, v in conds))
        per = 0xFF - len(conds) + 1
        for k in range(0, len(ws), per):
            chunk = ws[k:k + per]
            for i, (a, v) in enumerate(conds):  # nested: a false test skips the tests after it too
                out.append("patch=1,EE,E0%02X%04X,extended,%08X" % (len(chunk) + len(conds) - 1 - i, v, a & 0x0FFFFFFF))
            for addr, w in chunk:
                out.append("patch=1,EE,%08X,extended,%08X" % (0x20000000 | addr, w))
    print("\n".join(out))


def counts(args):
    ds = load(args.json)
    if args.state:  # a savestate of the run (pcsx2pad.py --reads' state-F.p2s): its EE RAM holds the table
        import zipfile
        with zipfile.ZipFile(args.state) as z:
            raw = z.read("eeMemory.bin")[CNT:CNT + 4 * len(ds)]
    else:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import pcsx2pad as P
        raw = P.Pine(args.sock).read(CNT, (4 * len(ds) + 7) & ~7)
    for i, d in enumerate(ds):
        n = struct.unpack_from("<I", raw, 4 * i)[0]
        if n or args.all:
            print(f"{d['ovl']}\t{d['name']}\t{n}")


def runs(a, b, base):
    """[(start address, words)] of the words that differ"""
    out, start, n = [], None, 0
    for i in range(0, min(len(a), len(b)) // 4 * 4, 4):
        if a[i:i + 4] != b[i:i + 4]:
            if start is None:
                start, n = base + i, 0
            n += 1
        elif start is not None:
            out.append((start, n))
            start = None
    if start is not None:
        out.append((start, n))
    return out


STATE_PARTS = (("eeMemory.bin", 0), ("Scratchpad.bin", 0x70000000), ("vu0Memory.bin", 0), ("vu1Memory.bin", 0),
               ("GS.bin", 0))


def show(name, a, b, base, ignore, maxruns):
    rs = [r for r in runs(a, b, base) if not any(lo <= r[0] < hi for lo, hi in ignore)]
    words = sum(n for _, n in rs)
    print(f"{name}: {words} words differ in {len(rs)} runs")
    for s, n in rs[:maxruns]:
        o = s - base
        print(f"  0x{s:08x} +{n:<5} A {a[o:o + 16].hex()}  B {b[o:o + 16].hex()}")
    return words


def cmp(args):
    """Each dump of run A against the same one of run B: pcsx2pad.py's dump-* / dumpwhen-* files (PS2 address in the
    name), or --reads' state-F.p2s savestates (EE RAM, the scratchpad, VU0 / VU1 data memory, GS.bin's registers
    and memory). EE RAM below 0x00100000 (the kernel, the pad stub, this cheat's code and counts) is not compared,
    nor the words a draft cheat (--json) writes at the originals' entries."""
    import zipfile
    a_dir, b_dir = Path(args.a), Path(args.b)
    ignore = list(args.ignore)
    for d in load(args.json) if args.json else []:
        ignore.append((d["orig"], d["orig"] + 8))
    total = 0
    for fa in sorted(a_dir.glob("dump*.bin")) + sorted(a_dir.glob("state-*.p2s"), key=lambda f: int(f.stem[6:])):
        fb = b_dir / fa.name
        if not fb.exists():
            print(f"{fa.name}: not in {b_dir}")
            continue
        if fa.suffix == ".bin":
            total += show(fa.name, fa.read_bytes(), fb.read_bytes(), int(fa.stem.split("-")[-1], 16), ignore, args.max)
            continue
        with zipfile.ZipFile(fa) as za, zipfile.ZipFile(fb) as zb:
            for part, base in STATE_PARTS:
                a, b = za.read(part), zb.read(part)
                ign = ignore + [(0, 0x00100000)] if part == "eeMemory.bin" else []
                total += show(f"{fa.name} {part}", a, b, base, ign, args.max)
    print(f"total {total} words differ")
    return total


def saved_at(run_dir):
    """{frame: the vsync of its hold the state holds} from pcsx2pad.py --reads' log"""
    import re
    out = {}
    log = Path(run_dir) / "pcsx2pad.log"
    for ln in log.read_text().splitlines() if log.exists() else []:
        m = re.search(r"\(frame (\d+)\): state saved at vsync (\d+)", ln)
        if m:
            out[int(m.group(1))] = int(m.group(2))
    return out


def state_diff(fa, fb, ignore):
    """words that differ between two savestates, by part (EE RAM from 0x00100000)"""
    import zipfile
    out = {}
    with zipfile.ZipFile(fa) as za, zipfile.ZipFile(fb) as zb:
        for part, base in STATE_PARTS:
            ign = ignore + [(0, 0x00100000)] if part == "eeMemory.bin" else []
            rs = [r for r in runs(za.read(part), zb.read(part), base) if not any(lo <= r[0] < hi for lo, hi in ign)]
            out[part] = rs
    return out


# Stacks hold dead frames whose bytes differ whenever a draft's frame is another size than the original's, and return
# addresses into the draft's code or the copy's: not state. The game's stacks (read from each savestate): the task
# system's buffer (src/util/task.c func_001bfe50: D_006257D4, its stacks and contexts are the first 0x16BC00 bytes),
# the sa_task coroutines' stack blocks (src/util/sa_task.c: D_00669A18[8], each Task's +0x0C .. +0x14) and the main
# thread's, above the task buffer to the top of RAM.
TASK_BUF, SA_TASKS = 0x006257D4, 0x00669A18
# the vsync counters a state taken a vsync later has moved (the frame counters D_002BBDE8..D_002BBDF8, D_004D90F4,
# D_004E433C): left out only when the two states were taken on other vsyncs of their holds
VSYNC_WORDS = [(0x002BBDE8, 0x002BBDFC), (0x004D90F4, 0x004D90F8), (0x004E433C, 0x004E4340)]


def stacks(ee):
    w = lambda a: struct.unpack_from("<I", ee, a)[0]
    out = []
    buf = w(TASK_BUF)
    if buf:
        out += [(buf, buf + 0x16BC00), (buf + 0x171388, 0x02000000)]
    for i in range(8):
        t = w(SA_TASKS + 4 * i)
        if t and 0x100000 <= t < 0x2000000:
            out.append((w(t + 0x0C), w(t + 0x14)))
    return out


def state_words(fa, fb, ignore, extra_stacks, vsync_differs):
    """differing EE RAM words outside the stacks and the ignored ranges (and the scratchpad / VU / GS parts)"""
    import zipfile
    with zipfile.ZipFile(fa) as za, zipfile.ZipFile(fb) as zb:
        a, b = za.read("eeMemory.bin"), zb.read("eeMemory.bin")
        ign = [(0, 0x00100000)] + ignore + stacks(a) + stacks(b) + extra_stacks
        if vsync_differs:
            ign += VSYNC_WORDS
        ign.sort()
        out = []
        for s, n in runs(a, b, 0):
            for k in range(n):
                x = s + 4 * k
                if not any(lo <= x < hi for lo, hi in ign):
                    out.append(("ee", x, a[x:x + 4], b[x:x + 4]))
        for part, base in STATE_PARTS[1:]:
            pa, pb = za.read(part), zb.read(part)
            if part == "GS.bin" and vsync_differs:
                continue
            for s, n in runs(pa, pb, base):
                out.append((part, s, pa[s - base:s - base + 4], pb[s - base:s - base + 4]))
        return out


def report(args):
    """The checked list: per route (NAME=A_DIR:B_DIR, A without the drafts, B with them, the same --reads script
    from the same state), each draft's calls in B (its last state's count table) and whether B's states equal A's."""
    ds = load(args.json)
    ignore = [(d["orig"], d["orig"] + 8) for d in ds]
    routes = []
    for r in args.route:
        name, dirs = r.split("=")
        a, b = dirs.split(":")
        routes.append((name, Path(a), Path(b)))
    calls, verdict = {}, {}
    import zipfile
    for name, a, b in routes:
        states = sorted(b.glob("state-*.p2s"), key=lambda f: int(f.stem[6:]))
        if not states:
            print(f"{name}: no states in {b}")
            continue
        with zipfile.ZipFile(states[-1]) as z:
            ee = z.read("eeMemory.bin")
        calls[name] = [struct.unpack_from("<I", ee, CNT + 4 * i)[0] for i in range(len(ds))]
        at_a, at_b = saved_at(a), saved_at(b)
        total, notes = 0, []
        # a stack freed before a later state keeps its dead frames: every stack any state of either run had
        seen = list(args.stack)
        for st in list(a.glob("state-*.p2s")) + states:
            with zipfile.ZipFile(st) as z:
                seen += stacks(z.read("eeMemory.bin"))
        for fb in states:
            f = int(fb.stem[6:])
            fa = a / fb.name
            if not fa.exists():
                notes.append(f"{f}: not in A")
                continue
            if at_a.get(f) != at_b.get(f):  # taken on other vsyncs of their holds: the game's counters moved on
                notes.append(f"{f}: not compared (states taken at vsync {at_a.get(f)} / {at_b.get(f)} of the hold)")
                continue
            d = state_words(fa, fb, ignore, seen, False)
            w = len(d)
            if w:
                notes.append(f"{f}: {w} words: " + " ".join(f"{p[:2]} {x:08x} {u[::-1].hex()}/{v[::-1].hex()}"
                                                           for p, x, u, v in d[:args.show]))
            total += w
        verdict[name] = total
        print(f"{name}: {sum(1 for c in calls[name] if c)} drafts called, {total} words differ" +
              ("".join(f"\n  {n}" for n in notes) if notes else ""))
    rows = ["# The overlays' near-miss drafts against the originals, both run by PCSX2 (tools/host/draftab.py report;",
            "# docs/native-overlays.md \"The drafts against the originals in PCSX2\"). calls: the draft's calls on each",
            "# route with the drafts in place (route: calls). status: same = every route that calls it gives the same",
            "# EE RAM, scratchpad, VU and GS memory as the run with the originals; differs = a route that calls it does",
            "# not (see the doc); not-run = no route calls it (then `static` in note when its code was read against the",
            "# original's).",
            "ovl\tfunc\twords\tcalls\tstatus\tnote"]
    for i, d in enumerate(ds):
        on = [(n, calls[n][i]) for n, _, _ in routes if n in calls and calls[n][i]]
        if not on:
            st = "not-run"
        elif all(verdict[n] == 0 for n, _ in on):
            st = "same"
        else:
            st = "differs:" + ",".join(n for n, _ in on if verdict[n])
        note = args.note.get(d["name"], "") if hasattr(args, "note") else ""
        rows.append("\t".join([d["ovl"], d["name"], str(d["words"]), " ".join(f"{n}:{c}" for n, c in on) or "-", st,
                                note]))
    if args.out:
        Path(args.out).write_text("\n".join(rows) + "\n")
        print(f"wrote {args.out}")


def _words(b):
    return struct.unpack(f"<{len(b) // 4}I", b[:len(b) // 4 * 4])


def _consts64(b):
    """64-bit constants above 32 bits built by lui / li / ori / dsll / dsll32 chains"""
    m, regs, out = (1 << 64) - 1, {}, set()
    for w in _words(b):
        op, rs, rt, rd, sa, fn, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31, (w >> 6) & 31, w & 63, w & 0xFFFF
        if op == 0x0F:
            regs[rt] = (imm << 16) & m
        elif op == 0x09 and rs == 0:
            regs[rt] = (imm - 0x10000 if imm & 0x8000 else imm) & m
        elif op == 0x0D and rs in regs:
            regs[rt] = regs[rs] | imm
        elif op == 0 and fn in (0x38, 0x3C) and rt in regs:
            regs[rd] = (regs[rt] << (sa + (32 if fn == 0x3C else 0))) & m
        else:
            if op == 0:
                regs.pop(rd, None)
            elif op in (0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x20, 0x21, 0x23, 0x24, 0x25, 0x37, 0x1A, 0x1B, 0x1E):
                regs.pop(rt, None)
            continue
        out |= {v for v in regs.values() if v >> 32}
    return out


def _stores(b):
    import collections
    names = {0x28: "sb", 0x29: "sh", 0x2B: "sw", 0x3F: "sd", 0x1F: "sq", 0x39: "swc1", 0x3E: "sqc2"}
    c = collections.Counter()
    for w in _words(b):
        if w >> 26 in names and (w >> 21) & 31 != 29:
            off = w & 0xFFFF
            c[f"{names[w >> 26]} {off - 0x10000 if off & 0x8000 else off}"] += 1
    return c


def _likely(b, base):
    """branch-likely sites whose annulled delay slot writes a register the fall-through path reads first"""
    ws, out = _words(b), []
    for i, w in enumerate(ws[:-1]):
        op, rt = w >> 26, (w >> 16) & 31
        if not (op in (0x14, 0x15, 0x16, 0x17) or (op == 1 and rt in (2, 3, 0x12, 0x13))):
            continue
        d = ws[i + 1]
        dst = (d >> 16) & 31 if d >> 26 in (0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x20, 0x21, 0x23, 0x24, 0x25, 0x37) \
            else (d >> 11) & 31 if d >> 26 == 0 and d else None
        if not dst:
            continue
        for k in range(i + 2, min(i + 14, len(ws))):
            x = ws[k]
            if (x >> 21) & 31 == dst or ((x >> 16) & 31 == dst and (x >> 26 == 0 or x >> 26 >= 0x28 or x >> 26 in (4, 5, 0x14, 0x15))):
                out.append((base + 4 * i, d, d >> 26 == 0x0F and 0x20 <= x >> 26 <= 0x3F and (x >> 21) & 31 == dst))
                break
            if (x >> 26 in (0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x20, 0x21, 0x23, 0x24, 0x25, 0x37) and (x >> 16) & 31 == dst) \
                    or (x >> 26 == 0 and x and (x >> 11) & 31 == dst):
                break
    return out


def scan(args):
    """The static scans of docs/native-overlays.md, original against compiled draft, for every draft of the JSONs:
    `lui` values in 0x00F0-0x01FF (overlay and 0x01xxxxxx data) the draft forms and the original does not; 64-bit
    constants one builds and the other not; branch-likely sites whose annulled delay slot is a `lui` the fall-through
    path then uses as a base (the func_00f46cb8 mistake); and with --stores, drafts whose stores differ in shape
    (opcode and offset; mostly address forms, a list to read from)."""
    root = Path(args.overlays)
    for d in load(args.json):
        ob = (root / f"{d['ovl']}.x").read_bytes()[d["orig"] - OVL_LO:d["orig"] - OVL_LO + d["orig_size"]]
        db = bytes.fromhex(d["hex"])
        lu = lambda b: {w & 0xFFFF for w in _words(b) if w >> 26 == 0x0F and 0xF0 <= (w & 0xFFFF) <= 0x1FF}
        notes = []
        if lu(db) - lu(ob):
            notes.append("lui only in the draft: " + " ".join(f"{x:#x}" for x in sorted(lu(db) - lu(ob))))
        ca, cb = _consts64(ob), _consts64(db)
        if cb - ca:
            notes.append("64-bit constants only in the draft: " + " ".join(f"{x:#x}" for x in sorted(cb - ca)[:4]))
        lk = [x for x in _likely(ob, d["orig"]) if x[2]]
        if lk:
            notes.append("annulled lui then a base: " + " ".join(f"{a:#010x}" for a, _, _ in lk))
        if args.stores:
            sa, sb = _stores(ob), _stores(db)
            if sa != sb:
                notes.append(f"stores only in the original {dict(sa - sb)}, only in the draft {dict(sb - sa)}")
        for n in notes:
            print(f"{d['ovl']}\t{d['name']}\t{n}")


def main():
    import argparse
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("--base", default="0x00080000")
    b.add_argument("--out", required=True)
    b.add_argument("--only", help="these drafts only (comma list)")
    b.add_argument("--into", help="with --only: rebuild them in place in this JSON (written to --out)")
    q = sub.add_parser("pnach")
    q.add_argument("json", nargs="+")
    q.add_argument("--overlays", default=str(ROOT / "decomp" / "out" / "overlays"))
    q.add_argument("--identity", action="store_true", help="the originals' own code in the drafts' place (a control)")
    q.add_argument("--only", help="patch only these drafts' entries (comma list; or $DRAFTAB_ONLY / $DRAFTAB_SKIP);"
                   " the counts keep every draft's index")
    c = sub.add_parser("counts")
    c.add_argument("json", nargs="+")
    c.add_argument("--sock")
    c.add_argument("--state", help="read the table from this savestate instead of a running PCSX2")
    c.add_argument("--all", action="store_true")
    m = sub.add_parser("cmp")
    m.add_argument("a")
    m.add_argument("b")
    m.add_argument("--max", type=int, default=40)
    m.add_argument("--json", nargs="*", help="draft cheats whose entry words to leave out")
    m.add_argument("--ignore", action="append", default=[], type=lambda s: tuple(int(x, 0) for x in s.split("-")))
    sc = sub.add_parser("scan")
    sc.add_argument("json", nargs="+")
    sc.add_argument("--overlays", default=str(ROOT / "decomp" / "out" / "overlays"))
    sc.add_argument("--stores", action="store_true")
    r = sub.add_parser("report")
    r.add_argument("json", nargs="+")
    r.add_argument("--route", action="append", default=[], help="NAME=A_DIR:B_DIR")
    r.add_argument("--out")
    r.add_argument("--notes", help="a TSV of func -> note (static reads) to carry into the list")
    r.add_argument("--show", type=int, default=6, help="differing words to print per state")
    r.add_argument("--stack", action="append", default=[], type=lambda s: tuple(int(x, 0) for x in s.split("-")),
                   help="LO-HI: another stack block (an sa_task's that no state of the run caught alive)")
    args = ap.parse_args()
    if getattr(args, "notes", None):
        args.note = dict(l.rstrip("\n").split("\t", 1) for l in open(args.notes) if l.strip() and not l.startswith("#"))
    dict(build=build, pnach=pnach, counts=counts, cmp=cmp, report=report, scan=scan)[args.cmd](args)


if __name__ == "__main__":
    main()
