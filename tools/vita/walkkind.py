#!/usr/bin/env python3
"""The game thread's split and the walk by kind, per stretch, from a Vita log's watchdog windows (docs/road-to-30.md
steps 4 and 9).

  tools/vita/walkkind.py RUN/kh1.log [--range NAME:FIRST-LAST ...] [--rooms] [--senders N] [--md]

A window is one `kh1-vita: watchdog N ms: frame F, ..., S shown` line and the lines after it, which describe the 2 s
that END at F (before 2026-12-26 this tool took the lines before it, the window earlier's: #438).  Its pictures
are S minus the window before's S; its frame is F.  A window is put in a stretch when its frame lies in the range
(`--range island:6560-7000`), or with `--rooms` in the room the log's last `room change` before it names; a window
with a room change inside it is left out of `--rooms`.  Windows with fewer than `--minpics` pictures (default 20) (a `shot=` stall,
a load) are left out.

Printed per stretch, means of a 2 s window and ms a picture: the `split:` line (DMA walks, the frame's commands,
present, vblank wait, waiting for the GS worker, the rest = the game's own code), the `threads:` line's game thread,
the `walk by kind` line (ms, VU1 ms in it, sends), the `walk senders` line's top senders, and, when the build ran with
`vu0rtime=1`, the builders' ms from the `vu0r=` line.
"""
import argparse
import collections
import re

WD = re.compile(r"kh1-vita: watchdog (\d+) ms: frame (\d+),.* (\d+) shown")
ROOM = re.compile(r"room change \d+ at frame (\d+): world (-?\d+) room (-?\d+)")
SPLIT = re.compile(r"kh1-vita: split: (\d+) ms in all, (\d+) in the DMA walks.*?, (\d+) the frame's commands, (\d+) present.*?, "
                   r"(\d+) the vblank wait, (\d+) waiting for the GS worker, (\d+) the rest")
THREADS = re.compile(r"kh1-vita: threads: game (\d+) ms.*?gs worker (\d+) ms.*?gpu (\d+) ms")
KIND = re.compile(r"kh1-vita: walk by kind \([^)]*\):(.*)")
KITEM = re.compile(r"\s*([A-Za-z0-9 ]+?) (\d+) / (\d+) / (\d+) / (\d+) / (\d+)$")
SEND = re.compile(r"kh1-vita: walk senders \([^)]*\):(.*)")
# ("the rest any": the census's shared last slot, #508)
SITEM = re.compile(r"\s*([0-9a-f]{8}|the rest) (VIF0|VIF1|GIF|any) (\d+) / (\d+) / (\d+) / (\d+) / (\d+)$")
VTIME = re.compile(r"vu0rtime: b3870 (\d+) ms, b8198 (\d+) ms, others (\d+) ms, of which (\d+) ms")
VCOUNT = re.compile(r"kh1-vita: vu0r=\S+ fast: (.*?), \d+ GIF sends")
GRID = re.compile(r"kh1-vita: natgridmemo=\d+: (\d+) P0 chains handed on")

SPLIT_COLS = ("all", "walks", "commands", "present", "vblank", "gs wait", "rest")


def windows(path):
    room, prev_shown, w, changed = None, None, None, False
    with open(path, errors="replace") as f:
        for line in f:
            m = ROOM.search(line)
            if m:  # (in the window the next watchdog line closes)
                room = (int(m[2]), int(m[3]))
                changed = True
                continue
            m = WD.search(line)
            if m:
                if w:
                    yield w
                shown = int(m[3])
                w = {"frame": int(m[2]), "room": room, "changed": changed,
                     "pics": None if prev_shown is None else shown - prev_shown, "lines": collections.defaultdict(list)}
                prev_shown, changed = shown, False
                continue
            if w is None:
                continue
            for key, rx in (("split", SPLIT), ("threads", THREADS), ("kind", KIND), ("send", SEND),
                            ("vtime", VTIME), ("vcount", VCOUNT), ("grid", GRID)):
                m = rx.search(line)
                if m:
                    w["lines"][key].append(m)
    if w:
        yield w


def parse(w):
    d = {"pics": w["pics"], "frame": w["frame"]}
    L = w["lines"]
    if L["split"]:
        d["split"] = [int(x) for x in L["split"][-1].groups()]
    if L["threads"]:
        d["threads"] = [int(x) for x in L["threads"][-1].groups()]
    if L["kind"]:
        kinds = {}
        for item in L["kind"][-1][1].split(";"):
            m = KITEM.match(item)
            if m:
                kinds[m[1]] = [int(x) for x in m.groups()[1:]]
        d["kind"] = kinds
    if L["send"]:
        sends = {}
        for item in L["send"][-1][1].split(";"):
            m = SITEM.match(item)
            if m:
                sends[m[1] + " " + m[2]] = [int(x) for x in m.groups()[2:]]
        d["send"] = sends
    if L["vtime"]:
        d["vtime"] = [int(x) for x in L["vtime"][-1].groups()]
    return d


def mean(xs):
    return sum(xs) / len(xs) if xs else 0.0


def report(name, ws, a):
    ws = [w for w in ws if w["pics"] is not None and w["pics"] >= a.minpics and "split" in w]
    if not ws:
        print("## %s: no windows" % name)
        return
    pics = mean([w["pics"] for w in ws])
    per = lambda v: v / pics if pics else 0.0
    md = a.md
    print("## %s: %d windows, frames %d-%d, %.1f pictures a window (%.1f /s)" %
          (name, len(ws), ws[0]["frame"], ws[-1]["frame"], pics, pics / 2))
    rows = []
    sp = [mean([w["split"][i] for w in ws]) for i in range(7)]
    for c, v in zip(SPLIT_COLS, sp):
        rows.append(("split: " + c, v, per(v), ""))
    th = [w["threads"] for w in ws if "threads" in w]
    if th:
        for i, c in enumerate(("game thread", "gs worker", "gpu thread")):
            v = mean([t[i] for t in th])
            rows.append(("threads: " + c, v, per(v), ""))
    kinds = collections.OrderedDict()
    for w in ws:
        for k in w.get("kind", {}):
            kinds.setdefault(k, None)
    for k in kinds:
        vals = [w["kind"].get(k, [0] * 5) for w in ws if "kind" in w]
        ms, vu1, sends = (mean([v[i] for v in vals]) for i in range(3))
        rows.append(("walk: " + k, ms, per(ms), "VU1 %.0f, %.0f sends" % (vu1, sends)))
    if any("vtime" in w for w in ws):
        vt = [w["vtime"] for w in ws if "vtime" in w]
        for i, c in enumerate(("b3870", "b8198", "other builders", "their GIF sends")):
            v = mean([t[i] for t in vt])
            rows.append(("vu0rtime: " + c, v, per(v), "(of the rest)" if i < 3 else "(in the builders')"))
    senders = collections.Counter()
    for w in ws:
        for k, v in w.get("send", {}).items():
            senders[k] += v[0]
    for k, tot in senders.most_common(a.senders):
        vals = [w["send"].get(k, [0] * 5) for w in ws if "send" in w]
        rows.append(("sender: " + k, tot / len(ws), per(tot / len(ws)),
                     "%.0f sends" % mean([v[2] for v in vals])))
    if md:
        print("\n| row | ms a window | ms a picture | |\n| --- | --- | --- | --- |")
        for r in rows:
            print("| %s | %.0f | %.1f | %s |" % r)
    else:
        for r in rows:
            print("  %-34s %7.0f ms  %5.1f ms/pic  %s" % r)
    print()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("log")
    ap.add_argument("--range", action="append", default=[], help="NAME:FIRST-LAST, frames of the window's end")
    ap.add_argument("--rooms", action="store_true", help="a stretch per world/room")
    ap.add_argument("--minpics", type=int, default=20)
    ap.add_argument("--senders", type=int, default=6)
    ap.add_argument("--md", action="store_true")
    a = ap.parse_args()
    ws = [dict(parse(w), room=w["room"], changed=w["changed"]) for w in windows(a.log)]
    for r in a.range:
        name, span = r.rsplit(":", 1)
        lo, hi = (int(x) for x in span.split("-"))
        report(name, [w for w in ws if lo <= w["frame"] <= hi], a)
    if a.rooms:
        rooms = collections.OrderedDict()
        for w in ws:
            if w["room"] is not None and not w["changed"]:
                rooms.setdefault(w["room"], []).append(w)
        for (wd, rm), group in rooms.items():
            report("world %d room %d" % (wd, rm), group, a)


if __name__ == "__main__":
    main()
