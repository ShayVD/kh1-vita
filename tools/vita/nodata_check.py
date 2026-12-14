#!/usr/bin/env python3
"""Check that the Vita ELF holds no bytes of the disc (docs/disc-support.md).

    python3 -I tools/vita/nodata_check.py out/vita/kh1.elf SLPS_251.98 [--also LIBSSL.IRX out/overlays/*.x]
                                          [--nm arm-vita-eabi-nm] [--pieces-only]

Every 64-byte window of each disc file, at each 4-byte step, that is not trivial (at least 12 distinct byte values),
is looked for in the Vita ELF's allocated sections.  For SLPS_251.98 that is the whole file, for --also files too.
A hit fails the check unless ALLOWED names it:
  * newlib's own math and printf tables (the game links the same libraries: their tables are not the game's), and the
    MPEG-2 standard's scan orders (scan_zigzag, scan_alternate: the movie decoder's, also in dkmovie.x);
  * jt_*: out/gen/vu0r_tr.c's jump tables, code addresses of the decomp's public asm;
  * a hit inside no symbol in .rodata: string literals compiled from the decomp's C (assert texts, error messages).
--pieces-only fails only on hits inside a data piece or a defs_host.c block (0.3.8's check, phase 1)."""
from __future__ import annotations

import argparse
import bisect
import re
import struct
import subprocess
import sys
from collections import Counter
from pathlib import Path

WIN = 64
ALLOWED = re.compile(r"^(two_over_pi|npio2_hw|__mprec_\w+|__tens|__tinytens|__bigtens|scan_zigzag|scan_alternate|jt_\w+)$")


def sections(raw: bytes):
    """[(vaddr, file offset, size, name)] of the allocated PROGBITS sections of an ELF32"""
    shoff, = struct.unpack_from("<I", raw, 32)
    shsz, shn, shstr = struct.unpack_from("<3H", raw, 46)
    sh = [struct.unpack_from("<10I", raw, shoff + i * shsz) for i in range(shn)]
    so = sh[shstr][4]
    out = []
    for s in sh:
        name = raw[so + s[0]: raw.index(b"\0", so + s[0])].decode()
        if s[1] == 1 and s[2] & 2 and s[5]:
            out.append((s[3], s[4], s[5], name))
    return out


def windows(data: bytes, into: dict, tag: str) -> None:
    for i in range(0, len(data) - WIN + 1, 4):
        w = data[i:i + WIN]
        if w not in into and len(set(w)) >= 12:
            into[w] = tag


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("vita_elf", type=Path)
    ap.add_argument("ps2_elf", type=Path)
    ap.add_argument("--also", type=Path, nargs="*", default=[], help="other disc files (LIBSSL.IRX, overlays)")
    ap.add_argument("--nm", default="arm-vita-eabi-nm")
    ap.add_argument("--pieces-only", action="store_true")
    a = ap.parse_args()
    wins: dict = {}
    windows(a.ps2_elf.read_bytes(), wins, a.ps2_elf.name)
    for f in a.also:
        if f.is_file():
            windows(f.read_bytes(), wins, f.name)
    vita = a.vita_elf.read_bytes()
    syms = []
    for ln in subprocess.run([a.nm, "-S", "--defined-only", str(a.vita_elf)], capture_output=True, text=True,
                             check=True).stdout.splitlines():
        f = ln.split()
        if len(f) == 4 and f[2] in "dDrRbBtT":
            syms.append((int(f[0], 16), int(f[1], 16), f[3]))
    syms.sort()
    starts = [s[0] for s in syms]
    hits = Counter()
    for vaddr, foff, size, sname in sections(vita):
        body = vita[foff:foff + size]
        i = 0
        while i <= len(body) - WIN:
            tag = wins.get(body[i:i + WIN])
            if tag:
                at = vaddr + i
                k = bisect.bisect_right(starts, at) - 1
                sym = syms[k][2] if k >= 0 and at < syms[k][0] + max(syms[k][1], 1) else "?" + sname
                hits[(sym, tag)] += 1
                i += WIN
            else:
                i += 4
    bad = 0
    for (sym, tag), n in sorted(hits.items(), key=lambda t: -t[1]):
        piece = sym.startswith(("D_", "kh1_hostblk_"))
        allowed = ALLOWED.match(sym) or sym == "?.rodata"
        fail = piece or (not a.pieces_only and not allowed)
        bad += fail
        print(f"nodata: {'FAIL' if fail else 'allowed' if allowed else 'note'}: {n} windows of {tag} in {sym}")
    if bad:
        print(f"nodata: FAIL: {bad} symbols carry the disc's bytes")
        return 1
    print(f"nodata: PASS: {len(wins)} windows of {1 + len(a.also)} disc files checked; "
          f"{'no piece or defs block holds them' if a.pieces_only else 'only allowed tables hold them'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
