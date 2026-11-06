#!/usr/bin/env python3
"""Check the source disc's western-text references before building this profile.

This corroborates addresses used by the existing C variants; it is not a
byte-for-byte equivalence proof for the complete executable.
"""
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    source = ROOT
    sys.path.insert(0, str(source / "tools"))
    from elf32 import Elf
    elf = Elf.load(source / "SLPS_251.98")
    if hashlib.sha256(elf.data).hexdigest() != "b447ee707f1f3ad36d70b4b3c2909632e69b242f6d6fcaabaa0d5a48f1c82485":
        raise RuntimeError("Executável diferente do perfil PT-BR")
    for address in (0x1F00EC, 0x1F0104):
        if elf.read(address, 4) != struct.pack("<I", 0x24050018):
            raise RuntimeError("O executável não usa a fonte ocidental esperada")
    layout = {}
    for line in (source / "layout.tsv").read_text().splitlines():
        fields = line.split("\t")
        if re.fullmatch("[0-9a-f]{8}", fields[0]):
            layout[int(fields[0], 16)] = int(fields[1], 16)
    header = re.compile(r"^[A-Za-z_]\w*(?:[ \t]+|[ \t]*\*[ \t]*)func_([0-9a-f]{8})\([^;{}]*\)\s*\{", re.M)
    macro = re.compile(r"KH1_EN_AT\(D_([0-9A-F]{8}),\s*(0x[0-9a-fA-F]+|\d+),\s*D_([0-9A-F]{8})\)")
    rows = []
    for path in (source / "src").rglob("*.c"):
        text = path.read_text()
        heads = list(header.finditer(text))
        for match in macro.finditer(text):
            enclosing = [head for head in heads if head.start() < match.start()]
            if not enclosing:
                raise RuntimeError(f"Função não identificada em {path}")
            address = int(enclosing[-1].group(1), 16)
            expected = int(match.group(1), 16) + int(match.group(2), 0)
            high, refs = {}, set()
            for (word,) in struct.iter_unpack("<I", elf.read(address, layout[address] - address)):
                opcode, rs, rt, imm = word >> 26, (word >> 21) & 31, (word >> 16) & 31, word & 65535
                signed = imm - 65536 if imm & 32768 else imm
                if opcode == 15:
                    high[rt] = imm << 16
                elif opcode in (9, 13) and rs in high:
                    refs.add((high[rs] + signed if opcode == 9 else high[rs] | imm) & 0xFFFFFFFF)
            rows.append({"file": str(path.relative_to(source)), "function": f"{address:08x}",
                         "pointer": f"{expected:08x}", "found": expected in refs})
    report = {"note": __doc__, "checked": len(rows), "found": sum(row["found"] for row in rows),
              "references": rows}
    output = ROOT / "build/reports/ptbr-text-audit.json"
    output.parent.mkdir(exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n")
    if not rows or report["found"] != len(rows):
        raise RuntimeError(f"Referências de texto incompatíveis; veja {output}")
    print(f"PT-BR: {len(rows)} referências de texto ocidental conferidas")


if __name__ == "__main__":
    main()
