#!/usr/bin/env python3
"""Play a host pad script (tests/host/pads/*.txt) in PCSX2 and dump memory at its frames (wm-native, 2026-11-11).

    python3 -I tools/host/pcsx2pad.py pnach > DATAPATH/cheats/SLPS-25198_CRC.pnach
    python3 -I tools/host/pcsx2pad.py run SCRIPT OUTDIR [--dump F[,F...]:ADDR:LEN ...] [--dumpwhen WADDR=VALUE:ADDR:LEN ...] [--frames N] [--pos N] [--state SLOT:FRAME] [--drop F,F...] [--keep] [--sock PATH]

The reference for docs/native-overlays.md's draft check: the same pad script on the host (KH1_HOST_PAD,
KH1_HOST_DUMP) and in PCSX2 on the same disc and memory card, memory compared at the same script frames.

How the pad gets in: `pnach` prints a PCSX2 cheat that puts a 36-instruction stub at 0x000F0000 (below the
ELF, unused by the game: checked zero after the field loads) and points func_0011f668's `jal scePad2Read`
(0x0011F708) at it. While the mailbox word at 0x000F0100 is 1 the stub copies the 6 bytes at 0x000F0104
(the buttons active low, then right x / y, left x / y) into the game's buffer, counts the read at 0x000F010C
and returns 32; otherwise it jumps on to scePad2Read (the keyboard). The cheat writes only code, every
vsync (place 1); this script writes the mailbox over PINE (EmuCore EnablePINE, a unix socket).

The script's clock: the host's frame is a vblank, so the clock is the emulated vsyncs since the game
started, counted at 0x000F0110 by the cheat itself (a continuous extended increment, applied once a vsync: the
game's own frame counters fall behind when it lags, and the emulator may run below full speed), held at a wait line (waittitle / waitcard / waitslots /
waitplayer: the same memory conditions as host/null/pad.c; waitword ADDR VALUE: the stub holds the game on the frame
the word equals VALUE, so the clock resumes on the same overlay frame as the host's) until its condition holds. A press is held
until the game has read it at least once (the field reads every other vblank), then released. `goto X Z
[R]` steers closed-loop: camera/view.c func_00124d58 turns the stick vector (x = left x, z = left y) by two
y rotations around a negated x, a reflection, so the world's angle is c - the stick's; c is learnt from the
last frame's movement (the host's steer() computes it from the camera instead). `goto vm K` is not supported.

--state SLOT:FRAME loads PCSX2's savestate SLOT (taken with this script at script frame FRAME, e.g. on the field
after the save loads: the title and load screens then need not be played each run) and starts the clock at FRAME.
--keep leaves the mailbox on at the end.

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
VBLANKS = 0x000F0110  # a 16-bit count of the emulated vsyncs: the cheat's extended increment, applied each vsync
STUB = 0x000F0000
MBOX = 0x000F0100
CALL = 0x0011F708  # func_0011f668's jal scePad2Read
PAD2READ = 0x00268CE8

BITS = dict(SELECT=0x0001, L3=0x0002, R3=0x0004, START=0x0008, UP=0x0010, RIGHT=0x0020, DOWN=0x0040,
            LEFT=0x0080, L2=0x0100, R2=0x0200, L1=0x0400, R1=0x0800, TRIANGLE=0x1000, CIRCLE=0x2000,
            CROSS=0x4000, SQUARE=0x8000)


def stub_words():
    w = [0x3C08000F,  # lui t0, 0x000F
         0x8D0D0118,  # lw t5, 0x118(t0)       a watched word's address (0: none)
         0x11A00008,  # beq t5, zero, hold
         0x00000000,
         0x8DAE0000,  # lw t6, 0(t5)
         0x8D0F011C,  # lw t7, 0x11c(t0)       the value it is waited for
         0x15CF0004,  # bne t6, t7, hold
         0x00000000,
         0x240E0001,  # addiu t6, zero, 1
         0xAD0E0114,  # sw t6, 0x114(t0)       there: hold the game here
         0xAD000118,  # sw zero, 0x118(t0)     once
         0x8D0D0114,  # hold: lw t5, 0x114(t0)
         0x15A0FFFE,  # bne t5, zero, hold     spin while held (the driver dumps, then clears it)
         0x00000000,
         0x8D090100,  # lw t1, 0x100(t0)       mailbox enabled?
         0x11200012,  # beq t1, zero, real
         0x250A0104,  # addiu t2, t0, 0x104   (delay) the bytes
         0x8D0B010C,  # lw t3, 0x10c(t0)
         0x256B0001,  # addiu t3, t3, 1
         0xAD0B010C]  # sw t3, 0x10c(t0)       reads counted
    for i in range(6):
        w += [0x914C0000 | i,  # lbu t4, i(t2)
              0xA0AC0000 | i]  # sb t4, i(a1)
    w += [0x03E00008,  # jr ra
          0x24020020,  # addiu v0, zero, 32 (delay)
          0x08000000 | (PAD2READ >> 2),  # real: j scePad2Read
          0x00000000]
    return w


def pnach():
    print("gametitle=Kingdom Hearts Final Mix (kh1-vita tools/host/pcsx2pad.py pad mailbox)")
    print("[pcsx2pad]")
    print("author=kh1-vita")
    print("description=func_0011f668 reads the pad from the mailbox at 0x000F0100 while it is enabled")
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
        step = 40000 * 8
        for base in range(a, a + n, step):
            k = min(step, a + n - base) // 8
            out.append(self._call(b"".join(struct.pack("<BI", 3, base + 8 * i) for i in range(k))))
        return b"".join(out)

    def status(self):
        return struct.unpack("<I", self._call(struct.pack("<B", 0xF)))[0]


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


def run(script, outdir, dumps, frames, sock, posevery=0, keep=False, state=None, start=0, dumpwhen=(), drop=()):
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
        p.s.settimeout(60)
        p._call(struct.pack("<BB", 0xA, state))
        time.sleep(2)
        p.s.settimeout(None)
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
    if not keep:
        p.write32(MBOX, 0)
    say("done at frame %d" % int(vblanks() - held))


def main():
    a = sys.argv[1:]
    if not a or a[0] not in ("pnach", "run"):
        sys.exit(__doc__)
    if a[0] == "pnach":
        return pnach()
    script, outdir = a[1], a[2]
    dumps, frames, pos, keep, state, start, when, drop = [], 0, 0, False, None, 0, [], set()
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
    run(script, outdir, dumps, frames, sock, pos, keep, state, start, when, drop)


if __name__ == "__main__":
    main()
