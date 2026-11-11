#!/usr/bin/env python3
"""Compare a host memory dump with a PCSX2 one of the same PS2 range (wm-native, 2026-11-11).

    python3 -I tools/host/memcmp.py HOSTDUMP PCSX2DUMP ADDR out/host/kh1-host [--ovl wm] [--ignore A-B ...] [--all]

HOSTDUMP is KH1_HOST_DUMP's file (host/null/main.c), PCSX2DUMP tools/host/pcsx2pad.py's, both LEN bytes from
PS2 address ADDR. A host word is a pointer the PS2 cannot hold: before two words count as different, the host's
is mapped back to the PS2 address it stands for, with the host binary's symbols (nm):
  - inside kh1_memmap (host/port/memmap.c): ADDR = 0x6A0000 + the offset;
  - inside a native data symbol D_XXXXXXXX: XXXXXXXX + the offset;
  - a native function func_XXXXXXXX or OVL_XXXXXXXX (an overlay's, tools/host/ovlnative.py): 0xXXXXXXXX.
The rest is printed as runs of differing words, each named by the overlay data symbol at or before it (the D_
names ovl/OVL's C uses), with both sides' first words. A run is behaviour (a draft, a timing difference: the two
dumps are taken at the same script frame, give or take a vblank) or a pointer the maps above do not cover.
"""
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def symbols(binary):
    """(sorted [(addr, size, name)] of data / functions, memmap (addr, size))"""
    out = subprocess.run(["nm", "-S", "--defined-only", binary], capture_output=True, text=True).stdout
    syms, mm = [], None
    for ln in out.splitlines():
        c = ln.split()
        if len(c) == 4:
            a, n, t, name = int(c[0], 16), int(c[1], 16), c[2], c[3]
        elif len(c) == 3:
            a, n, t, name = int(c[0], 16), 0, c[1], c[2]
        else:
            continue
        if name == "kh1_memmap":
            mm = (a, n)
        syms.append((a, n, t, name))
    syms.sort()
    return syms, mm


def mapper(binary):
    syms, mm = symbols(binary)
    funcs = {}
    data = []
    for a, n, t, name in syms:
        m = re.match(r"^(?:func|[a-z_0-9]+?)_([0-9a-f]{8})$", name)
        if t in "tTwW" and m:
            funcs[a] = int(m.group(1), 16)
        m = re.match(r"^D_([0-9A-F]{8})$", name)
        if t in "dDbBrRsSgG" and m and n:
            data.append((a, n, int(m.group(1), 16)))
    data.sort()
    starts = [d[0] for d in data]
    import bisect

    def ps2(w):
        if mm and mm[0] <= w < mm[0] + mm[1]:
            return 0x6A0000 + w - mm[0]
        if w in funcs:
            return funcs[w]
        k = bisect.bisect_right(starts, w) - 1
        if k >= 0 and w < data[k][0] + data[k][1]:
            return data[k][2] + w - data[k][0]
        return None

    return ps2


def names(ovl):
    s = set()
    d = os.path.join(ROOT, "ovl", ovl)
    for dp, _ds, fs in os.walk(d):
        for f in fs:
            if f.endswith(".c"):
                s |= set(int(x, 16) for x in re.findall(r"\bD_(00F[0-9A-F]{5})\b", open(os.path.join(dp, f), errors="replace").read()))
    return sorted(s)


def main():
    a = sys.argv[1:]
    if len(a) < 4:
        sys.exit(__doc__)
    hd, pd, base, binary = open(a[0], "rb").read(), open(a[1], "rb").read(), int(a[2], 16), a[3]
    ovl, ignore, show_all = None, [], False
    i = 4
    while i < len(a):
        if a[i] == "--ovl":
            ovl = a[i + 1]
            i += 2
        elif a[i] == "--ignore":
            lo, hi = a[i + 1].split("-")
            ignore.append((int(lo, 16), int(hi, 16)))
            i += 2
        elif a[i] == "--all":
            show_all = True
            i += 1
        else:
            sys.exit("unknown option " + a[i])
    n = min(len(hd), len(pd)) // 4
    H = struct.unpack("<%dI" % n, hd[:4 * n])
    P = struct.unpack("<%dI" % n, pd[:4 * n])
    ps2 = mapper(binary)
    same = ptr = 0
    diff = []
    for k in range(n):
        addr = base + 4 * k
        if any(lo <= addr < hi for lo, hi in ignore):
            continue
        if H[k] == P[k]:
            same += 1
            continue
        m = ps2(H[k])
        if m is not None and m == P[k]:
            ptr += 1
            continue
        diff.append(k)
    print("%d words: %d the same, %d the same pointer, %d differ" % (n, same, ptr, len(diff)))
    syms = names(ovl) if ovl else []
    import bisect
    runs = []
    for k in diff:
        if runs and k - runs[-1][1] <= 2:
            runs[-1][1] = k
        else:
            runs.append([k, k])
    for lo, hi in runs if show_all else runs[:200]:
        addr = base + 4 * lo
        j = bisect.bisect_right(syms, addr) - 1
        name = ("D_%08X+0x%x" % (syms[j], addr - syms[j])) if j >= 0 else "?"
        print("%08x %3d words  %-22s host %08x pcsx2 %08x" % (addr, hi - lo + 1, name, H[lo], P[lo]))
    if not show_all and len(runs) > 200:
        print("... %d runs more (--all)" % (len(runs) - 200))


if __name__ == "__main__":
    main()
