#!/usr/bin/env python3
"""Read a Vita log made with config.txt's waitprof=1 (and wptl=F1,F2,...): docs/native-plan.md "Traverse Town's waits".

  tools/vita/waitprof.py kh1.log [--frames LO-HI] [--elf out/vita/kh1.elf --offset 0x74000] [--timeline] [--pictures N]

Prints, averaged over the watchdog's 2 s windows whose frames lie in LO-HI:
  - pictures/s and game frames/s;
  - for the game thread, the GS worker and the GPU thread: the run clock (the `threads:` line), the time asleep by
    what was waited on (the `waitprof` lines) and the rest of the window (preempted, or a wait nobody names), so
    each thread's row sums to the window;
  - the callers of the queue waits (named with --elf, by arm-vita-eabi-addr2line).
With --timeline, each `wptl` capture as one row a picture: when the game put its frame op, when the GS worker ran
it, when the GPU thread submitted and presented it, and what each thread did over the picture's period.
"""
import argparse
import re
import subprocess
import sys

THREADS = ['game', 'gs worker', 'gpu']
KINDS = {0: 'gsq', 1: 'recq', 2: 'gpujob', 3: 'pool', 4: 'count', 5: 'idle', 6: 'vblank', 7: 'gpu-start', 8: 'gpu-upload',
         9: 'gpu-clut', 10: 'gpu-blit', 11: 'vgl-lock', 12: 'swap', 32: 'VBL', 33: 'FPUT', 34: 'WFRAME', 35: 'SUBMIT',
         36: 'PRESENT'}


def parse(path):
    wins, cur, caps, cap = [], None, [], None
    for line in open(path, errors='replace'):
        m = re.match(r'kh1-vita: watchdog (\d+) ms: frame (\d+), .* (\d+) shown;', line)
        if m:
            cur = {'t': int(m[1]), 'frame': int(m[2]), 'shown': int(m[3]), 'wp': {}, 'sites': {}, 'cpu': {}}
            wins.append(cur)
            continue
        if line.startswith('kh1-vita: wptl '):
            f = line.split()
            if f[2] == 'begin':
                cap = []
                caps.append(cap)
            elif f[2] != 'end' and cap is not None and len(f) >= 7:
                t = int(f[2])  # (a wait that began before the capture reads as just under 2^32)
                cap.append((t - (1 << 32) if t >> 31 else t, int(f[3]), int(f[4]), int(f[5]), int(f[6], 16)))
            continue
        if cur is None:
            continue
        m = re.match(r'kh1-vita: threads: (.*)', line)
        if m:
            for n, ms in re.findall(r'(?:^|, )([a-z0-9 ]+?) (\d+) ms \(core', m[1]):
                cur['cpu'][n] = int(ms)
            continue
        m = re.match(r'kh1-vita: waitprof callers of the (.*?)\'s waits[^:]*:(.*)', line)
        if m:
            cur['sites'][m[1]] = [(a, int(ms), int(n)) for a, ms, n in re.findall(r' ([0-9a-f]{8}) (\d+) ms \((\d+)\);', m[2])]
            continue
        m = re.match(r'kh1-vita: waitprof ([a-z ]+):(.*)', line)
        if m:
            cur['wp'][m[1]] = {r.strip(): (int(ms), int(a), int(n))
                               for r, ms, a, n in re.findall(r' ([^;]+?) (\d+) ms \((\d+) asleep, (\d+)\);', m[2])}
    return wins, caps


OFFSET = 0


def symbol(elf, addr):
    if not elf:
        return ''
    try:
        out = subprocess.run(['arm-vita-eabi-addr2line', '-f', '-e', elf, hex((int(addr, 16) & ~1) - OFFSET)], capture_output=True,
                             text=True).stdout.split('\n')
        return ' %s (%s)' % (out[0], out[1].split('/')[-1])
    except OSError:
        return ''


def table(wins, lo, hi, elf):
    rows = [(a, b) for a, b in zip(wins, wins[1:]) if a['frame'] >= lo and b['frame'] <= hi and b['wp'] and b['cpu']]
    if not rows:
        print('no windows with waitprof lines in frames %d-%d' % (lo, hi))
        return
    n = len(rows)
    dt = sum(b['t'] - a['t'] for a, b in rows) / n
    print('%d windows, frames %d-%d: %.1f pictures/s, %.1f game frames/s, window %.0f ms' % (
        n, rows[0][0]['frame'], rows[-1][1]['frame'], sum(b['shown'] - a['shown'] for a, b in rows) / n / dt * 1000,
        sum(b['frame'] - a['frame'] for a, b in rows) / n / dt * 1000, dt))
    for th in THREADS:
        cpu = sum(b['cpu'].get(th, 0) for a, b in rows) / n
        reasons = {}
        for a, b in rows:
            for r, (ms, asleep, cnt) in b['wp'].get(th, {}).items():
                x = reasons.setdefault(r, [0, 0, 0])
                x[0] += ms
                x[1] += asleep
                x[2] += cnt
        asleep = sum(x[1] for x in reasons.values()) / n
        print('  %-9s  running %6.0f ms   asleep %6.0f ms   rest (preempted, unnamed waits) %6.0f ms' % (
            th, cpu, asleep, dt - cpu - asleep))
        for r, x in sorted(reasons.items(), key=lambda kv: -kv[1][1]):
            print('      %-26s %6.0f ms asleep (%6.0f ms with its polls), %6.1f waits a window, %5.2f ms each' % (
                r, x[1] / n, x[0] / n, x[2] / n, x[0] / max(x[2], 1)))
    for q in ('GS queue', 'recording queue'):
        tot = {}
        for a, b in rows:
            for addr, ms, cnt in b['sites'].get(q, []):
                x = tot.setdefault(addr, [0, 0])
                x[0] += ms
                x[1] += cnt
        if tot:
            print('  callers of the %s\'s waits:' % q)
            for addr, x in sorted(tot.items(), key=lambda kv: -kv[1][0]):
                print('      %s %6.0f ms, %5.1f waits a window%s' % (
                    addr, x[0] / n, x[1] / n, ' a put, the ring full' if addr == '00000001' else symbol(elf, addr)))


def overlap(ev, th, kinds, t0, t1):
    s = 0
    for t, e_th, k, dur, arg in ev:
        if e_th == th and k in kinds:
            a, b = max(t, t0), min(t + dur, t1)
            if b > a:
                s += b - a
    return s


def timeline(cap, limit, elf):
    ev = sorted(cap)
    if not ev:
        return
    span = ev[-1][0] - ev[0][0]
    print('capture: %d events over %.0f ms' % (len(ev), span / 1000))
    put = {a & 0x7FFFFFFF: t for t, th, k, dur, a in ev if k == 33}
    wfr = {a & 0x7FFFFFFF: (t, dur) for t, th, k, dur, a in ev if k == 34}
    pres = [(t, dur) for t, th, k, dur, a in ev if k == 36]
    subs = [(t, dur, a) for t, th, k, dur, a in ev if k == 35 and a >> 31]
    waits = {}
    for t, th, k, dur, a in ev:
        if th == 0 and k == 0:
            x = waits.setdefault('%08x' % a, [0, 0])
            x[0] += dur
            x[1] += 1
    print('  ms from the capture\'s start; a picture\'s row: the game put its frame op (put), the GS worker began and ended')
    print('  the op (w0, w1), the GPU thread began the submit (s0), ended it (s1) and the present (shown); then, over the')
    print('  period since the picture before was shown: the game\'s wait for the GS worker, the GS worker idle and waiting')
    print('  for the GPU thread, the GPU thread idle and waiting for the GPU')
    print('  %5s %8s %8s %8s %8s %8s %8s | %6s | %6s %6s %6s %6s %6s | %s' % (
        'op', 'put', 'w0', 'w1', 's0', 's1', 'shown', 'period', 'g-wait', 'w-idle', 'w-gpu', 'p-idle', 'p-hw', 'put->shown'))
    last, rows = None, []
    for t, dur, a in subs:
        n = a & 0x7FFFFFFF
        p = [x for x in pres if x[0] >= t + dur - 5]
        if n not in put or n not in wfr or not p:
            continue
        shown = p[0][0] + p[0][1]
        if last is not None:
            per = shown - last
            row = (n, put[n], wfr[n][0], wfr[n][0] + wfr[n][1], t, t + dur, shown, per,
                   overlap(ev, 0, (0,), last, shown), overlap(ev, 1, (5,), last, shown),
                   overlap(ev, 1, (1, 2, 4), last, shown), overlap(ev, 2, (5,), last, shown),
                   overlap(ev, 2, (7, 8, 9, 10), last, shown), shown - put[n])
            rows.append(row)
        last = shown
    for r in rows[:limit]:
        print('  %5d %8.1f %8.1f %8.1f %8.1f %8.1f %8.1f | %6.1f | %6.1f %6.1f %6.1f %6.1f %6.1f | %6.1f' % (
            (r[0],) + tuple(x / 1000 for x in r[1:])))
    if rows:
        m = [sum(r[i] for r in rows) / len(rows) / 1000 for i in range(7, 14)]
        k = len(rows)
        print('  %d pictures, means: period %.1f ms (%.1f pictures/s); the game waiting for the GS worker %.1f; the GS worker '
              'idle %.1f, waiting for the GPU thread %.1f; the GPU thread idle %.1f, waiting for the GPU %.1f; put to shown '
              '%.1f' % (k, m[0], 1000 / m[0], m[1], m[2], m[3], m[4], m[5], m[6]))
        steps = [sum(r[i + 1] - r[i] for r in rows) / k / 1000 for i in range(1, 6)]
        print('  the path, means: put to the worker\'s op %.1f ms, the op %.1f, its end to the submit\'s start %.1f, the '
              'submit %.1f, the present %.1f' % tuple(steps))
    if waits:
        print('  the game\'s GS queue waits in the capture, by caller:')
        for addr, x in sorted(waits.items(), key=lambda kv: -kv[1][0]):
            print('      %s %7.1f ms in %d waits%s' % (addr, x[0] / 1000, x[1],
                                                    ' a put, the ring full' if addr == '00000001' else symbol(elf, addr)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('log')
    ap.add_argument('--frames', default='0-999999999')
    ap.add_argument('--elf')
    ap.add_argument('--offset', default='0', help="the module's load address less the ELF's (0.5.1x: 0x74000; take a "
                    "function the log names by address, w_gpu_frame among the `gs worker ops`, against nm)")
    ap.add_argument('--timeline', action='store_true')
    ap.add_argument('--pictures', type=int, default=30)
    a = ap.parse_args()
    global OFFSET
    OFFSET = int(a.offset, 0)
    lo, hi = (int(x) for x in a.frames.split('-'))
    wins, caps = parse(a.log)
    table(wins, lo, hi, a.elf)
    if a.timeline:
        for cap in caps:
            timeline(cap, a.pictures, a.elf)
    return 0


if __name__ == '__main__':
    sys.exit(main())
