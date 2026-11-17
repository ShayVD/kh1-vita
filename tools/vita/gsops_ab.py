#!/usr/bin/env python3
"""Read Vita logs side by side for the GS-ops cuts' wait (docs/gs-ops-wait.md, docs/road-to-30.md step 11).

  tools/vita/gsops_ab.py --frames 4450-5700 RUN_DIR_OR_LOG [RUN_DIR_OR_LOG ...]

Averages each log's watchdog windows (2 s) whose frames lie in LO-HI and prints one column a log:
pictures/s, the threads' run clocks, the waits that moved between 0.8.0's defaults and the five cuts off
(the game's wait for the GS worker, the worker's for the GPU thread, the GPU thread's for the GPU), the GPU
thread's parts the frame copy's notes land in (uploads into targets, the off-screen pass, the copy's read a
block), and the counters of the five cuts and srcsig. A column's name is its folder's name; "switches off"
abbreviates cluthash clh, clutlazy cll, cpblk cpb, srchash srh, kbpages kbp, srcsig srs.
"""
import argparse
import collections
import os
import re
import sys

METRICS = [
    ('pictures/s', None),
    ('game run clock', r'threads: game (\d+) ms'),
    ('gs worker run clock', r'threads: .*?gs worker (\d+) ms \(core'),
    ('gpu thread run clock', r'threads: .*?, gpu (\d+) ms \(core'),
    ('game waits for worker', r'gs worker: \d+ ms busy; the game waited (\d+) ms'),
    ('worker waits for gpu thr', r"gs worker's frame op: .*?, (\d+) waiting for the GPU thread"),
    ('gpu thr waits for GPU', r'gpu waits: (\d+) ms at the frame'),
    ('recording', r'rec/submit .*?recording (\d+) ms'),
    ('submit', r'rec/submit .*?submit (\d+) ms'),
    ('uploads into targets', r'uploads into targets written by the CPU \(pendfast=\d\): (\d+) ms'),
    ('off-screen pass', r'gpu passes .*off-screen (\d+) ms'),
    ('copy read ns/block', r'pend split \(\d+ sampled\): read (\d+) ns'),
    ('copy notes', r"frame copies' notes (\d+)"),
    ('notes decoded by readers', r"frame copies' notes \d+ \(summed over takes\), (\d+) decoded by readers"),
    ('sig stores (srcsig)', r'srcsig=\d: (\d+) waiting blocks stored for a signature'),
    ('sig stores (srchash=0)', r'(\d+) waiting blocks stored for a texture.s signature'),
    ('srchash memo hits', r'srchash=\d: (\d+) bound blocks'),
    ('cluthash loads', r'cluthash=\d: (\d+) CLUT loads'),
    ('clutlazy copies for a reader', r'clutlazy=\d: \d+ 8-bit loads left their buffer copy waiting, (\d+) copies'),
    ('kbpages blocks passed', r'kbpages=\d: (\d+) kept'),
    ('cpblk whole-block copies', r'cpblk=\d: (\d+) by whole blocks'),
    ('palette cache lookups', r'(\d+) palettes looked up in the palette cache'),
    ('worker CLUT loads ms', r"gs worker's CLUT loads \(clutskip=\d\): \d+, \d+ of them repeats left out, (\d+) ms"),
]
SWITCHES = ('cluthash', 'clutlazy', 'cpblk', 'srchash', 'kbpages', 'srcsig')
SHORT = {'cluthash': 'clh', 'clutlazy': 'cll', 'cpblk': 'cpb', 'srchash': 'srh', 'kbpages': 'kbp', 'srcsig': 'srs'}


def read(path, lo, hi):
    if os.path.isdir(path):
        path = os.path.join(path, 'kh1.log')
    wins, cur, sw = [], None, {}
    for line in open(path, errors='replace'):
        m = re.search(r'watchdog (\d+) ms: frame (\d+), .* (\d+) shown;', line)
        if m:
            cur = {'frame': int(m[2]), 'shown': int(m[3])}
            wins.append(cur)
            continue
        m = re.match(r'kh1-vita: (\w+)=(\d+) \(', line)
        if m and m[1] in SWITCHES:
            sw[m[1]] = m[2]
        if cur is None:
            continue
        for name, pat in METRICS[1:]:
            if name not in cur:
                m = re.search(pat, line)
                if m:
                    cur[name] = int(m[1])
    got = collections.defaultdict(list)
    for a, b in zip(wins, wins[1:]):
        if lo <= a['frame'] and b['frame'] <= hi:
            got['pictures/s'].append((b['shown'] - a['shown']) / 2)
            for name, _ in METRICS[1:]:
                if name in b:
                    got[name].append(b[name])
    return {k: sum(v) / len(v) for k, v in got.items()}, len(got['pictures/s']), sw


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--frames', default='4450-5700')
    ap.add_argument('logs', nargs='+')
    a = ap.parse_args()
    lo, hi = (int(x) for x in a.frames.split('-'))
    cols = []
    for p in a.logs:
        avg, n, sw = read(p, lo, hi)
        name = os.path.basename(os.path.normpath(p if os.path.isdir(p) else os.path.dirname(p))) or p
        cols.append((name[-18:], avg, n, sw))
    w = max(19, max(len(c[0]) for c in cols) + 2)
    print('frames %d-%d' % (lo, hi))
    print('%-30s' % '' + ''.join('%*s' % (w, c[0]) for c in cols))
    print('%-30s' % 'windows' + ''.join('%*d' % (w, c[2]) for c in cols))
    print('%-30s' % 'switches off' + ''.join('%*s' % (w, '+'.join(SHORT[k] for k in SWITCHES if c[3].get(k) == '0') or '-') for c in cols))
    for name, _ in METRICS:
        print('%-30s' % name + ''.join('%*s' % (w, '%.1f' % c[1][name] if name in c[1] else '-') for c in cols))
    if any(c[2] == 0 for c in cols):
        print('(a column with 0 windows has no watchdog windows wholly inside the frames)', file=sys.stderr)


if __name__ == '__main__':
    main()
