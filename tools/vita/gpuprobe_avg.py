#!/usr/bin/env python3
"""natra-8 (docs/native-renderer-a.md "Where the GPU's time goes"): summarise a kh1.log taken with config.txt's
gpuprobe=1 (and, better, gputime=1): for each class left out, the windows, mean pictures, mean frame-start wait and,
with gputime=1, the mean GPU time of the 3D target's scenes, each against the windows that left nothing out.

    python3 tools/vita/gpuprobe_avg.py kh1.log [first_line last_line]

The first window after a class change is a whole window of that class (the watchdog changes the class as it logs), but
take a stretch where the player stands still (the horizon, Deep Jungle 5:5): the classes are compared window to window.
"""
import re
import sys

NAMES = ["nothing", "map opaque", "map alpha test", "map blended", "other native", "GS path", "other targets",
         "native opaque with no discard",
         "map under a 1 x 1 scissor"]
GP = re.compile(r"gpuprobe=\d+: cut (\d+) \([^)]*\): (\d+) draws \((\d+) indices\) [a-z ]+; (\d+) pictures, (\d+) ms "
                r"waiting at the frame's start; census \(draws / K indices\):(.*)$")
GT = re.compile(r"gpu time: (\d+) ms busy;.*?3D target (\d+) ms")


def main():
    path = sys.argv[1]
    lo = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    hi = int(sys.argv[3]) if len(sys.argv) > 3 else 1 << 62
    rows = {}
    census = {}
    last = None
    with open(path, errors="replace") as f:
        for n, line in enumerate(f, 1):
            if n < lo or n > hi:
                continue
            m = GP.search(line)
            if m:
                cls, draws, idx, pics, wait = (int(m.group(i)) for i in range(1, 6))
                last = [cls, draws, idx, pics, wait, None, None]
                rows.setdefault(cls, []).append(last)
                for part in m.group(6).split(","):
                    p = part.strip().rsplit(" ", 3)
                    if len(p) == 4 and p[2] == "/":
                        c = census.setdefault(p[0], [0, 0, 0])
                        c[0] += int(p[1])
                        c[1] += int(p[3])
                        c[2] += 1
                continue
            m = GT.search(line)
            if m and last is not None and last[5] is None:
                last[5], last[6] = int(m.group(1)), int(m.group(2))

    def mean(v):
        v = [x for x in v if x is not None]
        return sum(v) / len(v) if v else None

    base = rows.get(0, [])
    b_pic, b_wait, b_3d = mean([r[3] for r in base]), mean([r[4] for r in base]), mean([r[6] for r in base])
    print("class                           windows  cut draws  pictures (d)    frame-start wait ms (d)   3D GPU ms (d)")
    for cls in sorted(rows):
        r = rows[cls]
        pic, wait, g3 = mean([x[3] for x in r]), mean([x[4] for x in r]), mean([x[6] for x in r])
        cut = mean([x[1] for x in r])

        def d(v, b):
            return "%7.1f (%+6.1f)" % (v, v - b) if v is not None and b is not None else ("%7.1f" % v if v is not None else "      -")
        print("%-31s %7d  %9.0f  %s  %s  %s" % (NAMES[cls] if cls < len(NAMES) else str(cls), len(r), cut or 0,
                                               d(pic, b_pic), d(wait, b_wait), d(g3, b_3d)))
    if census:
        print("\ncensus, mean a window (draws / K indices):")
        for k, (dr, ki, nw) in census.items():
            print("  %-16s %8.0f / %6.0f" % (k, dr / nw, ki / nw))


if __name__ == "__main__":
    main()
