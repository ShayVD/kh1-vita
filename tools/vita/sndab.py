#!/usr/bin/env python3
"""The sound line's A/B from one Vita log (docs/native-plan.md "Stage 8 on the Vita"): with config.txt sndneonab=1
and / or iopcbab=1 the windows alternate the switch, and this averages each stretch's windows by form.
  python3 tools/vita/sndab.py kh1.log [F0,F1,F2...] [--cb]
F0,F1,... split the run by frame into stretches; --cb groups by iopcb=, --mem by iopmem= (2026-11-11), --neon by each
sndneon= mask (default: sndneon= off or on). Columns: the tick
thread's and the mixer's ms per window, short buffers, the game's frames and the pictures shown per window, voices,
IOP instructions (M) and of them interpreted, the tick thread's ms waiting for the lock and in the queued sends.
--all groups by the three switches together (sndneon, iopcb, iopmem). --threads adds the threads: line's ms per window
(printed at the end of the same watchdog pass as the sound line): the game, GS worker and GPU threads, and the three sound threads
(ticks + mix + out) as the scheduler saw them (2026-11-12, stage 8 on the Vita)."""
import re, sys
rows = []
frame = prev_frame = None
for line in open(sys.argv[1], errors='replace'):
    if line.startswith('kh1-vita: threads:'):
        if rows and not rows[-1]['thr']:  # the end of the same watchdog pass as the last sound line
            rows[-1]['thr'] = {n.strip(): int(ms) for n, ms in re.findall(r'(?:^kh1-vita: threads:|,) ([a-z0-9 ]+?) (\d+) ms \(', line)}
        continue
    m = re.match(r'kh1-vita: watchdog (\d+) ms: frame (\d+).*? (\d+) shown', line)
    if m:
        prev_frame, frame = frame, int(m.group(2))
        prev_shown, shown = (shown if 'shown' in dir() else None), int(m.group(3)); continue
    m = re.match(r'kh1-vita: sound: (\d+) ms ticking, (\d+) ms mixing, (\d+) buffers played \((\d+) short\).*?(\d+) IOP instructions \((\d+) interpreted\), (\d+) voices on.*sndneon=(\d+)', line)
    if m and frame is not None:
        t, mx, b, s, ins, interp, v, nm = map(int, m.groups())
        m2 = re.search(r'ticking: (\d+) ms waiting for the lock, (\d+) ms in the queued sends \((\d+) IOP instructions\), iopcb=(\d+)', line)
        lk, dr, dins, cb = map(int, m2.groups()) if m2 else (0, 0, 0, 1)
        m3 = re.search(r'iopmem=(\d+)', line)
        mem = int(m3.group(1)) if m3 else 0
        rows.append(dict(thr={}, lock=lk, drain=dr, dins=dins, cb=cb, mem=mem, f=frame, df=frame - (prev_frame or 0), ds=shown - (prev_shown or 0), tick=t, mix=mx, bufs=b, short=s, ins=ins, interp=interp, v=v, neon=nm))
args=[a for a in sys.argv[2:] if not a.startswith('-')]
edges = [int(x) for x in args[0].split(',')] if args else [0, 10**9]
T = '--threads' in sys.argv
TH = (('game', ('game',)), ('gsw', ('gs worker',)), ('gpu', ('gpu',)), ('sndthr', ('sound ticks', 'sound mix', 'sound out')))
print(f"{'frames':>14} {'form':>9} {'n':>3} {'tick ms':>8} {'mix ms':>8} {'short':>6} {'frames/2s':>9} {'pics/2s':>7} {'voices':>6} {'IOP M':>6} {'interp':>9} {'lock':>5} {'drain':>5}" + (''.join(f" {k:>6}" for k, _ in TH) if T else ''))
for x in rows: x['all'] = f"{x['neon']}/{x['cb']}/{x['mem']}"
key = 'cb' if '--cb' in sys.argv else 'mem' if '--mem' in sys.argv else 'all' if '--all' in sys.argv else 'neon'
exact = '--neon' in sys.argv or key == 'all'  # each mask its own row (sndneonb=: an A/B between two masks)
forms = sorted({x[key] for x in rows}) if exact else (0, 1)
for a, b in zip(edges, edges[1:]):
    for nz in forms:
        r = [x for x in rows if a <= x['f'] < b and (x[key] == nz if exact else (x[key] != 0) == bool(nz)) and x['df'] > 0]
        if not r: continue
        avg = lambda k: sum(x[k] for x in r) / len(r)
        name = str(nz) if exact else ('on' if nz else 'off')
        tavg = lambda ns: sum(sum(x['thr'].get(n, 0) for n in ns) for x in r) / len(r)
        print(f"{a:>6}-{b:<7} {name:>9} {len(r):>3} {avg('tick'):8.0f} {avg('mix'):8.0f} {sum(x['short'] for x in r):6d} {avg('df'):9.1f} {avg('ds'):7.1f} {avg('v'):6.1f} {avg('ins')/1e6:6.2f} {avg('interp'):9.0f} {avg('lock'):5.0f} {avg('drain'):5.0f}" + (''.join(f" {tavg(ns):6.0f}" for _, ns in TH) if T else ''))
if '-v' in sys.argv:
    for x in rows: print(x)
