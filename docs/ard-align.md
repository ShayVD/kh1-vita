# Unaligned area sets (`.ard`): the Olympus Coliseum barrel-trial crash

2026-12-11. Reported against the public v0.3.0 English VPK (LANG=eniso): after the second barrel trial in the
Olympus Coliseum the game crashes on the way back to the lobby (world 11 room 2 -> room 1, entrance 3), twice in a row.

## What the dumps show

Both `psp2core-*.psp2dmp` files, read with `tools/vita/psp2dmp_threads.py DUMP --elf
build/symbols/KH_VITA_REMIX_EN_v0.3.0/kh1.elf --code-off 0x4e000` (or `0x7f000`: the log's `image: code` address
less 0x81000000), show the same fault:

- thread `KHDC00001` (the game), data abort, pc `func_00132790` `src/obj/roomobj.nostrict.c:156`;
- the instruction is `ldrd r1, r5, [r2, #8]` (the room table's `e->off[2]` / `e->off[3]`), with
  `r6 = f = 0x8453d200` (he02.ard, just loaded) and `r2 = e = 0x84661b2e`;
- `r7 = idx = 2`: the table of area 2, `f->off[9] = 0x12492e`, which is 2 mod 4. The loads just before it
  (`ldr`, which the Vita allows unaligned) read sane values: `e->off[1] = 0x80`, 23 entries.

The log ends at `loaded he02.ard: 1492876 bytes` (kh1.log.1); the other launch's log was cut before that line.

## Why

`.ard` (docs in decomp/docs/structs.md, "Area set"): `s32 off[0x21]` (`off[0] = 0x20`, `off[33]` the size), sections
1-6, then one room table per area (`7 + idx`) and the fallback block `off[32]`. Every retail file keeps every block at
a multiple of 0x80: 0 of 199 `.ard` files on our English ISO and 0 of 224 on the PT-BR one have a block that is not
16-byte aligned.

The user's disc is another build of the English fan patch: its he02.ard is 1,492,876 bytes (0x16C78C, not even a
multiple of 16; ours is 1,508,736) at another LSN, and the patch's tool packed the blocks after a resized text without
padding them. The EE's `lw` on such a block raises an address error on a real PS2; PCSX2 lets it through, which is
presumably why the patch shipped this way. The Vita build's `ldrd` faults like the PS2 would.

It does not depend on the port's language build: any VPK on that disc reads the same he02.ard.

## The fix (on by default)

`include/platform/ovl.h` `PlatArdAlign(p, size, key)` (host/port/ovl.c): `func_00132790` passes the room table it is
about to parse (and the fallback block `off[32]`, when it is read). An aligned block comes back as it is (retail discs:
nothing changes, nothing is copied). An unaligned one is copied to an aligned buffer kept for its object list (`o`, so
the room list `D_00525298` and the other list `D_00525328` never share one), grown on demand (the largest table on our
discs is 0x3A100 bytes) and reused at the next room. The entries are then parsed and written in the copy, as the game
did in the file; every later reader goes through the list's pointers. A `kh1-host: ardalign:` line is logged for each
of the first 16 copies. PS2 build: the macro is `(p)`.

Off switch: `ardalign=0` in `ux0:data/kh1/config.txt` (host/vita/keys/keys_game.c), `KH1_HOST_ARDALIGN=0` on the host.

## Check

`tests/host/ardalign_test.c` (tests/port_selftest.sh) links the game's `func_00132790` and parses a made-up area set,
aligned and with area 2's table (and `off[32]`) moved 2 bytes: the same list, from copies only for the shifted one.
`ardalign_test FILE IDX` does the same with a real file from your own disc (our he02.ard with 2 bytes put in before
block 9 is the user's layout). On ARM under qemu-arm, `ardalign_test --raw` (ardalign=0) takes a SIGBUS at the same
`ldrd`, as on the Vita.
