#!/usr/bin/env python3
"""The largest index the game's own data gives to a few tables (issue 523, docs/decomp-overreads.md).

  python3 -I tools/host/idxmax.py DISC.iso [DISC2.iso ...] [--jobs 3]
  python3 -I tools/host/idxmax.py --selftest        # made-up input, no game file

overreads.py finds the tables whose reader does not check its index. For the ones whose index comes from
the disc this tool reads the disc and prints the largest and smallest index per table, how much it looked at, and a
count of its own taken another way. It prints numbers and file names only, never the data. Exit code 1 means an index
outside a table, or a count that does not agree.

Where each index comes from (decomp/src unless another path is given):

  D_003514E8  obj/class1b.nostrict.c:274: byte 3 of an item's record. Table 1 of btltbl.bin (ITEMS below).
  D_002E2FCF  obj/objfx.c:104: byte 7 (an item's number) of a command record whose byte 6 is 3, table 0 of btltbl.bin.
              An item's command is its number + 30 (game/cmdmenu.nostrict.c), and only items of kind 0 get into a
              party member's item slots, or an item a script puts there (library function 416). The party AI's own
              numbers are two tables in the ELF and the constants 3 and 6.
  D_0030884F  game/objreq.nostrict.c:272: the low half of word 1 of a sound event, a 16-byte key of a track 0x6000N of
              a motion (model/motion.nostrict.c func_00164f18). Motions are listed by MMTN chunks.
  D_00469FC8  util/decode.c:32: byte 0 of a packed block: the gummi help's pictures (wm.x, gb.x) and the movies' sound
              packets of type 0x50 / 0x51 (dkmovie.x func_00f260c0).
  D_00494C00  gfx/grideff.c:633, 645: the first operand of the script library functions 542 and 543.
  D_00494AA0, D_00494B20  gfx/grideff.c:409, 431: one more per run of cells with one group number (map file, section 1);
              the first key is 0 only for a cell without a group.

A script's operand is read back from the pushes before the call. One that is computed is followed through the script's
own variables; the only source this handles is library function 379, the number of the floor under the player, whose
largest value is read from the room's map.
"""
import argparse
import collections
import contextlib
import io
import mmap
import multiprocessing
import os
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "shift"))
from extract_kingdom import Image, decompress, kh_hash, parse_idx  # noqa: E402

ELF_DELTA = 0x100000 - 0x80        # address - file offset
OVL_BASE = 0xF20000
OVERLAYS = "dkmovie dktitle gb wm xl_limit xs_bambi xs_dh_break xs_dumbo xs_genie xs_mushu xs_simba xs_tink".split()
MOVIES = "opn.dat end.dat end2.dat demo.dat end3.dat ffx2.dat".split()
BIG = 64 << 20                     # larger files are streams: not decoded
LIB, LIBN = 0x3D9FE0, 763          # the script library's table and its entries
CMDS, ITEMS, ITEMS_END = 0xA58, 0x1A58, 0x2E58   # btltbl.bin: 256 commands of 16 bytes, 256 items of 20
F_GIVE, F_CMD, F_FLOOR = 0x1D6A60, 0x1D74B8, 0x1D3948
F_OUT, F_IN = 0x1D9880, 0x1D98D0
NATIVE = (101, 190)                # the object scripts' two "add a command" functions (table D_002E2810)


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def s32(b, o):
    return struct.unpack_from("<i", b, o)[0]


def unpack(b):
    """extract_kingdom.decompress, three times as fast (the self-test compares them)"""
    key = b[-1]
    kb = bytes([key])
    d = b[-2] | b[-3] << 8 | b[-4] << 16
    out = bytearray(d)
    p = len(b) - 4
    while p > 0:
        q = b.rfind(kb, 0, p)
        n = p - q - 1
        if n:
            if n > d:
                raise ValueError("past the start")
            out[d - n:d] = b[q + 1:p]
            d -= n
            p = q + 1
        if q < 0:
            break
        o = b[q - 1]
        if o == 0:
            d -= 1
            out[d] = key
            p = q - 1
            continue
        c = b[q - 2] + 3
        p = q - 2
        if c > d:
            raise ValueError("past the start")
        if o >= c:
            out[d - c:d] = out[d - c + o:d + o]
        else:
            r = (c + o - 1) // o
            out[d - c:d] = (bytes(out[d:d + o]) * r)[r * o - c:]
        d -= c
    return bytes(out)


class Disc:
    def __init__(self, path):
        self.path = path
        self.img = Image(Path(path))
        self.root = self.img.root_files()
        self.base = self.root["SYSTEM.CNF"][0]
        self.idx = {e[0]: e for e in parse_idx(self.img.read_bytes(*self.root["KINGDOM.IDX"]))}

    def read(self, h):
        _, flags, sector, size = self.idx[h]
        b = self.img.read_bytes(self.base + sector, size)
        return unpack(b) if flags & 1 else b

    def has(self, name):
        return kh_hash(name) in self.idx

    def get(self, name):
        return self.read(kh_hash(name))

    def elf(self):
        return self.img.read_bytes(*self.root["SLPS_251.98"])


# ---- the field scripts ----

CONT = re.compile(rb"(?s)(?=([\0-\xff][\0-\x03]\0\0){3}[\0-\xff][\0-\x3f]\0\0)")
POP_OF = {10: 11, 12: 13, 14: 15, 16: 17}


def containers(b):
    """script files in b: s32 n0, n1, scripts, then n0 + n1 + scripts + 1 offsets, the first one the end of the table"""
    for m in CONT.finditer(b):
        o = m.start()              # (not always aligned: Olympus Coliseum's second room)
        n0, n1, n, t0 = struct.unpack_from("<4i", b, o)
        if n and t0 == 16 + 4 * (n0 + n1 + n):
            yield o, n0 + n1, n


def programs(b, o, skip, n):
    """(script, vm, code offset, words, label starts) of a script file, or None when it is something else"""
    out = []
    try:
        for s in range(n):
            at = u32(b, o + 16 + 4 * (skip + s))
            if not at:             # (no such script)
                continue
            c = o + at + 12
            vms = b[c]
            c += 1
            for v in range(vms):
                labels = b[c]
                c += 4
                st = c
                lb = []
                for _ in range(labels):
                    lb.append((c - st) // 4)
                    while b[c + 3] != 5:
                        c += 4
                    c += 4
                if max(b[st + 3:c:4], default=0) > 31:
                    return None
                out.append((s, v, st, (c - st) // 4, lb))
    except (IndexError, struct.error):
        return None
    return out or None


class Code:
    """one VM's words, with its operands read back"""
    NOARG = ()                     # library functions that take nothing and leave one value

    def __init__(self, b, st, n, labels=()):
        self.b, self.st, self.n = b, st, n
        self.targets = set(labels)
        for k in range(n):
            if self.op(k) in (2, 3):
                self.targets.add(k + self.arg(k))

    def op(self, k):
        return self.b[self.st + 4 * k + 3]

    def arg(self, k):
        q = self.st + 4 * k
        return self.b[q] | self.b[q + 1] << 8 | ((self.b[q + 2] ^ 128) - 128) << 16

    def tree(self, k):
        """(first word, expression) of the value the word k leaves on the stack"""
        if k < 0:
            raise ValueError("before the code")
        op, a = self.op(k), self.arg(k)
        if op == 9:
            return k, ("c", a)
        if op in (10, 12, 14, 16, 21, 30):
            return k, ("var", op, a)
        if op == 24 and a in self.NOARG:
            return k, ("lib", a)
        if op == 1:
            s, r = self.tree(k - 1)
            if a in (5, 15):
                return s, ("calc", a, r, None)
            s, l = self.tree(s - 1)
            return s, ("calc", a, l, r)
        raise ValueError("op %d" % op)

    def operand(self, k, depth):
        """the value `depth` below the top of the stack before the word k"""
        j, first = k - 1, None
        for _ in range(depth + 1):
            j, t = self.tree(j)
            first, j = j, j - 1
        if any(first < x <= k for x in self.targets):
            raise ValueError("a jump lands between the pushes and the call")
        return t

    def follow(self, t):
        """variables replaced by the one value the VM stores in them"""
        if t is None or t[0] in ("c", "lib"):
            return t
        if t[0] == "calc":
            return ("calc", t[1], self.follow(t[2]), self.follow(t[3]))
        at = [k for k in range(self.n) if self.op(k) == POP_OF.get(t[1]) and self.arg(k) == t[2]]
        if len(at) != 1:
            raise ValueError("%d stores to the variable %d" % (len(at), t[2]))
        return self.follow(self.tree(at[0] - 1)[1])

    def guard(self, k, t):
        """K when the call at k is behind `variable >= K` for the only variable of t"""
        while t[0] == "calc":
            t = t[2]
        for j in range(k - 1, 1, -1):
            if self.op(j) == 1 and self.arg(j) == 8 and self.op(j - 1) == 9 and \
                    (self.op(j - 2), self.arg(j - 2)) == t[1:]:
                z = next((x for x in range(j, k) if self.op(x) == 3), None)
                if z is not None and z + self.arg(z) > k:
                    return self.arg(j - 1)
        return None


def value(t, leaf):
    """an expression's value with library values and variables taken as `leaf`"""
    if t[0] == "c":
        return t[1]
    if t[0] == "calc":
        l = value(t[2], leaf)
        if t[3] is None:
            return -l if t[1] == 5 else ~l
        r = value(t[3], leaf)
        if t[1] not in (0, 1):
            raise ValueError("calc %d" % t[1])
        return l + r if t[1] == 0 else l - r
    if leaf is None:
        raise ValueError("not a constant")
    return leaf


def room_scripts(b):
    """where a room file's own tables say its script files are: section 4 of the area sets 7 to 32"""
    off = struct.unpack_from("<34i", b, 0)
    for i in range(7, 33):
        if off[i + 1] > off[i]:
            t = struct.unpack_from("<6i", b, off[i])
            if t[5] > t[4]:
                yield off[i] + t[4]


def scan_room(b, C):
    for o in room_scripts(b):
        C["sections"] += 1
        n0, n1, n, t0 = struct.unpack_from("<4i", b, o)
        if t0 != 16 + 4 * (n0 + n1 + n):
            C["sections other"] += 1
        elif not any(u32(b, o + 16 + 4 * (n0 + n1 + s)) for s in range(n)):
            C["sections empty"] += 1
        elif programs(b, o, n0 + n1, n):
            C["sections read"] += 1


def sane(b, i):
    """could the word at i be an instruction that leaves a value?"""
    op, a = b[i + 3], b[i] | b[i + 1] << 8 | b[i + 2] << 16
    return op == 9 or op == 1 and a < 18 or op == 24 and a < LIBN or op in (10, 12, 14, 16, 21, 30) and a < 0x10000


def scan_scripts(b, want):
    """calls of the library functions in want {number: operand depth}: (number, constant or None, tree, guard)"""
    C, calls, seen = collections.Counter(), [], set()
    for o, skip, n in containers(b):
        p = programs(b, o, skip, n)
        if p is None:
            C["other"] += 1
            continue
        C["files"] += 1
        C["scripts"] += n
        C["vms"] += len(p)
        for s, v, st, words, lb in p:
            C["words"] += words
            code = None
            for k in range(words):
                q = st + 4 * k
                if b[q + 3] != 24:
                    continue
                C["calls"] += 1
                x = b[q] | b[q + 1] << 8 | b[q + 2] << 16
                if x not in want or q in seen:
                    continue
                seen.add(q)
                code = code or Code(b, st, words, lb)
                try:
                    t = code.operand(k, want[x])
                except ValueError as e:
                    calls.append((x, None, str(e), None))
                    continue
                try:
                    calls.append((x, value(t, None), None, None))
                except ValueError:
                    g = code.guard(k, t)
                    try:
                        calls.append((x, None, (t, code.follow(t)), g))
                    except ValueError as e:
                        calls.append((x, None, str(e), g))
    # the same calls counted another way: the instruction's bytes anywhere in the file
    for x in want:
        pat = struct.pack("<HBB", x, 0, 24)
        i = b.find(pat)
        while i >= 0:
            C["raw"] += 1
            if i in seen:
                C["raw seen"] += 1
            elif i >= 4 and sane(b, i - 4):
                C["raw missed"] += 1
            i = b.find(pat, i + 1)
    return C, calls


# ---- the motions' sound events ----

def scan_motions(b):
    C, kinds, seen, chunks = collections.Counter(), collections.Counter(), set(), []
    for m in re.finditer(b"MMTN", b):
        c = m.start()
        if c & 3:
            continue
        try:
            size, off, listed = s32(b, c + 4), s32(b, c + 0x30), s32(b, c + 0x34)
            if not 0 < off <= size or not listed:
                C["other"] += 1
                continue
            C["chunks"] += 1
            chunks.append((c, c + 8 + size))
            k = 0
            while (v := s32(b, c + off + 4 * k)) != -1:
                if not 0 < v <= size:
                    raise ValueError("a motion outside its chunk")
                k += 1
                C["motions"] += 1
                mo = c + off + v
                t = mo + s32(b, mo + 0x3C)
                while (key := s32(b, t)) != -1:
                    if t in seen or not c < t < c + 8 + size:
                        break
                    if key >> 16 == 6 and key & 0xFFFF < 4:
                        seen.add(t)
                        n, p = s32(b, t + 4), s32(b, t + 8)
                        C["tracks"] += 1
                        for i in range(n):
                            kinds[struct.unpack_from("<H", b, mo + p + 16 * i + 4)[0]] += 1
                    t += 12
        except (struct.error, ValueError):
            C["bad"] += 1
    # counted another way: every sound track's three words inside a motion chunk
    for m in re.finditer(rb"[\0-\x03]\0\x06\0", b) if chunks else ():
        o = m.start()
        if o & 3 or o + 12 > len(b) or not any(x < o < y for x, y in chunks):
            continue
        n, p = s32(b, o + 4), s32(b, o + 8)
        if 0 < n < 1000 and 0 < p < 0x100000 and not p & 3:
            C["raw"] += 1
            C["raw missed"] += o not in seen
    return C, kinds


# ---- the object scripts ----

def scan_natives(b):
    """constants pushed right before one of the two natives that add a command to the menu"""
    out = collections.Counter()
    for f in NATIVE:
        pat = bytes([0x0B, f])
        i = b.find(pat)
        while i >= 0:
            if not i & 1 and i >= 6 and b[i - 6] & 0x3F in (0x02, 0x12):
                v = s32(b, i - 4)
                if 0 <= v < 256:
                    out[v] += 1
            i = b.find(pat, i + 1)
    return out


# ---- the maps ----

def map_groups(b):
    """((group number or None, has the cell a mesh) per cell, is the mesh table where the cell records end)

    The header counts the cells the game goes through; the file has one more record and one more row (row 0)."""
    g = s32(b, 16 + 8)
    cells, tab = struct.unpack_from("<2i", b, g)
    t = []
    for i in range(cells):
        at = g + 16 + 128 * i
        w, group = struct.unpack_from("<f", b, at + 12)[0], struct.unpack_from("<f", b, at + 76)[0]
        t.append((None if w == 0 else int(group), s32(b, g + tab + 16 * (i + 1)) != 0))
    return t, tab == 16 + 128 * (cells + 1)


def runs(groups):
    """the most runs one picture can have: every group shown, every cell in the same list"""
    n, last = 0, None
    for t, mesh in groups:
        if t is None or not mesh:
            continue
        n += t != last
        last = t
    return n


def floor_max(b):
    """the largest floor number (byte 11 of a triangle) in the map's collision"""
    c = s32(b, 16)
    off, size = u32(b, c + 24), u32(b, c + 28)
    return max(b[c + off + 11:c + off + size:20])


def rooms(wdt):
    """(map number, sorting off) per room of a world file"""
    sub = u32(wdt, 16)
    if not u32(wdt, 20):
        return []
    off, size = struct.unpack_from("<2I", wdt, sub)
    return [(s32(wdt, a) + 1, u32(wdt, a + 16) & 1)
            for a in range(sub + off, sub + off + (size & ~63), 64)]


# ---- btltbl.bin, the packed pictures, the movies ----

def items(b):
    """(byte 3 per item 1 to 256, kind per item, rows whose pointer lies in the file)"""
    r = [b[a:a + 20] for a in range(ITEMS, ITEMS_END, 20)]
    return [x[3] for x in r], [x[2] for x in r], sum(0 < u32(x, 12) < len(b) for x in r[:255])


def item_commands(b):
    """{command: item number} of the commands of type 3"""
    r = [b[a:a + 16] for a in range(CMDS, ITEMS, 16)]
    return {i: x[7] for i, x in enumerate(r) if x[6] == 3}


def clips(ovl, table, count, data, which=2):
    """(method, the block's size is the picture's) of an overlay's list of packed pictures"""
    t, n = u32(ovl, table - OVL_BASE + 4 * which), s32(ovl, count - OVL_BASE + 4 * which)
    out = []
    for i in range(n):
        off, w, h = struct.unpack_from("<i2h", ovl, t - OVL_BASE + 16 * i)
        out.append((data[off], u32(data, off + 1) == w * h))
    return out


def movie_packets(m, o):
    """packet types of a movie at m[o:], and whether every picture has its packet"""
    n, data = s32(m, o + 0xC), u32(m, o + 0x24) + 0x30
    off = struct.unpack_from("<%dI" % (n + 1), m, o + 0x30)
    types = collections.Counter()
    for k in range(n):
        p, end = o + data + off[k], o + data + off[k + 1]
        while p + 16 <= end:
            t = u32(m, p)
            types[t] += 1
            if t != 4:
                break
            p += 16 + struct.unpack_from("<h", m, p + 4)[0]
    return types, types[3] == n


# ---- one disc ----

def scan_blob(name, b, want, room=False):
    C, calls = scan_scripts(b, want)
    if room:
        scan_room(b, C)
    M, kinds = scan_motions(b)
    return name, C, calls, M, kinds, scan_natives(b)


_disc = _want = _ards = None


def _init(path, want, noarg, ards):
    global _disc, _want, _ards
    _disc, _want, _ards = Disc(path), want, ards
    Code.NOARG = noarg


def _one(h):
    return scan_blob(h, _disc.read(h), _want, h in _ards)


class Report:
    def __init__(self):
        self.bad = 0

    def row(self, name, lo, hi, first, last, text):
        ok = first <= lo and hi <= last
        self.bad += not ok
        print("  %-22s index %d to %d of %d to %d  %s   %s" % (name, lo, hi, first, last, "ok" if ok else "OUTSIDE", text))

    def check(self, ok, text):
        self.bad += not ok
        print("  %-22s %s" % ("" if ok else "DOES NOT AGREE", text))


def scan_disc(path, jobs, R):
    d = Disc(path)
    elf = d.elf()
    print("%s: %d files in the index" % (os.path.basename(path), len(d.idx)))
    lib = struct.unpack_from("<%dI" % LIBN, elf, LIB - ELF_DELTA)
    num = {a: lib.index(a) for a in (F_GIVE, F_CMD, F_FLOOR, F_OUT, F_IN)}
    want = {num[F_GIVE]: 1, num[F_CMD]: 0, num[F_OUT]: 1, num[F_IN]: 1}
    noarg = (num[F_FLOOR],)
    Code.NOARG = noarg
    wdt = {}                       # the worlds of the game's list D_002BCC28 (game/roomload.c)
    for p in struct.unpack_from("<22I", elf, 0x2BCC28 - ELF_DELTA):
        w = p and elf[p - ELF_DELTA:p - ELF_DELTA + 8].split(b"\0")[0].decode()
        if w and w not in wdt and d.has(w + ".wdt"):
            wdt[w] = rooms(d.get(w + ".wdt"))
    names = {}                     # the rooms' files and every map of these worlds
    for w, rs in wdt.items():
        names.update((kh_hash(n), n) for n in ["%s%02d.ard" % (w, k + 1) for k in range(len(rs))] +
                     ["%s00_%02d.bin" % (w, k) for k in range(100)] if d.has(n))
    ards = frozenset(h for h, n in names.items() if n.endswith(".ard"))
    big = [h for h, e in d.idx.items() if e[3] > BIG]
    small = sorted((h for h, e in d.idx.items() if e[3] <= BIG), key=lambda h: -d.idx[h][3])
    res = [scan_blob("SLPS_251.98", elf, want)]
    if jobs > 1:
        with multiprocessing.get_context("spawn").Pool(jobs, _init, (path, want, noarg, ards)) as pool:
            res += pool.imap_unordered(_one, small, 4)
    else:
        res += [scan_blob(h, d.read(h), want, h in ards) for h in small]
    S, M, kinds, natives = (sum((r[i] for r in res), collections.Counter()) for i in (1, 3, 4, 5))
    print("  read: the ELF and %d files" % len(small))
    R.check(sorted(big) == sorted(map(kh_hash, MOVIES + ["kingdom.img"])),
            "%d files over %d MB not read whole: the movies and the container's own entry" % (len(big), BIG >> 20))
    calls = collections.defaultdict(list)
    for r in res:
        for x, v, t, g in r[2]:
            calls[x].append((r[0], v, t, g))
    print("  scripts: %(files)d script files, %(scripts)d scripts, %(vms)d VMs, %(calls)d library calls" % S)
    R.check(S["sections"] == S["sections read"] + S["sections empty"] + S["sections other"],
            "%d rooms' own tables name %d script files: %d read, %d empty, %d of another kind" % (
                len(ards), S["sections"], S["sections read"], S["sections empty"], S["sections other"]))
    R.check(S["raw missed"] == 0, "the calls' bytes: %d places, %d in the scripts read, %d elsewhere, %d of those after a push"
            % (S["raw"], S["raw seen"], S["raw"] - S["raw seen"], S["raw missed"]))

    # the items
    bt = d.get("btltbl.bin")
    b3, kind, ptrs = items(bt)     # (the game turns the first 255 rows' offsets into pointers)
    R.row("D_003514E8", min(b3), max(b3), 0, 8, "all %d item records" % len(b3))
    R.check(ptrs == 255, "%d of the 255 offsets the game turns into pointers lie in the file" % ptrs)
    cmd = item_commands(bt)
    given = calls[num[F_GIVE]]
    slot = {i + 1 for i, k in enumerate(kind[:255]) if k == 0} | {v for _, v, _, _ in given if v is not None}
    byslot = {cmd[i + 30] for i in slot if i + 30 in cmd}
    ai = {3, 6} | set(struct.unpack_from("<10i", elf, 0x35BCC8 - ELF_DELTA)) | set(
        struct.unpack_from("<8i", elf, 0x35BCF0 - ELF_DELTA))
    R.row("D_002E2FCF", min(byslot | ai), max(byslot | ai), 0, 8,
          "%d items that can be in a slot, and the party AI's numbers" % sum(i + 30 in cmd for i in slot))
    print("  %-22s all %d item commands would give %d to %d" % ("", len(cmd), min(cmd.values()), max(cmd.values())))
    added = {v for _, v, _, _ in calls[num[F_CMD]]} | set(natives)
    R.check(None not in {v for _, v, _, _ in given} and None not in added and not added & set(cmd),
            "%d calls that give an item; %d numbers scripts add to the command menu, none an item's" % (
                len(given), len(added)))

    # the sound events
    R.row("D_0030884F", min(kinds), max(kinds), 0, 36, "%d events, %d tracks, %d motions, %d chunks" % (
        sum(kinds.values()), M["tracks"], M["motions"], M["chunks"]))
    R.check(M["raw missed"] == 0 and M["bad"] == 0 and M["raw"] >= M["tracks"] > 0,
            "%d sound tracks counted by their bytes, %d not reached, %d chunks not read" % (
                M["raw"], M["raw missed"], M["bad"]))

    # the packed blocks
    ov = {n: d.get(n + ".x") for n in OVERLAYS}
    help_ = d.get("gumi/ghelp.bin")
    meth = clips(ov["wm"], 0xFB4F30, 0xFB4F40, help_) + clips(ov["gb"], 0xF707B0, 0xF707C0, help_)
    R.row("D_00469FC8", min(m for m, _ in meth), max(m for m, _ in meth), 0, 2, "%d gummi help pictures" % len(meth))
    R.check(all(ok for _, ok in meth), "each block's size is its picture's")
    types, whole = collections.Counter(), True
    with open(path, "rb") as f:
        with mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as mm:
            for n in MOVIES:
                t, ok = movie_packets(mm, (d.base + d.idx[kh_hash(n)][2]) * 2048)
                types += t
                whole &= ok
    R.check(whole and not types[0x50] and not types[0x51], "movies: %s, one picture packet per picture, none packed" % (
        ", ".join("%d packets of type %d" % (c, t) for t, c in sorted(types.items()))))

    # the script's group numbers
    vals, done = [], []
    for f in (F_OUT, F_IN):
        for h, v, t, g in calls[num[f]]:
            if v is not None:
                vals.append(v)
                continue
            n = names.get(h, str(h))
            lo = hi = None
            if isinstance(t, tuple) and g is not None and n.endswith(".ard"):
                m = wdt[n[:2]][int(n[2:4]) - 1][0]
                lo, hi = value(t[0], g), value(t[1], floor_max(d.get("%s00_%02d.bin" % (n[:2], m))))
            done.append((n, lo, hi))
    lost = [x for x in done if x[1] is None]
    for n, lo, hi in done:
        if lo is not None:
            vals += [lo, hi]
    R.row("D_00494C00", min(vals), max(vals), 0, 31, "%d calls, %d computed (%s)" % (
        len(calls[num[F_OUT]]) + len(calls[num[F_IN]]), len(done),
        ", ".join("%s: %s to %s" % x for x in sorted(set(done))) or "-"))
    R.check(not lost, "%d computed ones not followed" % len(lost))

    # the maps' groups
    maps = {n: map_groups(d.get(n)) for n in names.values() if n.endswith(".bin")}
    nokey = sum(t is None for g, _ in maps.values() for t, _ in g)
    groups = {t for g, _ in maps.values() for t, _ in g if t is not None}
    off, on, nomap = [], [], 0
    for w, rs in wdt.items():
        for k, (m, nosort) in enumerate(rs):
            n = "%s00_%02d.bin" % (w, m)
            if n not in maps:
                nomap += 1
                continue
            (off if nosort else on).append((runs(maps[n][0]), n, k))
    used = {n for _, n, _ in off + on}
    R.row("D_00494AA0, D_00494B20", 0 if not nokey else -1, max(on)[0], 0, 31,
          "most groups in a row in a room that sorts them: %s" % max(on)[1])
    print("  %-22s rooms that do not sort them: up to %d (%s, room %d); %d maps no room uses: up to %d" % (
        "", *max(off), len(maps) - len(used), max((runs(g) for n, (g, _) in maps.items() if n not in used), default=0)))
    R.check(all(ok for _, ok in maps.values()) and min(groups) >= 0 and max(groups) <= 31,
            "%d maps, %d cells, %d without a group, groups %d to %d; %d rooms, %d without a map" % (
                len(maps), sum(len(g) for g, _ in maps.values()), nokey, min(groups), max(groups),
                len(on) + len(off) + nomap, nomap))


# ---- the self-test ----

def _word(op, a=0):
    return struct.pack("<I", (a & 0xFFFFFF) | op << 24)


def _script_file(*vms):
    """one script with these VMs, each one label"""
    code = b"".join(bytes([1, 0, 0, 0]) + b"".join(v) + _word(5) for v in vms)
    # the code follows the VM count at once, so its words are not aligned: as on the disc
    return struct.pack("<5i", 0, 0, 1, 20, 28) + b"text" + b"\0" * 4 + b"\0" * 12 + bytes([len(vms)]) + code


def _motion_chunk(*tracks):
    """an MMTN chunk with one motion per track (key, sound kinds)"""
    head = bytearray(0x40)
    body = b""
    base = 4 * (len(tracks) + 1)
    offs = []
    for key, ks in tracks:
        offs.append(base + len(body))
        body += b"\0" * 0x3C + struct.pack("<i", 0x40) + struct.pack("<3i", key, len(ks), 0x50) + struct.pack("<i", -1)
        body += b"".join(struct.pack("<fHHii", 1.0, k, 0, 0, 0) for k in ks)
    data = struct.pack("<%di" % (len(offs) + 1), *offs, -1) + body
    head[:4] = b"MMTN"
    struct.pack_into("<i", head, 4, 0x38 + len(data))
    struct.pack_into("<2i", head, 0x30, 0x40, len(data))
    return bytes(head) + data


def selftest():
    # the scripts: a constant, one out of range, a negative one, one computed from the floor's number
    Code.NOARG = (379,)
    V = [_word(24, 379), _word(17, 100), _word(16, 100), _word(9, 131), _word(1, 1), _word(17, 104),
         _word(16, 104), _word(9, 5), _word(1, 8), _word(3, 7),
         _word(16, 104), _word(9, 4), _word(1, 1), _word(9, 30), _word(24, 542), _word(0)]
    f = _script_file([_word(9, 7), _word(9, 30), _word(24, 542), _word(9, 40), _word(9, 30), _word(24, 543)],
                     [_word(9, -1), _word(9, 2), _word(24, 542)], V)
    C, calls = scan_scripts(b"\xff" * 64 + f + b"\0" * 64, {542: 1, 543: 1})
    assert [c[1] for c in calls] == [7, 40, -1, None], calls
    t, g = calls[3][2], calls[3][3]
    assert g == 5 and value(t[0], g) == 1 and value(t[1], 162) == 27 and value(t[1], 200) == 65
    assert C["files"] == 1 and C["vms"] == 3 and C["raw"] == C["raw seen"] == 4 and not C["raw missed"]
    # a call no script file leads to is noticed; so is a jump into the operands, and a second store
    C, calls = scan_scripts(b"\0" * 8 + _word(9, 99) + _word(9, 1) + _word(24, 542), {542: 1})
    assert not calls and C["raw missed"] == 1
    _, calls = scan_scripts(_script_file([_word(2, 3), _word(9, 1), _word(9, 2), _word(9, 3), _word(24, 542)]), {542: 1})
    assert calls[0][1] is None and "jump" in calls[0][2]
    _, calls = scan_scripts(_script_file([_word(9, 1), _word(17, 104)] + V), {542: 1})
    assert calls[0][1] is None and "2 stores" in calls[0][2]
    # a room's own tables: one script file, one set without, one empty script file, one that is no script file
    empty = struct.pack("<5i", 0, 0, 1, 20, 0)
    sets, off = b"", [0x88] * 8
    for x in (f, b"", empty, b"\1" * 20):
        sets += struct.pack("<6i", 24, 24, 24, 24, 24, 24 + len(x)) + x
        off.append(0x88 + len(sets))
    room = struct.pack("<34i", *(off + [off[-1]] * 34)[:34]) + sets
    C = collections.Counter()
    scan_room(room, C)
    assert C == {"sections": 3, "sections read": 1, "sections empty": 1, "sections other": 1}, C
    assert scan_scripts(room, {542: 1})[0]["files"] == 1
    # the motions: a kind past the table; a track that is not a sound; a track the list does not reach
    m = _motion_chunk((0x60000, [1, 25, 41]), (0x40000, [99]), (0x60003, [3]))
    M, kinds = scan_motions(b"\0" * 32 + m)
    assert sorted(kinds) == [1, 3, 25, 41] and M["motions"] == 3 and M["tracks"] == M["raw"] == 2, (M, kinds)
    cut = bytearray(m)
    struct.pack_into("<i", cut, 0x40, -1)
    assert scan_motions(bytes(cut))[0]["raw missed"] == 2
    # an object script's constant
    n = scan_natives(b"\0" * 8 + struct.pack("<Hi", 0x42, 33) + bytes([0x0B, 190]) + b"\0" * 8)
    assert n == {33: 1}
    # the maps: 33 groups in a row do not fit, a cell without a group or without a mesh does not count
    g = [(i % 32, True) for i in range(33)]
    assert runs(g) == 33 and runs([(1, True), (None, True), (2, False), (1, True)]) == 1
    sec = struct.pack("<4i", 2, 16 + 384, 0, 0) + b"".join(
        struct.pack("<32f", *[1.0 if k == 3 else w if k == 19 else 0.0 for k in range(32)]) for w in (0.0, 31.0, 40.0))
    sec += struct.pack("<12i", 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0)
    mp = struct.pack("<4i4i", 10, 0, 0, 0, 0, 0, 32, len(sec)) + sec
    assert map_groups(mp) == ([(0, True), (31, False)], True)
    # btltbl.bin
    bt = bytearray(ITEMS_END + 16)
    for i in range(256):
        struct.pack_into("<4B2IIi", bt, ITEMS + 20 * i, 0, 0, i > 7, 9 if i == 200 else i % 9, 0, 0, 16, 0)
    bt[CMDS + 16 * 31 + 6], bt[CMDS + 16 * 31 + 7] = 3, 17
    b3, kind, ptrs = items(bytes(bt))
    assert max(b3) == 9 and kind.count(0) == 8 and ptrs == 255 and item_commands(bytes(bt)) == {31: 17}
    # the packed pictures, a movie, a world's rooms, a floor
    ovl = struct.pack("<3I3i", 0, 0, OVL_BASE + 24, 0, 0, 1) + struct.pack("<i2h2i", 4, 8, 2, 0, 0)
    assert clips(ovl, OVL_BASE, OVL_BASE + 12, b"\0" * 4 + b"\x07\x10\0\0\0") == [(7, True)]
    mv = bytearray(0x30 + 8) + struct.pack("<Ih10x", 4, 4) + b"\0" * 4 + struct.pack("<I12x", 0x50)
    struct.pack_into("<i", mv, 0xC, 1)
    struct.pack_into("<I", mv, 0x24, 8)
    struct.pack_into("<2I", mv, 0x30, 0, 36)
    assert movie_packets(bytes(mv), 0) == ({4: 1, 0x50: 1}, False)
    w = struct.pack("<6I", 0, 0, 0, 0, 24, 1) + struct.pack("<2I", 8, 64) + struct.pack("<iI2iI44x", 6, 5, 0, 0, 1)
    assert rooms(w) == [(7, 1)]
    col = struct.pack("<4i2i", 0, 0, 0, 0, 24, 0) + struct.pack("<8I", 0, 0, 0, 0, 0, 0, 32, 40) + \
        (b"\0" * 11 + b"\x05" + b"\0" * 8) + (b"\0" * 11 + b"\xa2" + b"\0" * 8)
    assert floor_max(col) == 0xA2
    # the unpacker against extract_kingdom's: literals, the key itself, a copy, an overlapping copy
    pk = bytes([4, 1, 0xEE, 65, 66, 2, 3, 0xEE, 0, 0xEE, 67, 68, 0, 0, 0, 0xEE])
    size = 2 + 1 + 5 + 2 + 7
    pk = pk[:-4] + bytes([size >> 16, size >> 8 & 255, size & 255, 0xEE])
    assert unpack(pk) == decompress(pk) and len(unpack(pk)) == size
    # a value outside its table is an error
    R = Report()
    with contextlib.redirect_stdout(io.StringIO()):
        R.row("planted", 0, 41, 0, 36, "")
        R.row("planted", -1, 3, 0, 36, "")
        R.row("fits", 0, 36, 0, 36, "")
        R.check(False, "planted")
    assert R.bad == 3
    print("idxmax selftest: ok")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("disc", nargs="*")
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if not a.disc:
        ap.error("a disc image is needed")
    R = Report()
    for p in a.disc:
        scan_disc(p, a.jobs, R)
    print("idxmax: %s" % ("%d problems" % R.bad if R.bad else "every index is inside its table"))
    return 1 if R.bad else 0


if __name__ == "__main__":
    sys.exit(main())
