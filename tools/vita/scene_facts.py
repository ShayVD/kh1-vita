#!/usr/bin/env python3
"""Compare which scene two or more runs played, from their kh1.log files (#487, docs/autopilot-routes.md).

    python3 tools/vita/scene_facts.py A/kh1.log B/kh1.log [C/kh1.log ...]
    python3 tools/vita/scene_facts.py A/kh1.log              # one log: its facts only
    python3 tools/vita/scene_facts.py --selftest

The facts: the save loaded (or a new game), each room with the player's first position, each .evm, each event's start
and end. They come from the `kh1-facts:` lines (host/null/room.c). An older log has none: its `room change`, `loaded
*.evm`, `kh1-skip: frame N: event ...` and `view: player` lines are read instead, and what they lack is said and not
compared. Every log is compared with the first.

Times: a fact may come --frames later or earlier (default 60), counted from the run's start or from its room's change,
whichever is nearer. More is a difference: a console's run against Vita3K's needs --frames 200 (its loads are longer).
When one run stopped earlier, the other's later facts are left out. "The first difference is at frame F" says up to
where two runs can still be compared.

A log that holds "the frame's copy failed" (host/null/pipes.c: the heap had no room, #499, #501) is named: the GPU frame
ran on the GS worker from there until "the frame's copies again", and its counters (gs.snap.pages, gpu.gsreads) are no
measure of a change. Repeat that run before comparing them.

Exit: 0 the same scene, 1 the scenes differ, 2 a log cannot be read or holds too little to judge, or bad arguments,
3 nothing of that, but a frame's copy failed in a log (the scene is the same, or it is the one log given).
"""
import argparse
import re
import sys

F = re.compile(r"kh1-facts: frame (\d+): (.*)")
F_SAVE = re.compile(r"save slot (\d+): world (-?\d+) room (-?\d+) entrance (-?\d+)")
F_ROOM = re.compile(r"room (-?\d+) (-?\d+) entrance (-?\d+) asked (\d+) player (-?\d+) (-?\d+) (-?\d+)")
CHANGE = re.compile(r"kh1-host: room change 3 at frame (\d+): world (-?\d+) room (-?\d+) area -?\d+ entrance (-?\d+)")
GOTO = re.compile(r"kh1-host: goto: .* at frame (\d+)")
LOADED = re.compile(r"kh1-host: loaded (\S+\.evm):")
SKIP = re.compile(r"kh1-skip: frame (\d+): (event starts|event ends|event skipped)")
VIEW = re.compile(r"kh1-vita: view: player (-?\d+) (-?\d+) (-?\d+) ")
STOP = re.compile(r"kh1-vita: (\d+) frames: stop")
COPY = re.compile(r"pipes: the frame's (?:copy failed .* at the GS worker's frame (\d+)|copies again at the GS worker's frame (\d+))")
PERF = re.compile(r"vpk-perfcount: w \d+ (\d+) ")

EXACT, SAMPLED = 5, 300  # units a first position may differ on each axis: from the facts, from the 2 s view lines


class Visit:
    """one room: from its change to the next"""
    def __init__(self, frame, room):
        self.frame, self.room = frame, room
        self.pos = self.view = self.came = None
        self.evm = []     # [name, frame, exact]
        self.events = []  # [what, frame]


class Log:
    def __init__(self, path, text):
        self.path, self.visits, self.notes = path, [], []
        self.facts = "kh1-facts: frame" in text
        self.start = None       # ("save", slot or None, world, room, entrance) or ("new game",)
        self.slotkey = []
        self.end, self.stopped = 0, False
        self.lost = []  # [the GS worker's frame a copy failed at, the frame the copies came back or None]
        goto = skipped = False
        skips = False
        for line in text.splitlines():
            v = self.visits[-1] if self.visits else None
            m = CHANGE.search(line)
            if m:
                f, w, r, e = map(int, m.groups())
                if not self.start and not self.facts and (w, r) != (0, 0):  # an older log: out of the title by a load
                    played = v and v.view
                    self.start = ("new game",) if goto and played else ("save", None, w, r, e)
                goto = False
                self.visits.append(Visit(f, (w, r, e)))
                self.seen(f)
                continue
            m = F.search(line)
            if m:
                self.fact(int(m.group(1)), m.group(2), v)
                continue
            m = GOTO.search(line)
            if m:
                goto = True
                self.seen(int(m.group(1)))
                continue
            m = LOADED.search(line)
            if m and v:
                if not any(x[0] == m.group(1) for x in v.evm):
                    v.evm.append([m.group(1), self.end, False])
                continue
            m = SKIP.search(line)
            if m:
                f, what = int(m.group(1)), m.group(2)
                self.seen(f)
                skips = True
                if self.facts or not v:
                    continue
                if what == "event skipped":
                    skipped = True
                    continue
                if what == "event ends" and skipped:
                    what, skipped = "event ends skipped", False
                v.events.append([what, f])
                continue
            m = VIEW.search(line)
            if m and v and not v.view:
                v.view = tuple(map(int, m.groups()))
                continue
            m = COPY.search(line)
            if m:
                if not m.group(2):
                    if not self.lost or self.lost[-1][1] is not None:  # (else a try that failed too)
                        self.lost.append([int(m.group(1)), None])
                elif self.lost:
                    self.lost[-1][1] = int(m.group(2))
                continue
            m = STOP.search(line) or PERF.search(line)
            if m:
                self.seen(int(m.group(1)))
                self.stopped = self.stopped or "stop" in m.group(0)
        self.has_events = self.facts or skips
        if not self.facts:
            lack = ["save slot", ".evm frames"]
            if not self.has_events:
                lack.append("events (were printed with skipscenes=1 or scenelog=1 only)")
            lack.append("exact first positions (~: the 2 s view lines)" if any(x.view for x in self.visits)
                        else "positions")
            self.notes.append("no kh1-facts lines (an older build, or nothing loaded); not known: " + ", ".join(lack))
        if not self.stopped:
            self.notes.append("no stop line: the run or its log ended early (last frame known %d)" % self.end)

    def seen(self, f):
        self.end = max(self.end, f)

    def fact(self, f, what, v):
        self.seen(f)
        m = F_SAVE.match(what)
        if m:
            self.start = ("save",) + tuple(map(int, m.groups()))
        elif what == "new game":
            self.start = ("new game",)
        elif what.startswith("saveslot="):
            self.slotkey.append(what)
        elif not v:
            return
        elif what.startswith("evm "):
            v.evm.append([what[4:].strip(), f, True])
        elif what.startswith("event "):
            v.events.append([what, f])
        else:
            m = F_ROOM.match(what)
            if m and tuple(map(int, m.groups()[:3])) == v.room:
                v.pos, v.came = tuple(map(int, m.groups()[4:])), f

    def problem(self):
        """why the log cannot be judged, or None"""
        if not self.visits:
            return "no room change lines: too little to say which scene it played"
        if not self.start and len(self.visits) == 1:
            return "it never left the title: nothing loaded" + (" (%s)" % "; ".join(self.slotkey) if self.slotkey else "")
        return None

    def start_text(self):
        s = self.start
        if not s:
            return "nothing loaded"
        if s[0] == "new game":
            return "new game"
        return "save %s, in room %d %d (entrance %d)" % ("slot ?" if s[1] is None else "%02d" % s[1], s[2], s[3], s[4])


def lost_text(lost):
    """the frames a log's copies were lost"""
    return ", ".join("%d-%s" % (a, "the end" if b is None else b) for a, b in lost)


def near(fa, va, fb, vb, tol):
    return min(abs(fa - fb), abs((fa - va.frame) - (fb - vb.frame))) <= tol


def first_room(a, b):
    return min([v.frame for g in (a, b) for v in g.visits[1:2]] or [0])


def pos_text(v):
    if v.pos:
        return "%d %d %d at %d" % (v.pos + (v.came,))
    return "~%d %d %d" % v.view if v.view else "-"


def compare(a, b, tol):
    """[(frame, what differs)], in the order of play"""
    out = []

    def diff(frame, text):
        out.append((frame, text))
    stop = min(a.end, b.end) - tol  # a fact later than this may be past the shorter run's end

    def cut(x):
        return x > stop
    if a.start and b.start:
        sa, sb = a.start, b.start
        if None in (sa + sb):  # a slot not known: the room alone
            sa, sb = sa[:1] + sa[2:], sb[:1] + sb[2:]
        if sa != sb:
            diff(first_room(a, b), "start: %s / %s" % (a.start_text(), b.start_text()))
    elif a.start != b.start:
        diff(first_room(a, b), "start: %s / %s" % (a.start_text(), b.start_text()))
    for i in range(max(len(a.visits), len(b.visits))):
        va = a.visits[i] if i < len(a.visits) else None
        vb = b.visits[i] if i < len(b.visits) else None
        if not va or not vb:
            v = va or vb
            if not cut(v.frame):
                diff(v.frame, "room %d %d at %d: only in %s" % (v.room[0], v.room[1], v.frame, "A" if va else "B"))
            break
        if va.room != vb.room:
            if cut(va.frame) and cut(vb.frame):
                break
            diff(min(va.frame, vb.frame), "room %d %d entrance %d / %d %d entrance %d" % (va.room + vb.room))
            if [v.room for v in a.visits[i + 1:i + 2]] == [v.room for v in b.visits[i + 1:i + 2]]:
                continue  # another save's room, then the same jump
            break
        name = "room %d %d" % va.room[:2]
        if i:
            pa, pb = a.visits[i - 1], b.visits[i - 1]
            if not near(va.frame, pa, vb.frame, pb, tol):
                diff(min(va.frame, vb.frame), "%s: entered at %d / %d" % (name, va.frame, vb.frame))
        if va.pos and vb.pos:
            pa, pb, t = va.pos, vb.pos, EXACT
        else:
            pa, pb, t = va.view, vb.view, SAMPLED
        if pa and pb and max(abs(x - y) for x, y in zip(pa, pb)) > t:
            diff(max(va.frame, vb.frame), "%s: first position %d %d %d / %d %d %d" % ((name,) + pa + pb))
        ea, eb = [list(x) for x in va.evm], [list(x) for x in vb.evm]
        for x in ea:
            y = next((y for y in eb if y[0] == x[0]), None)
            if y:
                eb.remove(y)
                if x[2] and y[2] and not near(x[1], va, y[1], vb, tol):
                    diff(min(x[1], y[1]), "%s: %s at %d / %d" % (name, x[0], x[1], y[1]))
            elif not cut(x[1]):
                diff(x[1], "%s: %s only in A" % (name, x[0]))
        for y in eb:
            if not cut(y[1]):
                diff(y[1], "%s: %s only in B" % (name, y[0]))
        if a.has_events and b.has_events:
            for k in range(max(len(va.events), len(vb.events))):
                x = va.events[k] if k < len(va.events) else None
                y = vb.events[k] if k < len(vb.events) else None
                if x and y and x[0] == y[0] and near(x[1], va, y[1], vb, tol):
                    continue
                if all(cut(z[1]) for z in (x, y) if z):
                    break
                diff(min(z[1] for z in (x, y) if z),
                     "%s: %s / %s" % (name, "%s at %d" % tuple(x) if x else "no event",
                                      "%s at %d" % tuple(y) if y else "no event"))
                break
    return out


def rows(logs):
    """the facts as rows: a label and a cell a log"""
    yield "start", [g.start_text() for g in logs]
    if any(g.slotkey for g in logs):
        yield "saveslot", ["; ".join(g.slotkey) or "-" for g in logs]
    for i in range(max(len(g.visits) for g in logs)):
        vs = [g.visits[i] if i < len(g.visits) else None for g in logs]
        yield "room", ["%d %d entrance %d at %d" % (v.room + (v.frame,)) if v else "-" for v in vs]
        if any(v and (v.pos or v.view) for v in vs):
            yield "  player", [pos_text(v) if v else "-" for v in vs]
        for k in range(max(len(v.evm) if v else 0 for v in vs)):
            yield "  evm", ["%s %s%d" % (v.evm[k][0], "at " if v.evm[k][2] else "after ", v.evm[k][1])
                            if v and k < len(v.evm) else "-" for v in vs]
        for k in range(max(len(v.events) if v else 0 for v in vs)):
            yield "  event", ["%s at %d" % (v.events[k][0][6:], v.events[k][1])
                              if v and k < len(v.events) else "-" for v in vs]
    yield "last frame", [str(g.end) for g in logs]


def report(logs, tol):
    names = [chr(65 + i) if i < 26 else str(i) for i in range(len(logs))]
    for n, g in zip(names, logs):
        print("%s = %s" % (n, g.path))
    table = [("", names)] + list(rows(logs)) if any(g.visits for g in logs) else []
    if table:
        w = [max(len(r[1][i]) for r in table) for i in range(len(logs))]
        for label, cells in table:
            print(("%-11s" % label + "  ".join(c.ljust(x) for c, x in zip(cells, w))).rstrip())
    rc = 0
    for n, g in zip(names, logs):
        for t in g.notes:
            print("note %s: %s" % (n, t))
        if g.problem():
            print("TOO LITTLE %s: %s" % (n, g.problem()))
            rc = 2
    for n, g in zip(names[1:], logs[1:]):
        if not logs[0].visits or not g.visits:
            continue
        d = compare(logs[0], g, tol)
        for _, t in d:
            print("DIFFERS %s %s: %s" % (names[0], n, t.replace("only in A", "only in " + names[0]).replace(
                "only in B", "only in " + n)))
        if d:
            print("%s and %s: the first difference is at frame ~%d" % (names[0], n, min(f for f, _ in d)))
            rc = 1
        elif not logs[0].problem() and not g.problem():
            print("same scene: %s and %s (up to frame %d, times within %d frames)" % (names[0], n,
                                                                                    min(logs[0].end, g.end), tol))
    for n, g in zip(names, logs):
        if g.lost:
            print("COPY FAILED %s: %s: the frame's copy failed (GS worker's frames %s): do not compare its counters "
                  "(gs.snap.pages, gpu.gsreads), repeat the run" % (n, g.path, lost_text(g.lost)))
            rc = rc or 3
    return rc


def selftest():
    new = """kh1-host: room change 3 at frame 8: world 0 room 0 area -1 entrance 0
kh1-host: room change 3 at frame 2530: world 8 room 7 area -1 entrance 63
kh1-facts: frame 2530: save slot 6: world 8 room 7 entrance 63
kh1-facts: frame 2600: room 8 7 entrance 63 asked 2530 player -418 0 288
kh1-host: goto: world 5 room 2 entrance 6 (area 17) asked for at frame 2836
kh1-host: room change 2 at frame 2836: world 5 room 2 area 17 entrance 6
kh1-host: room change 3 at frame 2838: world 5 room 2 area -1 entrance 6
kh1-facts: frame 2900: evm tz03_a.evm
kh1-host: loaded tz03_a.evm: 10 bytes at 0x1 (hash 0x1, in the index)
kh1-facts: frame 2950: event starts
kh1-facts: frame 3006: room 5 2 entrance 6 asked 2838 player 8386 0 -761
kh1-facts: frame 3400: event ends skipped
kh1-vita: 4500 frames: stop
"""
    old = """kh1-host: room change 3 at frame 24: world 0 room 0 area -1 entrance 0
kh1-host: room change 3 at frame 2551: world 1 room 1 area -1 entrance 5
kh1-host: goto: world 3 room 0 entrance 0 (area 2) asked for at frame 2883
kh1-host: room change 3 at frame 2885: world 3 room 0 area -1 entrance 0
kh1-skip: frame 2937: event starts
kh1-host: loaded tw01_t011.evm: 9 bytes at 0x1 (hash 0x1, in the index)
kh1-vita: view: player -1770 -240 650 (5 NaN words); eye
kh1-vita: 7000 frames: stop
"""
    title = "kh1-host: room change 3 at frame 8: world 0 room 0 area -1 entrance 0\nkh1-vita: 4500 frames: stop\n"

    fail = ("kh1-host: pipes: the frame's copy failed (no memory: the texels' copy, 256 KiB asked; snapchunk=1, 10880 KiB "
            "in chunks) at the GS worker's frame %d: the GPU frame on the GS worker until the copies can be had (the next "
            "try at frame %d)%s\n")
    again = ("kh1-host: pipes: the frame's copies again at the GS worker's frame 2969 (lost at 2909, 1 times so far): the "
             "GPU frame on the GPU thread\n")
    lost = new.replace("kh1-facts: frame 2950", fail % (2909, 2969, "") + again + "kh1-facts: frame 2950")
    tried = new + fail % (2909, 2969, "") + fail % (2969, 3089, "; a try failed")

    def shift(s, n):  # a console's later loads: every frame from 2,000 on but the stop's
        return re.sub(r"(frame |asked )(\d{4})", lambda m: m.group(1) + str(int(m.group(2)) + n), s)
    late = shift(new, 45)
    cases = [
        ("equal", new, new, 0), ("later loads", new, late, 0), ("old, equal", old, old, 0),
        ("another slot", new, new.replace("slot 6", "slot 7"), 1),
        ("another save's room", old, old.replace("world 1 room 1", "world 3 room 10"), 1),
        ("another evm", old, old.replace("t011", "t021"), 1),
        ("another position", new, new.replace("8386 0", "8300 0"), 1),
        ("old position", old, old.replace("-1770", "65"), 1),
        ("event gone", new, new.replace("kh1-facts: frame 2950: event starts\n", ""), 1),
        ("event ends 200 later", new, new.replace("frame 3400", "frame 3600"), 1),
        ("shorter run", new, new.replace("kh1-facts: frame 3400: event ends skipped\n", "").replace("4500", "3300"), 0),
        ("another room", new, new.replace("world 5 room 2", "world 5 room 3"), 1),
        ("only the title", title, title, 2), ("title against a scene", new, title, 1), ("empty", new, "", 2),
        ("old against new, same scene", new, re.sub(r"kh1-facts.*\n", "", new), 0),
        ("a frame's copy failed", new, lost, 3), ("in the first log", lost, new, 3), ("in both", lost, tried, 3),
        ("a copy failed, another scene", new, lost.replace("slot 6", "slot 7"), 1),
        ("a copy failed, only the title", title, title + fail % (900, 960, ""), 2),
    ]
    bad = 0
    for name, text, want in (("back", lost, "2909-2969"), ("never back", tried, "2909-the end"), ("none", new, "")):
        got = lost_text(Log("x", text).lost)
        if got != want:
            bad += 1
            print("FAIL copy failed, %s: %s, wanted %s" % (name, got, want))
    import contextlib
    import io
    for name, a, b, want in cases:
        o = io.StringIO()
        with contextlib.redirect_stdout(o):
            got = report([Log("a", a), Log("b", b)], 60)
        if got != want:
            bad += 1
            print("FAIL %s: exit %d, wanted %d\n%s" % (name, got, want, o.getvalue()))
    print("scene_facts selftest: %d of %d passed" % (len(cases) + 3 - bad, len(cases) + 3))
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("logs", nargs="*", metavar="kh1.log")
    ap.add_argument("--frames", type=int, default=60, help="frames a fact may be apart (default 60)")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if not a.logs:
        ap.error("no log given")
    logs = []
    for p in a.logs:
        try:
            with open(p, encoding="utf-8", errors="replace") as f:
                logs.append(Log(p, f.read()))
        except OSError as e:
            print("scene_facts: %s" % e, file=sys.stderr)
            return 2
    return report(logs, a.frames)


if __name__ == "__main__":
    sys.exit(main())
