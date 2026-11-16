# origin/main (#80–#95) merged into feat-c2-c3-texture-map (2026-11-15)

## What main brought

- **#80** (this branch's native map, merged there) with review fixes (`6523d69`): natmap's room starts again on the
  game's room changes too (not only when natgrid's generation moves); a found cell's words are sampled-hashed as natgrid
  does and a changed cell goes back to the walk; a room reset waits for the GS worker (DIRECTs by reference); gxmrec
  binds again when regtile's tile form changes; one store count for every texture slot.
- **#83** recording cuts (`statememo keymemo natfold natrecskip primfirst`), **#85** `objtex` (object textures bound to
  their source on the GS worker; `dmawalk.c` / `pipes.c ot_*`), **#86** `pppref ldback qwake`.
- **#88** vitaGL fork `8284ffd` (`vglSharedDepthLoadStoreKH1`, `dls`), **#89** GPU fill (`fragcut`, `bgkeep`),
  **#91** the Destiny Islands decal lift (`natp23lift`), **#92** `gametime`, **#93** target uploads (`pendsame`,
  `pendunder`, off by default: exact but 0.7 pictures/s slower; main's own `pendskip`, default 1: a flush for targets
  with nothing pending skips the list), **#94** `road-to-30.md` (the ordered plan), **#95** the sound on core 1 by
  default when core 3 is refused.

## Conflicts and how they were resolved

| file | both sides | kept |
| --- | --- | --- |
| `host/null/dmawalk.c` | C2 / C3's set-up and tag 2 / main's `objtex` (`ot_try`) at the same place | both (independent: grid chains on VIF1, objtex on GIF) |
| `host/null/pipes.c` | natmap T1's counters / main's per-class CLUT and texture counters, objtex's bind | both |
| `host/port/natmap.c` | `nm_range` (T1) / main's `nm_hash` at each cell's first read | both |
| `host/vita/vitagl.c` | this branch's `pendskip` (0.0.143, measured no help) / main's `pendsame` (the same idea) and main's own `pendskip` key | main's; this branch's pendskip removed (its key, log and `gver` too); `drawrep` and drawsplit-by-kind kept beside main's subtime / pass counters |
| `third_party/vitaGL` | `a8fb5fa` + this branch's uncommitted `vglDrawElementsPackedSameKH1` / main's `8284ffd` (`a8fb5fa` + depth load/store) | `8284ffd` checked out, drawrep's fork change re-applied on it (uncommitted in the submodule) |
| `decomp` | `1e27b02` (the O4 hook, on `08d8895`) / main's `08d8895` | `1e27b02` |

The Vita config's `pendskip=0` line (this branch's old key) was removed: the key is main's now (default 1).
Host suite: `port selftest: PASS`. The changed files compile for the Vita (port and fork).

## What it means for this branch's next steps

- **drawrep and a "texture only" short path**: untouched by main (objtex is the objects' textures on the worker; the
  map's draws and the submit's packed path are as before).
- **The recording** is in main's plan (`road-to-30.md` section 3): step 7 (a recorded command pointing at its state
  instead of copying it: gxmrec / vitagl.c's submit, after main's steps 2 and 3), step 8 (the GS path's vertex
  conversion on the worker), step 10 (the walk over the worker's records on the GPU thread, natjc's stub hashes:
  "ggdrn's code, to be agreed first"). Main also measured that in Traverse Town's First District a recording cut
  became a wait for the GPU (#83); at the Destiny Islands horizon the GPU waits are 0 (0.0.142), so a cut there shows.

## Step 10 (road-to-30.md), first: what natjc's lookup costs at the Destiny Islands horizon (0.0.146)

Read from the code: natjc's plan hint (`afc9cc3`, `jcplan`) is used for P0's ops only (`!skin`); the map form's ops
(P2 / P3, `skin = 4`), most of the map's draws at the horizon, hash every record's four words and compare them with the
entry each frame. Skipping that needs the op to carry who its records are (natmap knows which room stubs a payload
holds), but the map payload's header words are all in use (F / ADC / cull), so such a key would travel through the GS
worker's ops into the recording, the code road-to-30.md's step 7 changes. Before that, the lookup is measured alone:
`cmdbuf.c kh1_cmd_native_jc`, from the op's records to the entry found (the hash, the plan hint, the records compared),
by kind, one op in 8 timed (since 2026-11-16 only with `jclook=1` in config.txt). Log: `natjc lookups (1 in 8 timed): P0 N ops, N records read, ms; the map form ...`.
That is step 10's ceiling at the horizon.

**0.0.146 on the Vita (a walk on the island):** natjc's lookups cost **P0 15–30 ms and the map form 7–11 ms a
window** (1,844–2,247 and 3,329–4,214 ops, ~40 K and ~10 K records read). Step 10's ceiling at Destiny Islands is
therefore ~25–40 ms a window, ~2 % of the graphics thread: not worth a key carried through the worker's ops into the
recording (step 7's code). Left as it is; the measurement stays in the log.

Also seen: `drawrep` now takes ~140 draws a window, not ~3,900. After main's regtile fix (`6523d69`: SET_TEXTURE again
when the sampler's tile form changes) consecutive map draws with different REGION_REPEAT tiles bind their own tile
textures, so far fewer of them repeat the draw before's state (0.0.145's count included draws that shared the first
tile's texture, the bug the fix closed). `drawrep` stays available (config, off by default in code), its gain now
negligible.

## The native map on by default (2026-11-15)

`natmap=3` (natmap.c), `natmapc2=5` (vu1.c, C2 / C3), `natsetup=1` (vu1_nat.h) and `natmapc4=1` (natmap.c) are the
code's defaults now; each key in config.txt still turns its part off (`natmap=0` the walk for every grid chain as
before). `drawrep` and the diagnostics (`natmapc1`, `natmapt1`, `drawsplit`) stay off by default.

**Later the same day:** `drawrep=2` (the precomputed draws' steps 1 and 2, validated at the horizon: ~15 -> ~18 pictures/s, the same image) is on by default in code too.
