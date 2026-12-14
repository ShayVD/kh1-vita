# One VPK for every supported disc

2026-12-11, 0.3.8. Until 0.3.7 the port shipped two language builds. `LANG=ptbr` embedded the data pieces and
overlays of the PT-BR translation's ELF, pinned by hash. `LANG=eniso` embedded those of whichever English-patched disc
it was built from (`--any-elf`). A user whose English disc was another build of the patch got a VPK made for somebody
else's disc (the Olympus Coliseum crash, docs/ard-align.md). Since 0.3.8 one VPK serves every supported disc. The data
comes from the user's own disc at boot, bound by the decomp's symbols, and the VPK holds no byte of any disc's ELF.

## What the discs share (measured)

English fan patch v2.001 (`ef2a55…`) against the PT-BR translation (`b447ee…`):

| | |
|---|---|
| size, ELF and section headers | identical (3,804,356 bytes; one PT_LOAD at 0x00100000, file 0x394068, memory 0x575018) |
| code, 0x00100000-0x00272c70 | identical: SHA-256 `884dc43e…` on both |
| data | 39,108 bytes differ, all in the data pieces, except 2 bytes in `D_004917D8` (a defs_host.c block, `hud/timer.c`'s strings) |
| the 8,034 pointer slots of the 413 `PIECE_BEGIN` pieces | none differs |
| LIBSSL.IRX | identical |
| overlays | 11 of 12 identical; `wm.x` differs only in data past its code (world names) |
| area sets | 199 `.ard` (EN) and 224 (PT-BR), none with a block off 16 bytes (`tools/host/discaudit.py`) |

The patches change data only, on code that is the same in both. So the map from a disc's ELF to the port is the
identity once its layout and code are recognised. No function matching per ELF is needed: the piece names are the PS2
addresses. If a patch ever moves data, a per-disc offset table keyed by its code hash would go in
`tools/vita/discmap.py`.

### Against the Japanese retail ELF (measured, 2026-12-13)

The same four ELFs, compared by function (`layout.tsv`) and by piece (`tools/host/en_ranges.py`'s list):

| | retail vs English (ISOMaker) | retail vs PT-BR | English vs PT-BR | ISOMaker vs v2.001 |
|---|---|---|---|---|
| bytes in functions | 384, in 66 functions | 384, in the same 66 | 0 | 0 |
| bytes in data pieces | 42,257, in 206 pieces | 45,070, in 210 pieces | 39,108, in 190 pieces | 2, in 1 piece |
| bytes in pointer slots | 0 | 0 | 0 | 0 |
| elsewhere in the segment | 22 (0x257D10-0x257D2B, 0x4917F8) | 23 (also 0x491818) | 2 | 1 |

- Both patches change the same 66 retail functions in the same way, among them the glyph-cell words at 0x1F00EC
  and 0x1F0104 (`li a1, 0x12` -> `0x18`). The port has those changes as the C variants behind `KH1_EN`
  (`include/lang.h`), which the disc's `western` column turns on.
- `wm.x` (632,810 bytes on every disc; code 0xF20000-0xF7F81C): retail vs English 262 bytes, retail vs PT-BR 279,
  English vs PT-BR 207, none inside a function. They are the world names at 0xF87BE0-0xF87DF8 and their offsets at
  0xFB4ECC-0xFB4F2D. `LIBSSL.IRX` is the same file (`5d69c946…`) on all three discs.
- The retail ELF's code hash (`tools/vita/discmap.py --check`) is `ec3aedb17951802af0cd8c8bb78a642f4afc280295bf58d57a7e704c966e50de`.
  It is not a `code` row in `discs.tsv`: the retail disc has one ELF, matched by its `elf` row, and no data-only
  variant of it is known.

## How it works

- **The map** (build time). `tools/vita/discmap.py` reads `src/data/data_*.s` into `out/gen/discmap.c`. The output
  holds names, PS2 addresses, sizes and hashes only:
  - every `PIECE` (copied whole);
  - every `PIECE_BEGIN` piece (copied whole except its `.word` slots), with the PS2 address each slot names
    (`sym+addend`);
  - the known discs of `tools/vita/discs.tsv`.

  `tools/host/census.py host_defs` adds `kh1_disc_defs[]` to `defs_host.c`: the D_ blocks that only the PS2 linker
  script places.
- **The build disc** (`scripts/build_vpk.py`). `scripts/import_decomp.py` links the root `SLPS_251.98` and
  `LIBSSL.IRX` to `decomp/`'s files, the owner's retail ELF, which in a worktree is often a hardlink shared with the
  main checkout. When the build disc's file differs, build_vpk replaces the link with that file for the build and
  restores it at exit (on failure too). It never writes through the link. `KH1_ORIG` points `tools/kh1tool.py`
  (`gen`, `cut_ptbr_pieces.py`) at the same file, since it would otherwise resolve `kh1.toml`'s ELF inside `decomp/`.
  Up to 0.4.0, a build from a patched disc wrote that disc's ELF over `decomp/SLPS_251.98`.
- **The VPK** (`tools/vita/build.py`). The pieces are assembled as `.fill` zeros and the defs blocks as zero arrays.
  `tools/vita/nodata_check.py` fails the build if any 64-byte window of the build ELF's data blob shows up in a piece or
  a defs block of the linked `kh1.elf`. `KH1_EMBED_PIECES=1` embeds the build disc's bytes as before, for comparisons;
  the disc's bytes still replace them at boot.
- **The boot** (`host/port/lang.c`, from `kh1_cd_image_open`). The loader reads `\SLPS_251.98;1` and checks its layout:
  one PT_LOAD at 0x00100000 that holds the code and every piece. It then looks up the ELF's SHA-256, then its code's,
  in the table. On a recognised disc:
  1. every slot is checked first. If the disc's word is the PS2 address the slot names, the port's relocated pointer
     stays. If it is an address inside another piece, the slot follows it. Any other value refuses the disc, and
     nothing is copied.
  2. the pieces and defs blocks are copied.
  3. the disc's row sets `kh1_lang_en`, the western-font path of `include/lang.h`, and the language of the port's own
     menus (`kh1_disc_ui`: English, or PT-BR for the scene pause menu, or Spanish for every port menu; host/vita/menu.c).

  The log line reads `kh1-disc: SLPS_251.98 sha256 …, code sha256 …: <name>`, then `kh1-disc: N data pieces and M
  blocks loaded …`.
- **An unknown disc**: another code, another layout, or a pointer no piece holds. host/vita/main.c shows an amber
  screen until START, and kh1.log has the hashes and the reason. `discany=1` in `ux0:data/kh1/config.txt` loads it
  anyway when the layout and the slots allow. `western=0|1` sets the font path for such a disc, or overrides a known
  one; the default is western. On the host the same switches are `KH1_HOST_DISCANY` and `KH1_HOST_WESTERN`.
- **Overlays** are read from the disc as before. Their native C used to run only for the pinned files
  (`ovl/overlays.tsv`, `ovl/NAME/pins.tsv`). Now a file of the pinned size whose bytes up to the end of its last
  function hash to `tools/vita/ovlcode.tsv`'s value runs it too, after every `relocs.tsv` word is checked: a function's
  word must be the original address, and a retargeted data pointer is followed while it stays in the file
  (`host/port/ovl.c` `ovl_by_code`). Otherwise the log says `native C off` and the overlay runs as an unpinned file.

## Recognised discs (`tools/vita/discs.tsv`)

| match | western | menus | disc |
|---|---|---|---|
| ELF `1993a4…` | 0 | en | Japanese retail (the decomp's target; code `ec3aed…`, not a row: see below) |
| ELF `53eca2…` | 1 | en | English fan patch, ISOMaker 2026-02-26 build |
| ELF `ef2a55…` | 1 | en | English fan patch v2.001 |
| ELF `b447ee…` | 1 | pt | PT-BR translation |
| ELF `864fc4…` | 1 | es | Spanish translation (supersora22) |
| code `884dc4…` | 1 | en | any variant of those patches with the same code |

To add a disc, run `python3 -I tools/vita/discmap.py --check /path/to/disc.iso`. It prints both hashes, whether the
layout holds and whether every slot resolves. Add a row for the code hash.

## Patched discs: what else could move

- **Unaligned blocks** (docs/ard-align.md). `PlatArdAlign` is on by default, with no config line. Its 4 slots became
  16, and an object list past them gets a kept copy of its own instead of the old unaligned pointer, so it can no
  longer crash. `discaudit.py` checks every `.ard` of a disc; other containers (`.evm`, `.kmb`, `*MSG.BIN`) are not
  parsed by it yet.
- **Files grown past a buffer.** `discaudit.py A.iso B.iso` lists the files whose size differs between two discs. PT-BR
  against EN: 245 files, the area sets up to +41 KB (`tw23.ard`).
- **Retargeted pointers**: handled by the slot check, in the ELF and in the overlays.
- **New code** (a patch hook in padding, like 0x257D10 in the English patch): caught by the code hash.
- **Compiled C literals.** `hud/timer.c`'s separator is `KH1_EN ? "f" : "/"` in the decomp's C, not read from the disc
  (the PT-BR ELF has `"\\"` there, v2.001 `"/"`). Cosmetic. The fix belongs in the decomp.
- **Sound driver**: a different LIBSSL.IRX falls back to the interpreter, as before (`kh1-iop` line).

## Phase 2: nothing from the disc in the VPK (0.3.9)

- **VU1 programs** (`tools/vu/vu1_translate.py`, `host/port/vu1.c` `tr_find`). `out/gen/vu1_tr.c` used to keep each
  program's words (`trw_N`) to compare micro memory against. It now keeps three 64-bit hashes per program, with the
  shortest programs first:
  - `h16`, of the first 16 words;
  - `ha`, a 64-bit FNV-1a over all the words;
  - `hb`, a multiply-xorshift over all the words.

  `tr_find` hashes micro memory in one pass, as far as the longest program whose `h16` matches, so a miss costs 16
  words. The translated C itself is the program's logic, like the decomp's C, and is not its bytes.
- **The sound driver** (`out/gen/iop_rec.c`) keeps addresses and translated C only, and is matched by a hash of the
  loaded text (`REC_HASH`). The strict check below finds no window of LIBSSL.IRX in it.
- **`data/di_start.sav`** is no longer packed; `KH1_PACK_DISTART=1` packs it. `distart=1` also reads it from
  `ux0:data/kh1/di_start.sav`.
- **The check** (`tools/vita/nodata_check.py`, run by every Vita build) covers the whole SLPS_251.98, LIBSSL.IRX and
  every overlay of the build disc, in any symbol of `kh1.elf`. The only hits it allows are:
  - newlib's tables (`two_over_pi`, `npio2_hw`, `__mprec_*`);
  - the MPEG-2 scan orders (`scan_zigzag`, `scan_alternate`);
  - `vu0r_tr.c`'s jump tables of code addresses (`jt_*`);
  - string literals compiled from the decomp's C, which belong to no symbol in `.rodata`.

  `KH1_NODATA_PIECES=1` limits it to the pieces and defs blocks, as in 0.3.8.

## Tests

- `python3 -I tools/vita/discmap.py --check DISC.iso [--compare-pieces out/data/pieces]` per disc.
- `tests/host/discload_test.c`: lang.c's loader on a made-up disc. It covers a known code, a retargeted slot (32-bit
  only), an unknown code, discany / western, a bad slot, another layout and no ELF.
- `tests/host/ovlcode_test.c`: `ovl_by_code`'s fix-ups, a retargeted data word, a changed function word and changed
  code. Build lines are in each file's header.
