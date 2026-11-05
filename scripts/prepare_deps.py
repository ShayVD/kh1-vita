#!/usr/bin/env python3
"""Build only the libvita2d modules used by KH-Vita, inside build/deps/."""
import hashlib
import json
import os
import shutil
import subprocess
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COMMIT = "a8f15ab09d5233f0a4e4ad0e8f6ade0da888cbed"
SHA256 = "97b48d7955882b283d67450936e1ca04aad1549f733141d5b0fa7953cf805bbc"


def main():
    deps = ROOT / "build/deps"
    deps.mkdir(parents=True, exist_ok=True)
    archive = deps / "libvita2d.tar.gz"
    url = f"https://codeload.github.com/xerpi/libvita2d/tar.gz/{COMMIT}"
    if not archive.exists():
        subprocess.run(["curl", "--fail", "-L", "--max-time", "120", url, "-o", str(archive)], check=True)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != SHA256:
        raise RuntimeError("Hash incorreto do pacote libvita2d; não será compilado")
    with tarfile.open(archive) as package:
        for member in package.getmembers():
            path = Path(member.name)
            if path.is_absolute() or ".." in path.parts or member.issym() or member.islnk():
                raise RuntimeError("Caminho inesperado no pacote libvita2d")
        package.extractall(deps, filter="data")
    source = deps / f"libvita2d-{COMMIT}" / "libvita2d"
    sdk = Path(os.environ.get("VITASDK", Path.home() / "vitasdk"))
    env = dict(os.environ, VITASDK=str(sdk), LC_ALL="C",
               PATH=str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""))
    objects = "source/vita2d.o source/vita2d_texture.o source/vita2d_draw.o source/utils.o source/vita2d_pgf.o source/texture_atlas.o source/bin_packing_2d.o source/int_htab.o"
    subprocess.run(["make", "-j4", "OBJS=" + objects], cwd=source, env=env, check=True)
    prefix = deps / "vita"
    (prefix / "lib").mkdir(parents=True, exist_ok=True)
    (prefix / "include").mkdir(exist_ok=True)
    shutil.copy2(source / "libvita2d.a", prefix / "lib/libvita2d.a")
    shutil.copy2(source / "include/vita2d.h", prefix / "include/vita2d.h")
    (deps / "libvita2d.json").write_text(json.dumps({
        "url": url, "commit": COMMIT, "archive_sha256": SHA256,
        "modules": objects.split(), "license": str(source.parent / "LICENSE"),
        "library_sha256": hashlib.sha256((prefix / "lib/libvita2d.a").read_bytes()).hexdigest(),
    }, indent=2) + "\n")
    print(f"Dependência pronta em {prefix}; SDK original preservado")


if __name__ == "__main__":
    main()
