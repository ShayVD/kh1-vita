# Renderer A (the map and scenery) fully native: the track (`natra`, 2026-12-02)

Goal: the map's draws (the grid chains P0 / P2 / P3, the far meshes P4, the P2 objects, the shadows' P1 blocks) go
from the game's map data to the Vita's GPU with no part of the PS2 model in the way: no DMA chain walk, no VIF unpack,
no VU1 program, no GIF parse and no GS register / memory model work for them, organised for the Vita's three cores.
Worktree `KH-Vita-natra` (branch `feat/native-ra`), started from 0.0.245. Patches `patches/natra-N.patch`, merged
by the main session into the combined VPK.

## What of renderer A still goes through the PS2 model (0.0.245, Destiny Islands 1:0, 90 windows)

ms a 2 s window, the means of the windows in the room (`natra-tools/ra_avg.py`; the worker's ops by
`tools/vita/gsops.py --elf build/symbols/0.0.245/kh1.elf`, offset 0x44000). Threads: game 1,415, GS worker 778,
GPU thread 1,386 ms a window; 58.2 pictures a window.

| thread | piece | ms | what of the PS2 model it is |
| --- | --- | --- | --- |
| game | grid P0 chains (58 a window, 5,086 cells) | 83 | the chain built by the game, sent, recognised at the send (nmc_send); natmap's cell lookups and tests 29, the payloads' hand-over 45 (each group's DIRECT and payload, the VU1 model's TOPS swaps per batch) |
| game | grid P3 chains (58, 9,488 cells, 12,511 batches) | 158 | the same; state and key 18, lookups 18, bounds 40, hand-over 23 (1 cell in 4 timed) |
| game | far meshes / P2 objects (natfar, 292 blocks) | 38 | of it the VU1 model 10: the set-up written into VU memory and the set-up programs run as C (raset=4) so the draws can read their state from VU registers; the blocks' DIRECTs (with inline IMAGE uploads) sent to the GS worker |
| game | set-up-only sends, program-alone sends, shadows' END blocks | 12 / 5 / 6 | VU1 model (5 ms of programs as C), VIF codes |
| game | payload writing, all native map kinds | (in the above) | PATH1 marks 10, pool room 18, written 86, handed over 24 |
| GS worker | `w_nmap` (116 ops) | 179 | the map's DIRECT words 65 (the GIF parse, the TEX0_2 / CLAMP_2 writes and the CLUT load into the GS model: 32), the payloads 113 (each through the GS register model's state and the texture lookup: 51) |
| GS worker | natfar's payloads and DIRECTs (in `w_native_dir`, `w_load_gen`) | not split | the inline IMAGEs into the GS memory model |
| GPU thread | P0 / P4 ops | 14 (329 ops) | none (native ops) |
| GPU thread | P3 ops (natjc map ops, ~5,300) | ~190 of the "other" native ops' 317 | none of the PS2 model, but one op and one draw per texture state: the GS model's split |

## Step 1: the map's texture DIRECTs without the GS model's CLUT load (`raclut=1`, natra-1)

Every map DIRECT is three qwords (a GIF tag, `TEX0_2` with CLD 1, `CLAMP_2`), and a memo by the record is exact on the
island (`nmcensus`, docs/gs-worker-ops.md). `dmawalk.c` keeps each DIRECT record as a **material** (its address,
qwords and natgrid's generation, its three qwords): the first time it goes the GS way, and pipes.c's `on_clut` says
what it found (the conversion's id, its count, the palette slot and the slot's gen: `kh1_pipes_ra_cap`). After that,
while its words, TEXA, the CLUT's pages (their stamp; none drawn) and the palette slot (its gen) are as then, w_nmap:

- writes `TEX0_2` and `CLAMP_2` with the load held (`kh1_gsmem_tex0_hold`): no GIF parse, no CLUT load;
- gives on_clut the answer (`kh1_pipes_ra_clut`): it puts the recorder's CLUT op exactly as the load would have
  (clutskip's and clutbound's tests as before), and the lookups of that TEX0 until the next DIRECT take the same answer
  for the bound palette's check (in place of `clutpeek` / `kh1_gsmem_clut`);
- owes the load to GS memory's CLUT buffer. Before any DIRECT that goes the GS way and at the op's end, the buffer is
  made as the loads left out would have left it: the last of them that fills it whole (8-bit, CT32) and those after
  it are done (no recorder hook: the recorder had its ops), the rest counted as done (`kh1_gsmem_clut_count`, so the
  digest's counts are the same).

The recorder's ops are the same, so the GPU thread's commands and the pictures are the same. Config `raclut=` (0 every
DIRECT the GS way, 1 the default, 2 the check mode: every DIRECT the GS way, each learned material's answer compared
with what the GS way found), host `KH1_HOST_RACLUT`. The Vita prints a `raclut=` line a window: DIRECTs given their
answer, materials learned, why the others went the GS way, loads replayed and left out, the check's compares.

**Host (the island, `tests/host/pads/di_jump.txt`, 7,000 frames, `KH1_HOST_GSQ_CHECK=50`).** `raclut=1`: 49,724 of the
49,799 map DIRECTs given their material's answer, 75 materials learned; the GS way for 47 (no material yet), 7 (words
changed), 21 (TEXA); CLUT loads replayed 3,907, left out 45,817. The 140 `gsq digest` lines (state with the CLUT-load
counts, all of GS memory, the recorder's command count, the registers) are the same as `raclut=0`'s. `raclut=2`:
49,724 answers compared with what the GS way found, 0 differ in count, slot or slot gen; 6,688 differ in the conversion's
id alone (gsmem.c took the kept CLUT's slot again with the same entries: the palette slot, the recorder's op, is the
same; the id only names it for `clutskip`'s and `pal_known`'s tests). `tests/port_selftest.sh`: PASS.

**On the Vita (0.0.247, 2026-12-03).** Destiny Islands 1:0 (30 windows, through the horizon, 56.7 pictures a window):
every map DIRECT given its material's answer (4,500-5,600 a window; 0 the GS way once learned), ~180 CLUT loads replayed
and ~4,500 left out a window. `w_nmap`'s parts against 0.0.245: the map's DIRECT words 65 -> 39 ms (their CLUT loads
32 -> 17), payloads 113 -> 102 (lookups 51 -> 41); `w_nmap` 179 -> 149 ms a window (1,551 -> 1,347 us an op); the
worker's work 771 -> 710. Wonderland 4:4 (44 windows): DIRECT words 29, payloads 82. No picture fault reported.

## The map's joins on the GPU thread (`natvbjcap=512`, natra-2)

The renderer B track's 0.0.246 log at the island's horizon (-1550, -472, -2540), where the GPU thread is the limit:
the `recording's native draws` line's joins went from 152-184 ms a window (0.0.245) to 369-392 (0.0.246) when rbop
moved the worker's publish timing. The same windows' lines say what changed:

| a window at the horizon | 0.0.245 | 0.0.246 |
| --- | --- | --- |
| natvbjoin: runs joined into the draw before | 6,734 | 45,268 |
| natjcext: natjc kept lists materialized (copied into the ring) to join the run after | 945 (232 KiB) | 2,438 (3,834 KiB) |
| natvbreb: indices raised by move-backs | 68,445 | 1,424,988 (raises over 1,024 indices: 288) |
| natjc runs drawn from kept lists with no join | 89,021 | 40,780 |
| GPU draws (vgldirect) | 13,951 | 13,781 |
| GPU thread run | 1,570-1,578 ms | 1,714-1,717 ms |

So the joins saved ~170 draws a window and cost ~220 ms: the run that follows a kept list is joined by copying the
whole list out of natjc's memory into the ring (and reading its bound back from the copy), and each run whose entry
lies before the draw's raises every index the draw holds so far, in the ring. Both costs are the draw so far, not the
run. cmdbuf.c `natvbjcap=N` (config, host `KH1_HOST_NATVBJCAP`; 512 the default, 0 no cap) refuses such a join when
the draw already holds more than N indices: the run is a draw of its own, as any run that does not join (the same
triangles, order and state). The watchdog's `natvbjcap=` line counts the refusals (lists not materialized, move-backs).
On the Vita: the joins' ms and the GPU thread's run at the horizon against 0.0.246, with the draws a little up.

Host (the island route, `KH1_HOST_NATVBREB=1` as the Vita, 7,000 frames): `natvbjcap=0` and `=1024` give the same 140
digests' state, memory and registers (the command count is the joins'). The host's runs are small (natjcext's lists
~430 bytes, ~110 indices a raise), so the cap refused 62 move-backs there; the Vita's 0.0.246 horizon (lists ~1.6 KiB,
raises up to 6,513 indices) is where it bites. 512 the default: about where copying or raising the draw so far costs
what the draw it saves does. `tests/port_selftest.sh`: PASS.

Also in natra-2 (measuring): pipes.c counts the map form's ops on the GPU thread (`KH1_NAT_MAP_PROG`: P0 with its colour
scale, P2 / P3, natfar's P2 objects) and their time; the Vita prints `natra: the map form's ops on the gpu thread` after
the `native ops on the gpu thread` line (they are in its "other").

## What a map group changes from the one before (host census, natra-3)

Could the GPU thread draw consecutive map groups as one draw, the region window (REGION_CLAMP / REPEAT) done in the
shader? Host, the island route (`raclut=1`, the groups given their material's answer, each against the group before it
in the same `w_nmap` op): of 49,724 groups, the same TEX0 and CLAMP 1, the same TEX0 with another CLAMP **0**, the
same texels with another palette 3,738, another texture 43,069. A map group's DIRECT is a texture change, so a draw
across groups needs several textures in one draw (texture units chosen per vertex), not a window in the shader; and
the P3 groups' order is the blend order. Not taken further until the Vita says how much of the GPU thread the map
form's ops are (natra-2's `natra: the map form's ops on the gpu thread` line).

Also in natra-3: `vu1.c kh1_vu1_map23_rect` (natp3sort's screen rectangles, ~43 ms a window of the game thread on the
island in "bounds") takes each axis' products once (two values an axis, 18 products in place of 72) and sums them per
corner in the same order: the same floats (`-ffp-contract=off`). Host: the 140 digests and natp3sort's counts the same.

## The map form's ops on the GPU thread (0.0.248-0.0.251 logs; natra-3's measuring)

natra-2's `natra: the map form's ops on the gpu thread` line, means of each log's windows (no island log with it yet):

| log | windows | the map form's ops a window | their ms (us an op) | all "other" native ops | GPU thread run |
| --- | --- | --- | --- | --- | --- |
| 0.0.248 Wonderland | 181 | 1,513 | 75 (50) | 4,310 (143 ms) | 1,154 |
| 0.0.249 Wonderland | 123 | 1,862 | 110 (59) | 4,643 (175 ms) | 1,189 |
| 0.0.250 Traverse Town | 221 | 2,662 | 148 (56) | 5,514 (220 ms) | 1,340 |
| 0.0.251 world 11 | 67 | 674 | 33 (50) | 2,719 (80 ms) | 894 |

The map form's ops are a third of the "other" ops and two thirds of their time: 50-59 us each, against ~23 us for the
rest. natvbjcap=512 refused nothing in these rooms (their joins were never the costly kind). natra-3 splits that time:
pipes.c `kh1_pipes_mfn_us` takes the recording's parts (as the `recording's native draws` line) for the map form's ops
alone, and cmdbuf.c marks the end of natjc's lookup (part 1, which natjc's path never used: the listing of uncached
triangles), so the Vita line `natra: the map form's ops by part` gives the matrices' fold, natjc's lookup, the draws'
joins, the batcher and new commands, the matrices into the ring and the rest. In the `recording's native draws` line
natjc's lookups now count as "the triangles' listing" (they were in "the joins").

## 0.0.255 at the horizon, and natjc by the run's id (`natjcrid=1`, natra-4)

**The horizon on 0.0.255** (-1482, -471, -2528; 10 windows; config with `ikpf=2 mopf=2 drawsplit=1 subtime=1
neonprof=1`) against 0.0.247 at the same spot (-1553, -470, -2614), a window:

| | 0.0.247 | 0.0.255 |
| --- | --- | --- |
| pictures | 56-58 | 47-51 |
| GPU thread run | 1,707-1,791 | 1,709-1,848 |
| its recording | 883-948 | 765-826 |
| its submit | 1,056-1,120 | 1,178-1,207 |
| native draws (vgldirect) | 15,716-16,686 | 13,532-14,728 |
| submit's `texture` ops | 51 ms | 128-138 ms |
| natvbjcap=512 refusals | (none: not in) | 0 lists, 47-52 move-backs |

The recording fell and so did the draws; the submit rose ~110 ms, its texture ops alone ~80 ms: `subtime=1` times
each submit op's parts (clock reads on the GPU thread) and `drawsplit=1` splits the draws' time. natvbjcap refused
~50 joins a window (50 more draws of ~13,700). So the lower picture rate is the profiling's, not natvbjcap's; the next
VPK without the profiling keys is the benchmark.

**The map form's ops at the horizon** (6,440-7,200 a window, 302-374 ms, ~50 us each; `natra: the map form's ops by
part`): the matrices' fold 13-22 ms, natjc's lookup 64-100, the draws' joins 57-149, the batcher and new commands
71-104, the matrices into the ring 13-24, the rest 31-42. natjc's lookup reads every record of the payload (written on
the game's core, each line a cache miss here), hashes them and compares them with the kept copy: ~12 us an op.

**natra-4 (`natjcrid=`, config; host `KH1_HOST_NATJCRID`; 1 the default, 0 off, 2 the check mode).** natmap.c gives
each map draw's run an id: the list of the room's stub indices it draws, kept in a table on the game thread and
compared whole there (exact while the room's stubs are, which are only appended between two `gpu_reset`s; the epoch in
the id's high half). vu1.c writes the id and the run's last sequence number into the map form payload's header
(words 5 and 7, which the map form never used). On the GPU thread, cmdbuf.c `kh1_cmd_native_jc` finds the run's kept
list by the id (its entry's gen, live, of n records, its natvb pages' sum standing): no hash, no compare, and none of
the payload's records read. The words natjc reads of them (3-6) come from the kept copy (`jc_cpu`), the sequence
numbers from the last one (a payload's are consecutive; one that wrapped past 0 is looked up the old way). A run the
lookup draws the plain way (`jc_plain`) gets the payload's own records back first. The check mode looks every run up
the old way too and compares the entry and each record's words 3-7. The Vita prints a `natjcrid=` line (runs found by
their id, ids kept, the check's compares and differences, natmap's ids seen before / new / not given).

Host (the island route with `KH1_HOST_NATVBREB=1` as the Vita, 7,000 frames): `natjcrid=1` found 50,457 of the 50,733
map form runs by their id (276 ids kept, natmap's ids 50,463 seen before and 270 new); `natjcrid=2` compared 50,444
runs with the old lookup, 0 differ; the 140 digests (state, memory, the command count, registers) the same as
`natjcrid=0`'s. (The host reads `KH1_HOST_NATJCRID` at natvbreb's first join, so its first few ops run the default.)
`tests/port_selftest.sh`: PASS. What it saves on the Vita is the `natra: the map form's ops by part` line's natjc
lookup, 64-100 ms a window at the horizon on 0.0.255, and some of the draws' parts (the records' lines no longer
read cold); the clean benchmark is the next VPK without the profiling keys.

## 0.0.256 at the horizon; natra-5: natjc's chunks drawn whole, the plane tests kept

**0.0.256** (no profiling keys), the island's horizon (-1447, -470, -2580), its heaviest windows: 56 pictures, game
1,760-1,785 ms, GPU thread 1,773-1,786. Both threads are the limit there, and renderer A is a large part of each:

- GPU thread: the map form's ops 7,785 a window, 441 ms; by part: the fold 16, natjc's lookup 86 (natjcrid: 7,578 runs
  found by their id), **the draws' joins 199**, the batcher and new commands 93, the matrices 17, the rest 40.
  natvbjoin joined 23,000-25,600 cached runs a window; natvbreb moved 1,160-1,441 draws' bases back.
- Game thread: grid P3 279 ms (16,320 cells, 21,752 batches), grid P0 115, the far mesh 55 (VU1 12). natmap's phases:
  P2 / P3 state and key 27, lookup and check 34, **bounds 76** (7,668 of the cells tested batch by batch), hand-over 41;
  P0 lookups and tests 37, hand-over 70; the payloads' parts: written 130, pool room 33, handed over 42.

**natjcown (`natjcown=`, config; host `KH1_HOST_NATJCOWN`; 1 the default, 0 off).** natjc cuts an op's runs into
chunks where a run's entry lies before the draw's (natvbrel's rule), each chunk one draw from its kept list. Since
natvbreb, the chunk's first run can join the draw before it by moving that draw's base back; the chunk is then not
the kept list's draw, and `jc_plain` joins every other run of it one by one (each run's indices widened into the ring,
its matrices put). That is the ~1,400 move-backs and the ~25,000 joined runs a window at the horizon. With natjcown the
chunk's first run makes a draw of its own (vb_join joins nothing for it), which the kept list fills: a draw more a
chunk, the same triangles in the same order with the same state. The Vita's `natra-5:` line counts the chunks and those
still drawn the plain way.

**natmapbm (`natmapbm=`, config; host `KH1_HOST_NATMAPBM`; 1 the default, 0 off, 2 the check mode).** A P2 / P3 cell's
plane tests (its box against the z planes, else each batch's box, then its vertices, then the far plane: C4 / C5) are
a function of the cell's room data (static between two `gpu_reset`s) and of what the tests read: vu1.c
`kh1_vu1_map23_tgen` returns a number that moves when map23_box_in's matrix and row, map23_pts_in's, or grid_rdy move,
compared bit for bit (0 off the `grid_once` path those tests take), taken once a chain. While it stands, the cell's
outcome (inside; drawn whole by C5; every batch passing, none cut) is kept and replayed with its counts; a cut cell or
one walked is tested each time. The check mode tests every cell and compares the kept outcome.

Host (the island route, `KH1_HOST_NATVBREB=1` as the Vita, 7,000 frames, `GSQ_CHECK=50`):

| | natjcown=0 natmapbm=0 | natjcown=1 natmapbm=1 (the defaults) | natjcown=0 natmapbm=2 (check) |
| --- | --- | --- | --- |
| natjc chunks / drawn the plain way (runs) | 66,293 / 9,967 (174,282) | 66,293 / **0** (0) | 66,293 / 9,967 (174,282) |
| natvbjoin's joined runs | 174,418 | **136** | 174,418 |
| natvbreb's move-backs (indices raised) | 9,967 (956,934) | 0 (0) | 9,967 (956,934) |
| cells from their kept plane tests | 0 | 50,652 (18,640 kept) | 50,652 compared, **0 differ** |
| 140 digests against natjcown=0 natmapbm=0 | | state, memory, registers the same (the command count is the draws') | the same, the command count too |

So the joins natvbjoin made were nearly all natjc chunks drawn the plain way. `tests/port_selftest.sh`: PASS.
