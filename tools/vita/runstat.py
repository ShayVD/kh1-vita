#!/usr/bin/env python3
"""Stretch means from Vita logs (kh1.log), a row a run and a block a stretch.
   runstat.py ROUTE RUNDIR...       ROUTE: tt (tt_vita.txt with goto=3,0,0), di (distart=1), fight (tt2_vita.txt
                                    with goto=3,1,0), or LO-HI[,LO-HI...] for frame stretches of your own
A window counts when its frame and the one before lie in the stretch (the reading of "0.6.0 on the Vita"); the
windows a shot= picture stalls are left out (a window within 60 frames of a vgl-shot-F-*.ppm in RUNDIR).
Per window: pictures/s, the threads' run clocks, the GPU thread's wait at the frame's start, the GS worker's wait for
the GPU thread, the game's wait for the worker, the sound's tick and mix ms and short buffers, and gputime's lines when
they are there. (From build/ff/ffstat.py of first-district-gpu, with the sound added; docs/owed-vita-checks.md.)"""
import os
import re
import sys

ROUTES = {
    # tt_vita.txt + goto=3,0,0: the First District from frame ~2,840 (pr99-review-fixes.md's stretches, and the pad's
    # pause menu and busier view, which tt_vita.txt reaches at the same frames wherever it plays)
    "tt": [("First District 3,200-4,450", 3200, 4450), ("First District 4,450-5,700", 4450, 5700),
           ("pause menu", 5745, 6095), ("busier view", 6560, 6950)],
    "di": [("DI 4,500-5,000", 4500, 5000), ("DI 4,000-12,000", 4000, 12000), ("DI 6,000-12,000", 6000, 12000)],
    "fight": [("Second District fight 4,200-6,600", 4200, 6600)],
}
PAT = [
    ("gw", r"kh1-vita: gpu waits: (\d+) ms at the frame's start"),
    ("wkw", r"kh1-vita: recording: \d+ ms on the gpu thread; the GS worker waited (\d+) ms"),
    ("gmw", r"kh1-vita: gs worker: \d+ ms busy; the game waited (\d+) ms"),
    ("tg", r"kh1-vita: threads: game (\d+) ms"),
    ("tw", r"kh1-vita: threads: game \d+ ms .*?gs worker (\d+) ms"),
    ("tp", r"kh1-vita: threads: game \d+ ms .*?gpu (\d+) ms"),
    ("st", r"kh1-vita: sound: (\d+) ms ticking"),
    ("sm", r"kh1-vita: sound: \d+ ms ticking, (\d+) ms mixing"),
    ("sb", r"kh1-vita: sound: .*?(\d+) buffers played"),
    ("ss", r"kh1-vita: sound: .*?buffers played \((\d+) short\)"),
]
PAT = [(k, re.compile(p)) for k, p in PAT]
GT = re.compile(r"kh1-vita: gpu time: (.*)")


def parse(path):
    wins, cur = [], None
    for l in open(path, errors="replace"):
        m = re.match(r"kh1-vita: watchdog (\d+) ms: frame (\d+), .*? (\d+) shown;", l)
        if m:
            cur = dict(t=int(m[1]), f=int(m[2]), s=int(m[3]))
            wins.append(cur)
            continue
        if cur is None or not l.startswith("kh1-vita: "):
            continue
        for k, p in PAT:
            if k not in cur:
                m = p.match(l)
                if m:
                    cur[k] = int(m[1])
        m = GT.match(l)
        if m and "gt" not in cur:
            cur["gt"] = {a.strip(): int(b) for a, b in re.findall(r"([A-Za-z? ][A-Za-z0-9? ]*?) (\d+) ms \(\d+", m[1])}
    return wins


def shots(d):
    return [int(m[1]) for n in os.listdir(d) for m in [re.match(r"vgl-shot-(\d+)-\d+\.ppm$", n)] if m]


def main():
    a = sys.argv[1:]
    if len(a) < 2:
        sys.exit(__doc__)
    if a[0] in ROUTES:
        st = ROUTES[a[0]]
    else:
        st = [("frames %s" % r, int(r.split("-")[0]), int(r.split("-")[1])) for r in a[0].split(",")]
    runs = []
    for d in a[1:]:
        log = os.path.join(d, "kh1.log")
        if not os.path.exists(log):
            print("(%s: no kh1.log)" % d)
            continue
        runs.append((os.path.basename(d.rstrip("/")), parse(log), shots(d)))
    keys = [k for k, _ in PAT]
    for n, lo, hi in st:
        print("\n## %s, means a 2 s window" % n)
        print("| run | windows | pictures/s | run clocks game / worker / GPU thread | wait at frame start | worker waits for GPU thread | game waits for worker | sound tick / mix ms | buffers (short, summed) | gpu time |")
        print("| --- |" + " --- |" * 9)
        for name, w, sh in runs:
            ps, acc, cnt, gts, short = [], {}, {}, {}, 0
            for p, c in zip(w, w[1:]):
                if not (lo <= p["f"] and c["f"] <= hi and c["t"] > p["t"]):
                    continue
                if any(p["f"] - 60 <= f <= c["f"] + 60 for f in sh):
                    continue
                ps.append((c["s"] - p["s"]) * 2000.0 / (c["t"] - p["t"]))
                for k in keys:
                    if k in c:
                        acc[k] = acc.get(k, 0) + c[k]
                        cnt[k] = cnt.get(k, 0) + 1
                short += c.get("ss", 0)
                for k, ms in c.get("gt", {}).items():
                    g = gts.setdefault(k, [0, 0])
                    g[0] += ms
                    g[1] += 1
            if not ps:
                print("| %s | 0 | - |" % name)
                continue
            m = lambda k: ("%d" % round(acc[k] / cnt[k])) if k in acc else "-"
            gt = ", ".join("%s %d" % (k, round(v[0] / v[1])) for k, v in gts.items() if v[0]) or "-"
            print("| %s | %d | %.1f | %s / %s / %s | %s | %s | %s | %s / %s | %s (%d) | %s |" % (
                name, len(ps), sum(ps) / len(ps) / 2, m("tg"), m("tw"), m("tp"), m("gw"), m("wkw"), m("gmw"),
                m("st"), m("sm"), m("sb"), short, gt))


main()
