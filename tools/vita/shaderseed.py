"""The shader cache seed (docs/shader-cache-plan.md): a vitaGL shader cache folder, as a console leaves it in
ux0:data/kh1/shaders-vitagl, packed into the VPK as app0:shaders/ so a new install reads the shaders instead of
compiling them (host/vita/shaderseed.h copies them into the cache at boot, config shaderseed=).

The seed is never part of the repo: it comes from a folder outside it (KH1_SHADER_SEED=DIR, else runtime/shaders-vitagl
when that exists; KH1_SHADER_SEED=0 packs none).  Only the version folder of the vitaGL being built (v<SHADER_CACHE_MAGIC>,
its source/shared.h: the layout serialize_shader writes) is taken, and only files that look like vitaGL's: the name
vN/v|f/XX/<16 hex>.gxp with XX the hash's top byte, a GXP program after the header that ends the file.

A file's name is the XXH3 of the Cg source it was compiled from, so a file from another shadergen.c is never read: it
is dead weight, not a wrong shader.  tools/vita/shaderkeys.c tells which files the current sources name."""
import os
import re
import struct
from pathlib import Path

MANIFEST = "shaders/seed.txt"
NAME = re.compile(r"^([vf])/([0-9A-F]{2})/([0-9A-F]{16})\.gxp$")
MAX_FILE = 64 << 10


def cache_magic(vitagl):
    """SHADER_CACHE_MAGIC of the vitaGL at `vitagl` (its source/shared.h), or None."""
    try:
        text = (Path(vitagl) / "source/shared.h").read_text(errors="replace")
    except OSError:
        return None
    m = re.search(r"#define\s+SHADER_CACHE_MAGIC\s+(\d+)", text)
    return int(m.group(1)) if m else None


def valid(data):
    """serialize_shader's layout: u32 matrix count and indices, u32 block count and blocks, (no bindings for the Cg
    shaders the port compiles), the GXP program to the end of the file (its size field, padded to at most 16)."""
    try:
        o = 4 + 4 * struct.unpack_from("<I", data, 0)[0]
        blocks = struct.unpack_from("<I", data, o)[0]
        o += 4
        for _ in range(blocks):
            o += 2 + data[o + 1]
        if data[o:o + 4] != b"GXP\0":
            return False
        size = struct.unpack_from("<I", data, o + 8)[0]
        return 0 <= len(data) - o - size <= 16
    except (struct.error, IndexError):
        return False


def seed_dir(root):
    """The seed folder this build packs, or None."""
    env = os.environ.get("KH1_SHADER_SEED")
    if env == "0":
        return None
    if env:
        return Path(env).expanduser()
    default = Path(root) / "runtime/shaders-vitagl"
    return default if default.is_dir() else None


def collect(folder, magic):
    """(files, skipped): files is a sorted list of (path on disk, path in the cache folder, e.g. v4/f/23/23...gxp)."""
    base = Path(folder) / f"v{magic}"
    files, skipped = [], 0
    if not base.is_dir():
        return files, skipped
    for path in sorted(base.rglob("*")):
        if not path.is_file():
            continue
        rel = path.relative_to(base).as_posix()
        if path.name.startswith("."):  # .DS_Store and the like
            continue
        m = NAME.match(rel)
        if not m or m.group(2) != m.group(3)[:2] or path.stat().st_size > MAX_FILE or not valid(path.read_bytes()):
            skipped += 1
            continue
        files.append((path, f"v{magic}/{rel}"))
    return files, skipped


def manifest(files):
    """shaders/seed.txt: a first line naming the set (host/vita/shaderseed.h compares it with the cache's copy to skip
    the copy on every later boot), then one cache path a line."""
    import hashlib
    names = [rel for _, rel in files]
    digest = hashlib.sha256()
    for path, rel in files:
        digest.update(rel.encode() + b"\0" + path.read_bytes())
    return "kh1-shader-seed 1 %d %s\n" % (len(names), digest.hexdigest()[:16]) + "".join(n + "\n" for n in names)


def art(root, vitagl, out):
    """The (source, path in the VPK) pairs for vpk_pack, and a line for the build's output."""
    folder = seed_dir(root)
    if folder is None:
        return [], "vita: no shader cache seed (KH1_SHADER_SEED=DIR, or runtime/shaders-vitagl): a new install " \
                   "compiles every shader on the console"
    magic = cache_magic(vitagl)
    if magic is None:
        return [], f"vita: shader cache seed not packed: no SHADER_CACHE_MAGIC in {vitagl}/source/shared.h"
    files, skipped = collect(folder, magic)
    if not files:
        return [], f"vita: shader cache seed {folder}: no v{magic} shaders in it ({skipped} files skipped); none packed"
    listing = Path(out) / "shaderseed.txt"
    listing.write_text(manifest(files))
    pairs = [(str(path), "shaders/" + rel) for path, rel in files] + [(str(listing), MANIFEST)]
    vert = sum(1 for _, rel in files if rel.split("/")[1] == "v")
    return pairs, (f"vita: packing the shader cache seed {folder} as app0:shaders/ ({vert} vertex and "
                   f"{len(files) - vert} fragment shaders of v{magic}, {skipped} files skipped)")
