#!/usr/bin/env python3
"""Host build census (phase 5, docs/vita-port-plan.md section 5 step 1).

Compiles every game C file (src/ minus src/sdk/, which the port replaces) with
a host compiler as a 32-bit x86 object under -DKH1_HOST, the null-platform
side of include/platform/, and counts what fails by cause. Nothing here
touches the PS2 build: objects go to out/host/.

    python3 -I tools/host/census.py                 # summary by cause
    python3 -I tools/host/census.py --files CAUSE   # the files failing with CAUSE
    python3 -I tools/host/census.py --cc clang

A file is counted under the cause of its first error; --all-errors counts
every error line instead. The summary is also written to out/host/census.tsv.

--link also assembles src/data/*.s for x86 (`.word` read as `.long`; needs
the pieces a PS2 `make` cuts into out/data/pieces/), compiles the null
platform host/null/*.c and the shared port code host/port/*.c, generates
out/host/defs_host.c (the bss and data D_ names only symbols.ld knows, sized
to the next known address, with the ELF's bytes where they lie below .bss)
and counts the symbols the compiled objects still leave undefined, by kind
(out/host/undefined.txt lists them). The near-miss C drafts of the unmatched
functions (shift/drafts.tsv, the func_ rows) are compiled with the game files
for the link: the port runs them (vita-port-plan section 3).

--exe (implies --link) then links out/host/kh1-host with the host compiler
(-m32 -no-pie, the host libc and libm) and host/null/main.c's main(), which
calls the game's main; `out/host/kh1-host` runs it to the first PlatCdRead.
"""
import argparse
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ovlnative  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "out", "host")

# -malign-double: long long / double align to 8 inside structs, as on the EE
# and the Vita's EABI (i386's default is 4, which moves fields).
# Builtins stay on as for the EE game code (implicit fabsf is the builtin).
# gnu89 + the -Wno-error list: gcc 2.96 C (implicit declarations, int <->
# pointer conversions) that gcc 14 refuses by default.
CFLAGS = [
    "-m32", "-malign-double", "-std=gnu89", "-O1", "-g", "-w",
    "-fno-strict-aliasing", "-fno-pic", "-fno-stack-protector", "-DKH1_HOST", "-Iinclude", "-Ihost/include", "-Isrc",
    # 2026-11-26: no loop trip counts taken from a trailing `ent[1]`'s bound (tools/vita/build.py's CFLAGS says why)
    "-fno-aggressive-loop-optimizations",
    # session 145: a struct of up to 8 bytes returned in registers, like an int (and like ARM's
    # AAPCS for up to 4): the game declares one function both ways (util.c's `Col func_001eddc0`,
    # called as returning u32 by choice.nofill.c), and i386's default hidden pointer broke those calls
    "-freg-struct-return",
    "-Wno-error=implicit-function-declaration", "-Wno-error=int-conversion",
    "-Wno-error=incompatible-pointer-types", "-Wno-error=implicit-int",
]

# --asan (session 137): AddressSanitizer on the stack and heap only, for portability.md rule 15 (a
# callee that reads past the local it was given). Globals stay uninstrumented: their redzones would
# move the D_ variables apart that the game reads as one block.
# Session 139 (the user's choice): single-precision float maths by default, as on the EE and the Vita's
# VFP; x87 keeps excess precision, and its positions drifted 0.01 apart between the plain and ASan builds
# (session 138). `--x87` builds the old way.
FLOAT_CFLAGS = ["-msse2", "-mfpmath=sse"]

ASAN_CFLAGS = ["-fsanitize=address", "-fsanitize-recover=address", "--param", "asan-globals=0", "-fno-omit-frame-pointer"]

# --init zero|pattern (session 138): every local starts as zeros or as gcc's 0xFE pattern, into
# out/host-init-KIND/. Two builds that differ only there and part ways in a run show a local read
# before it is written; --init-files FILE (one game path a line) gives the flag to those files only,
# to bisect which one.
INIT_ONLY = None
INIT_FLAG = []

# (cause, regex on the error text). First match wins.
CAUSES = [
    ("asm: MIPS instruction", r"Error: (no such instruction|invalid instruction suffix|bad register name|unknown pseudo-op|invalid char)"),
    ("asm: register variable", r"invalid register name for"),
    ("asm: constraint", r"impossible constraint|must specify a single register|invalid 'asm'|unknown register name|matching constraint|asm operand"),
    ("asm: other", r"\bError: "),
    ("u128 arithmetic", r"(incompatible types when assigning to type '\w+' \{aka '(kh1_[su]128|struct <anonymous>)'\}|invalid operands to binary .*kh1_[su]128|kh1_[su]128.*(used struct type value where scalar|incompatible type)|aggregate value used where an integer|used struct type value where scalar is required|conversion to non-scalar type|wrong type argument to (unary|increment|decrement))"),
    ("bitfield wider than type", r"width of '.*' exceeds its type"),
    ("struct size check", r"size of array '.*_check_.*' is negative|size of array '.*' is negative"),
    ("cast as lvalue", r"lvalue required as"),
    ("builtin / libc clash", r"conflicting types for '(fabsf|sqrtf|memcpy|memset|strlen|strcpy|abs|sinf|cosf|atan2f|printf|sprintf|memcmp|strcmp)'"),
    ("conflicting types", r"conflicting types for"),
    ("unknown type", r"unknown type name|storage size of .* isn't known|has incomplete type|invalid use of undefined type"),
    ("undeclared", r"undeclared"),
]


def game_files():
    out = []
    for d, dirs, files in os.walk(os.path.join(ROOT, "src")):
        rel = os.path.relpath(d, ROOT)
        if rel == "src/sdk" or rel.startswith("src/sdk/"):
            continue
        for f in files:
            if f.endswith(".c") and not f.startswith("."):
                out.append(os.path.join(rel, f))
    return sorted(out)


# unmatched functions whose C the host takes from host/port instead of the draft (session 91:
# host/port/view.c, checked against the original's code by tools/host/viewcheck.py)
HOST_TWINS = {"func_00110618": "host/port/view.c"}


def draft_files():
    """The C drafts of shift/drafts.tsv's game functions (not the SDK's, nor HOST_TWINS')."""
    out = []
    for l in open(os.path.join(ROOT, "shift", "drafts.tsv")):
        f = l.rstrip("\n").split("\t")
        if len(f) >= 2 and f[0].startswith("func_") and f[0] not in HOST_TWINS:
            out.append(f[1])
    return out


def classify(text):
    for name, rx in CAUSES:
        if re.search(rx, text):
            return name
    return "other"


def first_error(stderr):
    lines = [l for l in stderr.splitlines() if re.search(r"\berror: |\bError: ", l)]
    return lines


# 2026-12-02 (docs/black-after-scenes.md "Wonderland, 0.0.245"): the game's acosf / asinf are the SDK's fdlibm
# (src/sdk/libm/ef_acos.c, ef_asin.c), whose |x| > 1 answer is (x - x) / (x - x): 0 / 0, which the EE's FPU (no NaN)
# makes +FLT_MAX.  The port's libm gives a NaN, and the game leans on the EE's answer: lookat.nostrict.c's
# func_0014fe48 takes acosf of two unit vectors' dot product (1.0000001 once the head looks where it aims) and clamps
# it with `if (lim < a) a = lim`, which a NaN passes through.  host/port/sdk_host.c's kh1_ee_acosf / kh1_ee_asinf
# answer as the EE did; every game file calls them in place of the libm's
EE_MATH = ["-Dacosf=kh1_ee_acosf", "-Dasinf=kh1_ee_asinf"]


def game_flags(path):
    # Keep the matching PPP draw intact under a port-only scope wrapper.
    return EE_MATH + (["-Dfunc_00181b30=kh1c_func_00181b30"] if path == "src/ppp/pppsys.c" else [])


def compile_one(cc, path):
    obj = os.path.join(OUT, path + ".o")
    os.makedirs(os.path.dirname(obj), exist_ok=True)
    init = INIT_FLAG if INIT_ONLY is None or path in INIT_ONLY else []
    p = subprocess.run([cc] + CFLAGS + init + game_flags(path) + ["-c", "-o", obj, path], cwd=ROOT,
                       capture_output=True, text=True, env=dict(os.environ, LC_ALL="C"))
    errs = first_error(p.stderr)
    if p.returncode == 0:
        return path, True, []
    if not errs:
        errs = [p.stderr.strip().splitlines()[-1] if p.stderr.strip() else "unknown failure"]
    return path, False, errs


# Zero bytes after a data piece on the host only (session 86): code that reads past the piece onto the
# PS2's next variable, where the piece cannot hold it. snd_rpc.c's func_001ecb08 reads the status block
# D_0063D640 to +0x2118 (docs/sound-spec.md 3); the piece holds 0x2100 (MIPS gas pads a section aligned
# to 16 or more to 16, and 0x2118 would run into D_0063F758). The PS2's last 0x18 bytes (entry 47: the
# text words D_0063F744 ... D_0063F754) cannot match the search (D_0063F754 is never written, so a match
# needs id 0 and a negative sub against the pointer D_0063F748); zeros cannot either (`used` 0).
HOST_TAIL = {"D_0063D640": 0x18}
# 2026-12-11 (docs/disc-support.md): True (tools/vita/build.py's Vita build): host_defs writes no byte of the ELF into
# defs_host.c, only zeros and the table kh1_disc_defs[] that host/port/lang.c fills them from at boot, from the disc
DISC_ZERO = False


def assemble_data():
    objs = []
    d = os.path.join(OUT, "data")
    os.makedirs(d, exist_ok=True)
    for f in sorted(os.listdir(os.path.join(ROOT, "src", "data"))):
        if not f.endswith(".s"):
            continue
        src = open(os.path.join(ROOT, "src", "data", f)).read()
        src = re.sub(r"^(\s*)\.word\b", r"\1.long", src, flags=re.M)
        for name, n in HOST_TAIL.items():
            src = re.sub(r"^(\s*PIECE_END %s,.*)$" % name, r"\1\n\t.space 0x%x" % n, src, flags=re.M)
        tmp = os.path.join(d, f)
        open(tmp, "w").write(src)
        obj = tmp[:-2] + ".o"
        p = subprocess.run(["as", "--32", "-o", obj, tmp], cwd=ROOT, capture_output=True, text=True)
        if p.returncode:
            print("data: %s does not assemble: %s" % (f, p.stderr.strip().splitlines()[0]))
        else:
            objs.append(obj)
    return objs


# What the Vita build (tools/vita/build.py) swaps: the nm that reads its objects, the assembler's
# symbol-type prefix ("%" on ARM, where "@" starts a comment) and the platform directories, each
# with the files it leaves out (host/null's main.c and pad.c are the host runner's own).
NM = "nm"
TYPE_PREFIX = "@"
# vita-port-kit's modules every platform shares (third_party/vita-port-kit, vendored: docs/vita-port-kit.md);
# a PLATFORM_DIRS entry that names a path under third_party/ is that directory, not one under host/
KIT = "third_party/vita-port-kit/vita/runtime/"
KIT_COSTACK = KIT + "costack"
KIT_RING = KIT + "ring"
KIT_DISC = KIT + "discimage"
PLATFORM_DIRS = [("null", ()), ("port", ()), (KIT_COSTACK, ()), (KIT_RING, ()), (KIT_DISC, ())]


def nm(objs, defined):
    args = [NM, "--defined-only" if defined else "--undefined-only"] + objs
    out = subprocess.run(args, capture_output=True, text=True).stdout
    syms = set()
    for l in out.splitlines():
        parts = l.split()
        if defined and len(parts) == 3 and parts[1] not in "Nn":
            syms.add(parts[2])
        elif not defined and len(parts) == 2 and parts[0] == "U":
            syms.add(parts[1])
    return syms


def sym_kind(s, failing_defs, asm_defs):
    if s in failing_defs:
        return "defined in a game file that does not compile yet"
    if s in asm_defs:
        return "defined in src/asm/ (hand asm: needs C)"
    if s.startswith("sce"):
        return "SDK call outside include/platform/ (" + s[:6] + "*)"
    if s.startswith("D_"):
        a = int(s[2:10], 16)
        if a < 0x100000:
            return "D_ below 0x100000 (kernel / scratchpad offsets)"
        if a >= 0x6A0000:
            return "D_ in the fixed memory map (vita-port-plan section 4)"
        return "D_ data / bss only the PS2 linker script defines"
    if s.startswith("func_"):
        a = int(s[5:13], 16)
        if a >= 0x0024F2E0:
            return "func_ in the SDK segment (libc / libgraph ...: the port's own)"
        return "func_ game code in no host object (the 9 unmatched; ppp functions a macro defines in a failing file)"
    return "libc / libm / compiler (" + s + ")" if len(s) < 24 else "other"


def host_defs(undefined, cc):
    """Define the D_ variables only the PS2 linker script places (bss with no
    C definition, and data the data pieces do not cover) in
    out/host/defs_host.c: each a byte array up to the next known address
    (out/gen/symbols.ld, out/gen/data.tsv), aligned as its address is; inside
    the ELF's loaded section it takes the user's ELF bytes (build output only,
    never committed), in .bss zeros."""
    import bisect
    import tomllib
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    from elf32 import Elf
    from pathlib import Path
    want = sorted(s for s in undefined if re.fullmatch(r"D_[0-9A-F]{8}", s)
                  and 0x100000 <= int(s[2:], 16) < 0x6A0000)
    if not want:
        return None
    known = set()
    for l in open(os.path.join(ROOT, "out", "gen", "symbols.ld")):
        m = re.search(r"PROVIDE\(\w+ = 0x([0-9a-f]+)\)", l)
        if m:
            known.add(int(m.group(1), 16))
    for l in open(os.path.join(ROOT, "out", "gen", "data.tsv")):
        f = l.split("\t")
        if re.fullmatch(r"[0-9a-f]{8}", f[0]):
            known.add(int(f[0], 16))
    ks = sorted(known)
    cfg = tomllib.load(open(os.path.join(ROOT, "kh1.toml"), "rb"))
    elf = Elf.load(Path(ROOT) / cfg["target"]["elf"])
    bss = elf.section(".bss")
    # Session 69: names with no C definition between them keep their PS2 distances (one block each, the
    # names `.set` inside it): code reaches from one into the next (campath's D_00575940 + 0x40 is
    # D_00575970 + 0x10). A C or data-piece definition (out/gen/data.tsv) ends a block, as does .bss.
    # A name inside a C or data-piece definition (campath.c's Cam D_00575940 holds D_00575970 at +0x30) is
    # that definition's bytes: it is `.set` into it.
    objs = sorted((int(f[0], 16), int(f[3], 16), f[1]) for f in (l.rstrip("\n").split("\t") for l in
                  open(os.path.join(ROOT, "out", "gen", "data.tsv"))) if re.fullmatch(r"[0-9a-f]{8}", f[0]))
    defined = [o[0] for o in objs]
    inside = []
    blocks = []
    for s in want:
        a = int(s[2:], 16)
        i = bisect.bisect_right(defined, a) - 1
        if i >= 0 and defined[i] < a < defined[i] + objs[i][1]:
            inside.append((s, objs[i][2], a - defined[i], defined[i] + objs[i][1] - a))
            continue
        j = bisect.bisect_right(ks, a)
        end = ks[j] if j < len(ks) else 0x6A0000
        if blocks and bisect.bisect_right(defined, blocks[-1][0]) == bisect.bisect_right(defined, a) \
                and (blocks[-1][0] < bss.addr) == (a < bss.addr):
            blocks[-1][1].append((s, a, end - a))
            blocks[-1][2] = end
        else:
            blocks.append([a, [(s, a, end - a)], end])
    out = ["/* Generated by tools/host/census.py --link: the D_ variables only the PS2",
           " * linker script defines, sized to the next known address; names with no C",
           " * definition between them share a block at their PS2 distances. Build output. */"]
    # the runs host/port/lang.c copies from the disc's ELF (every name below .bss), in both modes
    runs = []
    for first, names, end in blocks:
        if len(names) == 1:
            s, a, size = names[0]
            al = min(16, a & -a)
            if a < bss.addr:
                runs.append((s, 0, a, size))
            data = elf.read(a, size) if a < bss.addr and not DISC_ZERO else None
            if data:
                body = ", ".join("0x%02x" % b for b in data)
                out.append("unsigned char %s[0x%x] __attribute__((aligned(%d))) = {%s};" % (s, size, al, body))
            else:
                out.append("unsigned char %s[0x%x] __attribute__((aligned(%d)));" % (s, size, al))
            continue
        pad = first & 15  # the block starts on 16, so every name keeps its PS2 alignment
        blk = "kh1_hostblk_%08x" % first
        if first < bss.addr:
            runs.append((blk, pad, first, end - first))
        data = elf.read(first, end - first) if first < bss.addr and not DISC_ZERO else None
        if data:
            body = ", ".join("0x%02x" % b for b in bytes(pad) + data)
            out.append("unsigned char %s[0x%x] __attribute__((aligned(16))) = {%s};" % (blk, pad + end - first, body))
        else:
            out.append("unsigned char %s[0x%x] __attribute__((aligned(16)));" % (blk, pad + end - first))
        for s, a, size in names:
            out.append(('__asm__(".globl %s\\n.type %s, @object\\n.size %s, 0x%x\\n.set %s, %s + 0x%x");'
                        % (s, s, s, size, s, blk, pad + a - first)).replace("@object", TYPE_PREFIX + "object"))
    # (KH1DiscRun of host/include/platform/discmap.h, spelled out: no header, the names above have their own types)
    out.append("const struct { unsigned char *dst; unsigned int vaddr, size; } kh1_disc_defs[] = {%s{0, 0, 0}};"
               % "".join("{%s + 0x%x, 0x%08xu, 0x%xu}, " % (s, o, a, n) for s, o, a, n in runs))
    out.append("const unsigned int kh1_disc_defs_count = %d;" % len(runs))
    host_defs.inside = inside
    src = os.path.join(OUT, "defs_host.c")
    open(src, "w").write("\n".join(out) + "\n")
    obj = src + ".o"
    p = subprocess.run([cc] + CFLAGS + ["-c", "-o", obj, src], cwd=ROOT, capture_output=True, text=True)
    if p.returncode:
        print("host definitions: out/host/defs_host.c does not compile:\n%s" % p.stderr[:2000])
        return None
    print("host definitions: %d D_ variables in out/host/defs_host.c (%d with the ELF's bytes, %d in %d blocks), "
          "%d inside a C definition (out/host/aliases.ld)"
          % (len(want) - len(inside), sum(1 for l in out if "= {" in l), sum(len(b[1]) for b in blocks if len(b[1]) > 1),
             sum(1 for b in blocks if len(b[1]) > 1), len(inside)))
    return obj


def iop_flags():
    """host/port/iop.c: the user's sound driver as C (tools/host/iop_translate.py), made from LIBSSL.IRX (copied
    from their own disc into the repo's root, never committed) into out/gen/iop_rec.c; without it the
    interpreter runs the driver (docs/sound-spec.md "The driver as C")."""
    irx = next((os.path.join(ROOT, n) for n in ("LIBSSL.IRX", "libssl.irx") if os.path.exists(os.path.join(ROOT, n))), None)
    gen = os.path.join(ROOT, "out", "gen", "iop_rec.c")
    tool = os.path.join(ROOT, "tools", "host", "iop_translate.py")
    if not irx:
        return []
    if not os.path.exists(gen) or os.path.getmtime(gen) < max(os.path.getmtime(irx), os.path.getmtime(tool)):
        os.makedirs(os.path.dirname(gen), exist_ok=True)
        p = subprocess.run([sys.executable, "-I", tool, irx, gen], cwd=ROOT, capture_output=True, text=True)
        if p.returncode:
            print("iop_translate failed, the interpreter runs the sound driver:\n" + p.stderr)
            return []
        print(p.stdout.strip())
    return ["-DKH1_IOP_REC", "-I" + os.path.join(ROOT, "out", "gen")]


def vu0r_flags():
    """host/port/vu0r.c: the hand-written VU0 packet builders as C (2026-11-09, tools/host/vu0r_translate.py), made
    from src/asm/vu0_render_*.s into out/gen/vu0r_tr.c (never committed); without it they are stubs that draw
    nothing (docs/vita-port-plan.md 5.1b)."""
    gen = os.path.join(ROOT, "out", "gen", "vu0r_tr.c")
    tool = os.path.join(ROOT, "tools", "host", "vu0r_translate.py")
    srcs = [os.path.join(ROOT, "src", "asm", n) for n in ("vu0_render_1.s", "vu0_render_2.s")] + \
        [os.path.join(ROOT, "src", "data", "data_0048.s"),
         os.path.join(ROOT, "host", "port", "vu0r_cover.def")]
    if not all(os.path.exists(s) for s in srcs):
        return []
    if not os.path.exists(gen) or os.path.getmtime(gen) < max(os.path.getmtime(p) for p in srcs + [tool]):
        os.makedirs(os.path.dirname(gen), exist_ok=True)
        p = subprocess.run([sys.executable, "-I", tool, gen, "--root", ROOT], cwd=ROOT, capture_output=True, text=True)
        if p.returncode:
            print("vu0r_translate failed, the VU0 packet builders stay stubs:\n" + p.stderr)
            return []
        print(p.stdout.strip())
    return ["-DKH1_VU0R_TR", "-I" + os.path.join(ROOT, "out", "gen"), "-I" + os.path.join(ROOT, "host", "port")]


def discmap_flags():
    """host/port/lang.c: the disc map (tools/vita/discmap.py -> out/gen/discmap.c, docs/disc-support.md), the pieces the
    port loads from the user's disc ELF at boot.  Names, addresses and hashes only, made from src/data/*.s."""
    gen = os.path.join(ROOT, "out", "gen", "discmap.c")
    p = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "vita", "discmap.py"), "--out", gen],
                       cwd=ROOT, capture_output=True, text=True)
    if p.returncode:
        sys.exit("discmap failed:\n" + p.stdout + p.stderr)
    return ["-DKH1_DISCMAP", "-I" + os.path.join(ROOT, "out", "gen")]


def platform_flags(d, f):
    """host/port/vu1.c: the user's VU1 programs as C (session 137v, tools/vu/vu1_translate.py), made from
    the ELF into out/gen/vu1_tr.c (never committed); without the ELF the interpreter runs them all."""
    if (d, f) == ("port", "lang.c"):
        return discmap_flags()
    if (d, f) == ("port", "iop.c"):
        return iop_flags()
    if (d, f) in (("port", "vu0r.c"), ("port", "vu0r_fast.c")):
        return vu0r_flags()
    if (d, f) != ("port", "vu1.c"):
        return []
    elf = os.path.join(ROOT, "SLPS_251.98")
    gen = os.path.join(ROOT, "out", "gen", "vu1_tr.c")
    tool = os.path.join(ROOT, "tools", "vu", "vu1_translate.py")
    if not os.path.exists(elf):
        return []
    # 2026-11-03: the Gummi engine's programs (wm.x / gb.x, renderer-spec 2.5) too, from the user's overlays in
    # out/overlays (or $KH1_OVERLAYS) when they are there; without them the world map's 3D runs on the interpreter
    ovl_dir = os.environ.get("KH1_OVERLAYS", os.path.join(ROOT, "out", "overlays"))
    ovls = [os.path.join(ovl_dir, n) for n in ("wm.x", "gb.x") if os.path.exists(os.path.join(ovl_dir, n))]
    if not os.path.exists(gen) or os.path.getmtime(gen) < max([os.path.getmtime(elf), os.path.getmtime(tool)]
                                                                + [os.path.getmtime(o) for o in ovls]):
        p = subprocess.run([sys.executable, "-I", tool, elf, gen] + (["--overlay"] + ovls if ovls else []), cwd=ROOT,
                           capture_output=True, text=True)
        if p.returncode:
            print("vu1_translate failed, the interpreter runs every program:\n" + p.stderr)
            return []
    return ["-DKH1_VU1_TR", "-I" + os.path.join(ROOT, "out", "gen")]


# #281: an override table row for an overlay's function names it as tools/host/ovlnative.py renames it (wm_00f65480 for
# wm.x's func_00f65480).  Those are not in the game objects: link_census weakens them in the overlay's objects instead
# (ovr_overlay below), when OVR_TOOLS is set (--ovr here; tools/vita/build.py sets its own binutils).
OVL_OVR_RX = re.compile(r"^(?!func_)[a-z][a-z0-9_]*_00f[2-9a-d][0-9a-f]{4}$")
OVR_TOOLS = None  # (readelf, objcopy, nm) for the overlays' overrides, or None: no overlay overrides


def ovr_names(overlay):
    """host/ovr/overrides.tsv's function names: the main ELF's (overlay False) or the overlays' (True)"""
    names = []
    for l in open(os.path.join(ROOT, "host", "ovr", "overrides.tsv")):
        if l.strip() and not l.startswith("#"):
            n = l.rstrip("\n").split("\t")[0]
            if bool(OVL_OVR_RX.match(n)) == overlay:
                names.append(n)
    return names


def weaken_overrides(objs, names, readelf, objcopy, nm_tool, who):
    """Each name made weak in the one object of objs that defines it, the same code given the global name kh1c_<name>;
    stop if a name is defined in none or several, or if an object has a clone of one (name.constprop.0, .isra, .part:
    calls that would bypass the override)"""
    found = {}
    for chunk in range(0, len(objs), 200):
        out = subprocess.run([readelf, "-sW"] + objs[chunk:chunk + 200], cwd=ROOT, capture_output=True, text=True).stdout
        cur = None
        for l in out.splitlines():
            if l.startswith("File: "):
                cur = l[6:].strip()
                continue
            f = l.split()
            if len(f) == 8 and f[3] == "FUNC" and f[4] == "GLOBAL" and f[6].isdigit() and f[7] in names:
                found.setdefault(f[7], []).append((cur, int(f[1], 16), int(f[6])))
    for n in names:
        if len(found.get(n, [])) != 1:
            sys.exit("%s: override %s: defined in %d overlay objects (host/ovr/overrides.tsv)" % (who, n, len(found.get(n, []))))
    for obj in set(f[0][0] for f in found.values()):
        for l in subprocess.run([nm_tool, obj], cwd=ROOT, capture_output=True, text=True).stdout.splitlines():
            f = l.split()
            if len(f) == 3 and "." in f[2] and f[2].split(".")[0] in names:
                sys.exit("%s: override %s: %s has a clone of it, %s (calls that bypass the override)" % (who, f[2].split(".")[0], obj, f[2]))
    by_obj = {}
    for n in names:
        obj, value, ndx = found[n][0]
        by_obj.setdefault(obj, []).append((n, value, ndx))
    for obj, rows in by_obj.items():
        secs = {}
        for l in subprocess.run([readelf, "-SW", obj], cwd=ROOT, capture_output=True, text=True).stdout.splitlines():
            m = re.match(r"\s*\[\s*(\d+)\]\s+(\S+)", l)
            if m:
                secs[int(m.group(1))] = m.group(2)
        args = []
        for n, value, ndx in rows:
            args += ["--weaken-symbol=" + n, "--add-symbol", "kh1c_%s=%s:0x%x,global,function" % (n, secs[ndx], value)]
        p = subprocess.run([objcopy] + args + [obj], cwd=ROOT, capture_output=True, text=True)
        if p.returncode:
            sys.exit("%s: objcopy %s failed: %s" % (who, obj, p.stderr))


def ovr_overlay(ovl_objs):
    """#281: the override table's overlay rows weakened in the overlays' objects (OVR_TOOLS set)"""
    names = ovr_names(True)
    if not OVR_TOOLS or not names:
        return
    readelf, objcopy, nm_tool = OVR_TOOLS
    weaken_overrides(ovl_objs, names, readelf, objcopy, nm_tool, "overrides")
    print("overrides: %d overlay functions weakened for host/ovr (%s)" % (len(names), " ".join(names)))


def apply_overrides(results):
    """2026-11-19 (--ovr): host/ovr's override table as tools/vita/build.py applies it, so the host takes the Vita's
    overrides (the model draw's natobj hook among them): each listed game function made weak in its object, the same
    code given the global name kh1c_<name>, host/ovr's strong definition taking every call"""
    names = ovr_names(False)
    objs = [os.path.join(OUT, p + ".o") for p, ok, _ in results if ok]
    found = {}
    for chunk in range(0, len(objs), 200):
        out = subprocess.run(["readelf", "-sW"] + objs[chunk:chunk + 200], cwd=ROOT, capture_output=True, text=True).stdout
        cur = None
        for l in out.splitlines():
            if l.startswith("File: "):
                cur = l[6:].strip()
                continue
            f = l.split()
            if len(f) == 8 and f[3] == "FUNC" and f[4] == "GLOBAL" and f[6].isdigit() and f[7] in names:
                found.setdefault(f[7], []).append((cur, int(f[1], 16), int(f[6])))
    by_obj = {}
    for n in names:
        if len(found.get(n, [])) != 1:
            sys.exit("census: override %s: defined in %d game objects (host/ovr/overrides.tsv)" % (n, len(found.get(n, []))))
        obj, value, ndx = found[n][0]
        by_obj.setdefault(obj, []).append((n, value, ndx))
    for obj, rows in by_obj.items():
        secs = {}
        for l in subprocess.run(["readelf", "-SW", obj], cwd=ROOT, capture_output=True, text=True).stdout.splitlines():
            m = re.match(r"\s*\[\s*(\d+)\]\s+(\S+)", l)
            if m:
                secs[int(m.group(1))] = m.group(2)
        args = []
        for n, value, ndx in rows:
            args += ["--weaken-symbol=" + n, "--add-symbol", "kh1c_%s=%s:0x%x,global,function" % (n, secs[ndx], value)]
        p = subprocess.run(["objcopy"] + args + [obj], cwd=ROOT, capture_output=True, text=True)
        if p.returncode:
            sys.exit("census: objcopy %s failed: %s" % (obj, p.stderr))
    print("overrides: %d game functions weakened for host/ovr" % len(names))


SLOW = ("vu1.c", "vu0r.c", "vu0r_fast.c", "iop.c")  # two to four minutes each for the Vita, all others together about five


def link_census(results, cc, jobs=1):
    """jobs: how many platform files compile at once, SLOW's first.  They do not depend on each other: the objects and
    their order in the link are the same whatever it is."""
    ok_objs = [os.path.join(OUT, p + ".o") for p, ok, _ in results if ok]
    data_objs = assemble_data()
    null_objs = []
    todo = []  # (the source, the object, the command)
    # host/null: the null platform; host/port: what every port platform shares
    for d, skip in PLATFORM_DIRS:
        src = d if d.startswith("third_party/") else os.path.join("host", d)
        for f in sorted(os.listdir(os.path.join(ROOT, src))):
            if (f.endswith(".c") or f.endswith(".S")) and f not in skip:
                obj = os.path.join(OUT, "kit" if src != os.path.join("host", d) else d, f + ".o")
                os.makedirs(os.path.dirname(obj), exist_ok=True)
                todo.append((src + "/" + f, obj, [cc] + CFLAGS + platform_flags(d, f) + ["-c", "-o", obj, os.path.join(src, f)]))
    with ThreadPoolExecutor(jobs) as ex:
        ran = {obj: ex.submit(subprocess.run, cmd, cwd=ROOT, capture_output=True, text=True)
               for path, obj, cmd in sorted(todo, key=lambda t: os.path.basename(t[0]) not in SLOW)}
    for path, obj, _cmd in todo:
        p = ran[obj].result()
        if p.returncode:
            print("null platform: %s does not compile:\n%s" % (path, p.stderr))
        else:
            null_objs.append(obj)
    # the overlays whose every function has C (tools/host/ovlnative.py, include/platform/ovl.h)
    ovl_objs, _linked = ovlnative.build(cc, CFLAGS, OUT, nm)
    ovr_overlay(ovl_objs)
    null_objs += ovl_objs
    objs = ok_objs + data_objs + null_objs
    defined = nm(objs, True)
    # functions.tsv names: C defines the name, the data blob's .word uses func_<addr>
    alias = {}
    for l in open(os.path.join(ROOT, "functions.tsv")):
        parts = l.split("\t")
        if len(parts) >= 2 and not l.startswith("#") and parts[1].split():
            alias[parts[0]] = "func_" + parts[1].split()[0].lower()[-8:]
    # the func_<addr> spelling the data blob and the drafts use for a functions.tsv name: an
    # alias symbol, so the real link (--exe) resolves it too
    refs = nm(objs, False)
    pairs = sorted((alias[n], n) for n in defined if n in alias
                   and alias[n] in refs and alias[n] not in defined)
    # (a linker script assignment: an assembler .set to another object's symbol stays undefined)
    link_census.script = None
    if pairs:
        src = os.path.join(OUT, "aliases.ld")
        open(src, "w").write("".join("PROVIDE(%s = %s);\n" % (f, n) for f, n in pairs))
        link_census.script = src
    defined |= set(alias[n] for n in defined if n in alias)
    undefined = refs - defined
    hobj = host_defs(undefined, cc)
    if hobj:
        objs.append(hobj)
        null_objs.append(hobj)
        undefined -= nm([hobj], True)
        inside = getattr(host_defs, "inside", [])
        if inside:
            src = os.path.join(OUT, "aliases.ld")
            with open(src, "a" if link_census.script else "w") as f:
                f.write("".join("PROVIDE(%s = %s + 0x%x);\n" % (n, d, off) for n, d, off, _sz in inside))
            link_census.script = src
            undefined -= set(n for n, *_r in inside)
    if ovlnative.build.script:
        src = os.path.join(OUT, "aliases.ld")
        with open(src, "a" if link_census.script else "w") as f:
            f.write(ovlnative.build.script)
        link_census.script = src
        undefined -= set(re.findall(r"^(?:PROVIDE\()?(\w+) =", ovlnative.build.script, re.M))
    if link_census.script:
        # session 137v: without SANE_EXPR ld makes `X = sym + off` (outside SECTIONS) an absolute
        # symbol, and a relocatable link (the Vita's) then loses every relocation to it: the Vita
        # loads the data segment away from its link address (Vita3K does not), so those names
        # pointed 0x140000 off there (dktitle.x's file names read as "")
        src = link_census.script
        text = open(src).read()
        if not text.startswith("LD_FEATURE"):
            open(src, "w").write('LD_FEATURE("SANE_EXPR")\n' + text)
    # where the missing names are defined on the PS2 side
    failing_defs, asm_defs = set(), set()
    for p, ok, _ in results:
        if not ok:
            src = open(os.path.join(ROOT, p), errors="replace").read()
            # definitions: a function head (no `;` on its line) or a variable
            names = set(re.findall(r"^(?!extern|typedef)[A-Za-z_][\w \t\*]*?\b(\w+)[ \t]*\([^;\n]*$", src, re.M))
            names |= set(re.findall(r"^(?!extern|typedef)[A-Za-z_][\w \t\*]*?\b((?:D|func)_[0-9A-Fa-f]{8}\w*)[ \t]*[\[=;]", src, re.M))
            failing_defs |= names | set(alias[n] for n in names if n in alias)
    for f in os.listdir(os.path.join(ROOT, "src", "asm")):
        src = open(os.path.join(ROOT, "src", "asm", f), errors="replace").read()
        asm_defs |= set(re.findall(r"^\s*(?:glabel\s+|\.globl\s+)?(func_[0-9a-f]{8})\s*:?", src, re.M))
    kinds = {}
    for s in undefined:
        kinds.setdefault(sym_kind(s, failing_defs, asm_defs), []).append(s)
    with open(os.path.join(OUT, "undefined.txt"), "w") as f:
        for k in sorted(kinds):
            for s in sorted(kinds[k]):
                f.write("%s\t%s\n" % (k, s))
    print("link: %d objects (%d game, %d data, %d null platform / port), %d symbols undefined"
          % (len(objs), len(ok_objs), len(data_objs), len(null_objs), len(undefined)))
    link_census.objs = objs
    link_census.undefined = undefined
    small = []
    for k, v in sorted(kinds.items(), key=lambda kv: -len(kv[1])):
        if k.startswith("libc"):
            small.extend(v)
        else:
            print("  %5d  %s" % (len(v), k))
    if small:
        print("  %5d  libc / libm / compiler: %s" % (len(small), " ".join(sorted(small))))


def link_exe(objs, cc):
    """Link out/host/kh1-host from the census objects against the host libc."""
    exe = os.path.join(OUT, "kh1-host")
    extra = [link_census.script] if link_census.script else []
    asan = [f for f in ASAN_CFLAGS if f.startswith("-fsanitize")] if ASAN_CFLAGS[0] in CFLAGS else []
    p = subprocess.run([cc, "-m32", "-no-pie"] + asan + ["-o", exe] + objs + extra + ["-lm"], cwd=ROOT,
                       capture_output=True, text=True, env=dict(os.environ, LC_ALL="C"))
    if p.returncode:
        errs = [l for l in p.stderr.splitlines() if "undefined reference" in l or "multiple definition" in l]
        print("exe: the link fails (%d lines; first: %s)" % (len(p.stderr.splitlines()),
              (errs or p.stderr.strip().splitlines() or ["?"])[0]))
        open(os.path.join(OUT, "link.log"), "w").write(p.stderr)
        return 1
    if os.path.exists(os.path.join(OUT, "link.log")):
        os.remove(os.path.join(OUT, "link.log"))
    print("exe: %s linked (%d objects)" % (os.path.relpath(exe, ROOT), len(objs)))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cc", default=os.environ.get("HOST_CC", "gcc"))
    ap.add_argument("--files", metavar="CAUSE", help="list the files whose first error is CAUSE (a prefix)")
    ap.add_argument("--all-errors", action="store_true", help="count every error line, not one per file")
    ap.add_argument("--show", metavar="FILE", help="print one file's errors")
    ap.add_argument("--link", action="store_true", help="also count the symbols left undefined (see above)")
    ap.add_argument("--exe", action="store_true", help="also link out/host/kh1-host (see above)")
    ap.add_argument("--asan", action="store_true",
                    help="build with AddressSanitizer (stack and heap) into out/host-asan/; run with "
                         "ASAN_OPTIONS=handle_segv=0:detect_leaks=0 (overlay calls are SIGSEGVs main.c redirects)")
    ap.add_argument("--init", choices=["zero", "pattern"],
                    help="-ftrivial-auto-var-init=KIND on the game files, into out/host-init-KIND/ (see above)")
    ap.add_argument("--init-files", metavar="FILE", help="with --init: only the game paths listed in FILE")
    ap.add_argument("--cflags", default="", help="extra host compiler flags")
    ap.add_argument("--ovr", action="store_true", help="also host/ovr with the override table, as the Vita build "
                    "(2026-11-19: the model draw's natobj hook, so renderer B's native path runs on the host)")
    ap.add_argument("--x87", action="store_true", help="x87 float maths (the default before session 139) instead "
                    "of SSE's single precision (FLOAT_CFLAGS)")
    ap.add_argument("--out", help="output directory (default out/host, out/host-asan or out/host-init-KIND)")
    ap.add_argument("-j", type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()
    global OUT, INIT_ONLY, OVR_TOOLS
    if a.asan:
        OUT = os.path.join(ROOT, "out", "host-asan")
        CFLAGS.extend(ASAN_CFLAGS)
    if a.init:
        OUT = os.path.join(ROOT, "out", "host-init-" + a.init)
        INIT_FLAG.append("-ftrivial-auto-var-init=" + a.init)
        if a.init_files:
            INIT_ONLY = set(l.strip() for l in open(a.init_files) if l.strip())
    if a.out:
        OUT = os.path.abspath(a.out)
    if not a.x87:
        CFLAGS.extend(FLOAT_CFLAGS)
    CFLAGS.extend(a.cflags.split())

    files = [a.show] if a.show else game_files() + draft_files()
    with ThreadPoolExecutor(a.j) as ex:
        results = list(ex.map(lambda f: compile_one(a.cc, f), files))

    if a.show:
        print("\n".join(results[0][2]) or "compiles")
        return 0

    by_cause = {}
    for path, ok, errs in results:
        if ok:
            continue
        if a.all_errors:
            for e in errs:
                by_cause.setdefault(classify(e), []).append(path)
        else:
            by_cause.setdefault(classify(errs[0]), []).append(path)

    if a.files:
        for cause, paths in sorted(by_cause.items()):
            if cause.startswith(a.files):
                print("\n".join(sorted(set(paths))))
        return 0

    nok = sum(1 for r in results if r[1])
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, "census.tsv"), "w") as f:
        f.write("path\tok\tcause\tfirst_error\n")
        for path, ok, errs in results:
            f.write("%s\t%d\t%s\t%s\n" % (path, ok, "" if ok else classify(errs[0]),
                                          "" if ok else errs[0].replace("\t", " ")))
    nd = sum(1 for r in results if r[0].startswith("nonmatchings/"))
    print("%s: %d / %d game files compile (%d fail; %d of them drafts of unmatched functions)"
          % (a.cc, nok, len(results), len(results) - nok, nd))
    for cause, paths in sorted(by_cause.items(), key=lambda kv: -len(kv[1])):
        print("  %5d  %s" % (len(paths), cause))
    if a.ovr:
        apply_overrides(results)
        OVR_TOOLS = ("readelf", "objcopy", "nm")
        PLATFORM_DIRS.append(("ovr", ()))
    if a.link or a.exe:
        link_census(results, a.cc)
    if a.exe:
        return link_exe(link_census.objs, a.cc)
    return 0


if __name__ == "__main__":
    sys.exit(main())
