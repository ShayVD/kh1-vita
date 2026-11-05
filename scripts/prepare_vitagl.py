#!/usr/bin/env python3
"""Build the sibling vitaGL checkout without committing or installing into the SDK."""
import hashlib
import json
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    library = Path(os.environ.get("VITAGL", ROOT.parent / "vitaGL"))
    sdk = Path(os.environ.get("VITASDK", Path.home() / "vitasdk"))
    header = library / "source/vitaGL.h"
    required = ("vglBindSharedDepthBuffer", "vglTexturePalettePointer", "vglGetBufferDataPointer", "vglGetTextureStride", "vglSetLogCallback", "vglGetSceneFence")
    if not header.exists() or not all(name in header.read_text() for name in required):
        raise SystemExit("Apply patches/vitagl-kh1.patch to the local vitaGL checkout before building")
    before = subprocess.check_output(["git", "-C", str(library), "rev-parse", "HEAD"], text=True).strip()
    env = dict(os.environ, VITASDK=str(sdk), LC_ALL="C",
               PATH=str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""))
    # All objects must use the same uniform ABI, cache and depth-store options.
    flags = ["HAVE_SHADER_CACHE=1", "STORE_DEPTH_STENCIL=1", "NO_SPLASHSCREEN=1",
             "SAFE_UNIFORMS=1", "SAFE_DRAW=1", "LOG_ERRORS=1", "HAVE_CUSTOM_HEAP=1", "HAVE_UNFLIPPED_FBOS=0",
             "DEPTH_STENCIL_HACK=0", "HAVE_ACCURATE_MSAA=0", "DEBUG_THREAD_SAFENESS=0"]
    subprocess.run(["make", "clean"], cwd=library, env=env, check=True)
    subprocess.run(["make", "-j4"] + flags, cwd=library, env=env, check=True)
    after = subprocess.check_output(["git", "-C", str(library), "rev-parse", "HEAD"], text=True).strip()
    if before != after:
        raise RuntimeError("The vitaGL commit unexpectedly changed")
    output = ROOT / "build/deps/vitagl.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    diff = subprocess.check_output(["git", "-C", str(library), "diff", "--binary"])
    output.write_text(json.dumps({"source": str(library), "commit": before, "flags": flags,
                                  "local_patch_sha256": hashlib.sha256(diff).hexdigest(),
                                  "library_sha256": hashlib.sha256((library / "libvitaGL.a").read_bytes()).hexdigest(),
                                  "committed_changes": False}, indent=2) + "\n")
    print("Built local vitaGL; no commits or SDK installation performed")


if __name__ == "__main__":
    main()
