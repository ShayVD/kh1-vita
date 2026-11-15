# Review of PR #80: native map renderer (natmap) and native objects groundwork

Date: 2026-11-14. Reviewed: `feat-map-native` at `7cd662b4` (ggdrn) against `main` at `57a4a06b` (VPK 0.6.0).
Method: a local, unpushed merge of `main` into the PR branch, tested with the unit tests, host runs (ARM build under
qemu, Vita-like draw path) and Vita3K. Nothing was posted on the PR and nothing was run on the Vita.

## Verdict: merge after fixes

The native map itself is careful work and tests clean, but it is **off by default** (`natmap=0`), so merging it
changes nothing for the map until someone turns it on. The risk of this PR is the rest of it: it carries four days of
other work (52 non-merge commits, 12,450 lines, 112 files) that the description does not mention, several of them
**on by default**. One of those (`regtile`) has a wrong-texture bug by reading. The merge also breaks one self-test.

Needed before merging:

1. Merge `main` into the branch (5 files conflict, all small; see "Conflicts").
2. Add `natmap.c` to `ldback_test`'s link line in `tests/port_selftest.sh` (finding 3).
3. Fix `regtile`'s texture binding, or ship it with `regtile=0` (finding 1).
4. Restore `VERSION` (the PR sets 0.0.104; main is at 0.0.68 and VPKs are 0.6.x).
5. Say in the PR what else it brings, with each switch's default (table below).

Wanted before `natmap` becomes the default (not blocking this merge): finding 2, and an answer to the one picture
difference seen on Vita3K at the beach (near-shore water, under "Tests").

Test artefacts (logs, pictures, scripts) are in the review worktree's ignored `build/rv/`; the test VPK is
`build/VPK/KH-Vita-0.6.90.vpk` there.

## What the PR changes, in plain words

**The native map (`natmap`).** Today the game sends the map every frame as PS2 packets (a chain of cells), and the
port walks each visible cell. With natmap, each map cell is read once from the map file's data, turned into vertices
and triangle lists, and kept in GPU memory (a "room", 4 MiB reserved at the top of the natvb arena). Each frame the
port only looks at which cells the game lists as visible and hands their ready-made draws on.

- `natmap=1`: shadow mode. Builds the room and counts, draws nothing from it.
- `natmap=2`: the opaque chain (P0) is drawn from the room, grouped by texture state.
- `natmap=3`: the translucent chains (P2 / P3) too, in the game's order. A cell that a z plane really cuts goes the
  old way (walk / natgrid).
- `natmapc1=N`: diagnostic dump of a chain's set-up data and the VU registers.
- `natmapc2=1`: checks that the state natmap reads from the VU equals the game's own set-up data; `2`: uses the
  game's data instead.

**Native objects groundwork (`natobj`, `objstat`).** Reads renderer B's model parts from the model tables, with a
shadow mode (1) and a native draw (2). Off by default and parked.

**Not in the description but in the diff** (all from ggdrn's 10–13 November work that was never merged):

| Switch | Default | What it does | 0 means |
| --- | --- | --- | --- |
| `natmap` | **0** | the native map, above | today's path |
| `natmapc1`, `natmapc2` | 0 | natmap diagnostics / check | off |
| `natobj`, `objstat` | 0 | native objects groundwork | off |
| `primprep` | **1** | one vertex context and batch key per GS primitive op | per primitive |
| `natgridplan` | **1** | natgrid keeps its P0 batch order between frames | regrouped every flush |
| `natjcplan` | **1** | natjc finds kept lists by a descriptor | hash lookup every op |
| `natjcsplit` | **1** | natjc's memory split in two equal halves (map / chain) | one shared arena |
| `natjcentries` | 8192 | natjc's entry table size (4096 or 8192) | – |
| `regtile` | **1** (Vita) | REGION_REPEAT tiles drawn from a repeated tile texture | shader taps |
| `texswz` | **1** | cached textures stored swizzled | linear |
| `loosesame` | **1** | an unchanged loose texture is not converted again | converted every time |
| `fasthalf` | **1** (Vita) | half-precision colour registers in the fast fragment form | float |
| `unirows` (existing) | 1 | now also names the rows for draws without matrices | whole buffer |
| three ring frames, double submit buffer | always (compile time) | one more frame in flight; +4.5 MiB | no switch |
| `skipmap`, `skipobj`, `skipppp`, `skipblend` | 0 | diagnostics that leave parts of the picture out | off |
| `jcdiag`, `presenttrace`, `flowprof`, `shaderstat`, `drawsplit` | 0 | profiling / diagnostics | off |

Also: `VERSION` 0.0.68 → 0.0.104, four config files, 35 new docs, new scripts and tests.

## Findings, by severity

Line numbers are in the merged tree (PR + main). "By reading" means not reproduced in a run.

### 1. `regtile` (default on): a draw can sample another draw's tile texture — high, by reading

- `host/port/gxmrec.c:123`: `SET_TEXTURE` is emitted only when the texture slot, palette, source or TEX0 changes. The
  sampler (CLAMP's region) is not compared.
- `host/vita/vitagl.c:2329`: the texture bound is now the tile texture or the whole texture **depending on the
  sampler** of the command that emitted `SET_TEXTURE`; later draws reuse `bound_texture`.
- So two consecutive draws with the same TEX0 but different regions (a tile at the origin, then another window of the
  same atlas) leave the second draw on the first one's texture. Before the PR the region was a per-draw uniform, so
  this could not happen. Map atlases with several regions are exactly where regtile applies.
- Related, lower: `vitagl.c:433` clears a recreated texture's `ver` to 0, so the tile cache (`vitagl.c:502`, keyed by
  source and `ver`) can match a tile made from the slot's earlier texture; `vitagl.c:~2281` a tiled sampler over a
  render target is only counted, and then samples the whole target with GL repeat.
- Fix: compare the sampler's tile fields in `gxmrec.c`, or resolve the tile at the draw; a global version counter.
- The host stand-in does not use regtile at all (`kh1_sampler_tile` 0), so only Vita3K or the Vita can show it. It
  did not show in my Vita3K views of Traverse Town and the beach.

### 2. natmap's room is never reset on a room change — medium (natmap is off by default)

- The room is reset when `kh1_natgrid_gen` moves (`host/port/natmap.c:446`, `:564`, `:819`). The doc says that is a
  room change. It is not: the only caller of `kh1_natgrid_reset` is `host/port/natgrid.c:670`, when natgrid's own
  tables fill up. With natmap 3 natgrid records almost nothing, so that practically never happens.
- Measured: the Traverse Town host run visits two rooms (End of the World 29, then Traverse Town). At the end:
  `resets 1` (the first use), `natgrid resets 0`, and the room holds both rooms' 942 cells in 1,901 of 4,096 KiB.
- Consequence A: the reserve fills after a few rooms (the largest single room takes 3,009 KiB by the doc). After that
  every new cell "does not fit" and is walked: natmap silently stops helping for the rest of the session.
- Consequence B: cells are found by address, size and kind only (`natmap.c:463`, `:601`, `:737`), with no content
  check. natgrid samples a hash for this reason. If another room's map file lands at the same address with a cell of
  the same size there, the old room's geometry is drawn. Not reproduced (End of the World → Traverse Town was clean).
- Fix: reset on the game's room change (and wait for the GPU as the code already does), and keep a content check.

### 3. The merged tree's self-test does not link — medium, trivial fix

`tests/port_selftest.sh:601` (`ldback_test`, from #86) links `dmawalk.c` without `host/port/natmap.c`: undefined
`kh1_natmap_shadow` and others. With `natmap.c` added to that line the script continues (result under "Tests").

### 4. `natjcsplit=1` halves the map's natjc memory — medium, by reading

`host/port/cmdbuf.c:1336-1345`: with the split, each side gets 4 of the 8 MiB and half the CPU records. A comment in
`vitagl.c` says 4 MiB was full in an earlier landscape. Expect more draws falling off natjc in big rooms. Needs a Vita
A/B (`natjcsplit=0`) before it stays default.

### 5. Three ring frames / double submit buffer have no off switch — medium (project rule)

`host/include/platform/ring.h:27` (`KH1_RING_FRAMES 3`), +4.5 MiB of rings and a second recorder. No race found by
reading. AGENTS.md asks for an explicit off switch for comparisons; this is compile-time only. The PR's own Vita
table for it shows 15 → 12 pictures a second with `recthread=1`.

### 6. `primprep=1` overlaps main's `keymemo` — low

`host/null/pipes.c:618-624`, `host/port/cmdbuf.c:760`: primprep computes a batch key per op and bypasses main's
`key_of` memo (one key per state), so it now builds more keys than main does, and `keymemo=2` no longer checks the GS
primitives. No wrong picture. After the merge primprep probably wants to default to 0 or be folded into keymemo.

### 7. Smaller natmap points — low

- `natmap.c:446`: at `natmap=2` the shadow mode (still run for P2 / P3) resets the room, GPU memory included, without
  waiting for the GPU as `:565` does. Only when natgrid's generation moves.
- `natmap.c:575-581`, `:826-830`: a reset on a colour-scale change reuses the DIRECT buffer that the GS worker may
  still read by reference (`dmawalk.c ng_direct`); only the tail DIRECT of the last chain is exposed. Narrow.
- `natmap.c:719-730` with `vu1.c kh1_vu1_map23_draw`: the PATH1 count is queued before the draw, and the draw returns
  0 (nothing handed over) if the grid is not ready; the worker would then wait for a payload that never comes. Only
  reachable with `natgridchain=0`.
- `natmap.c:112`: a batch keeps only the last DIRECT before it. On 130 real maps: 1 DIRECT of ~96,000 follows another
  with no batch between, and 3 have no CLAMP. Regrouping by DIRECT (natmap P0, and natgrid's sort already) then
  relies on the previous group's CLAMP for those.
- `host/null/dmawalk.c:2254`: `natmapc1=1` never dumps (`n % 1 == 1`).
- A colour-scale change rebuilds the whole room. On the distart route (fades): 79 resets, 44 chains walked while
  waiting. Correct, but a fade costs a rebuild a frame.
- The host build prints no natmap counters; I added a local line to read them (not in the PR).

### 8. Housekeeping — low

`host/vita/main.c:3836` is a second, dead `unirows` parser; the start-up log says `JC_KEEP=4` (now 5);
`KH1_HOST_FASTHALF` is named in a comment but not parsed; `natmap` being off by default goes against the "new
improvements on by default" rule unless that is deliberate until C2 is finished.

## Conflicts with today's main

`git merge origin/main` into the PR branch: 5 files, about 20 minutes of work.

| File | Hunks | How hard | What |
| --- | --- | --- | --- |
| `host/null/pipes.c` | 1 | easy | `r_prim_in`: primprep's key (PR) against `primfirst` (main, #83). Keep both: context once, key if prepared, then `steady = prim_first()` |
| `host/port/batch.c` | 3 | easy | both sides added the same function under two names (`kh1_batch_prim_key_sig` / `kh1_batch_prim_key`). Keep main's, make the PR's name a wrapper |
| `host/vita/vitagl.c` | 7 | medium | six are profiling lines side by side (PR's `drawsplit` / flows against main's `st()` / `PC()` from #81, #84): keep both. One is real: the `unirows` block, restructured by the PR; take the PR's and add main's `PC(PC_UNI_UP)` |
| `host/vita/main.c` | 1 | easy | log lines against `awake_start()` (#82): keep both |
| `tests/host/vu1_none.c` | 2 | easy | both added the same include and the weak `kh1_clocksmp` / `kh1_dma_cur_kind`: keep the PR's block |

Overlap with the recently merged work, beyond the text:

- **objtex (#85)**, `dmawalk.c` / `pipes.c`: merges cleanly. natmap's texture packets go to the GS worker the same
  way natgrid's do (`w_qwords_ref`), so objtex's guard sees nothing new. Digests are equal with objtex on.
- **Recording cuts (#83)**: the `pipes.c` and `batch.c` conflicts above, and finding 6.
- **`pendlazy` / `pendmemo` / `dls` (#84)**: no contact in code; `texswz` and `regtile` only touch cached textures,
  pendlazy only targets. The one contact is regtile over a target (finding 1).
- **`pppref` / `ldback` / `qwake` (#86)**: `ppp.c` merges cleanly (`skipppp` is one line); `ldback_test` is finding 3.

## Tests on the merged tree

**Unit tests** (`tests/port_selftest.sh` in the x86 container):

- As merged: stops at `ldback_test` (finding 3). Everything before it passes, including the PR's `natmap_test`,
  `natmap_room_test`, `natobj_test`, `natgridplan_test`, `primprep_test`, `texswz_test`, `ring_test`, `jcdiag_test`,
  `jcsplit_test`, `jcplan_test`. `ps2mc_test` fails, as it already does on main in this container.
- With `natmap.c` added to that one line (a scratch copy of the script, `ps2mc_test` skipped): **`port selftest: PASS`**,
  the whole script.
- `natmap_test` and `natmap_room_test` with 130 real map files extracted from the disc (the PR ran 180): PASS, 0 cells
  refused, 315 checks.

**Host runs** (ARM build, `KH1_HOST_VITALIKE=1`, GS digests every 250 frames):

| Route | Compared | GS memory / registers | Notes |
| --- | --- | --- | --- |
| Traverse Town (`tt_vita.txt` + `GOTO=3,0,0`, 7,000 frames) | main vs merged, natmap 0 | 18 / 18 equal | |
| | natmap 0 vs 1, 2, 3, 3 + `natmapc2=1`, 3 + `natmapc2=2` | 28 / 28 equal each | P0: 212,294 cells native, 11,587 walked; P3: 82,592 of 85,260 from the room |
| Destiny Islands beach (island save, 5,500 frames) | main vs merged, natmap 0 | 21 / 21 equal | |
| | natmap 0 vs 1, 2, 3, 3 + c2=1, 3 + c2=2 | 22 / 22 equal each | P0: 84,038 native, 9,926 walked; P3: 179,396 of 191,502 |
| `di_start.txt` (the distart route, 29,400 frames) | main vs merged natmap 0; natmap 0 vs 3 + c2=1 | 117 / 117 equal each | 79 room rebuilds on colour-scale changes |

- `tt_vita.txt` alone loads the card's newest save, which is End of the World here, so the route uses the room jump
  to Traverse Town's First District, as the other sessions' runs do.
- The digest's `state` word differs between natmap modes (it also hashes op counts). Memory and registers are equal.
- `natmapc2` check mode: 16,076 P0 + 8,934 P3 chains (Traverse Town), 15,120 + 32,873 (beach), 107,935 + 12,568
  (distart): **0 differ**, 0 not of the expected shape. With `natmapc2=2` the same digests.
- Pictures (host GPU stand-in): main and merged natmap 0 are **identical** at Traverse Town frame 3,506. natmap 0 vs
  3: **1 pixel** differs there (413, 301), and **12 isolated pixels** at the beach, frame 4,514 (edges of foliage and
  the hut's wood, each a different neighbouring colour). That is the changed order of opaque draws where edges meet,
  not a missing or wrong surface. Caveat: the stand-in still skips thousands of map-variant draws ("no pipeline"), so
  host pictures are weak evidence for P2 / P3; the digests and Vita3K carry that.
- A first Traverse Town baseline taken while the VM was overloaded diverged from a second run of the same binary
  (the room jump landed differently). The comparisons above use runs that reproduce.

**Vita3K** (VPK 0.6.90 = the merged tree, in this worktree's `build/VPK/`; main's 0.6.0 for comparison):

| Run | Config | Result |
| --- | --- | --- |
| Traverse Town (`tt_vita.txt`, `goto=3,0,0`, 7,000 frames) | 0.6.90 `natmap=0` | completes, 0 bad DMA sends |
| | 0.6.90 `natmap=3 natmapc2=1` | completes; P0 1,391 cells native, 0 walked; P3 624 of 650 from the room (last window); check: 0 differ |
| | 0.6.90 `natmap=3 natmapc2=2` | completes |
| | main's 0.6.0 | completes |
| Destiny Islands beach (island save, 5,400 frames) | 0.6.90 `natmap=0` | completes |
| | 0.6.90 `natmap=3 natmapc2=1` | completes; P0 4,651 native, 0 walked; P3 10,045 of 10,777 from the room; room 2,025 of 4,096 KiB; check: 0 differ |
| | main's 0.6.0 | completes |
| `distart=1` (30,200 frames) | 0.6.90 `natmap=0` and `natmap=3` | **not a valid test**: both stay on the title screen to the end. Another session's main-based build does the same on Vita3K today, so this is not the PR (follow-up below) |

Pictures (window captures at held frames):

- **Traverse Town**: the room load lands on frame 2,838 / 2,840 / 2,839 in the three runs, so the camera differs a
  little and the captures cannot be compared pixel by pixel. By eye the rooms (walls, floor, furniture, candles) are
  right in all three, natmap on and off.
- **Beach**: all three runs load the room on frame 3,442, so the captures compare exactly (1920 x 1144).
  - main 0.6.0 vs 0.6.90 `natmap=0`: ~155,000–198,000 pixels differ at each of the four frames, spread evenly over
    the whole picture, 97 % of them by 1–2 levels of one colour channel. That is the PR's default-on colour precision
    change (`fasthalf`), not visible by eye. About 400 pixels differ by more, at edges.
  - `natmap=0` vs `natmap=3`: frame 5,100 is **identical**. At frames 3,900, 4,300 and 4,700 a block in the lower
    right differs: the shallow water near the shore, to the right of Sora (roughly x 1,100–1,900, y 790–1,140 at
    frame 4,300; ~120,000–266,000 pixels, most by 8–32 levels). With `natmap=3` that water is a little brighter and
    even; with `natmap=0` (and on main) the same area has a slightly darker patch. Nothing is missing or misplaced in
    either. I cannot say which is right without a PS2 picture of the spot; it is a translucent map layer (P3) close
    to the camera coming out differently by the two paths, and it is worth ggdrn's look.
- regtile's wrong-texture case (finding 1) did not show in these views.

Follow-up, not this PR: `distart=1` stalls at the title on Vita3K (the data folder also holds an older
`di_start.txt` than the repo's).

## The two Destiny Islands ground glitches on 0.6.0

Screenshots: `build/hw/glitches-0.6.0/di-beach-strip.png` (a strip of sand at the water's edge with a stretched,
blurred texture) and `di-ledge-ground.png` (hard-edged grey and moss rectangles on the ledge).

- **natmap cannot explain them.** 0.6.0 is main, and none of this PR's code is in it. Both look like translucent
  ground layers (P3 decals) or a region of a texture atlas going wrong per cell, which is main's natgrid / natvb3 /
  GS-path territory.
- **Would the PR change them?** With `natmap=0` (the default): the map path is main's, but `regtile`, `texswz`,
  `loosesame` and `fasthalf` change how map textures are sampled and stored, so the pictures can differ there, in
  either direction (finding 1 is in that area). With `natmap=3`: cells inside the z planes are drawn from the room
  with the same vertex form, shader and texture packets as natgrid's replay, so they should look the same; cells a
  plane cuts still go main's way. If the glitches come from a handed-back (walked) cell, natmap does not touch them.
- What I could test: the glitches themselves do not show in Vita3K at the beach with main, with the merged tree, or
  with `natmap=3` (they were seen on hardware). But the beach comparison above shows that `natmap=3` does change how
  a near-camera translucent ground / water layer comes out, in a block with straight edges, which is the same kind
  of thing as both screenshots. So turning natmap on is likely to change them, and may reduce them where the odd
  cells are ones natmap takes from the room; it is not a fix to rely on, since the cells a plane cuts still go the
  old way. The spots should be re-shot on the Vita with `natmap=0` and `natmap=3` once this is merged.

## Message for ggdrn

> Reviewed #80 against today's main (merged locally, not pushed). The native map tests clean: GS memory and register
> digests are identical for natmap 0/1/2/3 on Traverse Town, the Destiny Islands beach and the distart route,
> natmapc2 finds 0 differences on ~190,000 chains, and natmap_test passes on real maps. Nice work.
>
> Before it merges:
> 1. Merge main: 5 conflicts (pipes.c r_prim_in, batch.c's two names for the keyed prim, vitagl.c's profiling lines
>    and the unirows block, main.c, vu1_none.c). Then add natmap.c to ldback_test's line in port_selftest.sh.
> 2. regtile: SET_TEXTURE is not re-emitted when only the sampler changes (gxmrec.c:123), but the bound texture now
>    depends on it (vitagl.c:2329). Two draws with the same TEX0 and different regions share the first one's texture.
>    Please fix or default regtile=0. Also the tile cache's `ver` restarts after the memset at vitagl.c:433.
> 3. VERSION is 0.0.104 in the branch; main uses 0.0.68 with 0.6.x VPKs.
> 4. The PR also brings primprep, natgridplan, natjcplan, natjcsplit, texswz, loosesame, fasthalf, regtile and the
>    three ring frames, most on by default. Please list them in the description. The ring frames need an off switch,
>    and natjcsplit halves the map's natjc memory, so it wants a Vita A/B.
>
> For natmap itself, before it goes on by default: the room is only reset when kh1_natgrid_gen moves, and that only
> happens when natgrid's tables fill, not on a room change. After End of the World → Traverse Town the room held
> both rooms' 942 cells in 1.9 of 4 MiB; a third room would fill the reserve and everything is walked from then on.
> Cells are also matched by address and size only, so a stale cell is possible. A reset on the game's room change
> plus a content check would cover both.
