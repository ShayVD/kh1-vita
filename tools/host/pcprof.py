#!/usr/bin/env python3
"""Stage 9: KH1_HOST_PCPROF's samples by function (host/null/pcprof.c).

    python3 -I tools/host/pcprof.py BINARY SAMPLES [--nm NM] [--from F --to T] [--top N] [--by-caller]

Each sample is the game thread's pc (and lr) at a millisecond of its CPU time.  Self time is the function the pc is
in; --by-caller also lists, for leaf helpers (libm, libvu0, the PlatVu0 / memcpy helpers), the function the lr is in,
so a matrix helper's time shows under the game function that calls it.  A function's share is its samples over all
the window's samples (spins and waits included).
"""
import argparse
import bisect
import collections
import subprocess
import sys

LEAF_PREFIXES = ("[shared", "sceVu0", "PlatVu0", "sinf", "cosf", "sqrtf", "atan2f", "acosf", "asinf", "memcpy", "memset",
                 "__aeabi_", "vu0_", "__ieee754", "__kernel_", "floorf", "fmodf")


def symbols(nm, binary):
    out = subprocess.run([nm, "-n", "--defined-only", binary], capture_output=True, text=True).stdout
    addrs, names = [], []
    for l in out.splitlines():
        f = l.split()
        if len(f) == 3 and f[1] in "tTwW":
            addrs.append(int(f[0], 16) & ~1)
            names.append(f[2])
    return addrs, names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("binary")
    ap.add_argument("samples")
    ap.add_argument("--nm", default="nm")
    ap.add_argument("--from", dest="lo", type=int, default=0)
    ap.add_argument("--to", dest="hi", type=int, default=1 << 31)
    ap.add_argument("--top", type=int, default=40)
    ap.add_argument("--by-caller", action="store_true")
    a = ap.parse_args()
    addrs, names = symbols(a.nm, a.binary)

    end = addrs[-1] if addrs else 0

    def where(pc):
        if pc > end + 0x100000:
            return "[shared libc / libm]"
        i = bisect.bisect_right(addrs, pc & ~1) - 1
        return names[i] if i >= 0 else "?"

    self_n = collections.Counter()
    caller_n = collections.Counter()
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
        pc, lr = int(f[0], 16), int(f[1], 16)
        n = where(pc)
        self_n[n] += 1
        if a.by_caller and n.startswith(LEAF_PREFIXES) and lr:
            caller_n["%s <- %s" % (n, where(lr))] += 1
    if not total:
        sys.exit("no samples in frames %d-%d" % (a.lo, a.hi))
    print("%d samples (ms of the game thread's CPU under qemu), frames %d-%d (%d frames)" %
          (total, min(frames), max(frames), len(frames)))
    print("%7s %6s  %s" % ("samples", "%", "function (self)"))
    for n, c in self_n.most_common(a.top):
        print("%7d %6.2f  %s" % (c, 100.0 * c / total, n))
    if a.by_caller:
        print("\nleaf helpers by caller:")
        for n, c in caller_n.most_common(a.top):
            print("%7d %6.2f  %s" % (c, 100.0 * c / total, n))


if __name__ == "__main__":
    main()
