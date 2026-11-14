#!/usr/bin/env python3
"""Every renderer B model on your own disc image: its texture records and palettes, as the port's objtex path
(host/null/dmawalk.c ot_try, docs/native-plan.md "Object textures from the model's file") needs them.

  python3 -I tools/host/objtex_scan.py GAME.iso [-v]

Reads KINGDOM.IDX / KINGDOM.IMG the way decomp/tools/shift/extract_kingdom.py does (stdlib only, nothing written,
nothing sent anywhere), decodes every file, and walks each `MOBJ` chunk (decomp/docs/structs.md "Renderer B model"):

  MOBJ +0x08 / +0x0C  texture records (16 bytes each) / their bytes
       +0x10 / +0x14  the pictures, one after another: record j's W x H bytes (PSMT8, row by row)
       +0x18 / +0x1C  the CLUTs: 1,024 bytes (256 CT32 words in the upload's 16 x 16 order) a record
       +0x20          the part table: +0x0C the part count, then 16 bytes a part
  record +0x0 u16 the picture's qwords (W x H / 16), +0x2 / +0x3 TW / TH, +0x4 / +0x6 W / H; +0x8 / +0xC are 0 in the
         file: the load (func_00161a08) writes the picture's and the CLUT's addresses there
  part   +0x4 the texture record's index, +0x8 the index of the record whose CLUT it is drawn with

It prints what the objtex path's shape test asks of a record (W = 1 << TW, H = 1 << TH, both >= 16, qwords = W x H /
16) and how many parts are drawn with another record's CLUT (a palette variant).  -v lists each model.
"""
from __future__ import annotations

import argparse
import importlib.util
import struct
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def load_extract():
    p = ROOT / "decomp" / "tools" / "shift" / "extract_kingdom.py"
    spec = importlib.util.spec_from_file_location("extract_kingdom", p)
    mod = importlib.util.module_from_spec(spec)
    sys.modules["extract_kingdom"] = mod
    spec.loader.exec_module(mod)
    return mod


def mobjs(d: bytes):
    """(offset, records, parts) of each plausible MOBJ chunk in d."""
    i = d.find(b"MOBJ")
    while i >= 0:
        if i % 4 == 0 and i + 0x40 <= len(d):
            size, to, tn, po, pn, co, cn, pt = struct.unpack_from("<8I", d, i + 4)
            if (tn and tn % 16 == 0 and tn <= 0x1000 and to + tn <= size + 8 and po + pn <= size + 8 and
                    co + cn <= size + 8 and pt + 0x10 <= size + 8 and i + size + 8 <= len(d) + 16):
                recs = [struct.unpack_from("<HBBHHII", d, i + to + 16 * j) for j in range(tn >> 4)]
                npart = struct.unpack_from("<i", d, i + pt + 0xC)[0]
                parts = []
                if 0 <= npart <= 512 and i + pt + 0x10 + 16 * npart <= len(d):
                    parts = [struct.unpack_from("<BBBBIII", d, i + pt + 0x10 + 16 * j) for j in range(npart)]
                yield i, recs, parts, (pn, cn)
        i = d.find(b"MOBJ", i + 4)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iso")
    ap.add_argument("-v", action="store_true")
    a = ap.parse_args()
    ek = load_extract()
    img = ek.Image(Path(a.iso))
    files = img.root_files()
    base = files["SYSTEM.CNF"][0]
    entries = ek.parse_idx(img.read_bytes(*files["KINGDOM.IDX"]))
    big = max(e[3] for e in entries)
    nfiles = nmobj = nrec = nok = nparts = nvar = nbadsum = 0
    sizes: Counter = Counter()
    why: Counter = Counter()
    for h, fl, sec, size in entries:
        if size == big or size < 0x100:  # kingdom.img itself, and files too small for a model
            continue
        try:
            d = img.read_bytes(base + sec, size)
            if fl & 1:
                d = ek.decompress(d)
        except Exception:  # noqa: BLE001 (a file the decoder does not take is not a model)
            continue
        found = 0
        for off, recs, parts, (pn, cn) in mobjs(d):
            found += 1
            nmobj += 1
            total = 0
            for qwc, tw, th, w, hh, pix, clut in recs:
                nrec += 1
                sizes[(w, hh)] += 1
                total += qwc * 16
                bad = []
                if w != 1 << tw or hh != 1 << th:
                    bad.append("W x H is not 1 << TW by 1 << TH")
                if w < 16 or hh < 16:
                    bad.append("under 16 a side")
                if qwc * 16 != w * hh:
                    bad.append("qwords are not W x H / 16")
                if pix or clut:
                    bad.append("a pointer set in the file")
                for b in bad:
                    why[b] += 1
                nok += not bad
            if total != pn or cn != 1024 * len(recs):
                nbadsum += 1
            for _f, _id, _g, _x, ti, ci, _mesh in parts:
                nparts += 1
                nvar += ti != ci
            if a.v:
                print(f"0x{h:08x} MOBJ at {off:#x}: {len(recs)} textures "
                      f"{sorted(Counter((r[3], r[4]) for r in recs).items())}, {len(parts)} parts, "
                      f"{sum(p[4] != p[5] for p in parts)} with another record's CLUT")
        nfiles += found > 0
    print(f"{len(entries)} index entries, {nfiles} files with a MOBJ chunk, {nmobj} MOBJ chunks")
    print(f"{nrec} texture records, {nok} of the objtex shape; the others: {dict(why) or 'none'}")
    print("sizes: " + ", ".join(f"{w}x{h} {n}" for (w, h), n in sorted(sizes.items(), key=lambda kv: -kv[1])))
    print(f"{nmobj - nbadsum} of {nmobj} chunks: the pictures' bytes are the records' qwords summed and the CLUTs "
          f"1,024 bytes a record")
    print(f"{nparts} parts, {nvar} drawn with another record's CLUT")
    return 0


if __name__ == "__main__":
    sys.exit(main())
