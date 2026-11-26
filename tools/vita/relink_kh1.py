#!/usr/bin/env python3
"""kh1-vita's relink_build hook for Encore's targets/vita/tools/relink.py (generalises worker #342's relink.py):
tools/vita/build.py as `make vpk` runs it, with every compile whose object the batch build left in OUT reused,
except the files relink.py lists (LIST) and generated sources (under out/), which are compiled again.  The game
overrides (host/ovr/overrides.tsv) are weakened only in the objects compiled here: the reused ones were weakened by
the batch build already, and a second objcopy pass would find no global definition and stop.

  relink_kh1.py OUT LIST        (cwd: the worker's checkout; env RELINK_FROM: the batch's build/work)
  relink_kh1.py FROM - --built-rev   the commit FROM's build was made from (tools/vita/relink.game's relink_built_rev)

The build's environment comes from the batch build's report (build/reports/<version>.json whose vita_elf_sha256 is
RELINK_FROM's vita/kh1.elf): the same version string, APP_VER, title and language, so an unchanged tree relinks to the
batch's kh1.elf byte for byte.
"""
import ast
import glob
import hashlib
import json
import os
import subprocess
import sys

ROOT = os.getcwd()
OUT, LIST = os.path.realpath(sys.argv[1]), sys.argv[2]
FROM = os.environ["RELINK_FROM"]
BUILD = os.path.dirname(FROM)  # the batch's build/


def report():
    elf = os.path.join(FROM, "vita", "kh1.elf")
    h = hashlib.sha256(open(elf, "rb").read()).hexdigest()
    for p in sorted(glob.glob(os.path.join(BUILD, "reports", "*.json")), key=os.path.getmtime, reverse=True):
        r = json.load(open(p))
        if r.get("vita_elf_sha256") == h:
            return r
    sys.exit("relink_kh1: no report in %s/reports names %s's SHA-256: was it built by make vpk?" % (BUILD, elf))


if len(sys.argv) > 3 and sys.argv[3] == "--built-rev":
    print(report()["source_commit"])
    sys.exit(0)

r = report()
sdk = os.environ.get("VITASDK", "/usr/local/vitasdk")
# The batch's objects carry its checkout's path in their debug info (DW_AT_comp_dir, file names); the files compiled
# here get the same one, so an unchanged tree relinks byte for byte (KH1_RELINK_BATCH_ROOT, default ../kh1-vita-batch
# beside the main checkout that owns RELINK_FROM).
batch_root = os.environ.get("KH1_RELINK_BATCH_ROOT",
                            os.path.join(os.path.dirname(os.path.dirname(BUILD)), "kh1-vita-batch"))
from_root = os.path.dirname(os.path.realpath(BUILD))  # the checkout that owns RELINK_FROM's build/ ($MAIN)


def batch_vitagl():
    """#359: the vitaGL the batch build linked, never the worker's or $MAIN's submodule (either can be an older
    library): the report's copy of build/deps/vitagl.json names its checkout and the library's SHA-256."""
    meta = r.get("vitagl")
    if isinstance(meta, str):
        meta = ast.literal_eval(meta)  # build_vpk.py stores it as str(dict)
    if not meta:
        meta = json.load(open(os.path.join(BUILD, "deps", "vitagl.json")))
    lib = os.path.join(meta["source"], "libvitaGL.a")
    if not os.path.isfile(lib):
        sys.exit("relink_kh1: the batch's vitaGL %s is gone: run make vpk" % lib)
    if hashlib.sha256(open(lib, "rb").read()).hexdigest() != meta["library_sha256"]:
        sys.exit("relink_kh1: %s is not the library the batch linked (SHA-256 %s in the report): the batch's vitaGL "
                 "was rebuilt since; run make vpk" % (lib, meta["library_sha256"]))
    print("relink: vitaGL %s from %s (the batch's)" % (meta.get("commit", "?")[:12], meta["source"]))
    return meta["source"]


DISC_NAMES = {"SLPS_251.98": ("SLPS_251.98",), "LIBSSL.IRX": ("LIBSSL.IRX", "libssl.irx")}


def disc_inputs():
    """#359: the user's SLPS_251.98 and LIBSSL.IRX where the batch build found them (the batch checkout's root or
    decomp/, then the --from tree's checkout and its runtime/), so a fresh worktree needs no links.  The worker's own
    copies win when it has them.  {path in the worker's root: the file to read instead}"""
    dirs = []
    for d in (batch_root, from_root):
        dirs += [d, os.path.join(d, "decomp"), os.path.join(d, "runtime")]
    found = {}
    for key, names in DISC_NAMES.items():
        if any(os.path.isfile(os.path.join(ROOT, n)) for n in names):
            continue
        for d in dirs:
            hit = next((os.path.join(d, n) for n in names if os.path.isfile(os.path.join(d, n))), None)
            if not hit:
                continue
            if key == "SLPS_251.98" and r.get("source_elf_sha256") and \
                    hashlib.sha256(open(hit, "rb").read()).hexdigest() != r["source_elf_sha256"]:
                continue  # (not the ELF the batch was built from: the PT-BR one, another disc)
            found[os.path.join(ROOT, key)] = os.path.realpath(hit)
            print("relink: %s from %s" % (key, os.path.realpath(hit)))
            break
    return found


def init_decomp():
    """#359: the game's sources, tables and kh1.ld are links into the decomp submodule (src -> decomp/src, ...).  A
    fresh worktree has it empty: check it out from the batch's (or --from's) local copy, never over the network."""
    if os.path.isfile(os.path.join(ROOT, "decomp", "kh1.toml")):
        return
    for d in (batch_root, from_root):
        src = os.path.join(d, "decomp")
        if not os.path.isfile(os.path.join(src, "kh1.toml")):
            continue
        print("relink: decomp/ is not initialised: checking it out from %s (no network)" % src, flush=True)
        p = subprocess.run(["git", "-c", "protocol.file.allow=always", "-c", "submodule.decomp.url=" + src,
                            "submodule", "update", "--init", "--reference", src, "decomp"], cwd=ROOT)
        if p.returncode == 0:
            return
    sys.exit("relink_kh1: decomp/ is not initialised and no local copy has its commit: run git -c "
             "protocol.file.allow=always submodule update --init --reference $MAIN/decomp decomp")


init_decomp()
vgl = batch_vitagl()
os.environ.update(VITASDK=sdk, VITAGL=vgl, KH1_VITA_DEPS=os.path.join(BUILD, "deps", "vita"),
                  KH1_BUILD_VERSION=r["version"], KH1_APP_VER=r["app_ver"], KH1_TITLE=r["title"], KH1_LANG=r["lang"],
                  LC_ALL="C", PATH=os.path.join(sdk, "bin") + os.pathsep + os.environ.get("PATH", ""))
DISC = disc_inputs()
if r.get("gummi_vu1_programs", "").startswith("translated (wm.x") and os.path.isdir(os.path.join(BUILD, "overlays-en")):
    os.environ["KH1_OVERLAYS"] = os.path.join(BUILD, "overlays-en")

if os.path.isdir(batch_root) and os.path.realpath(batch_root) != os.path.realpath(ROOT):
    PREFIX_MAP = ["-ffile-prefix-map=%s=%s" % (os.path.realpath(ROOT), batch_root)]
else:
    PREFIX_MAP = []

listed = {os.path.realpath(os.path.join(ROOT, l.strip())) for l in open(LIST) if l.strip()}
sys.path.insert(0, os.path.join(ROOT, "tools", "vita"))
sys.argv = [os.path.join(ROOT, "tools", "vita", "build.py")]
import build  # noqa: E402
import census  # noqa: E402
import ovlnative  # noqa: E402
build.CFLAGS.extend(PREFIX_MAP)


class _DiscPath:
    """os.path for build.py and census.py: a join that names a disc input in the worker's root gives DISC's file"""
    def __getattr__(self, n):
        return getattr(os.path, n)

    def join(self, *a):
        p = os.path.join(*a)
        return DISC.get(p, p)


class _DiscOs:
    path = _DiscPath()

    def __getattr__(self, n):
        return getattr(os, n)


if DISC:
    import pathlib  # noqa: E402
    import datamap  # noqa: E402  (build.py imports write_data_map from it at link time)

    build.os = census.os = _DiscOs()

    class _DiscRoot(type(pathlib.Path())):
        def __truediv__(self, n):
            return pathlib.Path(DISC.get(os.path.join(ROOT, str(n)), os.path.join(str(self), str(n))))

    datamap.Path = lambda p: _DiscRoot(p) if os.path.realpath(str(p)) == os.path.realpath(ROOT) else pathlib.Path(p)

    # census.host_defs loads the ELF as Path(ROOT) / kh1.toml's target elf, through tools/elf32.py
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import elf32  # noqa: E402
    _elf_load = elf32.Elf.load.__func__
    elf32.Elf.load = classmethod(lambda cls, path: _elf_load(cls, DISC.get(str(path), path)))

real_run = subprocess.run
reused, compiled, compiled_args = [], [], set()


def generated(src):
    return src.startswith(OUT + "/")


def keep(cmd):
    """True: a compile whose object is there and whose source is neither listed nor generated."""
    if not (isinstance(cmd, list) and "-c" in cmd and "-o" in cmd):
        return False
    obj = os.path.join(ROOT, cmd[cmd.index("-o") + 1])
    src = os.path.realpath(os.path.join(ROOT, cmd[-1]))
    if src in listed or generated(src) or not os.path.isfile(obj):
        compiled.append(os.path.relpath(src, ROOT))
        compiled_args.add(os.path.normpath(cmd[-1]))
        return False
    reused.append(src)
    return True


class Proxy:
    def __getattr__(self, n):
        return getattr(subprocess, n)

    def run(self, cmd, *a, **k):
        if keep(cmd):
            return subprocess.CompletedProcess(cmd, 0, "", "")
        return real_run(cmd, *a, **k)


census.subprocess = Proxy()
ovlnative.subprocess = Proxy()

real_compile = build.compile_game
fresh_game = []


def compile_game(cc, files, ovl, out):
    todo = [f for f in files if os.path.realpath(os.path.join(ROOT, f)) in listed
            or not os.path.isfile(os.path.join(out, f + ".o"))]
    res = {p: (p, ok, e) for p, ok, e in real_compile(cc, todo, ovl & set(todo), out)} if todo else {}
    if not todo:  # (real_compile sets these on build.compile_game, which is this function)
        compile_game.calls, compile_game.returns = {}, []
    fresh_game[:] = [p for p, ok, _ in res.values() if ok]
    compiled.extend(todo)
    print("relink: %d game files compiled, %d objects reused from the batch build" % (len(todo), len(files) - len(todo)))
    return [res.get(f, (f, True, [])) for f in files]


build.compile_game = compile_game


def globals_in(objs, nm):
    out = set()
    for o in objs:
        for l in real_run([nm, "-g", "--defined-only", o], capture_output=True, text=True).stdout.splitlines():
            f = l.split()
            if len(f) == 3 and f[1] == "T":
                out.add(f[2])
    return out


real_apply = build.apply_overrides


def apply_overrides(b, prefix, results, out):
    objs = [os.path.join(out, p + ".o") for p in fresh_game]
    names = set(build.census.ovr_names(False)) & globals_in(objs, b + prefix + "nm")
    if not names:
        print("relink: game overrides: none defined in the recompiled objects (the reused ones have theirs)")
        return
    saved = build.override_table
    build.override_table = lambda: sorted(names)
    try:
        real_apply(b, prefix, [(p, True, []) for p in fresh_game], out)
    finally:
        build.override_table = saved


build.apply_overrides = apply_overrides

real_ovr_overlay = census.ovr_overlay


def ovr_overlay(ovl_objs):
    # ovlnative names an overlay object after its source: ovl/wm/a.c -> OUT/ovl/wm/ovl__wm__a.c.o
    fresh = [o for o in ovl_objs if os.path.basename(o)[:-2].replace("__", "/") in compiled_args]
    if not fresh or not census.OVR_TOOLS:
        print("relink: overlay overrides: none recompiled (the reused objects have theirs)")
        return
    readelf, objcopy, nm = census.OVR_TOOLS
    names = sorted(set(census.ovr_names(True)) & globals_in(fresh, nm))
    if names:
        census.weaken_overrides(fresh, names, readelf, objcopy, nm, "overrides")
        print("relink: overlay overrides weakened in %d recompiled objects: %s" % (len(fresh), " ".join(names)))


census.ovr_overlay = ovr_overlay

rc = build.main()
print("relink: %d compiles reused, %d run: %s" % (len(reused), len(compiled), " ".join(sorted(set(compiled)))))
sys.exit(rc)
