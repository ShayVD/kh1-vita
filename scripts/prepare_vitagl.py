#!/usr/bin/env python3
"""Build the vitaGL submodule (third_party/vitaGL, the fork ggdrn/vitaGL-KH1) without installing it into the SDK.

  python3 scripts/prepare_vitagl.py      # make deps; VITAGL=/path/to/vitaGL builds another checkout instead
"""
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FORK = "ggdrn/vitaGL-KH1"
SUBMODULE = ROOT / "third_party/vitaGL"


def git(library, *args):
    return subprocess.check_output(["git", "-C", str(library)] + list(args), text=True).strip()


def main():
    library = Path(os.environ.get("VITAGL", SUBMODULE))
    sdk = Path(os.environ.get("VITASDK", Path.home() / "vitasdk"))
    header = library / "source/vitaGL.h"
    required = ("vglBindSharedDepthBuffer", "vglTexturePalettePointer", "vglGetBufferDataPointer", "vglGetTextureStride", "vglSetLogCallback", "vglGetSceneFence")
    if not header.exists() or not all(name in header.read_text() for name in required):
        raise SystemExit("%s lacks the KH1 extensions (https://github.com/%s): run "
                         "git submodule update --init third_party/vitaGL" % (library, FORK))
    before = git(library, "rev-parse", "HEAD")
    if library.resolve() == SUBMODULE.resolve():
        stage = git(ROOT, "ls-files", "-s", "third_party/vitaGL").split()  # the gitlink: mode, commit, stage, path
        pinned = stage[1] if stage and stage[0] == "160000" else None
        if pinned and before != pinned:
            print("warning: third_party/vitaGL is at %s, not the pinned %s; run "
                  "git submodule update --init third_party/vitaGL" % (before[:12], pinned[:12]), file=sys.stderr)
    remote = git(library, "remote", "get-url", "origin")
    branch = git(library, "rev-parse", "--abbrev-ref", "HEAD")
    dirty = bool(git(library, "status", "--porcelain", "--untracked-files=no"))
    if FORK not in remote:
        print("warning: vitaGL origin is %s, not the fork %s" % (remote, FORK), file=sys.stderr)
    if dirty:
        print("warning: vitaGL has uncommitted changes; commit them on a branch of the fork", file=sys.stderr)
    env = dict(os.environ, VITASDK=str(sdk), LC_ALL="C",
               PATH=str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""))
    # All objects must use the same uniform ABI, cache and depth-store options.
    # 0.0.40: SAFE_DRAW=0 with HAVE_VERTEX_LAYOUT_CACHE=1 (the default): STRICT_DRAW_COMPLIANCE turned the layout cache off,
    # so every draw re-aligned its attributes (one stream each) and looked its patched vertex program up; the port's
    # vertices are interleaved in one VBO a draw (vitagl.c), the case the packed path and the cache take.  The 0.0.37 log's
    # Destiny Islands had ~17,000 draws a 2 s window at ~20 us each on the GPU thread.  KH1_VGL_SAFE_DRAW=1 builds as
    # before (SAFE_DRAW=1, no layout cache)
    safe_draw = os.environ.get("KH1_VGL_SAFE_DRAW", "0") == "1"
    flags = ["HAVE_SHADER_CACHE=1", "STORE_DEPTH_STENCIL=1", "NO_SPLASHSCREEN=1",
             "SAFE_UNIFORMS=1", "SAFE_DRAW=1" if safe_draw else "SAFE_DRAW=0", "LOG_ERRORS=1", "HAVE_CUSTOM_HEAP=1",
             "HAVE_UNFLIPPED_FBOS=0", "DEPTH_STENCIL_HACK=0", "HAVE_ACCURATE_MSAA=0", "DEBUG_THREAD_SAFENESS=0"]
    if not safe_draw:
        flags.append("HAVE_VERTEX_LAYOUT_CACHE=1")
    subprocess.run(["make", "clean"], cwd=library, env=env, check=True)
    subprocess.run(["make", "-j4"] + flags, cwd=library, env=env, check=True)
    after = git(library, "rev-parse", "HEAD")
    if before != after:
        raise RuntimeError("The vitaGL commit unexpectedly changed")
    output = ROOT / "build/deps/vitagl.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps({"source": str(library), "remote": remote, "branch": branch, "commit": before,
                                  "uncommitted_changes": dirty, "flags": flags,
                                  "library_sha256": hashlib.sha256((library / "libvitaGL.a").read_bytes()).hexdigest()},
                                 indent=2) + "\n")
    print("Built vitaGL %s (%s) from %s; no SDK installation performed" % (before[:7], branch, remote))


if __name__ == "__main__":
    main()
