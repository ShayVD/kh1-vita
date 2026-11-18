#!/usr/bin/env python3
"""Two PPMs (P6) pixel for pixel: how many differ, by how much, and the box they lie in.
   ppmcmp.py [--over N] A.ppm B.ppm
--over N also counts the pixels where some channel differs by more than N levels (di-decal-lift.md's "over 32").
Exit 0 when identical, 1 when they differ, 2 on a size mismatch. (From build/ff/ppmcmp.py of first-district-gpu.)"""
import sys


def load(p):
    d = open(p, "rb").read()
    f, i = [], 0
    while len(f) < 4:
        while d[i:i + 1] == b"#" or d[i:i + 1].isspace():  # comments and blanks between the header's fields
            if d[i:i + 1] == b"#":
                while d[i:i + 1] not in (b"\n", b""):
                    i += 1
            i += 1
        j = i
        while d[j:j + 1] not in (b" ", b"\n", b"\t", b"\r", b""):
            j += 1
        f.append(d[i:j])
        i = j + 1
    if f[0] != b"P6":
        sys.exit("%s: not a P6 PPM" % p)
    w, h = int(f[1]), int(f[2])
    return w, h, d[i:i + w * h * 3]


def main():
    a = sys.argv[1:]
    over = None
    if a and a[0] == "--over":
        over, a = int(a[1]), a[2:]
    if len(a) != 2:
        sys.exit(__doc__)
    aw, ah, pa = load(a[0])
    bw, bh, pb = load(a[1])
    if (aw, ah) != (bw, bh) or len(pa) != len(pb):
        print("sizes differ: %dx%d / %dx%d" % (aw, ah, bw, bh))
        return 2
    if pa == pb:
        print("%d x %d: identical" % (aw, ah))
        return 0
    n = no = mx = 0
    x0, y0, x1, y1 = aw, ah, -1, -1
    row = aw * 3
    for y in range(ah):
        ra, rb = pa[y * row:(y + 1) * row], pb[y * row:(y + 1) * row]
        if ra == rb:
            continue
        for x in range(aw):
            d = max(abs(ra[x * 3 + k] - rb[x * 3 + k]) for k in range(3))
            if d:
                n += 1
                mx = max(mx, d)
                if over is not None and d > over:
                    no += 1
                x0, x1, y0, y1 = min(x0, x), max(x1, x), min(y0, y), max(y1, y)
    extra = "" if over is None else ", %d over %d levels" % (no, over)
    print("%d x %d: %d pixels differ (largest step %d of 255%s), inside x %d-%d, y %d-%d" % (aw, ah, n, mx, extra, x0, x1, y0, y1))
    return 1


if __name__ == "__main__":
    sys.exit(main())
