#!/usr/bin/env python3
"""Stage 9 round 3: KH1_HOST_PCPROF's samples by function, a call's return-address samples counted as the callee's.

    python3 -I tools/host/pcprof_ra.py BINARY SAMPLES --objdump OBJDUMP --nm NM [--from F --to T] [--top N]
                                       [--exclude REGEX] [--units MAP]

qemu-arm (the kh1fast VM's aarch64 host) emulates each NEON / VFP instruction by a helper and delivers the profile's
signal at the end of a translation block, so the time of a callee that ends its block in NEON code lands on its
caller's return address (docs/native-plan.md, stage 9 round 2).  This counts a sample whose pc is the instruction
after a `bl` / `blx` with a known target as that target's (the "ra" column); the rest is self time as pcprof.py.
--exclude drops functions (by name regex) from the ranking's "scalar game code" view; --units MAP sums by object
(MAP: "function object" lines, nm of the game's objects) for per-unit compiler flags.
"""
import argparse
import bisect
import collections
import re
import subprocess
import sys

BL = re.compile(r"^\s*([0-9a-f]+):\s+(?:[0-9a-f]{4,8}\s+){1,2}\s*(bl|blx)\s+([0-9a-f]+)\s+<([^>+]+)")


def symbols(nm, binary):
    out = subprocess.run([nm, "-n", "--defined-only", binary], capture_output=True, text=True).stdout
    addrs, names = [], []
    for l in out.splitlines():
        f = l.split()
        if len(f) == 3 and f[1] in "tTwW":
            addrs.append(int(f[0], 16) & ~1)
            names.append(f[2])
    return addrs, names


def call_sites(objdump, binary):
    """return address -> callee name, for every direct bl / blx"""
    ra = {}
    p = subprocess.Popen([objdump, "-d", binary], stdout=subprocess.PIPE,
                         text=True)
    for l in p.stdout:
        m = BL.match(l)
        if not m:
            continue
        a = int(m.group(1), 16)
        # Thumb bl is 4 bytes, ARM bl 4 bytes: the return address is a + 4 either way
        ra[a + 4] = m.group(4)
    p.wait()
    return ra


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("binary")
    ap.add_argument("samples")
    ap.add_argument("--nm", default="nm")
    ap.add_argument("--objdump", default="objdump")
    ap.add_argument("--from", dest="lo", type=int, default=0)
    ap.add_argument("--to", dest="hi", type=int, default=1 << 31)
    ap.add_argument("--top", type=int, default=50)
    ap.add_argument("--exclude", default=None)
    ap.add_argument("--units", metavar="MAP", help="a 'function object' line per function (nm of the game's objects): "
                    "the samples summed by object, for per-unit compiler flags")
    a = ap.parse_args()
    addrs, names = symbols(a.nm, a.binary)
    ra = call_sites(a.objdump, a.binary)
    end = addrs[-1] if addrs else 0

    def where(pc):
        if pc > end + 0x100000:
            return "[shared libc / libm]"
        i = bisect.bisect_right(addrs, pc & ~1) - 1
        return names[i] if i >= 0 else "?"

    n_all = collections.Counter()
    n_self = collections.Counter()
    n_ra = collections.Counter()
    total = 0
    frames = set()
    for l in open(a.samples):
        if l.startswith("#"):
            continue
        f = l.split()
        fr = int(f[2]) if len(f) > 2 else 0
        if not a.lo <= fr < a.hi:
            continue
        frames.add(fr)
        total += 1
        pc = int(f[0], 16) & ~1
        callee = ra.get(pc)
        if callee:
            n_ra[callee] += 1
            n_all[callee] += 1
        else:
            n = where(pc)
            n_self[n] += 1
            n_all[n] += 1
    if not total:
        sys.exit("no samples in frames %d-%d" % (a.lo, a.hi))
    ex = re.compile(a.exclude) if a.exclude else None
    print("%d samples, frames %d-%d (%d frames); a return address's samples counted as its callee's" %
          (total, min(frames), max(frames), len(frames)))
    print("%7s %6s %7s %7s  %s" % ("samples", "%", "self", "ra", "function"))
    shown = 0
    for n, c in n_all.most_common():
        if ex and ex.search(n):
            continue
        print("%7d %6.2f %7d %7d  %s" % (c, 100.0 * c / total, n_self[n], n_ra[n], n))
        shown += 1
        if shown >= a.top:
            break
    if ex:
        exc = sum(c for n, c in n_all.items() if ex.search(n))
        print("excluded (%s): %d samples, %.2f %%" % (a.exclude, exc, 100.0 * exc / total))
    if a.units:
        unit = {}
        for l in open(a.units):
            f = l.split()
            if len(f) == 2:
                unit.setdefault(f[0], f[1])
        by = collections.Counter()
        for n, c in n_all.items():
            if ex and ex.search(n):
                continue
            by[unit.get(n.split(".")[0], "(not a game object)")] += c
        print("\nby object (the excluded functions left out):")
        for u, c in by.most_common(a.top):
            print("%7d %6.2f  %s" % (c, 100.0 * c / total, u))


if __name__ == "__main__":
    main()
