#!/usr/bin/env python3
"""Pictures a second and the game's speed over stretches of a Vita run, from kh1.log's watchdog lines.

    stretch.py LOG [--anchor-room W,R | --anchor-reads LO-HI] LO-HI[:name] ...

docs/game-time.md "The First District's 0.7 with the count on" (2026-11-16).  A stretch is a range of game frames
(the log's `frame N`: vblanks given to the game).  The watchdog prints (ms, frame, shown) every 2 s; the stretch's
ends are interpolated between the windows around them, so a stretch is not rounded out to whole windows.

With an anchor the frames are counted from the end of a room's load: the last disc read of the load into world W
room R (`--anchor-room`, the first `room change` line into it, then its reads until 300 frames pass with none), or
the last disc read whose frame is in LO-HI (`--anchor-reads`, for logs without room change lines).  Use it to
compare a run with `gametime` on against one with it off: with the count on a load's stalls are game time, so the
route reaches each place later in game frames (75 to 110 frames in Traverse Town's First District on 0.6.61), and
the same absolute range is a different stretch of the route.

Each stretch also reports the disc reads in it and the vblanks dropped over gametime's cap in the windows that
overlap it.
"""
import re
import sys

WATCHDOG = re.compile(r'kh1-vita: watchdog (\d+) ms: frame (\d+), (\d+) disc reads.*?(\d+) shown')
GAMETIME = re.compile(r'kh1-vita: gametime=\d[^:]*: (\d+) vblanks given to the game in (\d+) hooks.*?(\d+) over the cap')
CDREAD = re.compile(r'kh1-host: PlatCdRead .*?frame (\d+)')
ROOM = re.compile(r'kh1-host: room change \d+ at frame (\d+): world (\d+) room (\d+)')


def parse(text):
    """windows: [(ms, frame, reads, shown, dropped)], reads: [frame], rooms: [(frame, world, room)]"""
    windows, reads, rooms, dropped = [], [], [], 0
    for line in text.splitlines():
        m = WATCHDOG.search(line)
        if m:
            ms, frame, nreads, shown = map(int, m.groups())
            windows.append((ms, frame, nreads, shown, dropped))
            dropped = 0
            continue
        m = GAMETIME.search(line)
        if m:
            dropped = int(m.group(3))
            continue
        m = CDREAD.search(line)
        if m:
            reads.append(int(m.group(1)))
            continue
        m = ROOM.search(line)
        if m:
            rooms.append(tuple(map(int, m.groups())))
    return windows, reads, rooms


def at(windows, frame):
    """(ms, shown) at a game frame, interpolated between the two windows around it; None outside the run"""
    for a, b in zip(windows, windows[1:]):
        if a[1] <= frame <= b[1] and b[1] > a[1]:
            t = (frame - a[1]) / (b[1] - a[1])
            return a[0] + t * (b[0] - a[0]), a[3] + t * (b[3] - a[3])
    return None


def load_end(reads, start, gap=300):
    """the last disc read of the run of reads from frame `start` on that ends when `gap` frames pass with none"""
    end = None
    for f in sorted(r for r in reads if r >= start):
        if end is not None and f - end > gap:
            break
        end = f
    return end


def anchor(reads, rooms, room=None, read_range=None):
    if room is not None:
        hits = [f for f, w, r in rooms if (w, r) == room]
        if not hits:
            raise SystemExit('no room change into world %d room %d in the log' % room)
        end = load_end(reads, hits[0])
        return end if end is not None else hits[0]
    if read_range is not None:
        lo, hi = read_range
        hits = [f for f in reads if lo <= f <= hi]
        if not hits:
            raise SystemExit('no disc read between frames %d and %d' % read_range)
        return max(hits)
    return 0


def stretch(windows, reads, lo, hi):
    """pictures/s, the game's speed (vblanks given / vblanks of the clock), disc reads, vblanks dropped"""
    a, b = at(windows, lo), at(windows, hi)
    if a is None or b is None:
        return None
    ms = b[0] - a[0]
    over = [w for w, v in zip(windows[1:], windows) if v[1] < hi and w[1] > lo]
    return {
        'fps': (b[1] - a[1]) * 1000.0 / ms,
        'speed': (hi - lo) * 1000.0 / ms / 59.94,
        'reads': sum(1 for f in reads if lo <= f <= hi),
        'dropped': sum(w[4] for w in over),
        'seconds': ms / 1000.0,
    }


def main(argv):
    args, room, read_range = [], None, None
    i = 1
    while i < len(argv):
        if argv[i] == '--anchor-room':
            room = tuple(map(int, argv[i + 1].split(',')))
            i += 2
        elif argv[i] == '--anchor-reads':
            read_range = tuple(map(int, argv[i + 1].split('-')))
            i += 2
        else:
            args.append(argv[i])
            i += 1
    if len(args) < 2:
        print(__doc__)
        return 2
    windows, reads, rooms = parse(open(args[0], errors='replace').read())
    base = anchor(reads, rooms, room, read_range)
    if room is not None or read_range is not None:
        print('anchor: frame %d (the load\'s last disc read)' % base)
    for spec in args[1:]:
        rng, _, name = spec.partition(':')
        m = re.fullmatch(r'(-?\d+)-(-?\d+)', rng)  # (from the anchor, a stretch may start before it: -200-0)
        if not m:
            raise SystemExit('a stretch is LO-HI[:name], not %r' % spec)
        lo, hi = int(m.group(1)), int(m.group(2))
        r = stretch(windows, reads, base + lo, base + hi)
        label = name or rng
        if r is None:
            print('%-22s outside the run' % label)
            continue
        print('%-22s frames %d-%d: %5.2f pictures/s, the game\'s speed %3.0f %%, %.1f s, %d disc reads, %d vblanks '
              'dropped in its windows' % (label, base + lo, base + hi, r['fps'], r['speed'] * 100, r['seconds'],
                                          r['reads'], r['dropped']))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
