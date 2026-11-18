#!/usr/bin/env python3
"""#152 (docs/shader-prewarm.md): a Vita log's 2 s windows with the GPU thread's `programs` time.

  python3 -I tools/vita/progwin.py build/hw/RUN/kh1.log [--all]

One row a watchdog window: its frame, the room (the last "world W room R" seen), the pictures (natobj's count), the
`programs` ms of the gpu ops line, the slowest frame (the cpu line), the shaders vitaGL built that window (shaderlog=1:
the count and their ms), progwarm's programs built on a first draw and progasync's counts (#164: fragment shaders
compiled off the GPU thread, program lookups that waited for one).  Without --all only the windows with programs
over 10 ms or a frame over 100 ms are printed; the summary line has the maxima."""
import re
import sys


def windows(path):
    rows, cur, room = [], None, "-"
    for line in open(path, errors="replace"):
        m = re.search(r"world (\d+) room (\d+)", line)
        if m:
            room = f"{m.group(1)},{m.group(2)}"
        m = re.search(r"kh1-vita: watchdog \d+ ms: frame (\d+)", line)
        if m:
            cur = {"frame": int(m.group(1)), "room": room, "pic": 0, "prog": 0, "slow": 0.0, "sh": 0, "sh_ms": 0.0,
                   "made": 0, "async": 0, "wait": 0}
            rows.append(cur)
            continue
        if cur is None:
            continue
        m = re.search(r"natobj=\d+: (\d+) pictures this window", line)
        if m:
            cur["pic"] = int(m.group(1))
        m = re.search(r"gpu ops:.* programs (\d+) ms", line)
        if m:
            cur["prog"] = int(m.group(1))
        m = re.search(r"slowest frame ([\d.]+) ms", line)
        if m:
            cur["slow"] = float(m.group(1))
        m = re.search(r"shader ready type [0-9a-f]+ in (\d+) us", line)
        if m:  # (printed during the window that the next watchdog line closes: counted into the open row's successor)
            cur.setdefault("_sh", []).append(int(m.group(1)))
        m = re.search(r"progwarm=\d+: (\d+) programs built on their first draw", line)
        if m:
            cur["made"] = int(m.group(1))
        m = re.search(r"progasync=\d+: (\d+) fragment shaders compiled off the GPU thread .*?(\d+) program lookups waited",
                      line)
        if m:
            cur["async"], cur["wait"] = int(m.group(1)), int(m.group(2))
        m = re.search(r"progwarm=\d+: .*?(\d+) programs built before the first frame \((\d+) fragment shaders\) in (\d+) ms",
                      line)
        if m:
            print(f"start: {m.group(1)} programs ({m.group(2)} fragment shaders) built before the first frame in "
                  f"{m.group(3)} ms")
    # a window's stats lines come after its watchdog line; shader lines come before it (during the window)
    for i, r in enumerate(rows):
        sh = rows[i - 1].get("_sh", []) if i else []
        r["sh"], r["sh_ms"] = len(sh), sum(sh) / 1000.0
    return rows


def main():
    rows = windows(sys.argv[1])
    show_all = "--all" in sys.argv
    print("frame\troom\tpic\tprograms_ms\tslowest_ms\tshaders\tshader_ms\tmade_on_draw\tasync\twaits")
    for r in rows:
        if show_all or r["prog"] > 10 or r["slow"] > 100:
            print(f"{r['frame']}\t{r['room']}\t{r['pic']}\t{r['prog']}\t{r['slow']:.1f}\t{r['sh']}\t{r['sh_ms']:.1f}\t"
                  f"{r['made']}\t{r['async']}\t{r['wait']}")
    if rows:
        print(f"# {len(rows)} windows; programs max {max(r['prog'] for r in rows)} ms, over 30 ms in "
              f"{sum(r['prog'] > 30 for r in rows)}; slowest frame max {max(r['slow'] for r in rows):.1f} ms, over "
              f"100 ms in {sum(r['slow'] > 100 for r in rows)}; shaders built in windows {sum(r['sh'] for r in rows)}; compiled off the GPU thread "
              f"{sum(r['async'] for r in rows)}")


main()
