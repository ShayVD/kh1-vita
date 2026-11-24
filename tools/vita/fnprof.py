#!/usr/bin/env python3
"""Rank the game thread's functions from a Vita log's `kh1-fnprof:` lines (host/vita/fnprof.c, config fnprof=1 in a
KH1_FNPROF=1 build; docs/native-plan.md stage 9).

  tools/vita/fnprof.py RUN/kh1.log --elf build/work/vita/kh1.elf [--top 40] [--callers 4] [--units] [--sections]

--sections (2026-11-22): a log whose run wrote a section a room (`kh1-fnprof: section world W room R frames A-B`, then
its samples) is ranked section by section, then as a whole.

A sample is (where, site): `where` is the instrumented function just entered (then `site` is its call site) or the
address the last instrumented call returned to.  Time in callees that are not instrumented counts for `where`'s
function.  Shares are of the samples taken while the game thread was running.
"""
import argparse
import bisect
import collections
import os
import re
import subprocess

LINE = re.compile(r"kh1-fnprof: s ([0-9a-f]{8}) ([0-9a-f]{8}) (\d+)")
BASE = re.compile(r"kh1-fnprof: fnprof=1 .* base ([0-9a-f]{8})")


def symbols(elf, nm):
    out = subprocess.run([nm, "-n", "--defined-only", elf], capture_output=True, text=True, check=True).stdout
    addrs, names = [], []
    for l in out.splitlines():
        f = l.split()
        if len(f) == 3 and f[1] in "tTwW" and not f[2].startswith("$"):
            a = int(f[0], 16) & ~1
            if addrs and addrs[-1] == a:
                # prefer the game's own name over the override table's kh1c_ alias
                if names[-1].startswith("kh1c_"):
                    names[-1] = f[2]
                continue
            addrs.append(a)
            names.append(f[2])
    return addrs, names


def units(elf, addr2line, addrs):
    out = subprocess.run([addr2line, "-e", elf] + ["%x" % a for a in addrs], capture_output=True, text=True).stdout
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))) + "/"
    # paths under this checkout lose it; a build made in another checkout keeps from host/ / src/ / decomp/ on
    def rel(p):
        if p.startswith(root):
            return p[len(root):]
        m = re.search(r"/((?:host|src|decomp|third_party|nonmatchings)/.*)", p)
        return m[1] if m else p
    return [rel(os.path.normpath(l.split(":")[0])) for l in out.splitlines()]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("log")
    ap.add_argument("--elf", required=True)
    ap.add_argument("--nm", default="/usr/local/vitasdk/bin/arm-vita-eabi-nm")
    ap.add_argument("--top", type=int, default=40)
    ap.add_argument("--callers", type=int, default=3)
    ap.add_argument("--units", action="store_true", help="also sum by source file (addr2line)")
    ap.add_argument("--sections", action="store_true", help="rank each room's section (fnprof.c kh1_fnprof_frame)")
    a = ap.parse_args()
    addrs, names = symbols(a.elf, a.nm)

    text = open(a.log, errors="replace").read()
    # the Vita loads the module at another address each run: the init line's own address gives the slide
    base = BASE.search(text)
    if not base or "kh1_fnprof_init" not in names:
        raise SystemExit("fnprof: no `kh1-fnprof: fnprof=1` line in the log, or no kh1_fnprof_init in the ELF")
    slide = (int(base[1], 16) & ~1) - addrs[names.index("kh1_fnprof_init")]

    def name(x):
        i = bisect.bisect_right(addrs, (x & ~1) - slide) - 1
        return names[i] if i >= 0 else "?"

    def rank(title, body):
        sn, cl, tot = collections.Counter(), collections.defaultdict(collections.Counter), 0
        for fn, site, n in LINE.findall(body):
            fn, site, n = int(fn, 16), int(site, 16), int(n)
            f = name(fn) if fn else "(before the first call)"
            sn[f] += n
            tot += n
            if site:
                cl[f][name(site)] += n
        if not tot:
            return
        print("\n### %s: %d samples" % (title, tot))
        print("| function | samples | share | entered from |")
        print("| --- | --- | --- | --- |")
        for f, n in sn.most_common(a.top):
            c = ", ".join("%s %d" % (k, v) for k, v in cl[f].most_common(a.callers))
            print("| %s | %d | %.2f %% | %s |" % (f, n, 100.0 * n / tot, c))

    if a.sections:
        parts = re.split(r"(kh1-fnprof: section world -?\d+ room -?\d+ frames \d+-\d+)", text)
        for i in range(1, len(parts) - 1, 2):
            m = re.search(r"world (-?\d+) room (-?\d+) frames (\d+)-(\d+)", parts[i])
            rank("world %s room %s, frames %s-%s" % m.groups(), parts[i + 1])
        print("\n## the whole run")

    self_n, callers, total = collections.Counter(), collections.defaultdict(collections.Counter), 0
    first = {}
    for fn, site, n in LINE.findall(text):
        fn, site, n = int(fn, 16), int(site, 16), int(n)
        f = name(fn) if fn else "(before the first call)"
        self_n[f] += n
        first.setdefault(f, (fn & ~1) - slide)
        total += n
        if site:
            callers[f][name(site)] += n
    if not total:
        raise SystemExit("fnprof: no samples in the log")
    m = re.search(r"kh1-fnprof: end .*", text)
    print("%d samples; %s" % (total, m[0] if m else "no end line (the run did not stop cleanly)"))
    print("| function | samples | share | entered from (samples taken before its first instrumented call returned) |")
    print("| --- | --- | --- | --- |")
    for f, n in self_n.most_common(a.top):
        c = ", ".join("%s %d" % (k, v) for k, v in callers[f].most_common(a.callers))
        print("| %s | %d | %.2f %% | %s |" % (f, n, 100.0 * n / total, c))
    if a.units:
        fs = list(self_n)
        us = units(a.elf, a.nm.replace("-nm", "-addr2line"), [first[f] for f in fs])
        by = collections.Counter()
        for f, u in zip(fs, us):
            by[u] += self_n[f]
        print("\n| source file | samples | share |\n| --- | --- | --- |")
        for u, n in by.most_common(25):
            print("| %s | %d | %.2f %% |" % (u, n, 100.0 * n / total))


if __name__ == "__main__":
    main()
