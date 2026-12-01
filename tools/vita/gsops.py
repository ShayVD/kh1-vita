#!/usr/bin/env python3
"""The GS worker's time by op and by room, from a Vita kh1.log (docs/gs-worker-ops.md).

  tools/vita/gsops.py kh1.log --elf build/symbols/0.0.222/kh1.elf [--min-pictures 20] [--rooms 3:2,3:3]

Reads each watchdog window's `gs worker ops:` line (each op's handler address, ms and calls), names the handlers with
the ELF's symbols (the log's addresses sit at a per-build offset from the ELF's: found by voting, every handler is a
w_* function start + 1, Thumb), and averages per room (the `room change` lines: world:room) over the windows with at
least --min-pictures pictures (the `[O5]` line; a window with fewer is a load or a pause).  Each room's block shows:

  - pictures a window, the worker's busy ms, the game's waits for it, the worker's waits for the GPU thread;
  - every op by ms a window (and calls), w_gpu_frame split into its wait for the GPU thread and the rest;
  - the texture work line (CLUT loads, lookups);
  - the GPU thread's waits for the GPU, and with gputime=1 in config.txt the GPU's time by scene kind, for all the
    windows, the fast ones (--fast pictures or more) and the slow ones (under --slow).

A window is 2 s: 30 pictures/s needs each thread under ~1,000 ms of work a window.
"""
import argparse
import re
import subprocess
import sys
from collections import defaultdict

NM = 'arm-vita-eabi-nm'


def symbols(elf):
    out = {}
    for tool in (NM, '/Users/galetech/vitasdk/bin/' + NM):
        try:
            txt = subprocess.run([tool, elf], capture_output=True, text=True, check=True).stdout
            break
        except (OSError, subprocess.CalledProcessError):
            txt = None
    if txt is None:
        sys.exit('gsops: no %s to read %s' % (NM, elf))
    for line in txt.splitlines():
        f = line.split()
        if len(f) >= 3 and f[1] in 'tT':
            out[int(f[0], 16)] = f[2]
    return out


def find_offset(addrs, syms):
    """The offset o with addr - 1 - o a symbol for the most handler addresses (w_* first)."""
    votes = defaultdict(int)
    ws = [a for a, n in syms.items() if n.startswith('w_')]
    for a in addrs:
        for s in ws:
            o = a - 1 - s
            if 0 <= o < 0x1000000 and o % 0x1000 == 0:
                votes[o] += 1
    if not votes:
        return None
    return max(votes.items(), key=lambda kv: kv[1])[0]


def parse(path):
    room = '?'
    wins, cur = [], None
    for line in open(path, errors='replace'):
        m = re.search(r'room change \d+ at frame \d+: world (-?\d+) room (-?\d+)', line)
        if m:
            room = '%s:%s' % (m[1], m[2])
            continue
        m = re.match(r'kh1-vita: watchdog (\d+) ms: frame (\d+)', line)
        if m:
            cur = {'room': room, 'frame': int(m[2]), 'ops': {}, 'pic': None}
            wins.append(cur)
            continue
        if cur is None:
            continue
        if line.startswith('kh1-vita: gs worker ops:'):
            for a, ms, n in re.findall(r'([0-9a-f]{8}) (\d+) ms \((\d+)\)', line):
                cur['ops'][int(a, 16)] = (int(ms), int(n))
            continue
        m = re.search(r'\[O5\] natobj=\d+: (\d+) pictures', line)
        if m:
            cur['pic'] = int(m[1])
            continue
        m = re.match(r'kh1-vita: gs worker: (\d+) ms busy; the game waited (\d+) ms for it', line)
        if m:
            cur['busy'], cur['gwait'] = int(m[1]), int(m[2])
            continue
        m = re.match(r"kh1-vita: gs worker's frame op: .*?, (\d+) waiting for the GPU thread, (\d+) the copies", line)
        if m:
            cur['fwait'], cur['fcopy'] = int(m[1]), int(m[2])
            continue
        m = re.match(r"kh1-vita: gs worker's CLUT loads \(clutskip=\d\): (\d+), (\d+) of them repeats left out, (\d+) ms; "
                     r"texture lookups \(texskip=\d\): (\d+), .*?, (\d+) ms", line)
        if m:
            cur['clut'], cur['clutms'], cur['look'], cur['lookms'] = int(m[1]), int(m[3]), int(m[4]), int(m[5])
            continue
        m = re.match(r'kh1-vita: gpu time: (\d+) ms busy;(.*?) of them (\d+) ms in', line)
        if m:  # (gputime=1: each scene's time on the GPU, by target kind)
            cur['gt'] = int(m[1])
            cur['gtk'] = {k.strip(): int(ms) for k, ms in re.findall(r' ([^,]+?) (\d+) ms \(\d+ scenes\)', m[2])}
            continue
        m = re.match(r"kh1-vita: gpu waits: (\d+) ms at the frame's start.*?(\d+) for CLUT readbacks", line)
        if m:
            cur['gwfs'], cur['gwrb'] = int(m[1]), int(m[2])
            continue
        m = re.search(r'threads: game (\d+) ms .*?gs worker (\d+) ms .*?gpu (\d+) ms', line)
        if m:
            cur['run'] = (int(m[1]), int(m[2]), int(m[3]))
    return wins


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--elf', required=True)
    ap.add_argument('--min-pictures', type=int, default=20)
    ap.add_argument('--rooms', help='world:room,... (default: every room)')
    ap.add_argument('--top', type=int, default=12)
    ap.add_argument('--fast', type=int, default=58, help='pictures a window for the fast windows\' GPU line')
    ap.add_argument('--slow', type=int, default=50, help='pictures a window under which a window is slow')
    a = ap.parse_args()
    syms = symbols(a.elf)
    wins = [w for w in parse(a.log) if w['ops'] and w['pic'] is not None and w['pic'] >= a.min_pictures]
    if not wins:
        sys.exit('gsops: no window with a gs worker ops line and enough pictures')
    off = find_offset({x for w in wins for x in w['ops']}, syms)
    if off is None:
        sys.exit('gsops: the handlers match no w_* symbol of %s (another build?)' % a.elf)
    print('offset 0x%x (log address = ELF address + offset + 1)' % off)
    want = set(a.rooms.split(',')) if a.rooms else None
    by = defaultdict(list)
    for w in wins:
        if want is None or w['room'] in want:
            by[w['room']].append(w)
    for room, ws in sorted(by.items(), key=lambda kv: -len(kv[1])):
        n = len(ws)
        avg = lambda k: sum(w.get(k, 0) for w in ws) / n
        print('\nroom %s: %d windows, %.1f pictures a window; worker busy %.0f ms, the game waited %.0f for it; '
              'the worker waited %.0f for the GPU thread (its frame op); frame copies %.0f'
              % (room, n, avg('pic'), avg('busy'), avg('gwait'), avg('fwait'), avg('fcopy')))
        if any('run' in w for w in ws):
            r = [sum(w['run'][i] for w in ws if 'run' in w) / max(1, sum('run' in w for w in ws)) for i in range(3)]
            print('  threads run: game %.0f, gs worker %.0f, gpu %.0f ms a window' % tuple(r))
        print('  CLUT loads %.0f (%.0f ms), texture lookups %.0f (%.0f ms)' % (avg('clut'), avg('clutms'), avg('look'),
                                                                                avg('lookms')))
        print('  the GPU thread waited for the GPU: %.0f ms at the frame\'s start, %.0f for CLUT readbacks'
              % (avg('gwfs'), avg('gwrb')))
        for lbl, sub in (('all', ws), ('%d+ pictures' % a.fast, [w for w in ws if w['pic'] >= a.fast]),
                         ('under %d' % a.slow, [w for w in ws if w['pic'] < a.slow])):
            g = [w for w in sub if 'gt' in w]
            if not g:
                continue
            kinds = defaultdict(int)
            for w in g:
                for k, ms in w['gtk'].items():
                    kinds[k] += ms
            print('  GPU time (gputime=1), %s (%d windows, %.1f pictures): %.0f ms busy; %s'
                  % (lbl, len(g), sum(w['pic'] for w in g) / len(g), sum(w['gt'] for w in g) / len(g),
                     ', '.join('%s %.0f' % (k, v / len(g)) for k, v in sorted(kinds.items(), key=lambda kv: -kv[1]))))
        tot = defaultdict(lambda: [0, 0])
        for w in ws:
            for ad, (ms, c) in w['ops'].items():
                tot[ad][0] += ms
                tot[ad][1] += c
        rows = []
        for ad, (ms, c) in tot.items():
            name = syms.get(ad - 1 - off, '?%08x' % ad)
            m = ms / n
            if name == 'w_gpu_frame':  # (its wait for the GPU thread is not work)
                m -= avg('fwait')
                name = 'w_gpu_frame (no wait)'
            rows.append((m, name, c / n))
        rows.sort(reverse=True)
        work = 0.0
        print('  %-22s %9s %9s %8s' % ('op', 'ms/window', 'calls', 'us/call'))
        for m, name, c in rows[:a.top]:
            work += m
            print('  %-22s %9.0f %9.0f %8.1f' % (name, m, c, 1000.0 * m / c if c else 0))
        rest = sum(r[0] for r in rows[a.top:])
        print('  %-22s %9.0f   (the worker\'s work a window, its waits left out: %.0f)' % ('the rest', rest, work + rest))


if __name__ == '__main__':
    main()
