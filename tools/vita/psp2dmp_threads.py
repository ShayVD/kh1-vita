#!/usr/bin/env python3
"""The threads of a Vita crash dump, from a whole one or from the .psp2dmp.tmp the system leaves when the dump stops
at 0% (docs/trickmaster-0.0.238.md: 5 KiB of 0.0.238's crash held both lists below).

    python3 -I tools/vita/psp2dmp_threads.py DUMP [--elf build/symbols/0.0.238/kh1.elf --code-off 0x12000]

The dump is gzip: what decompresses before the cut is read.  Its notes are found by name:
- THREAD_INFO: each thread's name, status word, stop reason (0x30004 a data abort, 0x30002 an undefined instruction,
  0x30003 a prefetch abort, 0x60080 a division by zero) and PC;
- THREAD_REG_INFO: each thread's registers: after the record's size and thread id, r0-r15 and CPSR (read off
  0.0.238's dump: its pc equal to THREAD_INFO's, CPSR's T bit set for Thumb code).
--code-off is the log's `image: code` address less the ELF's text address (0x12000 for 0.0.238; check it: a thread
waiting in sceKernelDelayThread must land there).  Each PC and LR is then given to addr2line.
"""
import argparse
import os
import struct
import subprocess
import zlib

STOP = {0x30002: "undefined instruction", 0x30003: "prefetch abort", 0x30004: "data abort", 0x60080: "division by zero"}


def u32(d, o):
    return struct.unpack_from("<I", d, o)[0]


def where(elf, off, addr):
    if not elf or not addr:
        return ""
    tool = os.path.expanduser("~/vitasdk/bin/arm-vita-eabi-addr2line")
    r = subprocess.run([tool, "-f", "-e", elf, "0x%x" % ((addr & ~1) - off)], capture_output=True, text=True)
    f = r.stdout.splitlines()
    return "  %s %s" % (f[0], os.path.basename(f[1])) if len(f) >= 2 else ""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dump")
    ap.add_argument("--elf")
    ap.add_argument("--code-off", type=lambda s: int(s, 0), default=0)
    a = ap.parse_args()
    raw = open(a.dump, "rb").read()
    try:
        d = zlib.decompressobj(16 + zlib.MAX_WBITS).decompress(raw)
    except zlib.error:
        d = raw
    print("%d bytes after decompression" % len(d))
    names = {}
    i = d.find(b"THREAD_INFO\0")
    if i >= 0:
        p = d.find(b"\xc8\x00\x00\x00", i)  # (the first record: 0xc8 bytes)
        while p >= 0 and p + 0xc8 <= len(d) and u32(d, p) == 0xc8:
            tid, name = u32(d, p + 4), d[p + 8:p + 40].split(b"\0")[0].decode("ascii", "replace")
            names[tid] = name
            stop, pc = u32(d, p + 0x74), u32(d, p + 0x9c)
            print("thread %08x %-28s status %08x stop %05x%s pc %08x%s" % (
                tid, name, u32(d, p + 48), stop, " (%s)" % STOP[stop] if stop in STOP else "", pc,
                where(a.elf, a.code_off, pc)))
            p += 0xc8
    i = d.find(b"THREAD_REG_INFO\0")
    if i >= 0:
        p = (i + 16 + 3) & ~3
        n = u32(d, p + 4)  # (a word, then the count)
        p += 8
        for _ in range(n):
            if p + 8 > len(d):
                break
            size, tid = u32(d, p), u32(d, p + 4)
            if size < 84 or p + 84 > len(d):
                break
            w = struct.unpack_from("<17I", d, p + 8)
            regs = " ".join("r%d=%08x" % (k, w[k]) for k in range(13))
            print("regs %08x %-20s %s sp=%08x lr=%08x pc=%08x cpsr=%08x" % (
                tid, names.get(tid, ""), regs, w[13], w[14], w[15], w[16]))
            if w[15]:
                print("    pc%s\n    lr%s" % (where(a.elf, a.code_off, w[15]) or " ?", where(a.elf, a.code_off, w[14]) or " ?"))
            p += size


if __name__ == "__main__":
    main()
