#!/usr/bin/env python3
"""Build the sibling vitaGL checkout (the fork ggdrn/vitaGL-KH1) without installing it into the SDK."""
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FORK = "ggdrn/vitaGL-KH1"


def git(library, *args):
    return subprocess.check_output(["git", "-C", str(library)] + list(args), text=True).strip()


def main():
    library = Path(os.environ.get("VITAGL", ROOT.parent / "vitaGL"))
    sdk = Path(os.environ.get("VITASDK", Path.home() / "vitasdk"))
    header = library / "source/vitaGL.h"
    required = ("vglBindSharedDepthBuffer", "vglTexturePalettePointer", "vglGetBufferDataPointer", "vglGetTextureStride", "vglSetLogCallback", "vglGetSceneFence")
    if not header.exists() or not all(name in header.read_text() for name in required):
        raise SystemExit("../vitaGL lacks the KH1 extensions: check out the master branch of https://github.com/%s" % FORK)
    before = git(library, "rev-parse", "HEAD")
    remote = git(library, "remote", "get-url", "origin")
    branch = git(library, "rev-parse", "--abbrev-ref", "HEAD")
    dirty = bool(git(library, "status", "--porcelain", "--untracked-files=no"))
    if FORK not in remote:
        print("warning: ../vitaGL origin is %s, not the fork %s" % (remote, FORK), file=sys.stderr)
    if dirty:
        print("warning: ../vitaGL has uncommitted changes; commit them on a branch of the fork", file=sys.stderr)
    env = dict(os.environ, VITASDK=str(sdk), LC_ALL="C",
               PATH=str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""))
    # All objects must use the same uniform ABI, cache and depth-store options.
    flags = ["HAVE_SHADER_CACHE=1", "STORE_DEPTH_STENCIL=1", "NO_SPLASHSCREEN=1",
             "SAFE_UNIFORMS=1", "SAFE_DRAW=1", "LOG_ERRORS=1", "HAVE_CUSTOM_HEAP=1", "HAVE_UNFLIPPED_FBOS=0",
             "DEPTH_STENCIL_HACK=0", "HAVE_ACCURATE_MSAA=0", "DEBUG_THREAD_SAFENESS=0"]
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
