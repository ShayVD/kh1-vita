#!/usr/bin/env python3
"""The GS memory blocks the GPU thread still reads, by their last writer, per room, from a Vita kh1.log with
gsprov=1 in config.txt (docs/gs-worker-ops.md "Who writes the blocks still read").

  tools/vita/gsprov.py kh1.log --elf build/symbols/0.3.2/kh1.elf [--min-pictures 20] [--rooms 1:0,5:12] [--top 10]

Each watchdog window's `gsprov=1:` lines (per reader: uploads into targets, loose textures; each writer's GS worker op,
sender and store kind) are summed per room (the `room change` lines) over the windows with at least --min-pictures
pictures, and printed as blocks a window.  The op is a w_* handler (named exactly); the sender is a return address in
the game code (named as the function it lies in, + its offset).  The log's addresses sit at a per-build offset from
the ELF's, found from the `gs worker ops:` lines as tools/vita/gsops.py finds it.
"""
import argparse
import bisect
import os
import re
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gsops  # noqa: E402

KINDS = {0: 'changed bytes', 1: 'pixel store', 2: 'source binding', 3: 'upload', 9: 'the rest'}
# natrec-8: a source binding's block stored from its source, by the reader that stored it (gsmem.h KH1_SBW_NAMES)
SBW = ['other', 'pixels', 'rects', 'copies', 'uploads', 'CLUT', 'read_tex', 'signatures', 'take', 'forget', 'sprites',
       'draws', 'binds', 'upload part', 'upload pieces', 'kept blocks']
KINDS.update({16 + i: 'bound, stored: ' + w for i, w in enumerate(SBW)})


def parse(path):
    room, wins, cur, reader = '?', [], None, None
    for line in open(path, errors='replace'):
        m = re.search(r'room change \d+ at frame \d+: world (-?\d+) room (-?\d+)', line)
        if m:
            room = '%s:%s' % (m[1], m[2])
            continue
        m = re.match(r'kh1-vita: watchdog (\d+) ms: frame (\d+)', line)
        if m:
            cur = {'room': room, 'ops': set(), 'pic': None, 'rd': defaultdict(lambda: defaultdict(int)), 'all': {}}
            wins.append(cur)
            continue
        if cur is None:
            continue
        if line.startswith('kh1-vita: gs worker ops:'):
            cur['ops'] |= {int(a, 16) for a in re.findall(r'([0-9a-f]{8}) \d+ ms \(\d+\)', line)}
            continue
        m = re.search(r'\[O5\] natobj=\d+: (\d+) pictures', line)
        if m:
            cur['pic'] = int(m[1])
            continue
        m = re.match(r'kh1-vita: gsprov=1: (uploads into targets|loose textures): (\d+) blocks', line)
        if m:
            reader = m[1]
            cur['all'][reader] = int(m[2])
            continue
        m = re.match(r'kh1-vita: gsprov=1:\s+(\d+) blocks: op ([0-9a-f]{8}) sender ([0-9a-f]{8}) store (\d+)', line)
        if m and reader:
            cur['rd'][reader][(int(m[2], 16), int(m[3], 16), int(m[4]))] += int(m[1])
            continue
        m = re.match(r'kh1-vita: gsprov=1:\s+(\d+) blocks: writer not known', line)
        if m and reader:
            cur['rd'][reader][None] += int(m[1])
    return wins


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--elf', required=True)
    ap.add_argument('--min-pictures', type=int, default=20)
    ap.add_argument('--rooms', help='world:room,... (default: every room)')
    ap.add_argument('--top', type=int, default=10)
    a = ap.parse_args()
    syms = gsops.symbols(a.elf)
    starts = sorted(syms)
    wins = parse(a.log)
    off = gsops.find_offset({x for w in wins for x in w['ops']}, syms)
    if off is None:
        sys.exit('gsprov: no gs worker ops line names a w_* symbol of %s (another build?)' % a.elf)
    print('offset 0x%x (log address = ELF address + offset + 1)' % off)

    def name(ad, exact):
        if not ad:
            return '-'
        if ad == 0xffffffff:  # (KH1_DMA_SENDER_REST: the sender census's shared last slot, no one function)
            return 'the rest'
        e = ad - 1 - off
        if exact and e in syms:
            return syms[e]
        i = bisect.bisect_right(starts, ad - off) - 1  # (a return address: inside its function)
        return '%s+0x%x' % (syms[starts[i]], ad - off - starts[i]) if i >= 0 else '?%08x' % ad

    want = set(a.rooms.split(',')) if a.rooms else None
    by = defaultdict(list)
    for w in wins:
        if w['all'] and w['pic'] is not None and w['pic'] >= a.min_pictures and (want is None or w['room'] in want):
            by[w['room']].append(w)
    if not by:
        sys.exit('gsprov: no window with gsprov=1 lines and enough pictures (gsprov=1 in config.txt?)')
    for room, ws in sorted(by.items(), key=lambda kv: -len(kv[1])):
        n = len(ws)
        print('\nroom %s: %d windows' % (room, n))
        for reader in ('uploads into targets', 'loose textures'):
            tot = defaultdict(int)
            for w in ws:
                for k, v in w['rd'][reader].items():
                    tot[k] += v
            print('  %s: %.0f blocks a window read from the copy (the eight largest writers each window listed: %.0f)'
                  % (reader, sum(w['all'].get(reader, 0) for w in ws) / n, sum(tot.values()) / n))
            for k, v in sorted(tot.items(), key=lambda kv: -kv[1])[:a.top]:
                if k is None:
                    print('    %7.0f  writer not known' % (v / n))
                else:
                    print('    %7.0f  %-24s op %-24s sender %s' % (v / n, KINDS.get(k[2], k[2]), name(k[0], 1),
                                                                    name(k[1], 0)))


if __name__ == '__main__':
    main()
