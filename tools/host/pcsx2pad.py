#!/usr/bin/env python3
"""Play a host pad script (tests/host/pads/*.txt) in PCSX2 and dump memory at its frames (wm-native, 2026-11-11).

    python3 -I tools/host/pcsx2pad.py pnach > DATAPATH/cheats/SLPS-25198_CRC.pnach
    python3 -I tools/host/pcsx2pad.py run SCRIPT OUTDIR [--dump F[,F...]:ADDR:LEN ...] [--dumpwhen WADDR=VALUE:ADDR:LEN ...] [--frames N] [--pos N] [--state SLOT:FRAME] [--drop F,F...] [--keep] [--save SLOT] [--reads [--sstates DIR]] [--sock PATH]

The reference for docs/native-overlays.md's draft check: the same pad script on the host (KH1_HOST_PAD,
KH1_HOST_DUMP) and in PCSX2 on the same disc and memory card, memory compared at the same script frames.

How the pad gets in: `pnach` prints a PCSX2 cheat that puts a 36-instruction stub at 0x000F0000 (below the
ELF, unused by the game: checked zero after the field loads) and points func_0011f668's `jal scePad2Read`
(0x0011F708) at it. While the mailbox word at 0x000F1100 is 1 the stub copies the 6 bytes at 0x000F1104
(the buttons active low, then right x / y, left x / y) into the game's buffer, counts the read at 0x000F110C
and returns 32; otherwise it jumps on to scePad2Read (the keyboard). The cheat writes only code, every
vsync (place 1); this script writes the mailbox over PINE (EmuCore EnablePINE, a unix socket).

The script's clock: the host's frame is a vblank, so the clock is the emulated vsyncs since the game
started, counted at 0x000F1110 by the cheat itself (a continuous extended increment, applied once a vsync: the
game's own frame counters fall behind when it lags, and the emulator may run below full speed), held at a wait line (waittitle / waitcard / waitslots /
waitplayer: the same memory conditions as host/null/pad.c; waitword ADDR VALUE: the stub holds the game on the frame
the word equals VALUE, so the clock resumes on the same overlay frame as the host's) until its condition holds. A press is held
until the game has read it at least once (the field reads every other vblank), then released. `goto X Z
[R]` steers closed-loop: camera/view.c func_00124d58 turns the stick vector (x = left x, z = left y) by two
y rotations around a negated x, a reflection, so the world's angle is c - the stick's; c is learnt from the
last frame's movement (the host's steer() computes it from the camera instead). `goto vm K` is not supported.

--state SLOT:FRAME loads PCSX2's savestate SLOT (taken with this script at script frame FRAME, e.g. on the field
after the save loads: the title and load screens then need not be played each run) and starts the clock at FRAME.
--keep leaves the mailbox on at the end. --save SLOT takes PCSX2's savestate SLOT at the end (the last frame, or
--frames). --reads (with --state) times every press and --dump on the stub's pad-read count instead of vsyncs, each
done with the game held at that read, so two runs from one state are frame-exact (run_reads; overlay-verify).

--dumpwhen WADDR=VALUE:ADDR:LEN (several allowed, taken in order) dumps when the word at WADDR equals VALUE,
with the game held still: the stub compares the word at each pad read (the game frame's start, right after its
vsync wait) and, once equal, spins until the dump is done (mailbox +0x114 hold, +0x118 the watched address, +0x11C
the value). A plain --dump reads while the game runs (a 0x60800-byte dump spans ~6 vsyncs). Use a counter the
overlay keeps (wm.x's D_00F850F8 counts its frames from its start) to dump at the same overlay frame as the host's
KH1_HOST_DUMP: OUTDIR/dumpwhen-WADDR-VALUE-ADDR.bin.

--dump writes OUTDIR/dump-F-ADDR.bin (LEN bytes from ADDR at script frame F), the same bytes KH1_HOST_DUMP
prints on the host (tools/host/memcmp.py compares them). Frame times are approximate (one or two vblanks):
compare things that are steady at that frame. Not part of any build.
"""
import math
import os
import socket
import struct
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
VBLANKS = 0x000F1110  # a 16-bit count of the emulated vsyncs: the cheat's extended increment, applied each vsync
STUB = 0x000F0000
MBOX = 0x000F1100  # a page of its own: PCSX2 2.8.2 write-protects a code page it has run long (the stub's hold
# loop), and a PINE write to the mailbox in that page then killed it (bus error, overlay-verify 2026-11-12)
CALL = 0x0011F708  # func_0011f668's jal scePad2Read
PAD2READ = 0x00268CE8

BITS = dict(SELECT=0x0001, L3=0x0002, R3=0x0004, START=0x0008, UP=0x0010, RIGHT=0x0020, DOWN=0x0040,
            LEFT=0x0080, L2=0x0100, R2=0x0200, L1=0x0400, R1=0x0800, TRIANGLE=0x1000, CIRCLE=0x2000,
            CROSS=0x4000, SQUARE=0x8000)


def stub_words():
    """The stub at STUB (t0 = 0x000F0000; the mailbox's fields at MBOX + 0x00 enabled, + 0x04 the six bytes, + 0x0C
    reads counted, + 0x10 vsyncs (the cheat's 16-bit count), + 0x14 held, + 0x18 a watched word's address, + 0x1C its
    value, + 0x20 a hold's length in vsyncs, + 0x24 the vsync count the hold ends at)."""
    m = MBOX - 0x000F0000

    def i(op, rs, rt, imm):
        return op << 26 | rs << 21 | rt << 16 | (imm & 0xFFFF)

    T0, T1, T2, T3, T4, T5, T6, T7 = 8, 9, 10, 11, 12, 13, 14, 15
    LW, LHU, LBU, SW, SH, SB, ADDIU, ANDI, BEQ, BNE = 0x23, 0x25, 0x24, 0x2B, 0x29, 0x28, 0x09, 0x0C, 0x04, 0x05
    w = [0x3C08000F,                      # 0  lui t0, 0x000F
         i(LW, T0, T5, m + 0x18),         # 1  lw t5, watch(t0)        a watched word's address (0: none)
         i(BEQ, T5, 0, 23 - 3),           # 2  beq t5, zero, mail
         0,
         i(LW, T5, T6, 0),                # 4  lw t6, 0(t5)
         i(LW, T0, T7, m + 0x1C),         # 5  lw t7, value(t0)
         i(BNE, T6, T7, 23 - 7),          # 6  bne t6, t7, mail
         0,
         i(ADDIU, 0, T6, 1),              # 8  there: held = 1
         i(SW, T0, T6, m + 0x14),
         i(SW, T0, 0, m + 0x18),          # 10 once
         i(LHU, T0, T7, m + 0x10),        # 11 the hold ends at vsyncs + length
         i(LHU, T0, T6, m + 0x20),
         T7 << 21 | T6 << 16 | T7 << 11 | 0x21,  # addu t7, t7, t6
         i(SH, T0, T7, m + 0x24),
         i(LW, T0, T5, m + 0x14),         # 15 hold: spin while the driver has not cleared held...
         i(BNE, T5, 0, 15 - 17),
         i(LHU, T0, T6, m + 0x10),        # 17 (delay)
         i(LHU, T0, T7, m + 0x24),        # ... or the vsync count is short of the end (16-bit)
         T6 << 21 | T7 << 16 | T6 << 11 | 0x23,  # subu t6, t6, t7
         i(ANDI, T6, T6, 0x8000),
         i(BNE, T6, 0, 15 - 22),
         0,
         i(LW, T0, T1, m + 0x00),         # 23 mail: the mailbox enabled?
         i(BEQ, T1, 0, 43 - 25),          #    beq t1, zero, real
         i(ADDIU, T0, T2, m + 0x04),      #    (delay) the bytes
         i(LW, T0, T3, m + 0x0C),
         i(ADDIU, T3, T3, 1),
         i(SW, T0, T3, m + 0x0C)]         #    reads counted
    for k in range(6):
        w += [i(LBU, T2, T4, k),          # lbu t4, k(t2)
              i(SB, 5, T4, k)]            # sb t4, k(a1)
    w += [0x03E00008,                     # 41 jr ra
          0x24020020,                     #    addiu v0, zero, 32 (delay)
          0x08000000 | (PAD2READ >> 2),   # 43 real: j scePad2Read
          0x00000000]
    assert len(w) == 45
    return w


def pnach():
    print("gametitle=Kingdom Hearts Final Mix (kh1-vita tools/host/pcsx2pad.py pad mailbox)")
    print("[pcsx2pad]")
    print("author=kh1-vita")
    print("description=func_0011f668 reads the pad from the mailbox at 0x000F1100 while it is enabled")
    for i, w in enumerate(stub_words()):
        print("patch=1,EE,%08X,word,%08X" % (STUB + 4 * i, w))
    print("patch=1,EE,%08X,word,%08X" % (CALL, 0x0C000000 | (STUB >> 2)))
    print("patch=1,EE,30200001,extended,%08X" % VBLANKS)  # 16-bit increment by 1, every vsync


class Pine:
    """PCSX2's PINE protocol: [u32 size][op u8][args] in, [u32 size][u8 0 ok][results] out."""

    def __init__(self, path, timeout=None):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.settimeout(timeout)
        self.s.connect(path)

    def _call(self, body):
        self.s.sendall(struct.pack("<I", len(body) + 4) + body)
        hdr = self._recv(4)
        n = struct.unpack("<I", hdr)[0]
        rep = self._recv(n - 4)
        if rep[0] != 0:
            raise IOError("PINE error")
        return rep[1:]

    def _recv(self, n):
        b = b""
        while len(b) < n:
            c = self.s.recv(n - len(b))
            if not c:
                raise IOError("PINE closed")
            b += c
        return b

    def read32(self, a):
        return struct.unpack("<I", self._call(struct.pack("<BI", 2, a)))[0]

    def write32(self, a, v):
        self._call(struct.pack("<BII", 6, a, v & 0xFFFFFFFF))

    def write8s(self, a, bs):
        self._call(b"".join(struct.pack("<BIB", 4, a + i, x) for i, x in enumerate(bs)))

    def read(self, a, n):
        """n bytes from a (a and n multiples of 8), in batches of Read64"""
        out = []
        step = 8192 * 8  # 40000 x 8 crashed PCSX2 2.8.2 now and then (bus error, overlay-verify)
        for base in range(a, a + n, step):
            k = min(step, a + n - base) // 8
            out.append(self._call(b"".join(struct.pack("<BI", 3, base + 8 * i) for i in range(k))))
        return b"".join(out)

    def status(self):
        return struct.unpack("<I", self._call(struct.pack("<B", 0xF)))[0]


SENTINEL = MBOX + 0x2C  # a word no savestate of ours holds anything but 0 in


def load_state(p, slot):
    """PINE's LoadState returns before PCSX2 has loaded it: write a sentinel the state overwrites, wait for that,
    so the driver's first mailbox writes are not lost under the state's own mailbox (overlay-verify)."""
    p.write32(SENTINEL, 0x5AFE5AFE)
    p.s.settimeout(60)
    p._call(struct.pack("<BB", 0xA, slot))
    p.s.settimeout(None)
    for _ in range(600):
        if p.read32(SENTINEL) != 0x5AFE5AFE:
            break
        time.sleep(0.1)
    else:
        raise SystemExit("PCSX2 did not load state %d" % slot)
    time.sleep(0.5)


def f32(p, a):
    return struct.unpack("<f", struct.pack("<I", p.read32(a)))[0]


# the wait lines' conditions (host/null/pad.c waited())
def waited(p, kind):
    if kind == "waitplayer":
        return p.read32(0x002E26A0) != 0
    if kind == "waitslots":
        return p.read32(0x006437DC) == 19
    if kind == "waitcard":
        return p.read32(0x00425C28) != 3
    if kind == "waittitle":  # dktitle.x's state 27 and the fade done (the host also checks dktitle.x is loaded)
        return p.read32(0x00F2C708) == 27 and p.read32(0x002BC07C) == 128
    raise ValueError(kind)


def parse(path, drop=()):
    lines = []
    for ln in open(path):
        ln = ln.split("#")[0].split()
        if not ln:
            continue
        L = dict(frame=int(ln[0], 0), buttons=0, stick=[128] * 4, wait=None, goto=None, end=False)
        if L["frame"] in drop:
            continue
        w = ln[1]
        rest = ln[2:]
        if w == "end":
            L["end"] = True
        else:
            if w != "-":
                L["buttons"] = int(w, 0) if w[0].isdigit() else sum(BITS[x] for x in w.split("+"))
            if rest and rest[0] == "waitword":
                L["wait"] = "waitword"
                L["word"] = (int(rest[1], 0), int(rest[2], 0))
            elif rest and rest[0].startswith("wait"):
                L["wait"] = rest[0]
            elif rest and rest[0] == "goto":
                if rest[1] == "vm":
                    raise SystemExit("goto vm is not supported here")
                L["goto"] = (float(rest[1]), float(rest[2]), float(rest[3]) if len(rest) > 3 else 16.0)
            elif rest and rest[0] in ("summon", "fx"):
                raise SystemExit("%s is host-only" % rest[0])
            elif rest:
                L["stick"] = [int(x, 0) for x in rest]
        lines.append(L)
    return lines


class Steer:
    def __init__(self):
        self.c = 0.0  # world angle + stick angle, learnt
        self.last = None

    def stick(self, p, gx, gz, r):
        pl = p.read32(0x002E26A0)
        if not pl:
            self.last = None
            return 128, 128
        x, z = f32(p, pl + 0x10), f32(p, pl + 0x18)
        dx, dz = gx - x, gz - z
        if math.hypot(dx, dz) <= r:
            self.last = None
            return 128, 128
        if self.last:
            lx, lz, a = self.last
            mx, mz = x - lx, z - lz
            if math.hypot(mx, mz) > 1.0:
                self.c = math.atan2(mz, mx) + a
        want = math.atan2(dz, dx)
        a = self.c - want
        self.last = (x, z, a)
        return int(128 + 127 * math.cos(a)), int(128 + 127 * math.sin(a))


def run(script, outdir, dumps, frames, sock, posevery=0, keep=False, state=None, start=0, dumpwhen=(), drop=(), save=None):
    os.makedirs(outdir, exist_ok=True)
    lines = parse(script, drop)
    log = open(os.path.join(outdir, "pcsx2pad.log"), "w")

    def say(s):
        log.write(s + "\n")
        log.flush()
        print(s, flush=True)

    for tries in range(240):  # the VM boots and the cheat goes in when the game starts (PINE may not answer before)
        p = None
        try:
            p = Pine(sock, 2.0)
            if all(p.read32(STUB + 4 * i) == w for i, w in enumerate(stub_words())):
                p.s.settimeout(None)
                break
        except (IOError, OSError):
            pass
        if p:
            p.s.close()
        time.sleep(0.5)
    else:
        raise SystemExit("the pad stub is not in memory: is the pnach enabled (EnableCheats, [Cheats] Enable)?")
    if p.read32(CALL) != 0x0C000000 | (STUB >> 2):  # noqa (checked with the stub above)
        raise SystemExit("func_0011f668's call is not patched")
    if state is not None:  # a savestate taken at script frame `start` (its slot in PCSX2's sstates)
        load_state(p, state)
    p.write8s(MBOX + 4, [0xFF, 0xFF, 128, 128, 128, 128])
    p.write32(MBOX, 1)
    clock = [start, p.read32(VBLANKS) & 0xFFFF]

    def vblanks():  # summed deltas: the word restarts while the game boots
        v = p.read32(VBLANKS) & 0xFFFF
        d = (v - clock[1]) & 0xFFFF
        clock[1] = v
        if d < 1000:
            clock[0] += d
        return clock[0]

    held = 0.0  # vblanks the wait lines held the clock
    cur = -1
    while cur + 1 < len(lines) and lines[cur + 1]["frame"] < start:  # done before the state was taken
        cur += 1
    pending = []  # dumps not done yet
    for d in dumps:
        for f in d[0]:
            if f < start:
                continue
            pending.append((f, d[1], d[2]))
    pending.sort()
    whens = list(dumpwhen)

    def arm():
        if whens:
            p.write32(MBOX + 0x1C, whens[0][1])
            p.write32(MBOX + 0x18, whens[0][0])

    p.write32(MBOX + 0x14, 0)
    p.write32(MBOX + 0x20, 0)  # holds end when the driver clears them
    arm()
    steer = Steer()
    sent = None
    reads_at_press = None
    waiting = None
    nextpos = (start // posevery + 1) * posevery if posevery else 0
    while True:
        now = vblanks()
        fr = now - held
        k = cur
        while k + 1 < len(lines) and lines[k + 1]["frame"] <= fr:
            k += 1
            if lines[k]["wait"] or lines[k]["goto"]:
                break
        L = lines[k] if k >= 0 else None
        if L and L["wait"] == "waitword" and waiting != -2 - k:
            # the stub holds the game on the frame the word equals the value; the clock resumes there
            if waiting != k:
                say("frame %d: waits (word %08x == %#x)" % (int(fr), L["word"][0], L["word"][1]))
                waiting = k
                p.write32(MBOX + 0x14, 0)
                p.write32(MBOX + 0x1C, L["word"][1])
                p.write32(MBOX + 0x18, L["word"][0])
            held = now - L["frame"]
            fr = L["frame"]
            if p.read32(MBOX + 0x14):
                say("frame %d: wait over (real %d)" % (int(fr), int(now)))
                waiting = -2 - k
                arm()
                p.write32(MBOX + 0x14, 0)
            else:
                time.sleep(0.002)
                continue
        elif L and L["wait"] and L["wait"] != "waitword" and not waited(p, L["wait"]):
            if waiting != k:
                say("frame %d: waits (%s)" % (int(fr), L["wait"]))
                waiting = k
            held = now - L["frame"]
            fr = L["frame"]
        elif waiting is not None and waiting == k:
            say("frame %d: wait over (real %d)" % (int(fr), int(now)))
            waiting = -1
        if k != cur:
            # a press must be read at least once before the next line releases it
            if sent and sent[0] and reads_at_press is not None and p.read32(MBOX + 12) == reads_at_press:
                time.sleep(0.002)
                continue
            cur = k
        if L and L["end"]:
            break
        b = L["buttons"] if L else 0
        st = list(L["stick"]) if L else [128] * 4
        if L and L["goto"]:
            st[2], st[3] = steer.stick(p, *L["goto"])
        want = (b, tuple(st))
        if want != sent:
            v = (~b) & 0xFFFF
            p.write8s(MBOX + 4, [v & 0xFF, v >> 8] + st)
            reads_at_press = p.read32(MBOX + 12)
            if b != (sent[0] if sent else 0):
                say("frame %d: pad %04x %s" % (int(fr), b, st))
            sent = want
        if whens and not (L and L["wait"] == "waitword" and waiting == k) and p.read32(MBOX + 0x14):
            wa, wv, a, n = whens.pop(0)
            data = p.read(a, n)
            open(os.path.join(outdir, "dumpwhen-%08x-%x-%08x.bin" % (wa, wv, a)), "wb").write(data)
            say("frame %d: dump %08x+%x held at [%08x] == %#x" % (int(fr), a, n, wa, wv))
            arm()
            p.write32(MBOX + 0x14, 0)
        while pending and pending[0][0] <= fr:
            f, a, n = pending.pop(0)
            data = p.read(a, n)
            open(os.path.join(outdir, "dump-%d-%08x.bin" % (f, a)), "wb").write(data)
            say("frame %d: dump %08x+%x (asked for %d)" % (int(fr), a, n, f))
        if posevery and fr >= nextpos:
            nextpos += posevery
            pl = p.read32(0x002E26A0)
            if pl:
                say("frame %d: pos %.1f %.1f %.1f" % (int(fr), f32(p, pl + 0x10), f32(p, pl + 0x14), f32(p, pl + 0x18)))
        if frames and fr >= frames:
            break
        time.sleep(0.004 if not (L and L["goto"]) else 0.016)
    if save is not None:  # --save SLOT: PCSX2's savestate SLOT here (for --state, or --reads runs from it)
        p.write32(MBOX, 0)  # the mailbox off in the state: a --reads run starts its read count from the state's
        p.s.settimeout(120)
        p._call(struct.pack("<BB", 0x9, save))
        p.s.settimeout(None)
        time.sleep(5)  # PCSX2 writes it on its own thread: give it time before anyone quits PCSX2
        say("frame %d: saved state %d" % (int(vblanks() - held), save))
    if not keep:
        p.write32(MBOX, 0)
    say("done at frame %d" % int(vblanks() - held))


SNAP_SLOT = 9  # the savestate slot --reads dumps go through
HOLD_PRESS = 6  # a --reads hold's length in emulated vsyncs: a press
HOLD_SNAP = 300  # a savestate (PCSX2 writes one in ~2-4 s)
SNAP_AT = 8  # the vsync of the hold a savestate is asked for after


def snapshot(p, sstates, out):
    """Save PCSX2's state to SNAP_SLOT (the game held), wait for the file, copy it to out."""
    import shutil
    import zipfile
    path = [os.path.join(sstates, f) for f in os.listdir(sstates) if f.endswith(".%02d.p2s" % SNAP_SLOT)]
    before = os.path.getmtime(path[0]) if path else 0
    # ask right after vsync SNAP_AT of the hold: PCSX2 saves at a vsync, and the game's other threads (and VU1)
    # run on while the stub holds the main one, so the state must be taken on the same vsync in every run
    end = p.read32(MBOX + 0x24) & 0xFFFF
    want = (end - p.read32(MBOX + 0x20) + SNAP_AT) & 0xFFFF
    while (p.read32(VBLANKS) - want) & 0x8000:
        time.sleep(0.001)
    p.s.settimeout(120)
    p._call(struct.pack("<BB", 0x9, SNAP_SLOT))
    p.s.settimeout(None)
    for _ in range(1200):
        path = [os.path.join(sstates, f) for f in os.listdir(sstates) if f.endswith(".%02d.p2s" % SNAP_SLOT)]
        if path and os.path.getmtime(path[0]) > before:
            try:
                with zipfile.ZipFile(path[0]) as z:
                    if "eeMemory.bin" in z.namelist():
                        break
            except (zipfile.BadZipFile, OSError):
                pass
        time.sleep(0.25)
    else:
        raise SystemExit("PCSX2 wrote no savestate in %s" % sstates)
    time.sleep(0.5)
    shutil.copyfile(path[0], out)
    with zipfile.ZipFile(out) as z:  # the vsync it holds, from the hold's start
        ee = z.read("eeMemory.bin")
    at = (struct.unpack_from("<H", ee, VBLANKS)[0] - want + SNAP_AT) & 0xFFFF
    return at


def run_reads(script, outdir, dumps, frames, sock, state, start, drop=(), save=None, sstates=None):
    """--reads (overlay-verify, 2026-11-12): from a savestate, every press and dump on a pad-read count.

    The vsync clock is not exact enough to compare two runs: after the stub has held the game (a dump), a press
    can land one game frame earlier or later, by how many vsyncs the hold took. Here script frame F is the stub's
    read count (MBOX + 12, one a game frame) r0 + (F - start + 1) // 2, where r0 is its count when the state is
    loaded, and each press or dump is done with the game held at that read (the stub's watch on MBOX + 12): the new
    buttons go into that very read. Two runs from the same state then see the same input on the same game frames.
    Wait lines are skipped (the state is past them), goto lines are refused. The state should be one --reads took
    with --save (it is held, so the game does not run between the load and the first event). A --dump at frame F saves the state
    there as OUTDIR/state-F.p2s (--sstates: PCSX2's savestate folder); tools/host/draftab.py cmp compares them."""
    os.makedirs(outdir, exist_ok=True)
    log = open(os.path.join(outdir, "pcsx2pad.log"), "w")

    def say(s):
        log.write(s + "\n")
        log.flush()
        print(s, flush=True)

    for tries in range(240):
        p = None
        try:
            p = Pine(sock, 2.0)
            if all(p.read32(STUB + 4 * i) == w for i, w in enumerate(stub_words())):
                p.s.settimeout(None)
                break
        except (IOError, OSError):
            pass
        if p:
            p.s.close()
        time.sleep(0.5)
    else:
        raise SystemExit("the pad stub is not in memory: is the pnach enabled?")
    load_state(p, state)
    # a state taken during a hold (--reads' own --save) comes back held: the game waits in the stub until the first
    # event is armed, so every run starts on the same vsync. A state taken while the game ran (run's --save) lets it
    # run on, mailbox off, for however long the driver takes to get here: not exact.
    held0 = p.read32(MBOX + 0x14) != 0
    p.write32(MBOX + 0x18, 0)
    if not held0:
        p.write32(MBOX + 0x14, 0)
    p.write8s(MBOX + 4, [0xFF, 0xFF, 128, 128, 128, 128])
    r0 = p.read32(MBOX + 12)
    if sstates:  # the count the state holds: the live one has moved on if the state's mailbox was on
        import zipfile
        f = [x for x in os.listdir(sstates) if x.endswith(".%02d.p2s" % state)]
        with zipfile.ZipFile(os.path.join(sstates, f[0])) as z:
            ee = z.read("eeMemory.bin")
        r0 = struct.unpack_from("<I", ee, MBOX + 12)[0]
        if held0:  # the hold ends HOLD_SNAP vsyncs after the state's own count, however long the driver takes
            p.write32(MBOX + 0x24, (struct.unpack_from("<H", ee, VBLANKS)[0] + HOLD_SNAP) & 0xFFFF)
    p.write32(MBOX, 1)
    events = {}  # read count -> [("pad", buttons, stick) | ("dump", F, addr, n) | ("end",)]
    for L in parse(script, drop):
        if L["frame"] < start or L["wait"]:
            continue
        if L["goto"]:
            raise SystemExit("goto is not supported with --reads (frame %d)" % L["frame"])
        r = r0 + (L["frame"] - start + 1) // 2
        events.setdefault(r, []).append(("end",) if L["end"] else ("pad", L["frame"], L["buttons"], L["stick"]))
    if dumps and not sstates:
        raise SystemExit("--dump with --reads needs --sstates DIR (PCSX2's savestate folder)")
    for fs, a, n in dumps:
        for f in fs:
            if f >= start:
                events.setdefault(r0 + (f - start + 1) // 2, []).append(("dump", f, a, n))
    if frames:
        events.setdefault(r0 + (frames - start + 1) // 2, []).append(("end",))
    say("reads: state %d at frame %d, read count %d, %d events%s" % (state, start, r0, len(events), "" if held0 else
        " (the state was not taken in a hold: the game ran between the load and the first event, this run is not exact)"))
    if events and min(events) <= r0 and held0:
        raise SystemExit("the first event must come after the state's read (frame > %d)" % (start + 1))
    if events and p.read32(MBOX + 12) >= min(events):
        raise SystemExit("the game ran past read %d (the first event) before it could be armed" % min(events))
    sent = None
    done = False
    late = 0
    for r in sorted(events):
        # the hold lasts HOLD_SNAP / HOLD_PRESS emulated vsyncs whatever the driver's speed (the game counts the
        # vsyncs a frame took, so a hold of another length would change what it does next)
        snap = any(ev[0] == "dump" for ev in events[r])
        p.write32(MBOX + 0x20, HOLD_SNAP if snap else HOLD_PRESS)
        p.write32(MBOX + 0x1C, r)
        p.write32(MBOX + 0x18, MBOX + 12)  # hold the game when the count equals r (the stub clears the watch)
        if held0:  # the state's own hold ends now that the first event is armed
            if not (p.read32(VBLANKS) - p.read32(MBOX + 0x24)) & 0x8000:
                say("the driver armed the first event after the state's hold ended: this run is not exact")
            p.write32(MBOX + 0x14, 0)
            held0 = False
            while not p.read32(MBOX + 0x14) and p.read32(MBOX + 12) == r0:
                time.sleep(0.002)
        while not p.read32(MBOX + 0x14):
            time.sleep(0.002)
        for ev in events[r]:
            if ev[0] == "pad":
                b, st = ev[2], list(ev[3])
                if (b, st) != sent:
                    v = (~b) & 0xFFFF
                    p.write8s(MBOX + 4, [v & 0xFF, v >> 8] + st)
                    if b != (sent[0] if sent else 0):
                        say("read %d (frame %d): pad %04x %s" % (r, ev[1], b, st))
                    sent = (b, st)
            elif ev[0] == "dump":
                # a savestate (all of EE RAM, VU / GS memory and a screenshot), not PINE reads: PCSX2 2.8.2 died
                # (bus error) in long Read64 runs now and then. Taken once a frame, whatever ADDR:LEN asked for.
                out = os.path.join(outdir, "state-%d.p2s" % ev[1])
                if not os.path.exists(out):
                    at = snapshot(p, sstates, out)
                    say("read %d (frame %d): state saved at vsync %d of the hold" % (r, ev[1], at))
            else:
                done = True
        over = (p.read32(VBLANKS) - p.read32(MBOX + 0x24)) & 0xFFFF
        if over and over < 0x8000:
            late += over
            say("read %d: the driver took %d vsyncs past the hold: this run is not exact" % (r, over))
        if done:
            if save is not None:
                p.s.settimeout(120)
                p._call(struct.pack("<BB", 0x9, save))
                p.s.settimeout(None)
                time.sleep(5)
                say("read %d: saved state %d" % (r, save))
            p.write32(MBOX + 0x14, 0)
            break
        p.write32(MBOX + 0x14, 0)
    say("done at read %d%s" % (p.read32(MBOX + 12), ", %d vsyncs late" % late if late else ", exact"))


def main():
    a = sys.argv[1:]
    if not a or a[0] not in ("pnach", "run"):
        sys.exit(__doc__)
    if a[0] == "pnach":
        return pnach()
    script, outdir = a[1], a[2]
    dumps, frames, pos, keep, state, start, when, drop = [], 0, 0, False, None, 0, [], set()
    reads, save, sstates = False, None, None
    sock = os.path.join(os.environ.get("TMPDIR", "/tmp"), "pcsx2.sock.28111")
    i = 3
    while i < len(a):
        if a[i] == "--dump":
            fs, addr, n = a[i + 1].split(":")
            dumps.append(([int(x) for x in fs.split(",")], int(addr, 16), int(n, 0)))
            i += 2
        elif a[i] == "--frames":
            frames = int(a[i + 1])
            i += 2
        elif a[i] == "--drop":  # script lines (by frame) PCSX2 skips: the real card's load list opens on the newest save
            drop |= set(int(x) for x in a[i + 1].split(","))
            i += 2
        elif a[i] == "--dumpwhen":
            w, addr, n = a[i + 1].split(":")
            wa, wv = w.split("=")
            when.append((int(wa, 16), int(wv, 0), int(addr, 16), int(n, 0)))
            i += 2
        elif a[i] == "--state":  # --state SLOT:FRAME
            state, start = (int(x) for x in a[i + 1].split(":"))
            i += 2
        elif a[i] == "--reads":
            reads = True
            i += 1
        elif a[i] == "--sstates":
            sstates = a[i + 1]
            i += 2
        elif a[i] == "--save":
            save = int(a[i + 1])
            i += 2
        elif a[i] == "--keep":
            keep = True
            i += 1
        elif a[i] == "--pos":
            pos = int(a[i + 1])
            i += 2
        elif a[i] == "--sock":
            sock = a[i + 1]
            i += 2
        else:
            sys.exit("unknown option %s" % a[i])
    if reads:
        if state is None or when:
            sys.exit("--reads needs --state and takes --dump, not --dumpwhen")
        return run_reads(script, outdir, dumps, frames, sock, state, start, drop, save, sstates)
    run(script, outdir, dumps, frames, sock, pos, keep, state, start, when, drop, save)


if __name__ == "__main__":
    main()
