#!/usr/bin/env python3
"""Stage 9: check that an override's copied game C is still the source's text (host/ovr/mdl.c).

    python3 -I tools/host/ovrcopy.py host/ovr/mdl.c [...]

Each block from a line `/* ---- copy: FILE[ (NEW is OLD)]...` to `/* ---- end of the copy */` must appear, line for
line, in FILE (under src/, the decomp's tree): with `(NEW is OLD)`, the block's `static ... NEW(` is the source's
`... OLD(` (the copy's own name for the function).  Exit 1 and the first line that differs when one does not."""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "src") if os.path.isdir(os.path.join(ROOT, "src")) else os.path.join(ROOT, "decomp", "src")
MARK = re.compile(r"^/\* ---- copy: (\S+?)(?: \((\w+) is (\w+)\))?[:,]")


def check(path):
    lines = open(path).read().split("\n")
    i, bad, n = 0, 0, 0
    while i < len(lines):
        m = MARK.match(lines[i])
        if not m:
            i += 1
            continue
        src, new, old = m.groups()
        j = lines.index("/* ---- end of the copy */", i)
        block = lines[i + 1:j]
        if new:
            block = [re.sub(r"^static ", "", l).replace(new + "(", old + "(") if new + "(" in l else l for l in block]
        text = open(os.path.join(SRC, os.path.relpath(src, "src"))).read().split("\n")
        try:
            k = text.index(block[0])
        except ValueError:
            print("ovrcopy: %s: its copy of %s starts with a line the source no longer has: %r" % (path, src, block[0]))
            return 1
        for a, b in zip(block, text[k:]):
            if a != b:
                print("ovrcopy: %s: its copy of %s differs from the source:\n  copy:   %r\n  source: %r" % (path, src, a, b))
                return 1
        n += len(block)
        i = j + 1
    print("ovrcopy: %s: %d copied lines, the same as the source" % (os.path.relpath(path, ROOT), n))
    return 0


sys.exit(max(check(p) for p in sys.argv[1:]))
