#!/usr/bin/env python3
"""Sum a host run's VU1 program runs by room (2026-11-09, natp-rest; docs/native-plan.md "Stages 2 and 3").

  python3 -I tools/host/vu1census.py host.log [host.log ...] [--progs 5,6,7,8,16,17,19,20]

The log is a kh1-host run with KH1_HOST_CLOCK=1 KH1_HOST_VU1CENSUS=N (host/null/main.c vu1_census: every N frames,
"kh1-host: census FRAME: P0 n P2 n ..." with each program's runs since the last line).  A room is the last map file
loaded before the line (kh1-host's "PlatCdRead lsn L, S sectors, frame F" then "loaded NAME: ..." lines; NAME the
<world><room> map, ww00.bin style, or an .ard).  Prints, for each listed program, its runs by room and the frames
they span; the user's disc is never read, only the log."""
import argparse
import re
import sys
from collections import defaultdict

ROOM = re.compile(r"^(?:[a-z]+/)?([a-z]{2}\d{2})[^ :]*\.(?:bin|ard)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("logs", nargs="+")
    ap.add_argument("--progs", default="5,6,7,8,16,17,19,20")
    a = ap.parse_args()
    want = [int(x) for x in a.progs.split(",")]
    for path in a.logs:
        runs = defaultdict(lambda: defaultdict(int))  # prog -> room -> runs
        span = defaultdict(lambda: [None, None])        # (prog, room) -> first, last frame
        total = defaultdict(int)
        room, frame = "-", 0
        for line in open(path, errors="replace"):
            m = re.search(r"PlatCdRead lsn \d+, \d+ sectors, frame (\d+)", line)
            if m:
                frame = int(m.group(1))
                continue
            m = re.match(r"kh1-host: loaded (\S+?):", line)
            if m:
                r = ROOM.match(m.group(1))
                if r:
                    room = r.group(1)
                continue
            m = re.match(r"kh1-host: census (\d+): (.*)", line)
            if not m:
                continue
            f = int(m.group(1))
            w = m.group(2).split()
            for k in range(0, len(w) - 1, 2):
                p, n = int(w[k][1:]), int(w[k + 1])
                total[p] += n
                if p in want:
                    runs[p][room] += n
                    s = span[(p, room)]
                    s[0] = f if s[0] is None else s[0]
                    s[1] = f
        print("== %s" % path)
        print("   all programs: " + ", ".join("P%d %d" % (p, total[p]) for p in sorted(total)))
        for p in want:
            if not runs[p]:
                print("   P%d: none" % p)
                continue
            print("   P%d: %d runs: " % (p, sum(runs[p].values())) +
                  ", ".join("%s %d (frames %d-%d)" % (r, n, span[(p, r)][0], span[(p, r)][1])
                            for r, n in sorted(runs[p].items(), key=lambda x: -x[1])))


if __name__ == "__main__":
    sys.exit(main())
