#!/usr/bin/env python3
"""Audit disc images for what a fan patch may have moved or resized (docs/disc-support.md "Patched discs").

    python3 -I tools/host/discaudit.py DISC.iso [DISC2.iso ...]

Reads KINGDOM.IDX and every file of KINGDOM.IMG (decompressed as the game does, tools/shift/extract_kingdom.py) and
prints, per disc:
  * the area sets (.ard, found by their layout: s32 off[0x21], off[0] = 0x20, off[33] the size, offsets in order): every
    block that is not 16-byte aligned (the Olympus Coliseum crash, docs/ard-align.md; the port's PlatArdAlign covers
    the room tables and the fallback block only), named when their name is <2 letters><2 digits>.ard;
  * with two or more discs: the files whose size differs between them (by index hash), largest growth first: a file
    longer than a fixed buffer of the game is where a translation would overrun.
Nothing is written; only names, offsets and sizes are printed (no game bytes)."""
from __future__ import annotations

import string
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "shift"))
from extract_kingdom import Image, decompress, kh_hash, parse_idx  # noqa: E402


def ard_names():
    out = {}
    for a in string.ascii_lowercase:
        for b in string.ascii_lowercase:
            for n in range(100):
                name = f"{a}{b}{n:02d}.ard"
                out[kh_hash(name)] = name
    return out


def read_disc(path: Path):
    """{hash: (flags, size as stored, bytes decompressed or None, their length)}"""
    img = Image(path)
    try:
        files = img.root_files()
        idx_lba, idx_size = files["KINGDOM.IDX"]
        base = files["SYSTEM.CNF"][0]
        out = {}
        for h, flags, sector, size in parse_idx(img.read_bytes(idx_lba, idx_size)):
            if size > (32 << 20) and not flags & 1:  # movies and sound streams: their size only, not read
                out[h] = (flags, size, None, size)
                continue
            try:
                raw = img.read_bytes(base + sector, size)
            except ValueError:
                continue
            data = decompress(raw) if flags & 1 else raw
            out[h] = (flags, size, data, len(data))
        return out
    finally:
        img.f.close()


def ard_blocks(b: bytes):
    """the block offsets off[0..33] of an area set (decomp/docs/structs.md "Area set": off[0] = 0x20, section n is
    [off[n], off[n+1]), off[33] its size), or None when b is not one"""
    if len(b) < 0x100:
        return None
    off = struct.unpack_from("<34i", b, 0)
    if off[0] != 0x20 or not 0 < off[33] <= len(b) or len(b) - off[33] >= 2048:
        return None
    prev = 0x88
    for o in off[1:]:
        if o < prev or o > off[33]:
            return None
        prev = o
    return off


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    names = ard_names()
    discs = []
    for p in sys.argv[1:]:
        print(f"== {p}")
        files = read_disc(Path(p))
        discs.append((p, files))
        ards = bad = 0
        for h, (_fl, _sz, b, _n) in sorted(files.items()):
            off = ard_blocks(b) if b else None
            if off is None:
                continue
            ards += 1
            mis = [(i, o) for i, o in enumerate(off[1:33], 1) if o % 16 and o < off[i + 1]]
            if mis:
                bad += 1
                print(f"  {names.get(h, f'hash 0x{h:08x}')}: {len(b)} bytes, blocks not 16-byte aligned: "
                      + ", ".join(f"off[{i}] = 0x{o:x} ({'room table of area %d' % (i - 7) if 7 <= i < 32 else 'fallback' if i == 32 else 'section %d' % i})"
                                  for i, o in mis))
        print(f"  {len(files)} files, {ards} area sets, {bad} with an unaligned block")
    if len(discs) > 1:
        (pa, a), (pb, b) = discs[0], discs[1]
        diff = sorted(((b[h][3] - a[h][3], h) for h in a.keys() & b.keys() if a[h][3] != b[h][3]), reverse=True)
        print(f"== sizes, {Path(pb).name} against {Path(pa).name}: {len(diff)} files differ; "
              f"{len(a.keys() - b.keys())} only in the first, {len(b.keys() - a.keys())} only in the second")
        for d, h in diff[:15]:
            print(f"  {names.get(h, f'0x{h:08x}')}: {a[h][3]} -> {b[h][3]} ({d:+d})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
