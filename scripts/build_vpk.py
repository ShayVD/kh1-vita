#!/usr/bin/env python3
"""Build the Vita VPK and archive each version under build/VPK/ without overwriting it.

  --lang en   (default) the retail SLPS_251.98 and LIBSSL.IRX from decomp/, checked against
              decomp/kh1.toml's [target] sha256. English text comes at runtime from the user's
              English-patched disc image (host/port/lang.c). When a disc image is at hand (--iso, $KH1_ISO,
              runtime/ux0/data/kh1/kh1.iso or out/en.iso) only wm.x and gb.x are read from it, for the
              Gummi engine's VU1 programs as C (P100-P104); nothing from it goes into the VPK. Without one
              the build stops, unless KH1_ALLOW_NO_GUMMI=1 (then those programs run on the interpreter).
  --lang ptbr the PT-BR flow: SLPS_251.98 and LIBSSL.IRX taken from runtime/ux0/data/kh1/kh1.iso,
              which must be the pinned PT-BR ELF; its data pieces and overlays are embedded.
"""
import argparse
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
# The PT-BR translation's SLPS_251.98 (keep in sync with KH1_PTBR_ELF_SHA256 in host/port/lang_ptbr.h).
PTBR_ELF_SHA = "b447ee707f1f3ad36d70b4b3c2909632e69b242f6d6fcaabaa0d5a48f1c82485"
ISO = ROOT / "runtime/ux0/data/kh1/kh1.iso"


def target_sha():
    """The retail ELF's SHA-256 pinned in decomp/kh1.toml [target]."""
    with open(ROOT / "decomp/kh1.toml", "rb") as f:
        return tomllib.load(f)["target"]["sha256"]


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


def gummi_overlays(requested):
    """The disc image to read wm.x / gb.x from for the en build, or None.

    tools/host/census.py translates the Gummi engine's VU1 programs (wm.x / gb.x's C0-C4 as P100-P104,
    docs/vita-build.md "The world map's Gummi programs as C") only when it finds those two overlays in
    $KH1_OVERLAYS or out/overlays; without them the world map, the Gummi flights and the Gummi editor run
    those programs on the VU1 interpreter (2-9 pictures/s in Vita3K, 2026-11-08 playthrough sweep)."""
    for candidate in (requested, os.environ.get("KH1_ISO"), ISO, ROOT / "out/en.iso"):
        if candidate and Path(candidate).is_file():
            return Path(candidate)
    return None


NO_GUMMI = ("no disc image for wm.x / gb.x (--iso, $KH1_ISO, runtime/ux0/data/kh1/kh1.iso, out/en.iso): the Gummi "
            "engine's VU1 programs would run on the interpreter (the world map, Gummi flights and editor several "
            "times slower, natgummivb counts nothing)")


def allow_no_gummi():
    """KH1_ALLOW_NO_GUMMI=1: build an en VPK without wm.x / gb.x, the Gummi programs on the interpreter."""
    return os.environ.get("KH1_ALLOW_NO_GUMMI", "") not in ("", "0")


def no_gummi_error(detail):
    return (f"Error: {detail}. Point the build at your disc image (make vpk KH1_ISO=/path/to/en.iso, or link "
            "out/en.iso to it; docs/vita-build.md \"Build\"), or set KH1_ALLOW_NO_GUMMI=1 to build without the "
            "Gummi programs as C")


def archive(version, log, lang, title, elf_sha, gummi="interpreter", pkg_name=None):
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
        "title_id": "KHDC00001", "title": title, "lang": lang, "source_elf_sha256": elf_sha,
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
        "translation": ("en-runtime: retail Japanese data embedded; English text is taken at runtime from an "
                        "English-patched disc image (host/port/lang.c)" if lang == "en" else
                        "ptbr-embedded: PT-BR data pieces and overlays embedded, western-font C path; "
                        "gameplay requires testing"),
    }
    (reports / f"{key}.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"VPK ready: {destination}")
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version")
    parser.add_argument("--name", help="the package's file name without .vpk (default KH-Vita-<version>)")
    parser.add_argument("--source", type=Path, default=ROOT / "decomp")
    parser.add_argument("--iso", type=Path, help="en: the disc image to read wm.x / gb.x from at build time "
                        "(default $KH1_ISO, runtime/ux0/data/kh1/kh1.iso, out/en.iso)")
    parser.add_argument("--lang", choices=("en", "ptbr", "eniso"), default="en",
                        help="en (default): retail ELF from decomp/, English at runtime; "
                             "ptbr: PT-BR ELF and data from runtime/ux0/data/kh1/kh1.iso")
    args = parser.parse_args()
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
    if args.lang == "en":
        elf = ROOT / "decomp/SLPS_251.98"
        if not elf.is_file() or not (ROOT / "decomp/LIBSSL.IRX").is_file():
            parser.error("Put the SLPS_251.98 and LIBSSL.IRX of your own retail disc in decomp/")
        elf_sha, expected = sha256_file(elf), target_sha()
        if elf_sha != expected:
            parser.error(f"decomp/SLPS_251.98 is not the retail target: SHA-256 {elf_sha}, "
                         f"decomp/kh1.toml [target] pins {expected}")
        title = "Kingdom Hearts - VITA REMIX"
        # Before the build starts: an en VPK without wm.x / gb.x measures the Gummi scenes wrongly (#265).
        if gummi_overlays(args.iso) is None and not allow_no_gummi():
            raise SystemExit(no_gummi_error(NO_GUMMI))
    elif args.lang == "eniso":
        # eniso: the PT-BR flow run on an English-patched disc image of any patch version (--iso / $KH1_ISO):
        # its ELF's data pieces and overlays are embedded, and the VPK turns the western-font path on only for
        # that exact ELF (KH1_LANG_EMBED). No pinned hash: the ELF only has to share the retail layout.
        disc = args.iso or (Path(os.environ["KH1_ISO"]) if os.environ.get("KH1_ISO") else None)
        if not disc or not Path(disc).is_file():
            parser.error("LANG=eniso needs the English disc image: KH1_ISO=/path/to/en.iso")
        sys.path.insert(0, str(SOURCE / "tools/shift"))
        from extract_kingdom import Image
        image = Image(Path(disc))
        try:
            entries = image.root_files()
            elf_sha = hashlib.sha256(image.read_bytes(*entries["SLPS_251.98"])).hexdigest()
        finally:
            image.f.close()
        title = "Kingdom Hearts - VITA REMIX"
    else:
        if not ISO.is_file():
            parser.error(f"The PT-BR build reads the disc image {ISO.relative_to(ROOT)}")
        elf_sha, title = PTBR_ELF_SHA, "Kingdom Hearts - VITA REMIX"
    env = dict(os.environ, VITASDK=str(sdk), VITAGL=str(vgl), KH1_VITA_DEPS=str(deps),
               KH1_BUILD_VERSION=version, KH1_LANG=args.lang, KH1_TITLE=title, LC_ALL="C",
               PATH=str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""))
    if args.lang == "eniso":
        env["KH1_EMBED_ELF_SHA256"] = elf_sha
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
    env["KH1_APP_VER"] = f"{package_number // 100:02d}.{package_number % 100:02d}"
    gummi = "interpreter" if args.lang == "en" else "translated (the ptbr overlays in out/overlays)"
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
        if args.lang == "en":
            # As main's `make vita` (decomp-inputs): the links to decomp/'s ELF and IRX are import_decomp's,
            # then decomp's port-inputs (the data pieces cut from the retail ELF and the symbol tables).
            # Not the decomp-inputs target itself: it requires out/gen/data.tsv from a Linux PS2 build,
            # which tools/vita/build.py now writes from the ARM objects (tools/vita/datamap.py).
            run(["make", "--no-print-directory", "-C", "decomp", "port-inputs"], ROOT)
            # The Gummi engine's VU1 programs as C need wm.x / gb.x at build time (census.py reads
            # $KH1_OVERLAYS); the ptbr flow below has them in out/overlays already.
            disc = gummi_overlays(args.iso)
            if disc:
                overlays = BUILD / "overlays-en"
                shutil.rmtree(overlays, ignore_errors=True)
                overlays.mkdir(parents=True)
                run([sys.executable, "-I", str(ROOT / "tools/shift/extract_kingdom.py"), str(disc.resolve()),
                     "--overlays", "--out", str(overlays)], ROOT)
                for item in overlays.glob("*.x"):
                    if item.name not in ("wm.x", "gb.x"):
                        item.unlink()
                if {p.name for p in overlays.glob("*.x")} == {"wm.x", "gb.x"}:
                    env["KH1_OVERLAYS"] = str(overlays)
                    gummi = f"translated (wm.x / gb.x from {disc.name})"
                    print(f"Gummi VU1 programs: from {disc}'s wm.x / gb.x", flush=True)
            if gummi == "interpreter":
                detail = (NO_GUMMI if disc is None else
                          f"wm.x / gb.x could not be extracted from {disc}: the Gummi engine's VU1 programs "
                          "would run on the interpreter")
                if not allow_no_gummi():
                    raise SystemExit(no_gummi_error(detail))
                print(f"Warning (KH1_ALLOW_NO_GUMMI): {detail}", flush=True)
        else:
            disc_image = Path(disc) if args.lang == "eniso" else ISO
            sys.path.insert(0, str(SOURCE / "tools/shift"))
            from extract_kingdom import Image
            image = Image(disc_image)
            try:
                entries = image.root_files()
                for name in ("SLPS_251.98", "LIBSSL.IRX"):
                    raw = image.read_bytes(*entries[name])
                    if (name == "SLPS_251.98" and args.lang == "ptbr"
                            and hashlib.sha256(raw).hexdigest() != PTBR_ELF_SHA):
                        raise RuntimeError("The ISO's SLPS_251.98 is not the pinned PT-BR ELF")
                    output = SOURCE / name
                    if not output.exists() or output.read_bytes() != raw:
                        output.write_bytes(raw)
            finally:
                image.f.close()
            if args.lang == "ptbr":
                run([sys.executable, str(ROOT / "scripts/audit_ptbr.py")], ROOT)
            run([sys.executable, "-I", "tools/kh1tool.py", "gen"])
            pieces = sorted(str(p.relative_to(SOURCE)) for p in (SOURCE / "src/data").glob("data_*.s"))
            run([sys.executable, "-I", str(ROOT / "scripts/cut_ptbr_pieces.py"), "--stamp", "out/data/pieces.stamp"]
                + (["--any-elf"] if args.lang == "eniso" else []) + pieces)
            with tempfile.TemporaryDirectory(prefix="overlays-", dir=BUILD) as temporary:
                run([sys.executable, "-I", "tools/shift/extract_kingdom.py",
                     str(disc_image), "--overlays", "--out", temporary])
                overlays = SOURCE / "out/overlays"
                overlays.mkdir(exist_ok=True)
                for item in Path(temporary).glob("*.x"):
                    output = overlays / item.name
                    if not output.exists() or output.read_bytes() != item.read_bytes():
                        shutil.copy2(item, output)
        run([sys.executable, "-u", "-I", "tools/vita/build.py"])
    archive(version, log, args.lang, title, elf_sha, gummi, args.name)


if __name__ == "__main__":
    main()
