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
vgl = os.path.join(ROOT, "third_party", "vitaGL")
if not os.path.isfile(os.path.join(vgl, "libvitaGL.a")):
    vgl = os.path.join(os.path.dirname(BUILD), "third_party", "vitaGL")
os.environ.update(VITASDK=sdk, VITAGL=vgl, KH1_VITA_DEPS=os.path.join(BUILD, "deps", "vita"),
                  KH1_BUILD_VERSION=r["version"], KH1_APP_VER=r["app_ver"], KH1_TITLE=r["title"], KH1_LANG=r["lang"],
                  LC_ALL="C", PATH=os.path.join(sdk, "bin") + os.pathsep + os.environ.get("PATH", ""))
if r.get("gummi_vu1_programs", "").startswith("translated (wm.x") and os.path.isdir(os.path.join(BUILD, "overlays-en")):
    os.environ["KH1_OVERLAYS"] = os.path.join(BUILD, "overlays-en")

# The batch's objects carry its checkout's path in their debug info (DW_AT_comp_dir, file names); the files compiled
# here get the same one, so an unchanged tree relinks byte for byte (KH1_RELINK_BATCH_ROOT, default ../kh1-vita-batch
# beside the main checkout that owns RELINK_FROM).
batch_root = os.environ.get("KH1_RELINK_BATCH_ROOT",
                            os.path.join(os.path.dirname(os.path.dirname(BUILD)), "kh1-vita-batch"))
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
