#!/usr/bin/env python3
"""Build the local PT-BR VPK and archive each version without overwriting it."""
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
import zipfile
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
SOURCE = ROOT
ELF_SHA = "b447ee707f1f3ad36d70b4b3c2909632e69b242f6d6fcaabaa0d5a48f1c82485"


def next_version(requested=None):
    version = requested or (ROOT / "VERSION").read_text().strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise ValueError("Use uma versão como 0.0.1")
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
            raise FileExistsError(f"A versão {version} já existe; escolha outra")
        major, minor, patch = map(int, version.split("."))
        version = f"{major}.{minor}.{patch + 1}"
    return version


def archive(version, log):
    vpk = SOURCE / "out/vita/kh1-decomp.vpk"
    with zipfile.ZipFile(vpk) as package:
        if package.testzip():
            raise RuntimeError("VPK com erro de CRC")
        required = {"eboot.bin", "sce_sys/param.sfo", "sce_sys/icon0.png",
                    "sce_sys/livearea/contents/template.xml"}
        if not required.issubset(package.namelist()):
            raise RuntimeError("VPK incompleto")
        if package.read("eboot.bin")[:4] != b"SCE\0":
            raise RuntimeError("eboot.bin não é um executável SELF")
        if any(n.lower().endswith((".iso", ".irx", ".img")) for n in package.namelist()):
            raise RuntimeError("VPK contém arquivos de disco que devem ficar separados")
        sfo = package.read("sce_sys/param.sfo")
        magic, _, keys, values, count = struct.unpack_from("<5I", sfo)
        if magic != 0x46535000:
            raise RuntimeError("PARAM.SFO inválido")
        fields = {}
        for index in range(count):
            key, fmt, length, _, offset = struct.unpack_from("<HHIII", sfo, 20 + index * 16)
            name = sfo[keys + key:sfo.index(b"\0", keys + key)].decode()
            value = sfo[values + offset:values + offset + length]
            fields[name] = value.rstrip(b"\0").decode() if fmt == 0x204 else value.hex()
        if fields.get("TITLE_ID") != "KHDC00001" or fields.get("TITLE") != f"Kingdom Hearts Vita {version}":
            raise RuntimeError("Identificação ou versão do VPK incorreta")
    folder = BUILD / "VPK"
    folder.mkdir(parents=True, exist_ok=True)
    destination = folder / f"KH-Vita-{version}.vpk"
    # Exclusive creation protects older packages from accidental overwrites.
    with destination.open("xb") as output, vpk.open("rb") as original:
        shutil.copyfileobj(original, output)
    reports = BUILD / "reports"
    reports.mkdir(exist_ok=True)
    manifest = {
        "version": version, "built_at": datetime.now().astimezone().isoformat(),
        "vpk": str(destination.relative_to(ROOT)), "size": destination.stat().st_size,
        "sha256": hashlib.sha256(destination.read_bytes()).hexdigest(),
        "title_id": "KHDC00001", "source_elf_sha256": ELF_SHA,
        "graphics_backend": "vitaGL (local library; legacy GXM renderer excluded)",
        "vitagl": json.loads((BUILD / "deps/vitagl.json").read_text()),
        "app_ver": fields["APP_VER"],
        "package_number": int(fields["APP_VER"].split(".")[0]) * 100 + int(fields["APP_VER"].split(".")[1]),
        "decomp_commit": json.loads((BUILD / "import.json").read_text())["commit"],
        "port_commit": json.loads((ROOT / "UPSTREAM.json").read_text())["commit"],
        "log": str(Path(log).relative_to(ROOT)),
        "validation": "ZIP CRC, required files, SELF magic, title ID and version checked",
        "runtime_validation": "Not tested on hardware or Vita3K",
        "translation": "PT-BR data with existing western-font C path; gameplay requires testing",
    }
    (reports / f"{version}.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"VPK pronto: {destination}")
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version")
    parser.add_argument("--source", type=Path, default=ROOT / "decomp")
    args = parser.parse_args()
    if sys.version_info < (3, 11):
        parser.error("A compilação exige Python 3.11 ou superior")
    version = next_version(args.version)
    logs = BUILD / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    log = logs / f"{version}.log"
    sdk = Path(os.environ.get("VITASDK", Path.home() / "vitasdk"))
    deps = BUILD / "deps/vita"
    if not (sdk / "bin/arm-vita-eabi-gcc").is_file():
        parser.error(f"VitaSDK ausente: {sdk}")
    vgl = Path(os.environ.get("VITAGL", ROOT.parent / "vitaGL"))
    library = vgl / "libvitaGL.a"
    metadata_path = BUILD / "deps/vitagl.json"
    if not library.is_file() or not metadata_path.is_file():
        parser.error("vitaGL local ausente: execute make deps primeiro")
    metadata = json.loads(metadata_path.read_text())
    if (Path(metadata["source"]).resolve() != vgl.resolve()
            or hashlib.sha256(library.read_bytes()).hexdigest() != metadata["library_sha256"]):
        parser.error("A biblioteca local mudou: execute make deps com o mesmo VITAGL")
    env = dict(os.environ, VITASDK=str(sdk), VITAGL=str(vgl), KH1_VITA_DEPS=str(deps),
               KH1_BUILD_VERSION=version, LC_ALL="C",
               PATH=str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""))
    # Vita APP_VER has two components; keep semantic versions in filenames
    # and titles, and use a monotonically increasing package counter in SFO.
    previous = []
    for report in (BUILD / "reports").glob("*.json"):
        data = json.loads(report.read_text())
        if "version" in data:
            previous.append(data.get("package_number", len(previous) + 1))
    package_number = max(previous, default=0) + 1
    if package_number > 9999:
        parser.error("Limite de 9999 pacotes APP_VER atingido")
    env["KH1_APP_VER"] = f"{package_number // 100:02d}.{package_number % 100:02d}"
    with log.open("w") as stream:
        def run(command, cwd=SOURCE):
            print("Executando:", command[1] if len(command) > 1 else command[0], flush=True)
            result = subprocess.run(command, cwd=cwd, env=env, stdout=stream, stderr=subprocess.STDOUT)
            stream.flush()
            if result.returncode:
                print(log.read_text(errors="replace")[-6000:])
                raise SystemExit(f"Build falhou; log: {log}")
        run([sys.executable, str(ROOT / "scripts/import_decomp.py"), "--source", str(args.source.resolve())], ROOT)
        sys.path.insert(0, str(SOURCE / "tools/shift"))
        from extract_kingdom import Image
        image = Image(ROOT / "runtime/ux0/data/kh1/kh1.iso")
        try:
            entries = image.root_files()
            for name in ("SLPS_251.98", "LIBSSL.IRX"):
                raw = image.read_bytes(*entries[name])
                if name == "SLPS_251.98" and hashlib.sha256(raw).hexdigest() != ELF_SHA:
                    raise RuntimeError("ISO diferente do perfil PT-BR fixado")
                output = SOURCE / name
                if not output.exists() or output.read_bytes() != raw:
                    output.write_bytes(raw)
        finally:
            image.f.close()
        run([sys.executable, str(ROOT / "scripts/audit_ptbr.py")], ROOT)
        run([sys.executable, "-I", "tools/kh1tool.py", "gen"])
        pieces = sorted(str(p.relative_to(SOURCE)) for p in (SOURCE / "src/data").glob("data_*.s"))
        run([sys.executable, "-I", str(ROOT / "scripts/cut_ptbr_pieces.py"), "--stamp", "out/data/pieces.stamp"] + pieces)
        with tempfile.TemporaryDirectory(prefix="overlays-", dir=BUILD) as temporary:
            run([sys.executable, "-I", "tools/shift/extract_kingdom.py",
                 str(ROOT / "runtime/ux0/data/kh1/kh1.iso"), "--overlays", "--out", temporary])
            overlays = SOURCE / "out/overlays"
            overlays.mkdir(exist_ok=True)
            for item in Path(temporary).glob("*.x"):
                output = overlays / item.name
                if not output.exists() or output.read_bytes() != item.read_bytes():
                    shutil.copy2(item, output)
        run([sys.executable, "-u", "-I", "tools/vita/build.py"])
    archive(version, log)


if __name__ == "__main__":
    main()
