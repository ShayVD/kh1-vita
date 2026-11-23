"""Data map for the native ARM build, from its real ELF32 object definitions."""
import re
import sys
from pathlib import Path


def write_data_map(root, objects):
    root = Path(root)
    sys.path.insert(0, str(root / "tools"))
    from elf32 import Elf
    if not (root / "SLPS_251.98").is_file():
        # #285: build.py stops before compiling without it; this is for any other caller.
        sys.exit("ARM data map: SLPS_251.98 (from your own disc's root) is not in the repo root: the map needs its "
                 ".bss address and data bytes")
    original = Elf.load(root / "SLPS_251.98")
    bss = original.section(".bss").addr
    rows = {}
    for obj in objects:
        elf = Elf.load(Path(obj))
        for symbol in elf.symbols():
            if (symbol.type != 1 or symbol.bind != 1 or not symbol.shndx
                    or not symbol.size or not re.fullmatch(r"D_[0-9A-F]{8}", symbol.name)):
                continue
            addr = int(symbol.name[2:], 16)
            if not 0x272C70 <= addr < 0x6A0000:
                continue
            if symbol.name in rows:
                raise RuntimeError(f"Duplicate game data definition: {symbol.name}")
            if addr < bss and original.vaddr_to_offset(addr + symbol.size - 1) is None:
                raise RuntimeError(f"Game data outside source ELF: {symbol.name}")
            rows[symbol.name] = (addr, symbol.name, str(Path(obj).relative_to(root)),
                                 symbol.size, "bss" if addr >= bss else "data")
    ordered = sorted(rows.values())
    for left, right in zip(ordered, ordered[1:]):
        if left[0] + left[3] > right[0]:
            raise RuntimeError(f"ARM data layout overlaps: {left[1]} / {right[1]}")
    output = root / "out/gen/data.tsv"
    output.write_text("addr\tsymbol\tobject\tsize\tregion\n" + "".join(
        f"{addr:08x}\t{name}\t{obj}\t{size:x}\t{region}\n"
        for addr, name, obj, size, region in ordered))
    print(f"ARM data map: {len(ordered)} definitions, no overlaps")
