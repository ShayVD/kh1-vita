#!/usr/bin/env python3
"""The first Vita build (phase 5, docs/vita-build.md): the game's C, the data pieces and the
platform code (host/null's GS model and DMA walk, host/port, host/vita) compiled for the Vita's
Cortex-A9 with vitasdk, linked, and packed as out/vita/kh1-decomp.vpk.

    python3 -I tools/vita/build.py               # needs $VITASDK (or /usr/local/vitasdk) and a
                                                  # PS2 `make` first (the data pieces, symbols.ld)
    python3 -I tools/vita/build.py --linux-arm   # the same code for 32-bit ARM Linux (the host's
                                                  # null runner, host/null/main.c): out/armlinux/kh1-arm,
                                                  # run under qemu-arm (gcc-arm-linux-gnueabihf,
                                                  # qemu-user), to check the ARM build without a Vita

It reuses tools/host/census.py's compile and link steps with the Vita's compiler: the game files
and the drafts of the unmatched functions as census --exe takes them, the D_ names only the PS2
linker script places (defs_host.c) and the functions.tsv aliases (aliases.ld).

**The VPK holds bytes from your own ELF** (the data pieces and defs_host.c's initial values, as
the host build does): it is build output for your own Vita, never to be shared or committed.
The game's disc image is not in it; the Vita reads it from ux0:data/kh1/ (host/vita/main.c).

For custom launcher art, put icon0.png, bg.png, startup.png, pic0.png and template.xml in
runtime/vita-art/. The images must be 8-bit indexed PNGs at the Vita's dimensions.

What runs and what does not: docs/vita-build.md.
"""
import argparse
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "host"))
import census  # noqa: E402
sys.path.insert(0, os.path.join(ROOT, "third_party", "vita-port-kit", "vita", "tools"))
import vpk_pack  # noqa: E402
import livearea_png  # noqa: E402
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import returncheck  # noqa: E402
import shaderseed  # noqa: E402

# KH1_TITLE / KH1_APP_VER: scripts/build_vpk.py's versioned archives override them.
TITLE = os.environ.get("KH1_TITLE", "Kingdom Hearts - VITA REMIX")
TITLE_ID = "KHDC00001"
VERSION = os.environ.get("KH1_APP_VER", "00.01")

# census.py's host flags for ARM: gnu89 and the gcc 2.96 leniencies, char signed as on the EE
# (ARM's is unsigned), no fused multiply-add (portability rule 7).  -fno-aggressive-loop-optimizations
# (2026-11-26, 0.0.229: the Gummi ship never fired): the game declares tables as `extern T x` with a
# trailing `ent[1]` and loops `ent[i]` for i < n; gcc 15 took ent[1]'s bound as the loop's trip count
# (more is undefined behaviour) and kept one pass (wm.x func_00f2f400 looked at the first piece only).
CFLAGS = [
    "-std=gnu89", "-g", "-w", "-fsigned-char", "-fno-strict-aliasing", "-ffp-contract=off",
    "-fno-aggressive-loop-optimizations",
    "-Iinclude", "-Ihost/include", "-Isrc", "-I" + census.KIT + "ucontext/std", "-Ihost/null", "-Ihost/vita",
    "-Wno-error=implicit-function-declaration", "-Wno-error=int-conversion",
    "-Wno-error=incompatible-pointer-types", "-Wno-error=implicit-int",
]
CFLAGS += ["-Ithird_party/vita2d-font", "-mfp16-format=ieee"]
CFLAGS.append('-DKH1_BUILD_VERSION="' + os.environ.get("KH1_BUILD_VERSION", "development") + '"')
# 2026-12-11 (docs/disc-support.md): one VPK for every supported disc.  The Vita build holds no byte of the disc's ELF:
# the data pieces (src/data/*.s) and defs_host.c's blocks are zeros, filled at boot from the user's own disc by
# host/port/lang.c (out/gen/discmap.c).  KH1_EMBED_PIECES=1 embeds the build ELF's bytes as before (the comparison;
# the disc's bytes still replace them at boot).  The ARM Linux build keeps the bytes (its tests run without a disc).
DISC_ZERO = os.environ.get("KH1_EMBED_PIECES", "") in ("", "0")
# The optimisation (`--opt`, or KH1_VITA_OPT): the game's flags, the platform's (host/null, host/port, host/vita:
# the VU1 programs, the GS worker, the GPU thread) and the link's.  vitasdk's gcc already targets the Vita's A9
# by default (armv7-a, -mtune=cortex-a9, -mfpu=neon, hard float, Thumb-2: `arm-vita-eabi-gcc -v`), so -mcpu /
# -mfpu add nothing.  None changes a float result: -ffp-contract=off stays, no -ffast-math.  LTO is for the
# platform only: the game's files declare a function as a variable where they take its address (`extern u8
# func_x[]`, legal one file at a time), which LTO's merge refuses.  Fat objects: census.py's nm reads them.
LTO = ["-flto=auto", "-ffat-lto-objects"]
OPTS = {
    "o2": (["-O2"], [], []),
    "o3": (["-O3"], [], []),
    "lto": (["-O2"], LTO, ["-O2", "-flto=auto"]),
    "o3lto": (["-O3"], LTO, ["-O3", "-flto=auto"]),
}
DEFAULT_OPT = "o2"  # o3lto measured no faster on a Vita (docs/vita-build.md "Clocks and compiler flags")

# Stage 9 round 3 (docs/native-plan.md): per-unit flags for the game's hottest objects in the qemu-arm profiles of the
# Destiny Islands room and Traverse Town (tools/host/pcprof_ra.py --units), after the game's own -O2.  None changes a
# float result (no -ffast-math, -ffp-contract=off kept, and gcc puts no float vector code on ARMv7's NEON without
# -funsafe-math-optimizations); the override table's functions in them stay called through their symbols (no clone
# of an overridden name: apply_overrides checks).  KH1_VITA_UNITOPT=0 builds without them (the A/B).
UNIT_OPT = {
    "src/model/motion.nostrict.c": ["-O3"],  # the motion curves, objmotion, the skeleton (4.5 / 2.5 %)
    "src/model/mdlgs.nostrict.c": ["-O3"],   # the bone matrices into the GS packets (4.0 / 3.1 %)
    "src/hand/vu0.c": ["-O3"],               # the VU0 asm's port C (3.2 / 1.3 %)
    "src/coll/mapcoll.c": ["-O3"],           # the map collision (2.9 / 2.8 %)
}
if os.environ.get("KH1_VITA_UNITOPT") == "0":
    UNIT_OPT = {}
# 2026-11-13 (busy-profile): headers forced into a game file (host/include/platform/vu0inl.h: the VU0 macro ops of the
# translated ppp code inlined, config vu0inl=).  Not tied to KH1_VITA_UNITOPT: the switch is at run time.
UNIT_INC = {
    "src/ppp/kemdl.nostrict.c": ["-include", "platform/vu0inl.h"],     # pppKeMdlDttDraw: models as sprites
    "src/ppp/keshpdtt.nostrict.c": ["-include", "platform/vu0inl.h"],  # the shapes' sprites
}

# Stage 9 (2026-11-13): KH1_FNPROF=1 builds the opt-in function profile (host/vita/fnprof.c, config fnprof=1):
# the game's files, host/ovr and the port's math / builder / walk entry files get -finstrument-functions.  A
# profiling build only: every instrumented call pays two hook calls.
# The headers' inline helpers (a NEON op each) are left out: a hook pair on each would outweigh them.
FNPROF = ["-finstrument-functions", "-finstrument-functions-exclude-file-list=vu0r_v4.h,vu0r_ops.h,vu0r_mat.h,forms.h,platform/vu.h,vu0inl.h"] \
    if os.environ.get("KH1_FNPROF") == "1" else []
FNPROF_PORT = {("port", f) for f in ("libvu0.c", "vu0.c", "asm_c.c", "vu0r.c", "vu0r_fast.c", "vu0r_native.c", "ppp.c", "ppp_batch.c")} | \
              {("null", f) for f in ("dmawalk.c", "plat_null.c", "threads.c")}

# gcc 14 and later refuse these by default (vitasdk's gcc is 15; the Linux cross gcc may be older)
CFLAGS_GCC14 = ["-Wno-error=return-mismatch", "-Wno-error=declaration-missing-parameter-type"]

# vitasdk's gcc (arm-vita-eabi, a bare-metal EABI) makes an enum as small as its values, one byte for most;
# the EE's gcc and every host's make it an int.  The game's structs have enum fields (EN, a one-value enum the
# matching code uses for its alias set: grideff.c's EntLb), so on the Vita their layout was not the EE's: the
# grid effect's DMA tags came out wrong and the Dive's floor vanished every other frame (docs/vita-build.md
# "The flashing floor").  The game's files take int enums (-fno-short-enums); host/vita's own files keep
# the SDK's one-byte enums, which its structs (SceGxm's, vita2d's) are laid out for.
census_platform_flags = census.platform_flags
PLATFORM_OPT = []
# memmap.c defines its names in top-level asm (`.set`), which LTO's symbol table does not see
NO_LTO = {("port", "memmap.c")}
def platform_opt(d, f):
    return [x for x in PLATFORM_OPT if x not in LTO] if (d, f) in NO_LTO else PLATFORM_OPT
def vita_platform_flags(d, f):
    # the kit's modules (third_party/vita-port-kit) are vitasdk code like host/vita's: the SDK's enums
    # host/vita/keys (#342): main.c's config keys by subsystem, compiled as main.c is
    sdk = d in ("vita", "vita/keys") or d.startswith("third_party/")
    prof = FNPROF if d == "ovr" or (d, f) in FNPROF_PORT else []
    # the kit's perfcount is C99 (a loop's own counter); the other kit modules keep the port's gnu89 (its inline rules)
    std = ["-std=gnu99"] if d == census.KIT + "perfcount" else []
    return census_platform_flags(d, f) + platform_opt(d, f) + (["-fshort-enums"] if sdk else []) + std + prof
def armlinux_platform_flags(d, f):
    return census_platform_flags(d, f) + platform_opt(d, f)

# --gxm's flags for host/vita/gxm.c and its stand-in (as tools/vita/gxmcheck.sh's, for ARM)
CFLAGS_GXM = ["-std=gnu99", "-w", "-DKH1_HOST", "-fno-pic", "-fno-stack-protector", "-mfpu=neon", "-Iinclude", "-Ihost/include", "-Isrc",
              "-Ihost/null", "-Ihost/vita"]

# the two targets: the Vita, and 32-bit ARM Linux for qemu-arm (the host's null runner as it is,
# with the kit's context switch and host/armlinux's overlay answer)
TARGETS = {
    "vita": dict(
        out="out/vita", prefix="arm-vita-eabi-", defines=["-DKH1_VITA", "-fno-short-enums"],
        dirs=[("null", ("main.c",)), ("port", ()), ("ovr", ()), ("vita", ("gxm.c",)), ("vita/keys", ()), ("third_party/vita2d-font", ()), (census.KIT_COSTACK, ()), (census.KIT_RING, ()), (census.KIT_DISC, ()), (census.KIT + "ucontext", ())]
        + [(census.KIT + m, ()) for m in ("config", "log", "clocks", "watchdog", "procparam", "audioout", "touch", "modmenu", "perfcount")],
        link=["-Wl,-q", "-Wl,--no-warn-rwx-segments", "-Wl,--no-enum-size-warning",
              "-Wl,--wrap=memcmp",  # 0.4.9: host/vita/fastcmp.c in front of every memcmp (fastcmp=)
              # #506: vitasdk's linker script keeps this much room after the text segment, where vita-elf-create
              # puts its import / export tables (Encore targets/vita/docs/gotchas.md 17): address space, not memory
              "-Wl,--defsym=__sce_headroom=0x4000"],
        libs=["-lvitaGL", "-lstdc++", "-lmathneon", "-lSceAppUtil_stub", "-lvitashark", "-lSceShaccCgExt", "-lSceShaccCg_stub", "-ltaihen_stub", "-lSceKernelDmacMgr_stub", "-lSceDisplay_stub", "-lSceGxm_stub", "-lSceSysmodule_stub", "-lSceCommonDialog_stub",
              "-lSceAppMgr_stub", "-lScePgf_stub", "-lSceAudio_stub", "-lSceNgsUser_stub", "-lSceNgs_stub", "-lSceCtrl_stub", "-lSceTouch_stub", "-lSceSysmem_stub", "-lSceKernelModulemgr_stub", "-lScePower_stub", "-lkubridge_stub_weak", "-lm"]),  # (kubridge: crashrep.c)
    "linux-arm": dict(
        out="out/armlinux", prefix="arm-linux-gnueabihf-", defines=["-DKH1_HOST", "-fno-pic", "-fno-stack-protector", "-mfpu=neon"],
        dirs=[("null", ()), ("port", ()), ("ovr", ()), ("vita", ("main.c", "pad.c", "display.c", "menu.c", "log_batch.c", "log_async.c", "vitagl.c", "vgl_ui.c", "movie.c", "perfcount.c", "crashrep.c", "fastcmp.c")), ("armlinux", ()),
              (census.KIT_COSTACK, ()), (census.KIT_RING, ()), (census.KIT_DISC, ()), (census.KIT + "ucontext", ())],
        link=["-no-pie", "-Wl,--no-warn-execstack"], libs=["-lm"]),
}

# The overlay entry D_00F20000: the game loads an overlay's MIPS code there and calls its first byte,
# and the same name is the load's destination (and a sound bank's or a capture's buffer).  In the
# files that name it, the preprocessed text's calls (`D_00F20000(` outside a declaration, or a cast
# of it called at once, `...) D_00F20000)(`) go to kh1_ovl_entry (host/vita/main.c); every other use
# stays the buffer.  gumisave.c's func_001b9c60 keeps a cast pointer and calls it later: on the Vita
# that call jumps into data (the Gummi overlays are not decompiled either).
OVL_CALL = re.compile(r"(?<![\w\s])(\s*)D_00F20000(\s*\(|\s*\)\s*\()|(\b(?:return|else|do)\s+)D_00F20000(\s*\()")


def ovl_callers(files):
    return set(f for f in files if "D_00F20000" in open(os.path.join(ROOT, f), errors="replace").read())


def ovl_rewrite(text):
    """The calls of the overlay entry in a preprocessed file to kh1_ovl_entry; the count."""
    n = [0]

    def sub(m):
        n[0] += 1
        if m.group(3) is not None:
            return m.group(3) + "kh1_ovl_entry" + m.group(4)
        return m.group(1) + "kh1_ovl_entry" + m.group(2)
    text = OVL_CALL.sub(sub, text)
    return "int kh1_ovl_entry();\n" + text, n[0]


def assemble_data(asm, out):
    """src/data/*.s for ARM: `.word` is 4 bytes as on MIPS; `@progbits` / `@object` are `%` (`@` starts
    an ARM comment).  census.HOST_TAIL's zeros after a piece as on the host."""
    objs = []
    d = os.path.join(out, "data")
    os.makedirs(d, exist_ok=True)
    inc = open(os.path.join(ROOT, "include", "data", "piece.inc")).read().replace("@progbits", "%progbits") \
        .replace("@object", "%object")
    if census.DISC_ZERO:
        # the pieces as zeros of their sizes (docs/disc-support.md): PIECE_END still checks each size
        a = '.incbin "out/data/pieces/\\name\\().bin", \\off, \\len'
        b = '.incbin "out/data/pieces/\\name\\().bin"\n'
        if a not in inc or b not in inc:
            sys.exit("vita: include/data/piece.inc changed: the zero pieces need its two .incbin lines")
        inc = inc.replace(a, ".fill \\len, 1, 0").replace(b, ".fill \\size, 1, 0\n")
    open(os.path.join(d, "piece.inc"), "w").write(inc)
    for f in sorted(os.listdir(os.path.join(ROOT, "src", "data"))):
        if not f.endswith(".s"):
            continue
        src = open(os.path.join(ROOT, "src", "data", f)).read()
        src = src.replace('"include/data/piece.inc"', '"%s"' % os.path.join(d, "piece.inc"))
        src = src.replace("@progbits", "%progbits").replace("@object", "%object")
        for name, n in census.HOST_TAIL.items():
            src = re.sub(r"^(\s*PIECE_END %s,.*)$" % name, r"\1\n\t.space 0x%x" % n, src, flags=re.M)
        tmp = os.path.join(d, f)
        open(tmp, "w").write(src)
        obj = tmp[:-2] + ".o"
        p = subprocess.run([asm, "-o", obj, tmp], cwd=ROOT, capture_output=True, text=True)
        if p.returncode:
            print("data: %s does not assemble: %s" % (f, p.stderr.strip().splitlines()[0]))
        else:
            objs.append(obj)
    return objs


# 2026-12-02 (0.0.244's crash, docs/gs-worker-ops.md "0.0.244: the override and IPA-RA"): a game file that defines a
# function of the override table is compiled with -fno-ipa-ra.  apply_overrides makes the name weak after the compile,
# so host/ovr's form takes the calls, but gcc's IPA-RA had already let the same file's callers keep values in the
# registers the game's own form leaves alone (r0-r3, r12, d0-d7, d16-d31) across the call.  0.0.244: mapcoll.c's
# func_001191c8 kept the face id in r0 across func_00115940, whose host/ovr form (neonprof=1's timed path) returns with
# r0 = kh1_ovr_now_us(): the id became a clock value and func_00104eb0 read past the triangles (a data abort)
OVR_NAMES = None


def noipa(path):
    global OVR_NAMES
    if OVR_NAMES is None:
        OVR_NAMES = set(override_table())
    try:
        text = open(os.path.join(ROOT, path), errors="replace").read()
    except OSError:
        return []
    # (a definition: at the start of a line, a return type, the name, its parameters, then the body's brace)
    return ["-fno-ipa-ra"] if any(re.search(r"^[A-Za-z_][\w \t*]*\b%s\s*\([^;{]*\)\s*\{" % re.escape(n), text, re.M)
                                  for n in OVR_NAMES) else []


def compile_game(cc, files, ovl, out):
    calls = {}
    # 2026-11-16 (triage ticket 2, tools/vita/returncheck.py): the game files without -w and with gcc's two warnings of
    # an undefined return value on; main() fails the build on a hit tools/vita/return_allow.tsv does not list
    cflags = returncheck.without_w(census.CFLAGS) + returncheck.warn_flags(gcc_major(cc))
    found = []

    def one(path):
        obj = os.path.join(out, path + ".o")
        os.makedirs(os.path.dirname(obj), exist_ok=True)
        src = path
        if path in ovl:
            p = subprocess.run([cc] + census.CFLAGS + census.game_flags(path) + UNIT_INC.get(path, []) + ["-E", path], cwd=ROOT, capture_output=True, text=True)
            if p.returncode:
                return path, False, census.first_error(p.stderr) or [p.stderr.strip()[-300:]]
            text, calls[path] = ovl_rewrite(p.stdout)
            src = os.path.join(out, path + ".i")
            open(src, "w").write(text)
        p = subprocess.run([cc] + cflags + census.game_flags(path) + FNPROF + UNIT_OPT.get(path, []) + (UNIT_INC.get(path, []) if path not in ovl else []) + noipa(path) + ["-c", "-o", obj, src], cwd=ROOT, capture_output=True, text=True,
                           env=dict(os.environ, LC_ALL="C"))
        found.extend(returncheck.hits(p.stderr))
        errs = census.first_error(p.stderr)
        return path, p.returncode == 0, errs or ([p.stderr.strip()[-300:]] if p.returncode else [])
    with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        res = list(ex.map(one, files))
    compile_game.calls = calls
    compile_game.returns = found
    return res


# Stage 9 (docs/native-plan.md, host/ovr/overrides.tsv): the port override table.  Each listed game function keeps its
# matching C, compiled as always, but the name is made weak in the game's object and the same code gets a second,
# global name kh1c_<name>; host/ovr's strong definition (the NEON form) then takes every call, those in the game's
# own file included, and calls kh1c_<name> when its bit of the override mask (config neon=, host KH1_HOST_NEON) is 0.
# #281: the table's overlay rows (wm_00f65480: ovlnative's names) are weakened in the overlays' objects by census's
# link step (census.ovr_overlay, with census.OVR_TOOLS set below), not here.
def override_table():
    return census.ovr_names(False)


def apply_overrides(b, prefix, results, out):
    names = override_table()
    if not names:
        return
    objs = [os.path.join(out, p + ".o") for p, ok, _ in results if ok]
    found = {}
    for chunk in range(0, len(objs), 200):
        p = run([b + prefix + "readelf", "-sW"] + objs[chunk:chunk + 200], "readelf")
        cur = objs[chunk]  # (readelf writes "File:" lines only for two files or more: a relink can bring one, #538)
        for l in p.stdout.splitlines():
            if l.startswith("File: "):
                cur = l[6:].strip()
                continue
            f = l.split()
            # Num: Value Size Type Bind Vis Ndx Name
            if len(f) == 8 and f[3] == "FUNC" and f[4] == "GLOBAL" and f[6].isdigit() and f[7] in names:
                found.setdefault(f[7], []).append((cur, int(f[1], 16), int(f[6])))
    for n in names:
        if len(found.get(n, [])) != 1:
            sys.exit("vita: override %s: defined in %d game objects (host/ovr/overrides.tsv)" % (n, len(found.get(n, []))))
    # round 3: a clone of an overridden function (name.constprop.0, .isra, .part) would take some of its calls past the
    # override; none may exist (per-unit -O3 makes more clones)
    for obj in set(f[0][0] for f in found.values()):
        for l in run([b + prefix + "nm", obj], "nm").stdout.splitlines():
            f = l.split()
            if len(f) == 3 and "." in f[2] and f[2].split(".")[0] in names:
                sys.exit("vita: override %s: %s has a clone of it, %s (calls that bypass the override)" % (f[2].split(".")[0], obj, f[2]))
    by_obj = {}
    for n in names:
        obj, value, ndx = found[n][0]
        by_obj.setdefault(obj, []).append((n, value, ndx))
    for obj, rows in by_obj.items():
        secs = {}
        for l in run([b + prefix + "readelf", "-SW", obj], "readelf").stdout.splitlines():
            m = re.match(r"\s*\[\s*(\d+)\]\s+(\S+)", l)
            if m:
                secs[int(m.group(1))] = m.group(2)
        args = []
        for n, value, ndx in rows:
            # the value keeps the Thumb bit, as readelf shows it
            args += ["--weaken-symbol=" + n, "--add-symbol", "kh1c_%s=%s:0x%x,global,function" % (n, secs[ndx], value)]
        run([b + prefix + "objcopy"] + args + [obj], "objcopy " + obj)
    print("overrides: %d game functions weakened for host/ovr (%s)" % (len(names), " ".join(names)))


def run(args, what):
    p = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
    if p.returncode:
        print("vita: %s failed:\n%s%s" % (what, p.stdout[-3000:], p.stderr[-3000:]))
        sys.exit(1)
    return p


def tool_prefix(name):
    """The compiler prefix's directory: vitasdk's bin, or PATH for the Linux cross compiler."""
    if name == "vita":
        sdk = os.environ.get("VITASDK", "/usr/local/vitasdk")
        b = os.path.join(sdk, "bin")
        if not os.path.exists(os.path.join(b, "arm-vita-eabi-gcc")):
            sys.exit("vita: no vitasdk at %s (set VITASDK; docs/vita-build.md says how to get it)" % sdk)
        return b + os.sep
    p = subprocess.run(["sh", "-c", "command -v arm-linux-gnueabihf-gcc"], capture_output=True, text=True)
    if p.returncode:
        sys.exit("vita: --linux-arm needs arm-linux-gnueabihf-gcc (apt install gcc-arm-linux-gnueabihf qemu-user)")
    return os.path.dirname(p.stdout.strip()) + os.sep


def gcc_major(cc):
    v = subprocess.run([cc, "-dumpversion"], capture_output=True, text=True).stdout.strip()
    return int(v.split(".")[0]) if v[:1].isdigit() else 0


def code_gap(b, elf):
    """Bytes between the end of the executable LOAD segment and the next LOAD segment's start."""
    out = subprocess.run([b + "arm-vita-eabi-readelf", "-lW", elf], capture_output=True, text=True).stdout
    loads = [l.split() for l in out.splitlines() if l.strip().startswith("LOAD")]
    loads = sorted((int(x[2], 16), int(x[5], 16), "E" in x[6:-1]) for x in loads)
    for i, (va, memsz, ex) in enumerate(loads[:-1]):
        if ex:
            return loads[i + 1][0] - (va + memsz)
    return None


# #530 (docs/vita-main-memory.md): the most the program may take of the Vita's main memory (its LOAD segments: code, data
# and .bss), in KiB.  GXM makes every render target from what is left after it, newlib's heap and vitaGL's pools, Vita3K
# does not model that limit, and 0.8.317 crashed at a save point with 122,361.  Do not raise it to make a build pass:
# put a large table in kh1_plat_bigmem's memory (host/vita/main.c) or in the heap, and measure on the console
STATIC_MAX_KIB = 118 * 1024


def static_kib(headers):
    """The LOAD segments' memory in KiB, from `readelf -lW`'s output."""
    loads = [l.split() for l in headers.splitlines() if l.strip().startswith("LOAD")]
    return sum(int(x[5], 16) for x in loads) // 1024


def static_check(b, elf):
    """Print the program's main memory; false when it is over the limit."""
    kib = static_kib(subprocess.run([b + "arm-vita-eabi-readelf", "-lW", elf], capture_output=True, text=True).stdout)
    print("vita: the program takes %d KiB of main memory (at most %d)" % (kib, STATIC_MAX_KIB))
    if 0 < kib <= STATIC_MAX_KIB:
        return True
    print("vita: too much static memory: a menu's render target would find none (docs/vita-main-memory.md)")
    return False


def package_art(out):
    """Use the local Vita artwork when installed, otherwise generate the default LiveArea."""
    folder = Path(ROOT) / "runtime" / "vita-art"
    if not folder.exists():
        return list(vpk_pack.placeholder_livearea(os.path.join(out, "sce_sys")))

    paths = {**livearea_png.IN_VPK, "pic0.png": "sce_sys/pic0.png",
             "template.xml": "sce_sys/livearea/contents/template.xml"}
    sizes = {**livearea_png.SIZES, "pic0.png": (960, 544)}
    art = []
    for name, destination in paths.items():
        source = folder / name
        if not source.is_file():
            raise vpk_pack.PackError(f"missing local Vita artwork: {source}")
        if name in sizes:
            error = livearea_png.check_png_bytes(source.read_bytes(), sizes[name], str(source))
            if error:
                raise vpk_pack.PackError(error)
        art.append((str(source), destination))
    return art


def package(b, out, elf):
    """The VPK: vita-port-kit's vita/tools/vpk_pack.py (the process-parameter check, vita-elf-create, make-fself,
    mksfoex with ATTRIBUTE2=12, pack-vpk); the work files stay in out/."""
    vpk = os.path.join(out, "kh1-decomp.vpk")
    try:
        art = package_art(out)
        if os.environ.get("KH1_DEEP_PROFILE") == "1":
            cpu_build = os.environ["KH1_LIBPERF_BUILD"]
            gpu_build = os.environ["KH1_GPUPROF_BUILD"]
            art += [(os.path.join(cpu_build, "user/libperf.suprx"), "libperf.suprx"),
                    (os.path.join(cpu_build, "libperf.skprx"), "libperf.skprx"),
                    (os.path.join(gpu_build, "psp2_gpuprof.skprx"), "psp2_gpuprof.skprx")]
        # 0.0.47: the Destiny Islands start's save image (host/null/room.c), made from the user's own disc by a host run
        # (KH1_HOST_SAVEDUMP), never committed (runtime/ stays out of git, as the ISO).  2026-12-11 (docs/disc-support.md,
        # phase 2): not packed by default, so the VPK holds nothing made from a disc; KH1_PACK_DISTART=1 packs it as
        # before.  distart=1 also reads it from ux0:data/kh1/di_start.sav (host/vita/main.c di_start)
        di = os.path.join(ROOT, "runtime", "di_start.sav")
        if os.environ.get("KH1_PACK_DISTART") == "1" and os.path.isfile(di):
            art.append((di, "data/di_start.sav"))
            print("vita: packing runtime/di_start.sav as app0:data/di_start.sav (the Destiny Islands start)")
        # 0.4.6 (docs/shader-cache-plan.md): a vitaGL shader cache from outside the repo (KH1_SHADER_SEED=DIR, else
        # runtime/shaders-vitagl; KH1_SHADER_SEED=0 none) packed as app0:shaders/; host/vita/shaderseed.h copies it into
        # ux0:data/kh1/shaders-vitagl at boot (config shaderseed=), so a new install reads its shaders, not compiles them
        seed, line = shaderseed.art(ROOT, os.environ.get("VITAGL", os.path.join(ROOT, "third_party", "vitaGL")), out)
        art += seed
        print(line)
        return vpk_pack.pack(elf, vpk, TITLE_ID, VERSION, TITLE, art, work=out, b=b)
    except vpk_pack.PackError as e:
        print("vita: %s" % e)
        sys.exit(1)


def translations_missing():
    """What census.platform_flags would fall back to the interpreter for (an empty list: both translations on):
    the sound driver (LIBSSL.IRX -> out/gen/iop_rec.c) and the VU1 programs (SLPS_251.98 -> out/gen/vu1_tr.c)."""
    out = []
    if not census.iop_flags():
        out.append("LIBSSL.IRX (from your own disc's root) is missing from the repo root or does not translate: "
                   "the sound driver would run on the interpreter")
    if not census_platform_flags("port", "vu1.c"):
        out.append("SLPS_251.98 is missing from the repo root or does not translate: the VU1 programs would run on "
                   "the interpreter")
    return out


def gummi_overlays_missing():
    """Which of wm.x / gb.x census.platform_flags will not find (in $KH1_OVERLAYS or out/overlays): without them the
    Gummi engine's VU1 programs (P100-P104) are left out of out/gen/vu1_tr.c and run on the interpreter."""
    d = os.environ.get("KH1_OVERLAYS", os.path.join(ROOT, "out", "overlays"))
    return d, [n for n in ("wm.x", "gb.x") if not os.path.isfile(os.path.join(d, n))]


def allow_no_gummi():
    """KH1_ALLOW_NO_GUMMI=1 (as scripts/build_vpk.py, #265): build without wm.x / gb.x, the Gummi programs on the
    interpreter."""
    return os.environ.get("KH1_ALLOW_NO_GUMMI", "") not in ("", "0")


def run_by_build_vpk():
    """scripts/build_vpk.py runs this script with KH1_VITA_DEPS and KH1_APP_VER both set, after it has checked
    wm.x / gb.x itself (#265): this script does not check them a second time then (#283)."""
    return bool(os.environ.get("KH1_VITA_DEPS")) and bool(os.environ.get("KH1_APP_VER"))


def check_gummi_overlays(name):
    """Stop an English build without wm.x / gb.x unless KH1_ALLOW_NO_GUMMI=1 (#282 for --linux-arm, #283 for the
    Vita when this script runs on its own).  build_vpk.py extracts them from its build disc into out/overlays."""
    if name == "vita" and run_by_build_vpk():
        return
    ovl_dir, lost = gummi_overlays_missing()
    if not lost:
        return
    detail = ("%s not in %s ($KH1_OVERLAYS, or out/overlays): the Gummi engine's VU1 programs would run on "
              "the interpreter (\"no translated program\"; Gummi profiles and digests from this build are "
              "wrong)" % (" / ".join(lost), os.path.relpath(ovl_dir, ROOT)))
    if not allow_no_gummi():
        sys.exit("%s: Error: %s. Copy your disc's wm.x and gb.x there (or set KH1_OVERLAYS to a folder with "
                 "them%s; docs/vita-build.md \"Build\"), or set KH1_ALLOW_NO_GUMMI=1 to build without the Gummi "
                 "programs as C" % (name, detail, "" if name == "linux-arm" else
                                     ", or build with `make vpk KH1_ISO=/path/to/en.iso`, which extracts them"))
    print("%s: Warning (KH1_ALLOW_NO_GUMMI): %s" % (name, detail), flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--linux-arm", action="store_true", help="build out/armlinux/kh1-arm for qemu-arm instead")
    ap.add_argument("--gxm", action="store_true",
                    help="with --linux-arm: also out/armlinux/kh1-arm-gxm, the Vita's GPU renderer on the sceGxm "
                         "stand-in (tools/vita/gxmcheck.sh's, compiled for ARM)")
    ap.add_argument("--opt", choices=sorted(OPTS), default=os.environ.get("KH1_VITA_OPT", DEFAULT_OPT),
                    help="the optimisation (default %s; KH1_VITA_OPT sets it too)" % DEFAULT_OPT)
    ap.add_argument("--allow-interpreter", action="store_true",
                    help="build even without LIBSSL.IRX in the repo root, or with an SLPS_251.98 that does not translate: "
                         "the sound driver (or the VU1 programs) then run on the interpreter, much slower "
                         "(KH1_VITA_ALLOW_INTERP=1 sets it too). A missing SLPS_251.98 still stops the build: the "
                         "data map and the link need it")
    a = ap.parse_args()
    global PLATFORM_OPT
    opt_c, PLATFORM_OPT, opt_link = OPTS[a.opt]
    name = "linux-arm" if a.linux_arm else "vita"
    # 2026-11-23 (#282): an English --linux-arm build without wm.x / gb.x ran the Gummi programs on the interpreter
    # without a word ("no translated program"), so #277's Gummi profile and digests from it were wrong.  Stop, as
    # scripts/build_vpk.py does for the VPK (#265), unless KH1_ALLOW_NO_GUMMI=1.  #283: the Vita build too when this
    # script runs on its own (not under build_vpk.py, which checks them itself).
    check_gummi_overlays(name)
    t = TARGETS[name]
    b = tool_prefix(name)
    cc = b + t["prefix"] + "gcc"
    out = os.path.join(ROOT, t["out"])
    if not os.path.exists(os.path.join(ROOT, "out", "gen", "symbols.ld")):
        sys.exit("vita: run the PS2 `make` first (out/gen/symbols.ld, out/data/pieces/)")

    # 2026-11-01: three VPKs in a row (natchain, pendgpu, main 9a95cf9) were built without LIBSSL.IRX in the repo
    # root, so their sound driver ran on the MIPS interpreter (~0.8 s of a core more per 2 s window) and nobody
    # noticed until a Vita log was read.  The translations are now required unless asked for otherwise.
    # 2026-11-23 (#283): --linux-arm too, whose profiles and digests are as wrong without them.
    missing = translations_missing()
    if missing:
        for m in missing:
            print("%s: %s" % (name, m))
        # #285: the opt-out covers a missing LIBSSL.IRX, or an SLPS_251.98 that does not translate, but not a
        # missing SLPS_251.98: the ARM data map (datamap.py, out/gen/data.tsv) reads its .bss address and checks each
        # D_ definition against it, and the link (census.host_defs) takes its bytes.  Stop now, not after compiling.
        if not os.path.isfile(os.path.join(ROOT, "SLPS_251.98")):
            sys.exit("%s: Error: SLPS_251.98 (from your own disc's root) is not in the repo root. --allow-interpreter "
                     "does not cover it: the ARM data map (out/gen/data.tsv) and the link read it. Copy it into the "
                     "repo root (docs/vita-build.md \"Build\")" % name)
        if not (a.allow_interpreter or os.environ.get("KH1_VITA_ALLOW_INTERP") == "1"):
            sys.exit("%s: refusing to build a slow %s; copy the file(s) above into the repo root, or pass "
                     "--allow-interpreter (docs/vita-build.md \"The sound's driver as C\")"
                     % (name, "VPK" if name == "vita" else "kh1-arm"))
        print("%s: %s\n%s: building WITHOUT the translation(s) above (--allow-interpreter)\n%s: %s"
              % (name, "!" * 60, name, name, "!" * 60))

    deps = os.environ.get("KH1_VITA_DEPS")
    if deps and name == "vita":
        CFLAGS.append("-I" + os.path.join(deps, "include"))
        t["link"].append("-L" + os.path.join(deps, "lib"))
    if name == "vita":
        vgl = os.environ.get("VITAGL", os.path.join(ROOT, "third_party", "vitaGL"))  # the pinned submodule
        CFLAGS.append("-I" + os.path.join(vgl, "source"))
        t["libs"][0] = os.path.join(vgl, "libvitaGL.a")
        if os.environ.get("KH1_DEEP_PROFILE") == "1":
            required = ("KH1_LIBPERF_ROOT", "KH1_LIBPERF_BUILD", "KH1_GPUPROF_ROOT", "KH1_GPUPROF_BUILD")
            if any(not os.environ.get(key) for key in required):
                sys.exit("vita: profiling needs " + ", ".join(required))
            cpu_root, cpu_build, gpu_root, gpu_build = (os.environ[key] for key in required)
            inputs = [os.path.join(cpu_build, "user/user_stubs/libScePerf_stub_weak.a"),
                      os.path.join(gpu_build, "stubs/libpsp2_gpuprof_stub_weak.a"),
                      os.path.join(cpu_build, "user/libperf.suprx"),
                      os.path.join(cpu_build, "libperf.skprx"),
                      os.path.join(gpu_build, "psp2_gpuprof.skprx")]
            if any(not os.path.isfile(path) for path in inputs):
                sys.exit("vita: build both profiling libraries before the diagnostic VPK")
            CFLAGS.extend(["-DKH1_DEEP_PROFILE", "-I" + os.path.join(cpu_root, "include"),
                           "-I" + os.path.join(gpu_root, "include")])
            t["libs"] = inputs[:2] + t["libs"]
    census.OUT = out
    census.CFLAGS = CFLAGS + opt_c + t["defines"] + (CFLAGS_GCC14 if gcc_major(cc) >= 14 else [])
    census.NM = b + t["prefix"] + "nm"
    census.TYPE_PREFIX = "%"
    census.PLATFORM_DIRS = t["dirs"]
    census.platform_flags = vita_platform_flags if name == "vita" else armlinux_platform_flags
    census.assemble_data = lambda: assemble_data(b + t["prefix"] + "as", out)
    census.DISC_ZERO = DISC_ZERO and name == "vita"
    print("%s: data pieces %s" % (name, "zeros, loaded from the disc at boot (docs/disc-support.md)" if census.DISC_ZERO
                                  else "with the build ELF's bytes (the disc's replace them at boot)"))
    os.makedirs(out, exist_ok=True)

    files = census.game_files() + census.draft_files()
    results = compile_game(cc, files, ovl_callers(files), out)
    bad = [r for r in results if not r[1]]
    calls = compile_game.calls
    print("%s: %d / %d game files compile (%d calls of the overlay entry in %d files)" %
          (name, len(results) - len(bad), len(results), sum(calls.values()), sum(1 for v in calls.values() if v)))
    for path, _ok, errs in bad[:20]:
        print("  %s: %s" % (path, (errs or ["?"])[0]))
    if bad:
        return 1
    if returncheck.judge(compile_game.returns, returncheck.load_allow(), who=name):
        return 1
    apply_overrides(b, t["prefix"], results, out)

    # Generate the native data map without the Linux-only PS2 compiler.
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from datamap import write_data_map
    data_objs = census.assemble_data()
    write_data_map(ROOT, [os.path.join(out, path + ".o") for path, ok, _ in results if ok] + data_objs)
    census.assemble_data = lambda: data_objs
    census.OVR_TOOLS = (b + t["prefix"] + "readelf", b + t["prefix"] + "objcopy", b + t["prefix"] + "nm")
    census.link_census(results, cc, jobs=min(4, os.cpu_count() or 1))
    objs = census.link_census.objs
    extra = [census.link_census.script] if census.link_census.script else []
    elf = os.path.join(out, "kh1.elf" if name == "vita" else "kh1-arm")
    t["link"] = opt_link + t["link"]
    p = subprocess.run([cc] + t["link"] + ["-o", elf] + objs + extra + t["libs"], cwd=ROOT,
                       capture_output=True, text=True)
    if p.returncode:
        open(os.path.join(out, "link.log"), "w").write(p.stderr)
        syms = sorted(set(re.findall(r"undefined reference to `([^']+)'", p.stderr)))
        lines = [l for l in p.stderr.splitlines() if "undefined reference" in l or "multiple definition" in l]
        print("%s: the link fails (%d undefined: %s; %s/link.log)" % (name, len(syms), " ".join(syms[:30]), t["out"]))
        print("\n".join((lines or p.stderr.splitlines())[:10]))
        return 1
    if name == "vita":
        # vita-elf-create puts its import / export tables (~3 KiB) after the code segment, before the
        # data segment's page: when the code ends just short of a page (session 140: 1,168 bytes
        # left) it fails with "segment 1 overlaps".  Pad the code segment onto the next page then.
        gap = code_gap(b, elf)
        if gap is not None and gap < 0x1000:
            pad = os.path.join(out, "segpad.o")
            asm = os.path.join(out, "segpad.s")
            open(asm, "w").write('.section .rodata.kh1_segpad,"a"\n.space %d\n' % (gap + 512))
            run([b + "arm-vita-eabi-as", "-o", pad, asm], "the segment pad")
            run([cc] + t["link"] + ["-o", elf] + objs + [pad] + extra + t["libs"], "the padded link")
            print("vita: the code segment padded by %d bytes (%d were left before the data's page)" % (gap + 512, gap))
    if name == "vita":
        # the SDK reads these by name (the process parameters, newlib's heap); LTO drops a variable
        # nothing references, and the app then starts with the default 256 KiB stack and stops at once.
        # The kit's check wants them defined: newlib leaves an undefined weak _newlib_heap_size_user behind
        lost = vpk_pack.check_procparams(elf, b)
        if lost:
            print("vita: %s missing from the link (dropped by LTO?)" % " ".join(lost))
            return 1
        if not static_check(b, elf):
            return 1
    # 2026-11-02: a CONTEXT_ONLY copy (common.h: weak off the EE, "the real definition wins at link") wins when the
    # real one is in a library: an archive member is not pulled for a symbol already defined.  wm.x's draft
    # func_00f7ad38's sinf / cosf returning 0 replaced libm's for the whole game, and the 3D went black on the Vita.
    # Weak code left in the link is such a copy (the toolchain's own __aeabi_*div0 aside, and glibc crt1's data_start
    # in the ARM Linux link)
    nms = subprocess.run([census.NM, elf], capture_output=True, text=True).stdout.splitlines()
    weak = sorted(set(f[2] for f in (l.split() for l in nms) if len(f) == 3 and f[1] == "W" and not f[2].startswith(("__aeabi_", "_Z", "__cxa_", "__gnu_", "_Unwind_")) and f[2] != "data_start"))
    if weak:
        print("%s: weak code in the link, a CONTEXT_ONLY copy in place of the real definition: %s" % (name, " ".join(weak[:20])))
        print("  (guard the copy with #ifdef KH1_PS2 in its source)")
        return 1
    print("%s: %s linked (%d objects, --opt %s, per-unit flags on %d objects)" % (name, os.path.relpath(elf, ROOT), len(objs), a.opt, len(UNIT_OPT)))
    if name == "linux-arm" and a.gxm:
        # 2026-10-31: tools/vita/gxmcheck.sh's run on ARM (NEON, the Vita's float and struct layout), so the
        # native renderer's pictures can be compared with the x86 stand-in's (vita-build.md)
        sdk = os.environ.get("VITASDK", "/usr/local/vitasdk")
        cf = CFLAGS_GXM + opt_c + ["-I" + os.path.join(sdk, "arm-vita-eabi", "include")]
        gobjs = []
        for src in ("host/vita/gxm.c", "tests/host/gxm_mock.c"):
            o = os.path.join(out, os.path.basename(src) + ".gxm.o")
            run([cc] + cf + ["-c", src, "-o", o], src)
            gobjs.append(o)
        gelf = elf + "-gxm"
        run([cc] + t["link"] + ["-o", gelf] + objs + gobjs + extra + t["libs"], "the gxm link")
        print("linux-arm: %s linked (the GPU renderer on its stand-in)" % os.path.relpath(gelf, ROOT))
    if name == "linux-arm":
        print("linux-arm: run it as the host runner: KH1_HOST_ISO=... QEMU_LD_PREFIX=/usr/arm-linux-gnueabihf "
              "qemu-arm %s" % os.path.relpath(elf, ROOT))
        return 0
    if census.DISC_ZERO:
        # docs/disc-support.md: no data piece or defs block may carry the build ELF's bytes
        # phase 2: the whole ELF, LIBSSL.IRX and the overlays, in any symbol (KH1_NODATA_PIECES=1: pieces only)
        ovl_dir = os.environ.get("KH1_OVERLAYS", os.path.join(ROOT, "out", "overlays"))
        also = [os.path.join(ROOT, "LIBSSL.IRX")] + sorted(
            os.path.join(ovl_dir, f) for f in (os.listdir(ovl_dir) if os.path.isdir(ovl_dir) else []) if f.endswith(".x"))
        chk = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "vita", "nodata_check.py"), elf,
                              os.path.join(ROOT, "SLPS_251.98"), "--nm", census.NM, "--also"] + also
                             + (["--pieces-only"] if os.environ.get("KH1_NODATA_PIECES") == "1" else []),
                             cwd=ROOT, capture_output=True, text=True)
        print(chk.stdout.strip() or chk.stderr.strip())
        if chk.returncode:
            return 1
    vpk = package(b, out, elf)
    print("vita: %s (%d KiB)%s" % (os.path.relpath(vpk, ROOT), os.path.getsize(vpk) // 1024,
          ": no bytes of the disc (nodata_check)" if census.DISC_ZERO and os.environ.get("KH1_NODATA_PIECES") != "1"
          and os.environ.get("KH1_PACK_DISTART") != "1" else ": holds bytes of your disc, never share it"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
