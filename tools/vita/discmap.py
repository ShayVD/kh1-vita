#!/usr/bin/env python3
"""The disc map (docs/disc-support.md): which of the port's data symbols take their bytes from the user's own disc ELF
at boot, and how a disc is recognised.  Built from the decomp's sources only (src/data/data_*.s, tools/vita/discs.tsv):
names, PS2 addresses, sizes and hashes, never a byte of the game.

    python3 -I tools/vita/discmap.py --out out/gen/discmap.c        # the table host/port/lang.c loads from
    python3 -I tools/vita/discmap.py --check DISC.iso|SLPS_251.98   # what that disc's ELF would give the port
    python3 -I tools/vita/discmap.py --check X --compare-pieces out/data/pieces   # and against cut pieces

Every `PIECE name, size, align` is one piece copied whole; a `PIECE_BEGIN` piece is copied whole except its `.word`
slots (pointers the port's linker already relocated), each checked against the PS2 address its `sym+addend` names.
The pieces keep the PS2 layout (the name is the address), so today the map from a disc's ELF to the port is the
identity once the layout and the code are recognised; a patch that moved data would add a per-disc offset table
here, keyed by its code hash."""
from __future__ import annotations

import argparse
import hashlib
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NUM = r"(0x[0-9a-fA-F]+|\d+)"
PIECE_RE = re.compile(r"^\s*PIECE\s+(D_([0-9A-F]{8}))\s*,\s*%s\s*,\s*(\d+)" % NUM)
BEGIN_RE = re.compile(r"^\s*PIECE_BEGIN\s+(D_([0-9A-F]{8}))\s*,\s*%s\s*,\s*(\d+)" % NUM)
BYTES_RE = re.compile(r"^\s*PIECE_BYTES\s+(D_[0-9A-F]{8})\s*,\s*%s\s*,\s*%s" % (NUM, NUM))
WORD_RE = re.compile(r"^\s*\.word\s+((?:D|func)_([0-9A-Fa-f]{8}))\s*(?:([+-])\s*%s)?\s*(?:/\*.*)?$" % NUM)
END_RE = re.compile(r"^\s*PIECE_END\s+(D_[0-9A-F]{8})\s*,\s*%s" % NUM)

# The main ELF's layout (decomp layout.tsv's header and data_relocs.tsv): code 0x00100000-0x00272c70, the data blob
# after it up to the end of the loaded file.  The code hash is of the file bytes of 0x00100000-0x00272c70.
CODE_START, CODE_END = 0x00100000, 0x00272C70


def parse_pieces(data_dir: Path):
    """[(name, vaddr, size, [(off, expected_ps2_value)])] in address order, from src/data/data_*.s"""
    pieces = []
    for src in sorted(data_dir.glob("data_*.s")):
        cur = None
        pos = 0
        for n, ln in enumerate(src.read_text().splitlines(), 1):
            m = PIECE_RE.match(ln)
            if m:
                pieces.append((m.group(1), int(m.group(2), 16), int(m.group(3), 0), []))
                continue
            m = BEGIN_RE.match(ln)
            if m:
                cur = (m.group(1), int(m.group(2), 16), int(m.group(3), 0), [])
                pos = 0
                continue
            if cur is None:
                continue
            m = BYTES_RE.match(ln)
            if m:
                off, length = int(m.group(2), 0), int(m.group(3), 0)
                if off != pos:
                    sys.exit(f"error: {src}:{n}: {cur[0]} bytes at +0x{off:x}, expected +0x{pos:x}")
                pos = off + length
                continue
            if re.match(r"^\s*\.word\b", ln):
                m = WORD_RE.match(ln)
                if not m:
                    sys.exit(f"error: {src}:{n}: a .word the map cannot read: {ln.strip()}")
                value = int(m.group(2), 16)
                if m.group(3):
                    add = int(m.group(4), 0)
                    value += add if m.group(3) == "+" else -add
                cur[3].append((pos, value & 0xFFFFFFFF))
                pos += 4
                continue
            m = END_RE.match(ln)
            if m:
                if m.group(1) != cur[0] or pos != cur[2]:
                    sys.exit(f"error: {src}:{n}: {cur[0]} ends at +0x{pos:x}, its size is 0x{cur[2]:x}")
                pieces.append(cur)
                cur = None
    pieces.sort(key=lambda p: p[1])
    for a, b in zip(pieces, pieces[1:]):
        if a[1] + a[2] > b[1]:
            sys.exit(f"error: {a[0]} (0x{a[2]:x} bytes) overlaps {b[0]}")
    return pieces


def parse_discs(path: Path):
    """tools/vita/discs.tsv: kind (elf | code), sha256, western (0 | 1), ui (en | pt | es), name"""
    rows = []
    for ln in path.read_text().splitlines():
        if not ln.strip() or ln.startswith("#") or ln.startswith("kind\t"):
            continue
        kind, sha, western, ui, name = ln.split("\t", 4)
        if (kind not in ("elf", "code") or not re.fullmatch(r"[0-9a-f]{64}", sha) or western not in ("0", "1")
                or ui not in ("en", "pt", "es") or '"' in name or "\\" in name):
            sys.exit(f"error: {path}: bad row {ln!r}")
        rows.append((kind, sha, int(western), ui, name))
    return rows


def elf_layout(raw: bytes):
    """(entry, [(type, offset, vaddr, filesz, memsz, flags)]) of a little-endian ELF32"""
    if raw[:4] != b"\x7fELF" or raw[4] != 1 or raw[5] != 1:
        sys.exit("error: not a little-endian ELF32")
    entry, phoff = struct.unpack_from("<II", raw, 24)
    phsz, phn = struct.unpack_from("<HH", raw, 42)
    ph = []
    for i in range(phn):
        t, off, va, _pa, fs, ms, fl, _al = struct.unpack_from("<8I", raw, phoff + i * phsz)
        ph.append((t, off, va, fs, ms, fl))
    return entry, ph


def load_segment(ph):
    loads = [p for p in ph if p[0] == 1]
    if len(loads) != 1:
        sys.exit(f"error: the ELF has {len(loads)} PT_LOAD segments, the KH1 layout has 1")
    return loads[0]


def read_elf(path: Path) -> bytes:
    """SLPS_251.98 itself, or read from a disc image (tools/shift/extract_kingdom.py's reader)"""
    raw = path.read_bytes() if path.stat().st_size < (64 << 20) else None
    if raw is not None:
        return raw
    sys.path.insert(0, str(ROOT / "tools" / "shift"))
    from extract_kingdom import Image
    image = Image(path)
    try:
        return image.read_bytes(*image.root_files()["SLPS_251.98"])
    finally:
        image.f.close()


def check(raw: bytes, pieces, discs, compare: Path | None) -> int:
    entry, ph = elf_layout(raw)
    _t, off, va, fs, ms, _fl = load_segment(ph)
    full = hashlib.sha256(raw).hexdigest()
    code = hashlib.sha256(raw[off + CODE_START - va: off + CODE_END - va]).hexdigest()
    print(f"elf sha256 {full}\ncode sha256 {code}\nlayout: entry 0x{entry:x}, load 0x{va:x} file 0x{off:x}+0x{fs:x}, "
          f"memory 0x{ms:x}")
    known = [d for d in discs if (d[0] == "elf" and d[1] == full) or (d[0] == "code" and d[1] == code)]
    print("recognised: " + ("; ".join(f"{d[4]} ({d[0]}, western={d[2]}, ui={d[3]})" for d in known) if known else "NO"))
    starts = [p[1] for p in pieces]
    import bisect
    bad = outside = moved = differ = 0
    total = 0
    for name, addr, size, slots in pieces:
        if addr < va or addr + size > va + fs:
            outside += 1
            continue
        body = raw[off + addr - va: off + addr - va + size]
        total += size
        for so, want in slots:
            have = struct.unpack_from("<I", body, so)[0]
            if have != want:
                k = bisect.bisect_right(starts, have) - 1
                if k >= 0 and have < pieces[k][1] + pieces[k][2]:
                    moved += 1
                else:
                    bad += 1
                    if bad <= 10:
                        print(f"  slot {name}+0x{so:x}: 0x{have:08x}, expected 0x{want:08x} (no piece holds it)")
        if compare:
            f = compare / f"{name}.bin"
            if f.exists():
                cut = f.read_bytes()
                if cut != body:
                    differ += 1
                    if differ <= 10:
                        print(f"  {name}: differs from {f}")
    nslots = sum(len(p[3]) for p in pieces)
    print(f"pieces: {len(pieces)} ({total} bytes), {outside} outside the file; slots: {nslots}, "
          f"{moved} retargeted into a piece, {bad} unresolved" + (f"; {differ} differ from the cut pieces" if compare else ""))
    return 1 if outside or bad or differ or not known else 0


def c_hex(sha: str) -> str:
    return "{" + ", ".join("0x" + sha[i:i + 2] for i in range(0, 64, 2)) + "}"


def emit(pieces, discs, out: Path) -> None:
    lines = ["/* Generated by tools/vita/discmap.py from src/data/data_*.s and tools/vita/discs.tsv: names, PS2 addresses,",
             " * sizes and hashes only (no game bytes).  host/port/lang.c copies each piece from the disc's ELF at boot. */",
             '#include "common.h"', '#include "platform/discmap.h"', ""]
    for name, *_ in pieces:
        lines.append(f"extern u8 {name}[];")
    lines += ["", "const KH1DiscSlot kh1_disc_slots[] = {"]
    first = []
    n = 0
    for name, addr, size, slots in pieces:
        first.append(n)
        for so, want in slots:
            lines.append(f"    {{0x{so:x}, 0x{want:08x}u}},")
            n += 1
    lines += ["    {0, 0}", "};", "const KH1DiscPiece kh1_disc_pieces[] = {"]
    for (name, addr, size, slots), f in zip(pieces, first):
        lines.append(f"    {{{name}, 0x{addr:08x}u, 0x{size:x}u, {f}u, {len(slots)}u}},")
    lines += ["};", f"const u32 kh1_disc_piece_count = {len(pieces)};", "",
              "const KH1DiscKnown kh1_disc_known[] = {"]
    for kind, sha, western, ui, name in discs:
        lines.append(f'    {{{1 if kind == "code" else 0}, {western}, {("en", "pt", "es").index(ui)}, {c_hex(sha)}, "{name}"}},')
    lines += ["};", f"const u32 kh1_disc_known_count = {len(discs)};",
              f"const u32 kh1_disc_code_start = 0x{CODE_START:08x}u, kh1_disc_code_end = 0x{CODE_END:08x}u;", ""]
    text = "\n".join(lines)
    if not out.exists() or out.read_text() != text:
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(text)
    print(f"discmap: {len(pieces)} pieces ({sum(p[2] for p in pieces)} bytes), {n} slots, {len(discs)} known discs -> {out}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", type=Path, default=ROOT / "src" / "data")
    ap.add_argument("--discs", type=Path, default=ROOT / "tools" / "vita" / "discs.tsv")
    ap.add_argument("--out", type=Path)
    ap.add_argument("--check", type=Path, nargs="*", default=[], help="a disc image or SLPS_251.98 to check")
    ap.add_argument("--compare-pieces", type=Path, help="with --check: a folder of cut pieces (out/data/pieces)")
    a = ap.parse_args()
    pieces = parse_pieces(a.data)
    discs = parse_discs(a.discs)
    rc = 0
    if a.out:
        emit(pieces, discs, a.out)
    for path in a.check:
        print(f"== {path}")
        rc |= check(read_elf(path), pieces, discs, a.compare_pieces)
    if not a.out and not a.check:
        ap.error("give --out and/or --check")
    return rc


if __name__ == "__main__":
    sys.exit(main())
