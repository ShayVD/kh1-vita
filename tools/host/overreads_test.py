#!/usr/bin/env python3
"""overreads.py on made-up input (no game file): python3 -I tools/host/overreads_test.py"""
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import overreads as o


def sym(ps2, size, port):
    return "D_%08X" % ps2, port, size, 1


# Four objects: A and B keep their PS2 distance in the port, C and D are placed elsewhere.
A, B, C, D = 0x300000, 0x300010, 0x300018, 0x300020
objs, ovl = o.port_objects([sym(A, 0x10, 0x9000), sym(B, 8, 0x9010), sym(C, 8, 0x100), sym(D, 0x20, 0x4000),
                            sym(0xF20010, 4, 0x5010), ("func_00100000", 0x10, 4, 2)])
runs = o.port_runs(objs)
assert [[x[0] for x in r] for r in runs] == [[A, B], [C], [D]], runs
assert ovl == [("D_00F20010", 0xF20010, 0x5010)]

# The PS2's words: A is a table of 4 function pointers, B two more, C (2 more) ends it, D is numbers.
image = {a: 0x100000 for a in range(A, D, 4)} | {a: 5 for a in range(D, D + 0x20, 4)}
ptrs = {a: "f" for a in range(A, D, 4)}


def read(a, n):
    return struct.pack("<I", image.get(a, 0)) if n == 4 else bytes(n)


def cls(base, size, end, kinds=("idx-next[idx]",), stride=4, use="", p=ptrs):
    return o.classify(set(kinds), [(base, "idx", stride, use)], (base, size, "", 0), end, read, p)


assert cls(A, 0x10, C) == "ftab+"                      # issue 332's shape: the PS2 has one more function pointer
assert cls(A, 0x20, D) == "ftab"                       # it does not: the PS2 could not have used it
assert cls(D, 0x20, D + 0x20, use="call") == "ftab"    # no table of relocated pointers, but its word is called
assert cls(A, 0x10, C, kinds=("idx-next[idx-ub]",)) == "bound"
assert cls(A, 0x10, C, kinds=("addr", "idx-next[idx]")) == "fixed"
assert cls(D, 0x1C, D + 0x1C, stride=8) == "part"      # 3 elements and a half: the last one is cut
assert cls(D, 0x20, D + 0x40) == "kept"                # the run goes on
assert cls(C, 4, C + 4, p={}) == "one"
assert cls(D, 0x20, D + 0x20) == "data"

# The bytes of the PS2 that no object holds.
assert o.uncovered([(o.DATA_START, 4, "", 0), (o.BSS_START - 4, 4, "", 0)], lambda a, n: b"\1") == \
    [(o.DATA_START + 4, o.BSS_START - 4)]

# The C text: a constant index and a declaration do not count, a comment is no code.
uses, defs = o.c_scan([("a.c", "extern s32 D_00300000[];\nvoid func_00100000(s32 i) {\n    /* D_00300000[i] */\n"
                               "    f(D_00300000[3]);\n    f(D_00300000[i - 1]);\n}\n")])
assert uses == {"D_00300000": [("a.c", 5, "func_00100000", "i - 1")]}, uses
assert defs == {"func_00100000": "a.c:2"}, defs

with tempfile.TemporaryDirectory() as td:
    doc = Path(td) / "doc.md"
    doc.write_text("D_00300000 in the text\n| object | verdict |\n|---|---|\n| `D_00300010`, D_00300018 | safe | D_00300020 |\n")
    assert o.reviewed_names(doc) == {"D_00300010": "safe", "D_00300018": "safe"}
print("overreads_test: ok")
