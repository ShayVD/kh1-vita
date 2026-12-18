#!/usr/bin/env python3
"""Build the Vita VPK and archive each version under build/VPK/ without overwriting it.

One VPK for every supported Kingdom Hearts Final Mix disc (docs/disc-support.md): the Japanese retail disc, the
English fan patch, the PT-BR translation and other variants of them.  The VPK holds no data piece or overlay of any
disc: host/port/lang.c loads the data from the user's own disc at boot, by the decomp's symbols.

The build still reads one supported disc image (--iso, $KH1_ISO, else the first of runtime/iso/*.iso,
runtime/ux0/data/kh1/kh1.iso, out/en.iso) for what is translated at build time: SLPS_251.98's VU1 programs and data
map, LIBSSL.IRX (the sound driver) and wm.x / gb.x (the Gummi programs).  Those are the same on every supported disc
(their code hashes, tools/vita/discs.tsv); until phase 2 (hashes in place of their words) the VPK is still private.

  make vpk RELEASE=0.3.8 PY=/opt/homebrew/bin/python3.12
"""
import argparse
import atexit
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
if sys.version_info < (3, 11):
    raise SystemExit("Building needs Python 3.11 or later; select it with make vpk PY=/path/to/python3.12")
import tomllib
import zipfile
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
SOURCE = ROOT
ISO = ROOT / "runtime/ux0/data/kh1/kh1.iso"


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def next_version(requested=None):
    version = requested or (ROOT / "VERSION").read_text().strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise ValueError("Use a version like 0.0.1")
    if not requested:
        existing = []
        for package in (BUILD / "VPK").glob("KH-Vita-*.vpk"):
            match = re.fullmatch(r"KH-Vita-(\d+)\.(\d+)\.(\d+)\.vpk", package.name)
            if match:
                existing.append(tuple(map(int, match.groups())))
        if existing and max(existing) >= tuple(map(int, version.split("."))):
            major, minor, patch = max(existing)
            version = f"{major}.{minor}.{patch + 1}"
    while (BUILD / "VPK" / f"KH-Vita-{version}.vpk").exists():
        if requested:
            raise FileExistsError(f"Version {version} already exists; pick another one")
        major, minor, patch = map(int, version.split("."))
        version = f"{major}.{minor}.{patch + 1}"
    return version


def restore_link(path, target):
    """Put back a root link to decomp/ that the build replaced with the build disc's file."""
    if path.is_symlink() or path.exists():
        path.unlink()
    path.symlink_to(target)


def build_disc(requested):
    """The disc image the build reads its translation inputs from: --iso, $KH1_ISO, then the first image found."""
    found = [requested, os.environ.get("KH1_ISO")] + sorted((ROOT / "runtime/iso").glob("*.iso")) + [ISO, ROOT / "out/en.iso"]
    for candidate in found:
        if candidate and Path(candidate).is_file():
            return Path(candidate)
    return None


def disc_check(disc):
    """tools/vita/discmap.py --check: the disc's ELF is one tools/vita/discs.tsv knows (by its own hash or its code's)"""
    p = subprocess.run([sys.executable, "-I", str(ROOT / "tools/vita/discmap.py"), "--check", str(disc)],
                       cwd=ROOT, capture_output=True, text=True)
    return p.returncode == 0, p.stdout.strip() or p.stderr.strip()


def archive(version, log, title, elf_sha, gummi, disc_name, pkg_name=None):
    vpk = SOURCE / "out/vita/kh1-decomp.vpk"
    vita_elf = SOURCE / "out/vita/kh1.elf"
    if not vita_elf.is_file():
        raise RuntimeError("The matching Vita ELF is missing")
    with zipfile.ZipFile(vpk) as package:
        if package.testzip():
            raise RuntimeError("VPK has a CRC error")
        required = {"eboot.bin", "sce_sys/param.sfo", "sce_sys/icon0.png",
                    "sce_sys/livearea/contents/template.xml"}
        if not required.issubset(package.namelist()):
            raise RuntimeError("VPK is incomplete")
        if package.read("eboot.bin")[:4] != b"SCE\0":
            raise RuntimeError("eboot.bin is not a SELF executable")
        if any(n.lower().endswith((".iso", ".irx", ".img")) for n in package.namelist()):
            raise RuntimeError("VPK contains disc files that must stay separate")
        sfo = package.read("sce_sys/param.sfo")
        magic, _, keys, values, count = struct.unpack_from("<5I", sfo)
        if magic != 0x46535000:
            raise RuntimeError("Invalid PARAM.SFO")
        fields = {}
        for index in range(count):
            key, fmt, length, _, offset = struct.unpack_from("<HHIII", sfo, 20 + index * 16)
            name = sfo[keys + key:sfo.index(b"\0", keys + key)].decode()
            value = sfo[values + offset:values + offset + length]
            fields[name] = value.rstrip(b"\0").decode() if fmt == 0x204 else value.hex()
        if fields.get("TITLE_ID") != "KHDC00001" or fields.get("TITLE") != title:
            raise RuntimeError(f"Wrong VPK title ID or title: {fields.get('TITLE_ID')} {fields.get('TITLE')!r}, "
                               f"expected KHDC00001 {title!r}")
    folder = BUILD / "VPK"
    folder.mkdir(parents=True, exist_ok=True)
    # --name (make vpk NAME=...): a release package's own file name, e.g. KH_VITA_REMIX_0.3_EN; its symbols,
    # report and log are kept under the same name so two languages of one version do not collide.
    key = pkg_name or version
    destination = folder / (f"{pkg_name}.vpk" if pkg_name else f"KH-Vita-{version}.vpk")
    symbols = BUILD / "symbols" / key
    if destination.exists() or symbols.exists():
        raise FileExistsError(f"Archive {destination.name} (symbols {key}) already exists")
    symbols.mkdir(parents=True)
    # Exclusive creation protects older packages from accidental overwrites.
    with destination.open("xb") as output, vpk.open("rb") as original:
        shutil.copyfileobj(original, output)
    archived_elf = symbols / "kh1.elf"
    shutil.copy2(vita_elf, archived_elf)
    vita_elf_sha = sha256_file(archived_elf)
    source_commit = subprocess.run(
        ["git", "rev-parse", "HEAD"], cwd=ROOT, check=True,
        capture_output=True, text=True).stdout.strip()
    reports = BUILD / "reports"
    reports.mkdir(exist_ok=True)
    manifest = {
        "version": version, "built_at": datetime.now().astimezone().isoformat(),
        "vpk": str(destination.relative_to(ROOT)), "size": destination.stat().st_size,
        "sha256": hashlib.sha256(destination.read_bytes()).hexdigest(),
        "title_id": "KHDC00001", "title": title, "lang": "any",
        "build_disc": disc_name, "build_disc_elf_sha256": elf_sha,
        "source_commit": source_commit,
        "symbols": str(archived_elf.relative_to(ROOT)), "vita_elf_sha256": vita_elf_sha,
        "graphics_backend": "vitaGL (local library; legacy GXM renderer excluded)",
        "vitagl": json.loads((BUILD / "deps/vitagl.json").read_text()),
        "app_ver": fields["APP_VER"],
        "package_number": int(fields["APP_VER"].split(".")[0]) * 100 + int(fields["APP_VER"].split(".")[1]),
        "decomp_commit": json.loads((BUILD / "import.json").read_text())["commit"],
        "port_commit": json.loads((ROOT / "UPSTREAM.json").read_text())["commit"],
        "log": str(Path(log).relative_to(ROOT)),
        "validation": "ZIP CRC, required files, SELF magic, title ID and version checked",
        "runtime_validation": "Not tested on hardware or Vita3K",
        "gummi_vu1_programs": gummi,
        "disc_data": ("none embedded: the data pieces and defs blocks are zeros, loaded at boot from the user's "
                      "own disc by symbol (host/port/lang.c, docs/disc-support.md); overlays read from the disc"),
        "translation": "any supported disc: its text, font path and menu language come from the disc at boot",
    }
    (reports / f"{key}.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"VPK ready: {destination}")
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version")
    parser.add_argument("--name", help="the package's file name without .vpk (default KH-Vita-<version>)")
    parser.add_argument("--source", type=Path, default=ROOT / "decomp")
    parser.add_argument("--iso", type=Path, help="the disc image read at build time for the translation inputs "
                        "(default $KH1_ISO, else the first of runtime/iso/*.iso, runtime/ux0/data/kh1/kh1.iso, out/en.iso)")
    parser.add_argument("--public", action="store_true",
                        help="a public release with a patch number (0.4.5): the plain title and APP_VER 00.45, as "
                        "x.y.0 releases get")
    parser.add_argument("--lang", help="ignored: one VPK serves every supported disc (docs/disc-support.md)")
    args = parser.parse_args()
    if args.lang:
        print(f"Warning: --lang / LANG={args.lang} is ignored: the VPK takes its language from the disc at boot",
              flush=True)
    if args.name and not re.fullmatch(r"[A-Za-z0-9_.-]+", args.name):
        parser.error("--name takes letters, digits, '_', '.' and '-' only")
    if args.name and (BUILD / "VPK" / f"{args.name}.vpk").exists():
        parser.error(f"build/VPK/{args.name}.vpk already exists; pick another name")
    if args.name and args.version and not re.fullmatch(r"\d+\.\d+\.\d+", args.version):
        parser.error("Use a version like 0.3.0")
    version = args.version if args.name and args.version else next_version(args.version)
    logs = BUILD / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    log = logs / f"{args.name or version}.log"
    sdk = Path(os.environ.get("VITASDK", Path.home() / "vitasdk"))
    deps = BUILD / "deps/vita"
    if not (sdk / "bin/arm-vita-eabi-gcc").is_file():
        parser.error(f"VitaSDK not found: {sdk}")
    vgl = Path(os.environ.get("VITAGL", ROOT / "third_party/vitaGL"))
    library = vgl / "libvitaGL.a"
    metadata_path = BUILD / "deps/vitagl.json"
    if not library.is_file() or not metadata_path.is_file():
        parser.error("The local vitaGL is not built: run make deps first")
    metadata = json.loads(metadata_path.read_text())
    if (Path(metadata["source"]).resolve() != vgl.resolve()
            or hashlib.sha256(library.read_bytes()).hexdigest() != metadata["library_sha256"]):
        parser.error("The local vitaGL library changed: run make deps again with the same VITAGL")
    disc = build_disc(args.iso)
    if disc is None:
        parser.error("No disc image to read the translation inputs from: KH1_ISO=/path/to/your.iso, or put it in "
                     "runtime/iso/")
    ok, report = disc_check(disc)
    print(f"Build disc: {disc}\n" + "\n".join("  " + ln for ln in report.splitlines()), flush=True)
    if not ok:
        parser.error(f"{disc}: its SLPS_251.98 is not a disc tools/vita/discs.tsv knows (see above)")
    # A release (x.y.0, e.g. 0.4.0) has the plain title and an APP_VER read from its version (0.4.0 -> 00.40);
    # a development build (0.3.7) carries its version in the title and a package counter in APP_VER.
    # --public (0.4.5): a release with a one-digit patch gets the same, its APP_VER minor the minor and the patch
    # (0.4.5 -> 00.45).
    release = re.fullmatch(r"(\d+)\.(\d)\.0", version) or (args.public and re.fullmatch(r"(\d+)\.(\d)\.(\d)", version))
    if args.public and not release:
        parser.error("--public takes a version like 0.4.5 (one-digit minor and patch)")
    title = "Kingdom Hearts - VITA REMIX" if release else f"Kingdom Hearts - VITA REMIX {version}"
    env = dict(os.environ, VITASDK=str(sdk), VITAGL=str(vgl), KH1_VITA_DEPS=str(deps),
               KH1_BUILD_VERSION=version, KH1_TITLE=title, LC_ALL="C",
               PATH=str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""))
    env.pop("KH1_LANG", None)
    # Vita APP_VER has two components; keep semantic versions in filenames
    # and titles, and use a monotonically increasing package counter in SFO.
    previous = []
    for report in (BUILD / "reports").glob("*.json"):
        data = json.loads(report.read_text())
        if "version" in data:
            previous.append(data.get("package_number", len(previous) + 1))
    package_number = max(previous, default=0) + 1
    if package_number > 9999:
        parser.error("APP_VER limit of 9999 packages reached")
    env["KH1_APP_VER"] = (f"{int(release.group(1)):02d}.{release.group(2)}"
                          f"{release.group(3) if release.re.groups == 3 else '0'}" if release
                          else f"{package_number // 100:02d}.{package_number % 100:02d}")
    embed = os.environ.get("KH1_EMBED_PIECES", "") not in ("", "0")
    with log.open("w") as stream:
        def run(command, cwd=SOURCE):
            shown = [Path(c).name if os.sep in c else c for c in command[1:5]]
            print("Running:", " ".join(shown + ["..."] * (len(command) > 5)), flush=True)
            result = subprocess.run(command, cwd=cwd, env=env, stdout=stream, stderr=subprocess.STDOUT)
            stream.flush()
            if result.returncode:
                print(log.read_text(errors="replace")[-6000:])
                raise SystemExit(f"Build failed; log: {log}")
        run([sys.executable, str(ROOT / "scripts/import_decomp.py"), "--source", str(args.source.resolve())], ROOT)
        # the translation inputs from the build disc: SLPS_251.98 (VU1 programs, data map), LIBSSL.IRX, the overlays
        sys.path.insert(0, str(SOURCE / "tools/shift"))
        from extract_kingdom import Image
        image = Image(disc)
        try:
            entries = image.root_files()
            for name in ("SLPS_251.98", "LIBSSL.IRX"):
                raw = image.read_bytes(*entries[name])
                if name == "SLPS_251.98":
                    elf_sha = hashlib.sha256(raw).hexdigest()
                output = SOURCE / name
                if not output.exists() or output.read_bytes() != raw:
                    if output.is_symlink():
                        # import_decomp's link points at decomp/'s file, the owner's retail ELF (in a worktree
                        # often a hardlink shared with the main checkout): never write through it. The disc's file
                        # takes its place for this build; the link comes back at exit, failure included, as
                        # import_decomp expects on the next run.
                        target = os.readlink(output)
                        output.unlink()
                        atexit.register(restore_link, output, target)
                    output.write_bytes(raw)
        finally:
            image.f.close()
        # tools/kh1tool.py (gen, cut_ptbr_pieces) resolves kh1.toml's target.elf inside decomp/ (kh1.toml and
        # kh1tool.py are links there); census.py and tools/vita read the root name. Point them all at the build
        # disc's file: before, they read it only because it had been written into decomp/'s file.
        env["KH1_ORIG"] = str(SOURCE / "SLPS_251.98")
        run([sys.executable, "-I", "tools/kh1tool.py", "gen"])
        if embed:
            # KH1_EMBED_PIECES=1 (the comparison build): the build disc's bytes in the pieces, as before 0.3.8
            pieces = sorted(str(p.relative_to(SOURCE)) for p in (SOURCE / "src/data").glob("data_*.s"))
            run([sys.executable, "-I", str(ROOT / "scripts/cut_ptbr_pieces.py"), "--stamp", "out/data/pieces.stamp",
                 "--any-elf"] + pieces)
        with tempfile.TemporaryDirectory(prefix="overlays-", dir=BUILD) as temporary:
            run([sys.executable, "-I", "tools/shift/extract_kingdom.py", str(disc), "--overlays", "--out", temporary])
            overlays = SOURCE / "out/overlays"
            overlays.mkdir(exist_ok=True)
            for item in Path(temporary).glob("*.x"):
                output = overlays / item.name
                if not output.exists() or output.read_bytes() != item.read_bytes():
                    shutil.copy2(item, output)
        gummi = (f"translated (wm.x / gb.x from {disc.name})"
                 if all((SOURCE / "out/overlays" / n).is_file() for n in ("wm.x", "gb.x")) else "interpreter")
        env["KH1_OVERLAYS"] = str(SOURCE / "out/overlays")
        run([sys.executable, "-u", "-I", "tools/vita/build.py"])
    archive(version, log, title, elf_sha, gummi, disc.name, args.name)


if __name__ == "__main__":
    main()
