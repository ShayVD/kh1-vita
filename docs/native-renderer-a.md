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

## Deep Jungle's horizon (0.0.258) and natjc's chunks by their span (`natjcspan=1`, natra-6)

**0.0.258, Deep Jungle 5:5** (the user's second reference scene with the island; `logs/0.0.258/r55.log`, window 19,
44 pictures, ~22 fps): the GPU thread is the limit. Recording 1,972 ms of the window's 2,005 (the GS worker waited
1,205 ms for it, the game 772 for the worker); the submit 1,270 (447 of it waiting for the GPU at the frame's start),
25,981 draws. Renderer A there:

- the fogged mesh A (grid P2): 60,032 batches a window in 44 flushes, **1,320 texture groups** (natp2sort: ~30 a
  picture, ~45 batches each); the translucent mesh B (P3): 14,327 batches in 9,156 runs (10,698 texture changes in the
  game's order; natp3sort moved 1,837); P0 1,622 cells.
- the map form's ops on the GPU thread: 11,617 a window, 341 ms (29 us an op): the fold 23, natjc's lookup 47, the
  joins 43, **the batcher and new commands 158**, the matrices 31, the rest 57. natjc: 11,875 map ops, **18,063
  chunks** (one draw each), 24,441 native draws a window.

A natjc chunk ended wherever a run's entry lay before the chunk's first run's entry (the list's indices counted from
that entry). A P2 group's ~45 batches come in the game's cell order, and their entries lie in the room's reserve in
the order the cells were first built, so most groups were cut into several chunks and drawn in several draws.

**natjcspan (`natjcspan=`, config; host `KH1_HOST_NATJCSPAN`; 1 the default, 0 off).** A chunk's list now counts from
its lowest entry (its run kept in the chunk's word 1, high half: `JC_BASE`; the chunk's draw takes that entry as its
vertex base), and a run starts a new chunk only when the chunk's entries would span `VB_JOIN_SPAN` vertices or more
(every index still below 65,536) or its indices `VB_JOIN_MAX_I`. The same runs in the same order with the same state,
in fewer draws: the picture is the same. The Vita prints a `natra-6:` line (chunks made, of them cut by the span or
size).

Host (the island route, `KH1_HOST_NATVBREB=1`, 7,000 frames; the island has no fogged mesh A, so only P0 / P3 ops):
natjc's chunks made 361 -> 301 (the 60 cut by an entry before the first all gone, none cut by the span); the 140
digests' state, memory and registers the same as `natjcspan=0`'s (41 of them with fewer commands: the draws).
`KH1_HOST_NATJC=2` (natjc's check: every list against the indices the joins would write, from its base) 0 differing;
`KH1_HOST_NATVBCHECK=1` 51.4 M indices checked, 0 outside their run's matrices. `tests/port_selftest.sh`: PASS.

## Deep Jungle on 0.0.259 (natra-6 measured) and natjc's map arena (`natjcmap=7`, natra-7)

**natra-6 on the Vita (0.0.259, Deep Jungle 5:5, the main session's means):** the GPU thread's recording 1,859 ->
1,286 ms a window, its draws 25,425 -> 13,305 (draw time 386 -> 227 ms), 22-28 -> 24-30 fps (the last ten windows
28.5-30.5).

**What the slow windows still show** (r55.log windows 3-9, 49-56 pictures): the recording ~2,000 ms with the GS worker
waiting ~1,000-1,200 ms for it; the map form's ops 8,800-14,000 a window, 335-448 ms (natjc's lookup 83-133, the
batcher 102-145); **natjc made 500-1,070 lists a window and drew 148-783 map ops the plain way for no room**, with
~3.3-3.9 MiB of natjc's 8 MiB in use. With `natjcsplit=1` the map's lists (pool 0) have half of natjc's GPU bytes and
CPU words, and renderer B's chains (natbjoin / natbjk, pool 1) the other half; but since natobj draws renderer B's parts,
pool 1 is empty (`natbjoin=1: 0 chains`, `natbjk=1: 0 chain lists` in every window). The map's half fills: an op whose
list does not fit is drawn record by record, and lists evicted are made again.

**natjcmap (`natjcmap=`, config, read before rendering; host `KH1_HOST_NATJCMAP`; 7 the default, 4 the halves as
before).** With natjcsplit=1 the map's pool takes N eighths of natjc's GPU bytes and CPU words (7 MiB and 112 K qwords
of the 8 MiB and 128 K), the chains' pool the rest; the entries stay halves (4,096 each; ~700-1,300 in use). No draw
changes when a list fits either way; fewer ops go the plain way and fewer lists are made again. The Vita's start lines
print `natjcmap=`; the `natjc=1:` line's "lists made" and "no room" are what it moves.

Host: the island route (`KH1_HOST_NATVBREB=1`) with `natjcmap=4` and `=7`: the 140 digests the same (the island's
lists use ~1.2 MiB, so nothing is evicted either way). Two of natjc's unit tests were written for the halves:
`tests/host/jcsplit_test.c` now runs its checks with `natjcmap=4` and adds a `natjcmap=7` case (pool 0 7/8 of the bytes
and CPU words, pool 1 the rest, the entries halves, each pool allocating in its own range), and
`tests/host/jcahead_test.c` (natjcahead's stall, sized for a 64 KiB pool 0) sets `natjcmap=4`.
`tests/port_selftest.sh`: PASS.

## Deep Jungle on 0.0.260 (natra-6 + natra-7) and where the GPU's time goes (`gpuprobe=`, natra-8)

**0.0.260, Deep Jungle 5:5 (r55.log, 124 windows):** mostly 30 fps (mean 58.5 pictures a window, 0.0.259 54.1).
natjc: 91.0% of the map ops from kept lists, 8.5% lists made, 0.66% no room (0.0.259 2.5%). Every 60-picture window
waits 0 ms for the GPU at the frame's start, the slow ones (42-57 pictures) 200-800 ms, with every frame submitted
while the one before is still drawing (`framewait=0: 51 of 51`): **the slow windows are GPU-bound.**

What separates them is the map's geometry, not the draw count (means a picture, 27 slow windows against 93 at 59-61):

| a picture | slow | 30 fps |
|---|---|---|
| triangles (native renderer) | 32,663 | 19,560 |
| P2 batches drawn (natp23) | 650 | 215 |
| P3 batches | 213 | 125 |
| natjc runs from kept lists | 1,161 | 645 |
| natobj parts | 43.9 | 30.5 |
| far meshes (P0 / P4 ops) | 9.9 | 9.1 |

The slow views look across the jungle: three times the P2 cells, ~13,000 more triangles a picture. The 3D target is
the PS2's size (no `rscale=`), so a pixel cost would come from the shaders and the layers, not from the resolution;
the triangles point at the vertices and the binning as much as at the pixels. vitaGL gives no time per draw, so natra-8
measures it by taking work out.

**The probe (`gpuprobe=`, config, a diagnostic, 0 the default; the picture is wrong while it runs; Vita only,
host/vita/vitagl.c).** The draws are put in classes on the GPU thread: 1 the map form's opaque draws (natjc's kept
lists and the map variants, no blend, no discard), 2 its alpha-tested ones (a discard), 3 its blended ones, 4 the other
native draws (objects, far meshes, shadows), 5 the GS path's draws, all into the 3D target; 6 every draw into the slot
capture, off-screen, Z-as-colour and other targets. `gpuprobe=1` leaves out one class a 2 s window at a time, cycling
0 (nothing) .. 8; `gpuprobe=2+N` holds class N. Two classes cut nothing: 7 draws the native opaque draws with
programs built with no alpha test (no discard: what the GPU's hidden-surface removal would gain if the test could be
dropped), 8 sends the map's draws (1-3) under a 1 x 1 scissor (the GPU runs their vertices and bins their triangles
but shades none of their pixels: the geometry's cost; classes 1 + 2 + 3 less it is their pixels'). Class 7's programs
are not written into progkeys.bin. Each window logs one line:

    kh1-vita: gpuprobe=1: cut 2 (map alpha test): N draws (M indices) not sent; P pictures, W ms waiting at the
    frame's start; census (draws / K indices): display etc. .., map opaque .., map alpha test .., map blended ..,
    other native .., GS path .., other targets ..; the map's fragment forms: exact .., fast .., direct ..; region
    steps ..; the other 3D draws' fragment forms: ...

The census counts every window whatever is cut. With `gputime=1` too (vitagl.c's scene fences, polled; the `gpu time:`
line by target kind; DEBUG.md's note that it is off under vitaGL is out of date) each window also has the 3D target's
GPU time. `tools/vita/gpuprobe_avg.py kh1.log [first last]` averages the windows by class against class 0: pictures,
frame-start wait, 3D GPU ms, and the census. Run: stand still at Deep Jungle 5:5's slow view (or the island's horizon)
for ~40 s (two cycles of nine windows) with `gpuprobe=1` and `gputime=1`.

**What each class would point at, and what a cut there changes on screen:**

1. **Geometry (class 8 close to classes 1 + 2 + 3).** The map's vertices and binning: fewer triangles (P2 cells past
   the fog's end drawn as one colour, or a cheaper far form), fewer varyings in the native map vertex shader (the lin
   path's colour and fog multiplied by w), or the parameter buffer (`parambuf=`, 16 MiB now: a config-only try at 32;
   a full buffer makes the GPU render a scene in parts). Exact: the varyings and the buffer; a fog-colour stand-in for
   fully fogged cells is not exact (what is behind them shows where the PS2 drew fog).
2. **The alpha test (class 7 much faster than 0).** The map's opaque draws keep a discard while their texture and
   vertex alpha can never fail it: a program with no discard for them is exact and nothing changes on screen. It needs
   each texture's alpha range (the texture cache, at its decode) and the draw's vertex alpha.
3. **Map pixels (classes 1-3 well above class 8).** The fragment forms the census shows: a draw on the exact form or
   with a region step where the fast or direct form would give the same texel; front-to-back order of the opaque
   alpha-tested cells (the depth test then stops hidden pixels before their shader; only pixels at equal depths
   could differ: GEQUAL keeps the later of two, GREATER the first).
4. **Blended layers (class 3).** The P3 layers (water, mist): a cheaper fragment form or fewer layers; any cut there
   shows (the water's shine, the fog's layers).
5. **Other targets (class 6).** The slot capture's and off-screen scenes (~138 each a window): each scene loads and
   stores its tiles. `pendsame=0` in the log: the slot capture's unchanged blocks are drawn again each picture
   (pendkeep's quads, ~7,000-8,000 a window); `pendsame=1` with its check mode (`=2`) would say whether they can be
   left.

**natjcmb=12 (config only): not safe in Deep Jungle.** natjc's buffer is allocated once at the start from vitaGL's GPU
memory (CDRAM); 12 takes 4 MiB more for the whole run. r55.log's windows have 3.0-3.5 MiB of CDRAM free, the heap's
largest block 0.8 MiB (heapinfo, 300 frames into the room): 4 MiB less would fail texture and tile allocations there
(vitaGL's unsafe allocation retries, or textures refused). The no room left (0.66% of the ops) is small next to that.
There is room to take from instead: natvb's 24 MiB arena holds natmap's 4 MiB reserve, natobj's 8 MiB and natvb's ring,
~12 MiB that every window of all three 0.0.260 logs leaves empty (`natvb=2: 0 entries made, 0 KiB of 24576 in use`).
`natvbmb=20` + `natjcmb=12` keeps the total, but natobj's reserve needs an arena three times its size
(natobj.c kh1_natobj_reserve), so at 20 it would drop to 6 MiB; a code change (the reserve sized from the arena less
the ring natvb uses) would be needed first, and only if the probe says no room still matters.

Also seen: `skipblend=2` (the P2 / P3 layers only) picks the draws with the map vertex variants (KH1_VERT_MAP ..,
natvb3's entries); 0.0.260 made no such entry (`natvb3=1: 0 ... entries made`) and the map's layers come through
natjc's lists, so it would cut nothing of the map now. The probe's class 3 takes its place.

Host: the probe is the Vita backend's (vitagl.c, main.c, keys_debug.c); it compiles with vitasdk's gcc (`-Wall`, no
error). `tests/port_selftest.sh`: PASS (the host build is unchanged by it).

## The alpha test that cannot fail (`atfree=1`, natra-9)

0.0.261's probe (Deep Jungle 5:5, the slow view): every map draw is alpha-tested (2,780 draws, 1.9 M indices a window,
no map draw is opaque), and drawing the native non-blended draws with no discard (class 7) took 475 ms of 3D GPU time
off a window and the frame-start wait with it. The SGX turns off its hidden-surface removal and early depth for a
draw whose shader can discard; a discard that never fires costs all of that for nothing.

**What atfree does.** At recording (cmdbuf.c native(), the natjc map form: skin 4), a draw with the test's discard (one
draw, KEEP, no destination alpha test) is drawn with the same state less the discard when its fragments' alpha can
never fail the test (host/port/atfree.c, include/platform/atfree.h):
- the texel alpha's range: an indexed texture's palette alphas at the indices its texels use (a summary kept by the
  texture cache slot and its hash: a mask of the indices used), a CT32 texture's alpha bytes, CT24 / CT16's TEXA
  (TA0, TA1, 0 for a black texel with AEM). A CLUT read from a render target is refused (its slot is not what the GPU
  reads); a texture narrower than 8 texels counts its rows' padding (index 0);
- the vertex alpha's range: the draw's batch's, noted by natmap as it copies the batch into its reserve (natmap.c
  va_note: one word a slot, by the batch's offset; a slot taken by a batch at another offset makes the first unknown,
  refused). A natjc chunk takes the union over the batches of all its runs. A draw whose vertices are not in natmap's
  reserve is refused, and so is a payload with its colour scale on (KH1_NAT_MAP_SC: the scaled alpha can wrap);
- the texture function (MODULATE T*V/128, HIGHLIGHT T+V, DECAL / HIGHLIGHT2 T, no TCC V; texfunc.h) is monotonic, so
  the fragment's range is f(Tmin, Vmin) .. f(Tmax, Vmax); the test must pass over it widened by 1 each side (the
  GPU's filtering and interpolation). The island's map draws test GREATER 16: an opaque texture (0x80) with every
  vertex of its batch at alpha 18 or more is taken (MODULATE).

Exactness: a fragment that always passed is written the same with or without the discard, so the picture is the same
pixel for pixel. tests/host/atfree_test.c checks the range test against atest.c's kh1_atest for every ATST, a spread of
AREFs, TFX / TCC and texel / vertex ranges (their ends and points between, one past each end), and the texture
summaries.

The texel ranges come with each texture's and palette's upload, not from the GS worker's cache, which may be a frame ahead
(`atfsafe=1`, #471; docs/emulation-map.md "atfree on the lit object draws").

Keys: `atfree=1` (default; host `KH1_HOST_ATFREE`), `0` as before, `2` check mode: nothing changes on screen; each draw
that would be taken has its texel range read again from the texture (no memo) and its runs' own vertex alphas compared
with natmap's range (natjc's whole chunk). Log a window (`kh1-vita: natra-9: atfree=...`): draws and indices taken,
draws asked, and why the rest were not (no vertex range, the texture, the palette, a colour scale, the test can fail),
natmap's TEX0 table (batches noted, of an unknown shape, entries), and in check mode the draws compared and differing
(must be 0).

Host (the island route, di_jump, 7,000 frames, `KH1_HOST_ATFREE=0/1/2`): 51,121 alpha-tested map draws asked, 17,955
taken (35%; 15.2 M indices with their chunks' other runs); not taken: the test can fail 31,212, vertex range not known
1,954 (82 slot collisions in natmap's table); textures and palettes always known. Check mode: 17,955 compared, 0
differing. The GS digests (140 a run) are the same for 0, 1 and 2. A first form keyed the vertex range by TEX0 took
nothing: one TEX0's batches include vertices of alpha 0 (the map's faded edges, GREATER 16 there), so the range must be
the batch's own. With the draw's own runs scanned instead, 19,809 would pass (39%): the per-batch range loses little.

What to look for on hardware (Deep Jungle 5:5's slow view, gputime=1 if wanted): the share taken (draws taken against
asked; the rest is mostly "the test can fail": real cutouts) and the 3D GPU time against 0.0.261's class 0. Class 7
was the bound: what atfree takes is the part of it that is exact.

**Textures with cutouts (the jungle's foliage: ask 2).** Their draws keep the discard; exact cheaper forms:
1. *Per triangle, not per draw.* A cutout texture is often opaque over most of its area (a leaf's middle, a trunk's
   bark) with the holes at the edges. A per-texture block map of the minimum alpha (e.g. 8 x 8 texel blocks, made at
   the summary) and each triangle's UV bounding box (plus a texel for the filter) say which triangles sample only
   opaque texels; those go to a second index list with no discard. natjc's lists are kept per chunk, so the split is
   made once a chunk, not per frame. Exact by the same argument as atfree; the win depends on how many triangles of a
   cutout mesh stay inside its opaque area (to measure: a host census of the triangles that would split).
2. *Draw order (opaque-able first).* On the SGX a discarding draw still has its pixels depth-tested before the shader
   runs when the depth already in the tile is nearer; what it loses is the deferral (later opaque draws cannot hide
   it). Drawing every no-discard draw (atfree's and the split triangles) before the discarding ones lets HSR resolve
   the opaque ones and lets the cutouts behind them fail early depth. It is exact for depth-tested, depth-writing,
   unblended draws except where two draws meet at equal depth (GEQUAL keeps the later of two, GREATER the first), and
   blended P2 / P3 layers must keep their place. Needs a check mode (render both orders, compare) before trusting it;
   it is the next step after atfree's numbers, not part of natra-9.
3. Alpha to coverage, or alpha blending instead of the test, are not exact (edges change) and are not proposed.

**The GS path's big draws (ask 3).** 0.0.261's census for the GS path: 1,379 draws and 41 K indices a window in the
slow view, ~30 indices a draw: quads and short strips, not meshes. Cutting them took ~400 ms, the second-largest cut,
so their cost is in pixels, not vertices: large screen-space sprites (sky, the canopy's light shafts, mist, fog and
overlay layers drawn through the GS path, mostly blended). A blended draw gains little from losing its discard (blending
already keeps it out of HSR), and the log does not say which program they use. To
name them: `fillstat=1` (0.0.68's key, off in 0.0.261's config) prints the GS path's pixel cover a window, blended and
not, and the invisible part (alpha 0, a blend that keeps the colour); a draw that writes nothing visible is a cut that
is exact. atfree is not applied to the GS path in natra-9: its draws come with their vertices from the GS's queue, not
from natmap's reserve, and the census says they are few and large, so the vertex range would be per draw (a scan of
~30 vertices) — cheap, and the next step if fillstat shows many of them alpha-tested and unblended.

## atfree on 0.0.262, its vertex ranges kept, and the GS path (natra-10)

0.0.262 (Deep Jungle 5:5, r55.log, 59 windows): 41,594 of 190,036 alpha-tested map draws taken (22%); refused for the
vertex range 103,390 (54%), the test can fail 45,052 (24%). The first window noted 1,729 batches, 275 of them into a
slot another batch held; later windows note none (natjc draws its kept lists, natmap lays nothing out) while 1,700-3,400
lookups a window are not known. natra-9's table was hashed by offset (16,384 words): a batch that lost its word stayed
lost for the room, and a natjc chunk is refused when one of its runs is. The GPU showed no gain (3D ~1,555 ms against
0.0.261's ~1,492 ms at a similar view; the views may differ).

**Vertex ranges kept (natmap.c va_tab).** A word for every 128 bytes of natmap's reserve (4 MiB: 32 K words, 128
KiB, allocated with the reserve once), indexed by the batch's offset; the word holds the range and the offset / 32 mod 4,
so two batches starting in the same 128 bytes (only short ones can) leave the first not known, never wrong. Batches are
appended between two gpu_reset, so a word stays while natjc's kept lists draw its batch. The log's natmap part:
`batches noted, over another's slot` (now: two batches in 128 bytes) `, lookups not known`.

**The GS path (cmdbuf.c atf_gs_new / atf_gs_frame).** Its primitives reach the recorder one op at a time (bulk puts,
prepared keys, a draw going on across transfers: xjoin), so the decision is the draw command's, when the frame is done:
- the texel range is taken when the command is made (new_cmd), from the texture and palette bound then (KH1Cmd.atlo /
  athi, two bytes of existing padding); a later upload into the same slot ends the command (xjoin refuses a texture
  upload into its slot and a CLUT fill into its palette slot), so the range holds every primitive the command gets;
- the vertex range is the command's own vertices in the frame's vertex slot (every vertex it draws);
- a command that cannot fail has its state record changed to no discard (a shared record copied first, st_own).
The analysis passes (clears, loads, stores) run before it, on the state as recorded. Draws with no texture take the
vertex range alone. Log: `kh1-vita: natra-10: atfree's GS path: ... draw commands with no discard (... vertices) of ...
asked; not: texture, the test can fail, no record; check mode ... texel ranges read again, ... differing`. Check mode
(atfree=2) changes nothing; each GS command's texel range is read again with no memo and compared.

Host (the island route, 7,000 frames, `KH1_HOST_ATFREE=0/1/2`): the map's draws taken 19,809 of 51,121 (39%; natra-9
took 17,955), vertex range not known 0 (55 batches shared their 128 bytes with another; no draw looked one up); that is the bound a scan of
each draw's own runs gave (19,809). The GS path: 7,942 of 45,433 draw commands taken (59,898 vertices); not: the texture
6,259 (a CLUT from a target, or not kept), the test can fail 31,232. Check mode: the map's 19,809 compared, 0 differing;
the GS path's 31,346 texel ranges read again, 0 differing. The GS digests (140) are the same for 0, 1 and 2.

**How much of class 7 these can reach (ask 3).** Class 7 (every native non-blended draw with no discard) took 475 ms
of 3D time; its census was the map's alpha-tested draws (~1.15 M indices a window) and the other native draws (~1.25 M:
characters and objects), so the map's share is about half, ~240 ms, if the gain goes with the indices. With every
vertex range known, 0.0.262's known draws pass at 48% (41,594 of 86,646), the host's island at 35-39%: about half the
map's draws, so ~100-150 ms if the gain were linear. It is likely less than linear: the SGX's hidden-surface removal
works a tile at a time in the order of submission, and a discarding draw has to be shaded before the depth it leaves is
known, which (by PowerVR's own guidance: opaque first, alpha-tested after) breaks the deferral for the draws around it
in that tile; so the gain needs the no-discard draws together, ahead of the discarding ones. That is why 22% showed nothing, and why the draw order (no-discard first; natra-9's
note, ask 2) is the step that cashes it in. The GS path: fillstat says ~30-38 M unblended pixels a window; it was not
in class 7, so its share of the -475 ms is none, and what it gives depends on how many of its draws are alpha-tested
(the new line's `asked`) and hidden by what follows them.

## The map's materials carry their page answers (`nmat=1`, natra-nmap)

What `w_nmap` still did per map group after raclut (the 0.0.262 Deep Jungle log, r55.log, ~13,000 groups a window):
the DIRECT's checks of its CLUT (`rac_cstamp`: a scan of the CLUT's pages for their newest stamp; `rac_drawn`: two
drawn-bit reads), the two register writes, and for the group's payload the texture lookup, whose first step scans the
texture's pages for their newest stamp and the target they lie in (`kh1_gsmem_tex_stamp` / `_target`) before the
texture cache's get. The map's lookups were 13,109 a window, 62 ms (`gs worker's texture work by GS address`).

**natra-nmap.** Each material (raclut's: the DIRECT record's address, qwords and natgrid's generation) keeps, once
learned, the answers read from GS memory's pages, and holds them while those pages are unchanged:

- GS memory (gsmem.c) keeps a change count for each group of 8 pages (64 KiB, `kh1_gsmem_pgv[64]`), moved at every
  write of a page's stamp, drawn bits or target (every such write site, and the reset). An answer read from pages
  (a stamp, a target, drawn bits) holds while the counts of the groups its pages lie in are as when it was read
  (`KH1GsPgv`: up to 6 groups, `kh1_gsmem_pgv_take` / `kh1_gsmem_pgv_same`). The invalidation is exact by
  construction: nothing changes those pages without moving their group's count.
- The CLUT: raclut's material keeps its CLUT pages' groups (`cg`) when its full check passes; while they hold, the
  stamp scan and the drawn reads are left out.
- The texture: dmawalk.c tells the recorder which material's answer it just gave (`kh1_pipes_nm_mat`: raclut's table
  index and the learning's count, cleared at the next DIRECT and at the op's end); the lookups of that material's TEX0
  take its kept stamp and target (pipes.c `nmapmat.h`, `nm_stamp`) with no scan. The first use, and a use after its
  pages moved, scans and keeps the answer.

Everything after the stamp (the texture cache's get with its marks, the palette, the ops put) is as before, so the
recorder's ops and both caches' state are the same. Config `nmat=` (0 every lookup and CLUT check scans the pages as
before, 1 the default, 2 the check mode: every kept answer used is also scanned and compared), host `KH1_HOST_NMAT`.
The Vita prints a line a window:

    kh1-vita: nmat=1: map lookups given their material's page answer N, answers kept N, scanned again (pages moved) N,
    another TEX0 N, not keepable N; CLUT pages checked by their groups N, in full N; check mode: N + N compared, N + N differ

**Host (the island, `tests/host/pads/di_jump.txt`, 7,000 frames, `KH1_HOST_GSQ_CHECK=50`).** `nmat=1` and `nmat=2`:
the 140 `gsq digest` lines identical to `nmat=0`'s. Of 49,724 map lookups, 45,221 took the material's answer, 4,503
scanned (75 first uses, 4,440 after the pages' groups moved: uploads into the same 64 KiB); of 49,724 CLUT checks
49,661 by the groups, 63 in full. Check mode: 45,221 + 49,661 compared, 0 differ. `w_nmap`'s parts (1 op in 8 timed,
x8; the host is emulated amd64, three runs side by side, so a guide only): the map's DIRECT words 1,016 -> 566 ms,
the payloads' lookups 681 -> 539 ms, the payloads 4,420 -> 3,891 ms. `tests/port_selftest.sh`: PASS.

**What is left of the GS model in `w_nmap` (not done here).** Per group, the two register writes (`TEX0_2`,
`CLAMP_2`, with the load held) and per payload `kh1_gs_native_sum` (the draw record's `gs_find`, which keys on those
registers, and GS memory's draw marks): the registers are in the digest and the draw records are found by them, so
taking them out needs the registers owed to the op's end and the draw record kept by material and frame. The texture
cache's get (its hinted stamp hit, ~0.75 us on the Vita), the state op (statememo already keeps its derivation) and
the ops put remain the recorder's hand-over.

## The map's materials carry their GS model answers (`nmat=1`, natra-nmap2)

What natra-nmap left of the GS model in `w_nmap`: per group the two register writes (`TEX0_2`, `CLAMP_2`, each a
`kh1_gs_write` dispatch), and per payload `kh1_gs_native_sum`, whose `gs_find` builds the draw state's key (a
`KH1GsDraw`: PRIM, the context's registers, TEXA, FOGCOL), hashes it and probes the records, then scans the texture's
pages for a render target (`g_target`) when the record has none.

**natra-nmap2.** The material (raclut's `RacMat`, new field `dr`: `KH1GsNmRec`, gsnmap.h) also keeps its GS model
answers, and `w_nmap` hands its draws over with them (gsregs.c `gsregs_nmap.h`):

- The registers: `kh1_gs_nm_tex2` sets `TEX0_2` and `CLAMP_2` as `kh1_gs_write(0x07)` / `(0x09)` do (the same
  `set()`: register file, `kh1_gs_gen`, draw state, TEX0's GS memory side) with no address dispatch. The registers are
  still stored: the digest hashes them, `gs_find` keys on them and pipes reads them, so owing them to the op's end
  would change `kh1_gs_gen`'s and the draw record's meaning for no gain. A CLAMP stretch (`gs_sw`) and the check
  shadow take the GS way.
- The draw record: the material keeps the record its payload found (`idx`), the key and hash it was found by, the
  PRIM and TEX0 / CLAMP. While the records were not cleared (`nm_epoch`, moved by `kh1_gs_clear_draws` and the
  shadow's restore) and the key holds, the record is given with no search. After a clear (every frame) the record is
  found or made from the kept key and hash (the same probe and insert as `gs_find`, the scissor rule included) with no
  key built or hashed. The key holds while no key register changed (`nm_base`, moved in `set()` only when a value of a
  register other than PRIM and context 2's TEX0 / CLAMP changes, and at a reset), else when its fields equal the
  registers (`nm_key_same`: those the PRIM reads; another draw's registers come and go between a material's uses).
- The render-target scan: a record with no target keeps the TEX0 scanned and its pages' change counts (`tg`); while
  they are unchanged the scan is left out (no page of the texture became drawn).
- GS memory's change counts are now per page and move only on a real change (`kh1_gsmem_pgv[512]`, the
  `PW_SET` / `PW_AND` / `PW_OR` writes): natra-nmap's per-64 KiB counts also moved at a write of an unchanged value
  and at a neighbour page's write. An answer keeps up to 32 pages (`KH1_GS_PGV`).

Config `nmat=` as natra-nmap's (0 off, 1 default, 2 check mode: every record given is also looked up as `gs_find`
would, every left-out target scan made and compared); host `KH1_HOST_NMAT`. The Vita prints a second line a window:

    kh1-vita: nmat=1 (GS side): rescans with the same answer N; TEX0_2 / CLAMP_2 set with no dispatch N (N the GS way);
    draw records given by the material N, found or made from its key N, with a key built N; render-target scans left
    out N, made N; check mode: N compared, N differ

**Host (the island, as natra-nmap's).** `nmat=1` and `nmat=2`: the 140 `gsq digest` lines identical to `nmat=0`'s;
`tests/port_selftest.sh` PASS. Of 49,724 map draws: 49,724 register pairs set with no dispatch; draw records 13,001
given by the material, 34,195 from its kept key, 2,528 with a key built; render-target scans 45,221 left out, 4,503
made. Check mode: 94,945 compared, 0 differ. `w_nmap`'s DIRECT words 380 -> 232 ms (x8 sampled; emulated host,
three runs side by side, a guide only); the payloads within noise (1,349 -> 1,389 ms).

**"Scanned again (pages moved)".** With per-page, change-only counts the island's rescans stay 4,440 of 49,724, and
none of them found the same stamp and target (`rescans with the same answer 0`): the pages were really written (the
textures uploaded again into the same pages), so no exact invalidation keeps those answers. Deep Jungle's 900 of
2,100 a window is likely the same; the Vita line's first count says so on hardware (0: every move was a real upload).

## The map's P0 / P3 lists without their chains (`natch=1`, natra-chains)

Before this step (natmapcall=3) the game built P0's and P3's lists as VIF1 DMA chains: grideff.c's func_00107548 wrote,
for each cell inside the view, the cell's REF tag (the two words of its entry in the map file's cell table) into P0's
chain buffer, and func_00107c48 did the same for P3 (the entry's second REF: the cell's mesh B), each list ended by an
END tag. At the draw task (host/ovr/grideff.c grid_task) dmawalk.c kh1_dma_nmc_call took the chain and nmc_send walked
it tag by tag (each tag and its data checked against the game's memory, the ids read, up to the END) before natmap read
the cells.

`host/ovr/natch.c` overrides the two builders (host/ovr/overrides.tsv, no neon= bit). They make the game's own calls and
writes (the clip test func_00107ab8, the cells' states, the counts D_0029B2FC / D_0029B2F4 / D_0029B2F0, the key groups,
the z keys) but keep each listed P0 / P3 cell as a pointer to its entry in the map file's cell table: no REF is written
into P0's or P3's chain buffer, and no END tag. P0's z order (func_001072c0 per key group) is applied to the pointers
by a copy of func_00107120's comparisons and swaps, so the order is the same. P2's list (the clipped cells) is still a
chain: not this step's. At the draw task the list goes to dmawalk.c `kh1_dma_natch_call`: everything kh1_dma_nmc_call
does around the draw (the GS state flushed, ppp's barrier, renderer B's owed set-up paid, the channel's end and
handlers, so the draw list goes on), with nmc_send reading the list's rows (the head's three set-up tags, a row per cell
pointing at its table entry, the END template) in place of walking a chain. natmap reads each cell's REF in place in
the cell table, so its lookups, memo (natmapmemo), tests and hand-over are unchanged.

Where a chain is still needed (natmapcall < 3, a trace or switch nmc_send's gate refuses, the walker thread, map skips,
a set-up natmap refuses, a cell entry that is not a REF), natch writes the chain from the list at the task, exactly as
the game would have (each REF, then the END), and it goes the old way (counted as "written out as chains").

Config `natch=` (keys_natmap.c; 1 the default, 0 the game's C as before, 2 the check mode: the lists kept and the
chains written as before, each list compared word by word with its chain at the task, then the chain the old way),
host `KH1_HOST_NATCH`. The Vita prints a line a window (keys_natmap.c part 2, after the natgridmerge line):

    kh1-vita: natch=1: P0 lists N (cells), P3 lists N (cells) kept from the map's cell table; N drawn from it,
    N written out as chains (the old way); check mode N compared, N differ; ms: builders, P0 tasks, P3 tasks

"drawn from it" should equal the P0 + P3 lists with "written out" 0; "builders" is func_00107548 + func_00107c48 (the
clip tests are most of it), "P0 / P3 tasks" grid_task's whole time for those lists (natmap's draw included), measured
the same way with natch=0.

**Host (the island, `di_jump.txt`, 7,000 frames, `KH1_HOST_GSQ_CHECK=50`).** natch=0, 1 and 2: the same 140 `gsq
digest` lines. natch=1: 1,901 P0 lists (37,456 cells) and 1,901 P3 lists (69,359 cells) kept; 2,921 lists drawn from
the cell table (the 1,900 P0 and 1,021 P3 lists the draw list ran), 0 written out. natch=2: 2,921 compared, 0 differ.
Cost (two runs each, ms over the route; runs in parallel containers, noise ~10 %): P0 tasks 429 / 491 (natch=0) and
432 / 488 (natch=1), P3 tasks 534 / 596 and 533 / 563, builders 1,716 / 2,000 and 1,878 / 1,892. The chain's walk and
its tag writes were a small part of the 240 ms a window: the change is below the host's noise. The time stays in
natmap (the island's phases: P0 lookups and tests ~145, hand-over ~210; P3 state and key ~90, lookup ~63, bounds ~95,
hand-over ~88 over the route) and in the payloads' hand-over to the GS worker. `tests/port_selftest.sh`: PASS.

What of P0 / P3 still goes through the PS2 model after natch: the set-up's three tags are read from the chain's head
(written once by the game; kh1_natmap_setup checks their VIF codes and copies VU qwords 0-47 for kh1_vu1_grid_game, from
which kh1_vu1_map_ready / map23_ready read the colour scale and F), the two PATH1 marks a chain put on the GS worker,
STCYCL and VIF1's end (kh1_vif1_code / kh1_vif1_end), the PATH2 publish, and the payloads through vu1.c's pool to
w_nmap (the GS worker's session). Next exact steps on the game thread, in natmap.c: (1) cells looked up by their index
in the cell table (a slot per index, set at the room's layout) in place of hashing their data address; (2) P3's state
and key read once per list, not per cell (kh1_vu1_map23_ready, ~90 ms of the route), with a check mode; (3) the set-up
read from the game's tables (D_0048BFD8 ...) in place of the head's REF data.

## Renderer A's small sends at their send (`rasmall=1`, natra-small)

**What was left (0.0.260 / 0.0.262, Deep Jungle 5:5, `other VIF1 by shape`, ms a window):** program alone 5-14 ms /
~150 sends (VU1 0), set-up only 6-15 / ~150 (VU1 3-7), END block 7-13 / ~150 (VU1 0). The three shapes
(dmawalk.c `ov_shape` 1-3) and what each still did:

| shape | sender | before natra-small | after |
|---|---|---|---|
| program alone: REF to a program's words, END | the grid programs' uploads (P0, P3) before the map chains | the DMA walk: tag loop, `vif_block` / `vif_word` over its codes, the GS worker's send start (`w_send`) and flush | recognised once by its address (`rs_memo`), its codes (NOPs, FLUSHes, MPGs) handed to VIF1 as learned, the MPGs' words in one call each; no walk, nothing put on the GS queue |
| set-up only: REF P1's MPG, REF 9, REF 42, REF header, END | the shadows' receivers (`func_001274c8`) | `ra_send` (raset=4): tags 1-3 through VIF1's code calls and two VU1 starts (`start_run`: program search over micro memory after the MPG changed it, the run dispatch, then P1's set-up as C) | the same send (marks, raset's state for natp1call) with tags 1-3 written by `vu1.c kh1_vu1_rs_p1`: the 48 qwords and the GIF tag copied, the register codes set, P1's two set-up entries (`nat_setup_c(1, 0)`, `(1, 4)`) called directly with each start's TOPS swap; the program known from tag 0's MPGs by a memo |
| END block: one END tag with P1's batches | the shadows' batches (`func_00127500`) | already native (natp1call: words read in place, `kh1_vu1_p1_block`) | unchanged |

natfar's set-up and far-mesh chains (`ov_shape` 0, P4 / P2) are left to ra_send / natfar.

**What is kept, and why.** Micro memory stays written at the program's send: the map chains' own set-ups (natmap, C2)
and every walked fallback start a VU1 run that finds its program there (`tr_find`). The VU registers and memory a P1
set-up leaves are written in full (not dropped): raset's drop rule diverged in 78 of 140 digests (dma-vif-native.md,
step 4 third), so the state is written, only without the walk and the starts. The program search after a P1 upload is
replaced by a memo (`rs_known`): tag 0's MPG pieces (contiguous from micro word 0) keyed by the first piece's address and
the pieces' hashes (natone's `mpg_hash`), the answer worked out once from the table of programs against micro memory;
it is not used when a longer program starts with the same words (what is after them in micro memory would decide).
`kh1_vu1_rs_p1` refuses (and ra_write takes the send as before) whenever start_run would do more than the C set-up:
the interpreter or translation checks (`vu1tr`, `vu1nat=2`, verbose, dumps), gumskip=2, gumparts, nd_rest on P1, a
held unpack, STMOD set, another code shape. The walk's other work around a program alone is kept: the HUD shift's op
(`hud_send`), raset's pay of a live or owed set-up, the after-send hook. Its `w_send` + flush are left out: they put no
GS state (w_send clears the per-send logs, which the next send's start clears again) — the island digests below are
the check.

**Files.** `host/null/rasmall.h` (included in dmawalk.c before `dma_walk`; one hook line in dma_walk's raset /
natp1call block), `host/port/vu1_rasmall.h` (included at the end of vu1.c), the key and the log line in
`host/vita/keys/keys_dma.c`.

**Keys.** Config `rasmall=` (host `KH1_HOST_RASMALL`): 1 the default; 0 off (the walk / ra_send as before); 2 the
check mode: each send taken is also made today's way from the same VIF1 / VU1 state (the program alone through
`vif_block`, the set-up through `ra_write`) and the two states compared with `kh1_vif1_differs` (VU memory, VF / VI /
ACC, ROW / COL, held unpacks, micro memory, VIF1 / VU1 registers incl. TOPS, DBF, TPC, micro_gen, tr_gen); today's
result is kept.

**Vita log line** (every 2 s, after `path2 pixels`):

    kh1-vita: rasmall=1: programs alone taken N (shapes learned N, changed N); P1 set-ups taken N (written directly N,
    by ra_write N); check: N compared, N differ (first: none)

`other VIF1 by shape` keeps measuring the three shapes: program alone and set-up only should fall, set-up only's VU1
column to 0.

**Host checks** (island route `di_jump.txt`, 7,000 frames, `VITALIKE=1 NATIVE=1 VU1=1 VU1TR=1 NATP0NEAR=0 NATOBJ=2
NATVB13=2 TRACE=2 GSQ=1 GSQ_CHECK=50 CLOCK=1`, one binary, `KH1_HOST_RASMALL` per run):

| | rasmall=0 | rasmall=1 | rasmall=2 (check) |
|---|---|---|---|
| programs alone taken | 0 | 2,921 (4 shapes learned, 0 changed) | 2,921 |
| P1 set-ups taken / written directly | 0 | 4,616 / 4,616 (MPG memo: 1 learned, 0 undecided) | 4,616 / 4,616 |
| check | | | 7,537 compared, **0 differ** |
| `gsq digest` lines | 140 | **140, identical** | **140, identical** |

(4,617 set-up chains: the first one of the route is walked once to learn its program, as ra_send does.)

**Host cost** (`other VIF1 by shape`, the whole 7,000-frame route, every send timed: `KH1_HOST_CLOCKSMP=0`; two
off / on pairs run one after the other, ms for the route; the sampled runs, 1 send in 8, were too noisy with other
sessions' containers on the machine):

| shape (sends) | rasmall=0 | rasmall=1 | change |
|---|---|---|---|
| program alone (2,921) | 63.5 / 65.8 | 34.2 / 31.5 | **-50 %** (22 -> 11 us a send) |
| set-up only (4,617) | 211.7 / 204.3, of it VU1 91.3 / 88.4 | 196.7 / 192.7, VU1 **0** | -6 % (~3 us a send) |
| END block (4,618) | 155.8 / 155.7 | 164.6 / 169.6 | none (unchanged path; noise) |

The set-up's VU1 column was mostly its own clock: with every send timed, each start read the clock twice; what the
direct write saves on the run itself is ~3 us a set-up. What is left in a set-up send (~42 us on the host) is the send's
own work: ra_shape and natmap's copy of the 48 qwords, the P1 MPG compared and copied into micro memory (P0 / P3 / P4 /
P1 alternate there every frame), raset's matrix fold for natp1call, the PATH1 marks and the GS worker's send start.
`tests/port_selftest.sh`: **PASS** (dmawalk_test links the VU stub, which has no `kh1_vu1_rs_p1`: rasmall.h takes it
weak and falls back to ra_write). The Vita
files (dmawalk.c, vu1.c, keys_dma.c) compile with arm-vita-eabi-gcc `-Wall` with no warning from the new code.

**Not done / left.** The END blocks were already native and keep their cost (the draw itself: P1's payload built and
handed over). The MPG upload into micro memory stays (a model of micro memory as a program id would need every reader
of micro memory, the fallbacks included, to go through it: step 5, which the walk / VU model's role as fallback rules
out for now). No mutant was run for the check mode; it uses raset=5's comparison (`kh1_vif1_differs`), which #346's
vi13 mutant proved sees a change in the C set-up's registers.

## The map's no-discard draws first (`atorder=1`, natra-11)

0.0.263 (Deep Jungle 5:5): atfree takes 830,430 of 1,359,045 map draws (61%), 0 refused for the vertex range; the
slow view's frame-start wait fell from ~400 to ~112 ms, and the 5:4 cutscene (windows 319-333) stays at 20-23 fps with a
750-1,180 ms wait, GPU-bound on renderer A's geometry. The SGX hides hidden surfaces a tile at a time in the order of
submission; a draw that can discard is shaded before the depth it leaves is known, which ends the deferral for what
follows it in the tile (PowerVR's guidance: opaque first, alpha-tested after). atfree made ~60% of the map's draws
opaque, but they stay interleaved with the discarding ones in the game's order.

**What moves (cmdbuf.c atorder, after atf_gs_frame in kh1_cmd_frame).** In each pass, a stretch is a run of map draws
(skin 4, nmat) that test and write depth, with no blend, no stencil, no frame read, one write mask, discard none or
the alpha test's, and the transfers among them that only fill a texture or palette slot, bind one (a CLUT with no fill)
or touch GS memory alone. Each no-discard draw moves up past the discarding draws (and those transfers) before it,
to just ahead of the first discarding draw it passes; it stops at the stretch's start, at the no-discard draw before it
(their order is kept), or at a transfer into its own texture or palette slot (hoist's slot_clash: it sees what it
saw). A no-discard draw with a texture but no texture cache entry stays. Any other draw or transfer (a blended map
draw, a non-map draw, a target upload, a palette read back from a target) ends the stretch. The game interleaves a CLUT
command (mostly a bind) between nearly every two map draws, so stretches without the transfers held one draw each.

**Exactness.** Within a stretch every draw tests and writes depth and none blends, so a pixel ends up with the nearest
fragment that passed, whatever the order. Where two of them meet at the same depth the depth function picks by
order (GEQUAL the later, GREATER the first), so such a pixel can differ: the only inexact case. Blended layers never
move and nothing moves across them. The analysis passes (loads, stores, clears, drawstats) run before it, on the order
as recorded; the GS model does not see it.

**Keys.** Config `atorder=` (host `KH1_HOST_ATORDER`): 1 the default; 0 off; 2 check mode (nothing moves; the stretches
and the draws that would move counted). Vita log line (every window, after natra-10's):

    kh1-vita: natra-11: atorder=1: N stretches of map draws with no-discard draws moved up, N moved (N map draws in
    them, N with no discard); N stretches with both kinds and none moved, N map draws ending a stretch, N held back
    by a transfer into their slot

**Host.** Island route (7,000 frames): 9,479 draws moved in 1,020 stretches (25,071 map draws in them, 13,819 with no
discard); 20,154 map draws end a stretch (blended; 19,220 of the map's 51,121 draws write no depth); 19 held back by a
slot. Check mode counts the same. The 140 `gsq digest` lines are identical for atorder 0, 1 and 2. Deep Jungle on the
host (card mc-aw08, pad tz_nan/tz.txt, `KH1_HOST_GOTO=5,5,1`, 3,600 frames): 7,343 moved in 443 stretches (15,140 map
draws, 7,359 with no discard; 16,917 end a stretch). `tests/port_selftest.sh`: PASS. The Vita files (cmdbuf.c,
keys_gs.c, main.c) compile with arm-vita-eabi-gcc `-Wall -Wextra` with no warning from the new code.

**What is left of the GPU wait.** Not measured on the host: the gxm mock's deferred-GPU count (KH1_HOST_GXM_CALLS,
`kh1-gxm-tbdr`) counts a discarded fragment before its depth test, so it can only show a lower bound; that run follows
as a note. The Vita's numbers to read: the slow view's frame-start wait (~112 ms on 0.0.263) and the 5:4 cutscene's
750-1,180 ms, with `atorder=0` against `1` in the same place. What it can reach: the discarding draws' fragments behind
an opaque map draw no longer shaded (atfree's no-discard draws are ~60% of the map's), and the opaque draws' deferral
kept up to the first discarding draw of each stretch. The blended map draws (about 40% of the map's on the island)
and the draws that write no depth are untouched.

## The probe at the island's horizon and Agrabah's 8:19 (0.4.19, 2026-12-15)

`gpuprobe=1` + `gputime=1`, ~40 s still at each place (logs kept locally, logs/gp). 3D target GPU ms a 2 s window,
each class against class 0 (`tools/vita/gpuprobe_avg.py`, 7-8 windows a class). Noise: cuts that cannot save time
read up to +72 ms (map opaque at the horizon), so differences under ~70 ms are not signal.

| class cut | horizon 1:0 | 8:19 |
|---|---|---|
| nothing (3D GPU ms) | 704 | 534 |
| map alpha test | -91 | -69 |
| map blended | -180 | -51 |
| other native (characters, objects) | -118 | -107 |
| **GS path** (draws into the 3D target) | **-185** | **-253** |
| **native opaque with no discard** (class 7) | -39 (noise) | **-182** |
| map under a 1 x 1 scissor | -76 | -140 |

Read: at the horizon the discard costs little (class 7 within noise); its 3D time goes to the GS path (1,233 draws,
53 K indices: pixels, not geometry) and the map's blended layers (4,935 draws). At 8:19 the discard costs about a
third of the 3D target (-182 ms, ~3.5 ms a picture; the census: 4,904 other-native draws, 2.86 M indices, the
characters, against the map's 1,560) and the GS path about half (1,884 draws, 54 K indices). The GS path is the
largest class at both places.

## The GS path's draws, by group (host `KH1_HOST_GSFILL=F0,F1`, 2026-12-15)

`KH1_HOST_GSFILL=F0,F1` (needs `KH1_HOST_GSQ_CHECK=1`, which runs the recorder) groups the draws into the 3D target
that the probe's class 5 holds (every 3D-target draw not in natvb's cache) by texture, blend and state, from frame F0
to F1, at the end of each recorded frame (cmdbuf.c `gsfill`; `gsfill=F0,F1[,STEP]` on the Vita since #527). GS path
primitives got their screen bounding box here, the area inside the target since #527 ([DEBUG.md](DEBUG.md)); native
draws kept in the ring (matrices, skinned, joined indices) only their draws and vertices (not transformed yet).

**The beach (beach_still_vita.txt, 1:0, frames 4150-4400).** The GS path covers ~1.03 M pixels a recorded frame; one
group is 61% of it: ~85 triangles (~42 quads) a frame from texture 0x3600 (PSMT8, 256 x 256, an 8 x 8 sheet of puffs),
blue-grey (62-74, 102-109, 140), alpha 4-29 of 128, each ~100 x 150 pixels in the middle of the view, z 0 with the
depth test (GREATER: drawn only where nothing nearer is), no depth write: the horizon's haze / clouds, about 2.2
screens of overdraw a picture. Its state: alpha test GREATER 0 (a discard where the alpha is 0), blend (Cs - Cd) As + Cd
(ONE, ONE_MINUS_SRC_ALPHA on colour; alpha written as As, ONE / ZERO). A fragment of alpha 0 leaves the colour as it was,
so the discard changes only the target's alpha channel there (As 0 written instead of kept). The next groups: a
128 x 64 sprite of 114 K pixels (one primitive, 0x38a0) and smaller sheets (0x37c0, 0x3920, 0x3940).

**Agrabah 8:19 (frames 3500-3690).** The GS path proper is almost nothing in the 3D target (8 opaque untextured
primitives, 96 K pixels: clears). Class 5 there is native draws in the ring: ~15 draws / 7,800 vertices a recorded frame
of one blended, alpha-tested, depth-writing texture (0x3600, 128 x 128), plus the shadows drawn onto the scene from the
slot's copies (native, sampling a target) and the objects' opaque parts. Their screen area is not known on the host.

### hazecut: half the faint layers (2026-12-15, config `hazecut=`, host `KH1_HOST_HAZECUT`; 0 the default, a test)

At the frame's end (`cmdbuf.c hazecut`), a GS path command into the 3D target that blends with 1 - As (add, no
depth write, triangles) has its faint layers (a quad: two triangles in a row of one colour; else a triangle; every
vertex's alpha at most 32/128) thinned: every other one kept with its alpha doubled (two layers of a give 2a - a²,
one of 2a gives 2a; within a², under 5 %). Layers above that alpha are left as they are. The picture changes a
little. Host beach route (`beach_still_vita`, frames 4150-4400): the haze group 627 -> 438 Kpx a frame (-30 %), the
GS path into the 3D target 1027 -> 833 Kpx. Its quads reach 161/128 at their brightest, so only part is faint.

Console (0.4.20, the island's horizon 1:0 standing still; logs/hz/on and logs/hz/off, windows with recording over
800 ms): hazecut=1 27.76 fps (21 windows), hazecut=0 27.96 fps (28 windows); recording 886 / 888 ms, submit 1120 /
1101 ms, the GS worker waiting for the GPU thread 371 / 340 ms a 2 s window. No gain: the 30 % fewer haze pixels do
not show. Left off (0, the default).

## Reusing P3 order on a fixed view (A1, 0.4.33)

The game thread can skip the eight-corner projection, backward run search and stable counting sort
for an exact repeat of one uncut translucent grid list. This changes CPU work before the draw. It
does not reduce the number of draws. P0, opaque P2, far blocks and renderer B keep their existing paths.

| Vita config | Host environment | Behavior |
| --- | --- | --- |
| `rap3memo=0` | `KH1_HOST_RAP3MEMO=0` | Compute the P3 order on every flush. Keep `natp3sort=1` for the reference. |
| `rap3memo=1` | `KH1_HOST_RAP3MEMO=1` | Default. Reuse only an exact permutation match. |
| `rap3memo=2` | `KH1_HOST_RAP3MEMO=2` | Recompute, compare all indices and count deltas, invalidate on any difference and always submit the reference. |
| `rap3prof=1` | `KH1_HOST_RAP3PROF=1 KH1_HOST_CLOCK=1` | Time ordering and handoff. Off by default. |

`natp3sort=0` bypasses the sorter completely. `natp3sort=2` forces a fresh sort and the original
swapped-pair overlap audit, even on a hit. A comparison hit still counts in `hits` and `checked`.
Only a skipped sort contributes to `saved_batches`.

### Why the permutation can be reused

1. [vu1.c](../host/port/vu1.c) supplies the exact 16 floats of `grid_m` only for a ready P3 chain.
   [natmap.c](../host/port/natmap.c) remembers the first projection and waits for a second bit-identical
   projection before filling a list. A moving camera usually pays only the matrix check. Even one changed
   bit starts admission over. The plane-test generation is independent.
2. The complete list must match in length, stub number at each position, DIRECT group and all six
   bounding-box floats. The screen-space margin, positive-W threshold, unknown-bound barriers and
   64-run search stay in the reference sorter. Matching indices and groups imply the same group
   boundaries, final run and original tail material.
3. A room or arena reset invalidates the entry before stub IDs are recycled. Refusing a changed cell
   also clears it. A held C4 cut, a missing projection, a stale room or a list longer than 2,048 batches
   takes the reference path. The 8,192-batch hold limit is unchanged. The ARM cache occupies 73,820
   bytes in static storage, with a compile-time ceiling of 96 KiB. No per-frame allocation is required.
4. A hit restores the permutation into the shared scratch and accounts for the original sort statistics.
   The normal handoff reads today's DIRECTs, stubs, UV data, matrix, colour scale and sequence numbers.
   It still sends PATH1 marks, splits payloads at the VU limit, restores the original last DIRECT when
   necessary and leaves STCYCL as the last cell specified.

### Reading a capture

The `rap3memo` line reports window deltas on Vita and totals at host exit. Compare it with
`natp3sort` in the same run. `camera` includes cold starts. `size` includes the first fill after a
stable projection. `list` counts same-length mismatches and `prefix_sum / list` gives the mean first
differing index when nonzero. `cut` counts whole flushes rejected for C4. `skip` includes disabled
reuse and other ineligible flushes. `fills` counts newly stored permutations.

With profiling enabled, `order` includes validation, any fill, projection (`rect`), run construction
(`scan`) and stable scatter, and the layers when `rap3layer` is on (their own time ends the `rap3layer` line). `hand` includes `direct`, including tail restoration. All are microseconds.
Do not add a component to its parent. `first` and `later` separate the first P3 flush per picture from
further flushes. Low `later_hits` with frequent later flushes can expose thrashing of the single entry.

Run [the host route](vita-native-pipeline-action-plan.md#12-verification-and-release) with
`KH1_HOST_RAP3MEMO` set to 0, 2 and 1 in separate runs. Require consecutive digest frames, the same
submission hash, matching P3 batch/run/move/tail counts, positive comparisons with zero differences
and positive saved batches in mode 1. [The room test](../tests/host/natmap_room_test.c) also exercises
the real projection, payload writer, cut callback and tail restoration without disc data.

On Vita compare the same fixed horizon, slow pan, foliage and room re-entry. Collect one diagnostic
run in mode 2, then compare modes 0 and 1 with profiling disabled for frame pacing. Repeat with
profiling enabled to isolate order time. A moving camera should reject stale orders. Check translucent
edges and draw order during the pan. Use `rap3memo=0` to isolate a regression while retaining P3 sorting.

### Host evidence for the first implementation

The 7,000-frame `di_jump.txt` replay loaded `dh00_03.bin` (world 0, room 5, entrance 7). Modes
0, 1 and 2 matched on all 7,000 GS digests and on submission hash `6da470df`. Each saw 1,021 P3
flushes, 78,693 batches and 19,220 runs. Mode 2 checked all 755 matches with zero discrepancies.
Mode 1 skipped ordering for 57,380 batches (72.9%). The 265 cold or changed projections and one
initial fill account for the other 266 flushes. Total ordering time in these single profiled host
runs was 79,359 µs in mode 0, 42,156 µs in mode 1 and 100,003 µs in mode 2. Treat those timings
as diagnostic observations only. There were no C4 cuts or later P3 flushes in this
route. The synthetic test covers those paths. This run does not establish performance on Vita
or coverage of the world 1, room 0 horizon in the hardware captures.

### Console result of A1 (0.4.33)

Two 0.4.33 runs (DI 1:1 → 1:0, then Agrabah 8:5, 8:18 and 8:19; `rap3memo=1`, no `rap3prof`, no
`rap3memo=0` control) reused the order for 100,041 of 861,137 P3 batches (11.6%) and 87,682 of 782,694
(11.2%). Every flush with a moving camera counts in `camera`: the projection changes each picture, so reuse
happens only once the camera has come to rest. The host's 72.9% came from `di_jump.txt`, whose camera barely
moves. Where reuse was complete (DI 1:0, frames 3680, 3800 and 4154) the P3 task cost about 7.6 µs per batch,
against about 12.4 µs in the same view without reuse (frame 3445): about 4.8 µs saved per reused batch, or
about 1 ms per picture while standing still. Over the whole runs that is 0.2–0.5% of the game thread.

## A cheaper P3 sorter for every flush (rap3fast, 0.4.34)

A1 helps only a still camera. `rap3fast` makes the sorter itself cheaper, so every P3 flush gains, with the
same runs, order and counters as before.

| Vita config | Host environment | Behavior |
| --- | --- | --- |
| `rap3fast=0` | `KH1_HOST_RAP3FAST=0` | The float sorter (`p3_order_slow`), as in 0.4.33. |
| `rap3fast=1` | `KH1_HOST_RAP3FAST=1` | Default. Integer look-back (`p3_order_fast`). |
| `rap3fast=2` | `KH1_HOST_RAP3FAST=2` | Both sorters on every flush; counts `fast_checked` / `fast_bad` and sends the float sorter's order. |

After the 2-pixel margin, [natmap.c](../host/port/natmap.c) keeps each rectangle as ordered integers
(`p3_key`, with -0 equal to +0) in the storage of the float arrays, so there is no extra memory. The look-back
over up to 64 runs then compares integers. On the A9 each float compare must move the VFP flags to the core
(`vmrs`). A batch or run with no bound is kept as the whole plane, which overlaps everything. This gives the
reference's barrier without a separate test. `rap3fast` sits under `rap3memo`: a reuse hit skips both sorters.
The `rap3memo` line ends with `rap3fast=N fast_checked=N fast_bad=N`. `rap3prof=1` splits `order` into
`rect`, `scan` and `scatter` in every mode.

### Console measurement (0.4.34)

`rap3memo=0` (every flush sorts) and `rap3prof=1`, standing still in DI 1:0 with about 20,000 P3 batches per
2-second window. Medians over the still windows:

| Per P3 batch | `rap3fast=0` (20 windows) | 4-division rectangles only (29) | Both (74) |
| --- | ---: | ---: | ---: |
| `rect` (projection) | 2.857 µs | 2.789 µs | 2.798 µs |
| `scan` (look-back) | 0.305 µs | 0.255 µs | 0.248 µs |
| Whole order | 3.21 µs | 3.10 µs | 3.10 µs |
| Game thread per picture | 30.96 ms | 30.86 ms | 30.91 ms |

The second and third columns used the 0.4.34 test values `rap3fast=3` and `rap3fast=1`. The camera stopped at
slightly different points in the three runs, so compare per batch.

- The look-back on integers is 16–19% cheaper, a real but small saving: about 0.05 µs per batch, or 0.02 ms
  per picture.
- 0.4.34 also tried a rectangle with 4 divisions instead of 16, bit-identical through exact double cross
  products of the corners' x and w. It cost the same as `kh1_vu1_map23_rect` on the A9, because the double
  multiplies and compares used up what the 12 divisions saved. It was removed, along with its test value
  `rap3fast=3`.
- The whole order costs about 1.1 ms per picture (3.5% of the game thread), and the projection is 89% of it.
  The P3 task costs about 10.5 µs per batch: order 3.1, hand-over 2.65, and about 4.7 in reading and checking
  the cells before the sort (`natmap phases`: state and key, lookup and check, bounds). The next P3 target is
  that cell work, not the sort.

### Host evidence

[natmap_room_test.c](../tests/host/natmap_room_test.c) compares the two sorters (`rap3fast=2`) on 20,000 random
lists, including negative screen positions, moved batches, boxes without bounds and lists over 64 runs. It also
compares the `natp3sort=2` pair audit. The test passes on x86 (SSE) and on ARM under qemu-arm, which the
selftest's ARM section also runs. Mutants that break the order of negative keys or the 64-run window fail. The
7,000-frame `di_jump.txt` replay matched in all modes on the GS digests and on submission hash `6da470df`, the
A1 value.

## P3's order in layers (rap3layer, #548)

The sorters above make the same greedy runs, so in a view full of translucent batches of a few DIRECTs most of
the runs stay (299-302 for 529 batches at the entrance of Atlantica's 9:3). `rap3layer=1` (the default;
`KH1_HOST_RAP3LAYER`) makes a second order after theirs, from the same rectangles, and hands over the one with fewer
runs (149 there). [native-map-renderer.md](native-map-renderer.md) has the rule, why the picture is the same, the search
and the numbers ("P3 in layers").

It is extra work for the game thread at every flush with a moving camera, bought with fewer map ops, run ids and GPU
draws. In Atlantica's views the search takes 8-19 steps a batch, a step being one integer rectangle compared or one
run record looked at; it is not run when each DIRECT has a single run already, and a `rap3memo` hit skips it with the
rest. Under `rap3prof=1` its time is the last number of the `rap3layer` line. That time is part of `order` in the
`rap3memo` line, but not of `rect`, `scan` or `scatter`.

## The P2 / P3 list in one pass (natp3list, 0.4.35)

`dmawalk.c` `nmc_send` hands a chain's P2 or P3 cells to `kh1_natmap23_cell` one at a time. Before 0.4.35, each
call repeated the chain's checks: room and generation (`nm_stale`), the VU's readiness and colour scale
(`kh1_vu1_map23_ready`), and the scale key (`nm_sc_k`, or the `vf27` compare). Each call also read the clock
twice for `st->us`, plus about five more times on the 1 cell in 4 that the `natmap phases` line samples. On the
Vita a clock read is a system call of about 0.7 µs (`kh1-vita: clock: 699 ns a read`), so the clock alone cost
about 2.3 µs a cell. At the island's horizon, standing still, the P3 list has about 14,700 cells a window
(`natch=1: P3 lists 59 (14715 cells)` in the 0.4.34 log), which is about 34 ms a window, or 0.6 ms a picture,
spent reading the clock.

With `natp3list=1` (the default), `nmc_send` brackets the cells with `kh1_natmap23_list_begin` and `_end`:

- The chain's first cell makes the checks and keeps their answer (the colour scale, its key). The cells after
  it take that answer.
- A cell given back to the walk clears the kept answer, because walked words run VU programs and may change what
  the checks read. The next cell makes the checks again.
- The cells drawn natively in between change none of what the checks read. The room and the generation move on
  the game thread outside the draw, and the VU's state moves only through walked words.
- The clock is read once a list. `st->us` gets the list's whole time, walked cells included.
- The P2 / P3 phases of the `natmap phases` line are sampled only with `natmapph=1`. With the default they read 0.
- The `nm_sctest` and `keydiag` diagnostics still run on every cell: with either on, no answer is kept.

`natp3list=0` is the old path. `natp3list=2` makes the checks on every cell, compares each answer with the kept
one, and uses the cell's own answer. The window log adds one line:

```text
kh1-vita: natp3list=1: N P2 / P3 lists, M cells on their list's checks; check mode C compared, D differ
```

### Testing natp3list on the console

Stand still at the island's horizon (DI 1:0) for about a minute, once with each value, the rest of the config
the same:

```ini
natp3list=0
```

```ini
natp3list=1
```

Compare `P3 tasks` in the `natch=1` line per P3 cell, and the game thread per picture. One run with
`natp3list=2` should show `0 differ`.

### Console result of natp3list (0.4.35)

Standing still at the island's horizon (DI 1:0), with both runs at about 15,800 P3 cells a window in 57 to 59
lists:

| | `natp3list=0` (52 windows) | `natp3list=1` (47 windows) |
| --- | ---: | ---: |
| P3 task per P3 cell | 10.52 µs (median 10.42) | **7.25 µs** (median 7.17) |
| P3 task per picture | 2.81 ms | **2.02 ms** |
| Game thread per picture | 30.04 ms | **29.38 ms** |
| GS worker per window | 1,133 ms | 1,076 ms |

The P3 task costs 31% less per cell, about 0.8 ms per picture, more than the 0.6 ms estimated for the clock
reads alone. The camera stopped at slightly different points in the two runs (`-1665 -680 -2889` and
`-1768 -695 -2827`), so compare per cell. In the `natp3list=1` run, 741,334 cells used their list's checks.

## P0's chain without the cache misses (natp0fast, 0.4.36)

P0 already goes to natmap as one call a chain (`kh1_natmap_draw`). With the camera still, natmapmemo hands the
frame before's order on, so `natp3list`'s trick has nothing to cut here. At the island's horizon on 0.4.35, the
P0 task cost 112 ms a window for 56 chains and about 8,900 cells:

- Lookups and tests: 37 ms a window, about 0.66 ms a chain, on the memo path. The tag compare and the 7 in 8
  cells that skip their check are cheap. The rest is mostly `nm_hash`. One cell in eight is hashed each frame,
  and a P0 cell there is about 470 qwords (66 MiB of P0 cells a window). The hash reads one qword in eight, so
  each hashed cell touches about 60 lines that are not in the cache, one after another.
- Hand-over: 67 ms a window for about 2,460 payloads, about 27 µs each. vu1.c copies each stub (32 bytes, a
  line) from `sh_stub` in the order the grouping left, which is scattered. Each payload's run id is also worked
  out again (`nm_rid`: a hash of its stub indices, probes, and a compare with the kept list).

With `natp0fast=1` (the default) the results are the same, bit for bit:

- `nm_hash` asks for the lines 8 reads ahead (`__builtin_prefetch`, a `pld` on the A9), so the misses overlap.
  This covers P3 cells as well.
- P0's hand-over asks for each stub's line while it lists the payload's stubs, before vu1.c copies them.
- A P0 chain taken from natmapmemo keeps each payload's run id. The ids stay valid while the id table is the
  one that gave them (`rid_gen`, counted at each `rid_reset`), and while the payloads are split the same way
  (`max`).

`natp0fast=0` is the old path. `natp0fast=2` works the ids out as before and compares them with the kept ones.
The window log adds one line:

```text
kh1-vita: natp0fast=1: P0 payloads' run ids kept N, taken from the memo M; check mode C compared, D differ; cells' qwords hashed Q
```

### Testing natp0fast on the console

Stand still at the island's horizon (DI 1:0) for about a minute with `natp0fast=0`, then with `natp0fast=1`.
Compare `P0 tasks` in the `natch=1` line per P0 cell, `P3 tasks` per P3 cell, and the game thread per picture.

### Console result of natp0fast (0.4.36)

Standing still at the island's horizon (DI 1:0). The baseline is the 0.4.35 `natp3list=1` run, which had no
natp0fast:

| | 0.4.35 (47 windows) | 0.4.36, `natp0fast=1` (53 windows) |
| --- | ---: | ---: |
| P0 cells per window | 9,021 | 9,773 |
| P0 task per P0 cell | 12.41 µs (11.61–13.25) | **8.64 µs** (7.92–9.88) |
| Lookups and tests per P0 cell | 3.82 µs | **2.19 µs** |
| Hand-over per P0 payload | 28.0 µs | **21.3 µs** |
| P0 task per picture | 1.97 ms | **1.44 ms** |
| P3 task per P3 cell | 7.25 µs | 7.06 µs |
| Game thread per picture | 29.38 ms | **28.62 ms** |

The P0 task costs 30% less per cell, about 0.5 ms per picture, and the window ranges do not overlap. The second
run stood at a slightly heavier spot (8% more P0 cells and P3 cells), and still took less time. In it, 2,572
payloads a window took their run id from the memo.

## The payload hand-over, measured first (0.4.37)

The next target is the map payloads' hand-over: about 21 µs per P0 payload on 0.4.36 (`natmap phases`
hand-over, timed per chain), and about 2.6 µs per P3 batch. What each side reads of a payload today:

- The GS worker reads none of it. The game thread sums each payload up as it hands it over (`dmawalk.c`
  `nat_sum`), and with `natdirect` the worker does the GS model's bookkeeping from that summary alone.
- The recorder reads the header, the rows once a chain (natmapop's rows by reference), and the first stub's word 3.
  With `natjcrid` it finds the run's kept list by its id and reads none of the other stubs.

So a payload without its stubs, when the recorder already holds the run, would save the stubs' copy on the game
thread (and its pool lines), not work on the worker. Before that protocol change, 0.4.37 measures the parts
properly:

- **Sampling fixed.** The payloads' parts and `ph_direct` shared one sample counter, advanced once a group and
  once a payload. Each kind stayed on one parity, so a payload was timed 1 in 4 but counted ×8 (twice its time),
  and the DIRECTs were never timed (`DIRECTs ~0`). The payloads now have their own counter (`pay_smp`).
- **The written part split.** `natmap payloads' parts` now reads `stubs copied` (the stub loop, `kh1_natmap_ph[18]`)
  and `rows` (the header's id, the rows and the rows-by-reference compare), in place of `written`.
- **P3's stubs read ahead** (under `natp0fast`), as P0's: `m23_run_flush` asks for each stub's line while it lists
  the run, before vu1.c copies it.

### Console result of 0.4.37

Standing still at the island's horizon (DI 1:0), 33 windows, about 9,400 P0 cells and 16,600 P3 cells a window.
The payloads' parts of P0 and P3 together, per window, with the sampling fixed:

| Part | ms a window | Note |
| --- | ---: | --- |
| PATH1 marks | 9 | |
| Pool room | 13 | the TOPS swaps, `settle`, `kh1_pool_room` |
| Stubs copied | 26 | the stub loop |
| Rows | 19 | the run id, the rows built and compared with the last ones put |
| Handed over | 19 | `nd_give`: `nat_put`, natmapop's record, `nat_sum` |
| DIRECTs (P0 / P3) | 4 / 6 | now timed; 0 before the fix |

Each sampled payload reads the clock about five times (0.7 µs a read), and each part holds one read, so each part
is over by about 5 ms a window. The P0 task was 8.73 µs per cell (0.4.36: 8.64) and the P3 task 6.87 µs per
cell (0.4.36: 7.06): P3's stubs read ahead saved about 3% of the P3 task, inside the windows' spread. The game
thread was 28.57 ms per picture (0.4.36: 28.62).

The hand-over is not one big cost but several small ones. Leaving the stubs out of a payload the recorder knows
would save at most the stub loop, about 21 ms a window (0.35 ms a picture), plus part of `nat_sum`. Building and
comparing the rows only when they change would save about 14 ms a window.

## Rows once, payloads without their stubs (rowsonce, natshort, 0.4.38)

0.4.37's corrected parts put the P0 + P3 hand-over at ~26 ms a window copying stubs and ~19 ms building rows
(standing at DI 1:0, each part ~5 ms over from its clock reads).  Two changes, both exact, each with its switch.

**rowsonce** (`config rowsonce=`, host `KH1_HOST_ROWSONCE`; 1 the default, 0 off, 2 check).  Every map payload built
its 24 rows (matrix, chain rows, colour scale) and natmapop compared them with the last ones put, though they change
only when the chain's state does.  `vu1.c map_rows_put` remembers, for the last rows that went by reference: `rows_ver`
(moved by `kh1_vu1_grid_ready`, the only writer of `grid_m` / `grid_rows` / `grid_f`), `sc_ver` (moved by
`kh1_vu1_map_sc` when the scale or its switch changes), F, the form, the qword count and natmapop's rows generation
(`dmawalk.c nmo_rows_gen`, moved each time `nmo_rows` are replaced).  While all match, `nmo_rows_same` checks
`nmo_rows_cb`'s conditions and sets the payload's rows by reference with nothing built or compared.  Check mode builds
the rows anyway and compares them with the kept copy before offering them as before.

**natshort** (`config natshort=`, host `KH1_HOST_NATSHORT`; 1 the default, 0 off, 2 check).  A map form payload whose
run has an id (`natmap.c nm_rid`, natra-4) and whose rows go by reference is handed over as its 2-qword header only,
word 6 `KH1_NAT_SHORT`, word 5 the run id, word 7 the last sequence number (the numbers are still taken one per stub).
Its header keeps the record count and length, so the GPU thread's op accounting is as before.

- Summary: the GS worker reads only nat_sum's summary (`w_nmap` -> `nat_one`, direct path).  The first payload of a
  run goes with its stubs; `map_sum_keep` keeps nat_sum's summary by run id (`kh1_natmap_rid_sum_put`, `rid_by`,
  valid for the current `rid_gen`), and `nmo_short` puts that summary in place of nat_sum's for the short ones.  The
  summary depends only on the stubs' words 1-2 and the program, never on the sequence numbers.
- GPU thread (`pipes.c sr_fix`): when the op will be one whole segment and natjc finds the run by its id
  (`cmdbuf.c kh1_cmd_jc_rid_ok`, the same tests `kh1_cmd_native_jc` makes first), nothing reads the records.  If the
  joined draw falls back to the plain way, `kh1_cmd_jc_recs` rebuilds them.  Otherwise the records are rebuilt from
  natmap's room before the op (`kh1_natmap_rid_recs`: `sh_stub[rid_ids[...]]`, word 7 counted back from the last
  sequence number, skipping 0).
- Safety: ids, `rid_by` and stubs are only appended between two `gpu_reset`, and every `sh_reset` waits for the GPU to
  pass the last payload (`nm_behind`), so a payload's run is intact while the GPU thread reads it.
- Check mode: every payload carries its stubs and word 6 `KH1_NAT_SHORTCHK`.  The GPU thread rebuilds the records and
  compares them with the real ones, and a kept summary is compared with nat_sum's.

Window lines: `rowsonce=... rows by reference unbuilt, built; check mode compared, differ` and `natshort=... payloads
without their stubs, with an id but with them, summaries kept; check mode ...; GPU thread: by the id, rebuilt, records
compared, differ, not rebuilt`.

Host, DI 7000 frames: rowsonce/natshort 0/0, 1/1 and 2/2 all hash `6da470df` (no frame differs).  1/1: 46,878 of
50,733 payloads' rows unbuilt, 49,534 payloads without their stubs (265 with them: each run's first), all 49,534 drawn
by the run's id.  2/2: 46,878 rows compared, 49,534 summaries compared, 50,733 rebuilt record sets compared, 0 differ.
With natjc=0 (so every short payload's records are rebuilt on the GPU thread): 0/0 and 1/1 both hash `65663c92`,
49,534 rebuilt.

### Console result of 0.4.38

Standing still at the DI 1:0 horizon (22 windows, eye -1754 -653 -2903; 0.4.37 baseline 33 windows at -1813 -667 -2867,
~5% more cells).  Every short payload was drawn by its run's id (none rebuilt, none dropped).

| | 0.4.37 | 0.4.38 |
|---|---:|---:|
| P0 task | 8.73 us/cell | 6.70 us/cell |
| P0 hand-over | 20.9 us/payload | 13.4 us/payload |
| P3 task | 6.87 us/cell | 6.57 us/cell |
| parts (P0+P3, ms/window): stubs / rows / handed | 26 / 19 / 19 | 8 / 18 / 11 |
| game thread | 28.57 ms/picture | 28.29 ms/picture |

(0.4.38's rows part is measured from the header to after `map_rows_put` and `map_short`, the old one after the stubs,
so the two are not the same span.)  Pictures a window 59 -> 55 at the other spot; the log thread was busy (67 vs 6 ms
a window) with a HUD icon diagnostic repeating (~30 lines a window, host/ovr/hudicons.c, fixed after 0.4.38).

### Console result of 0.4.39 (the HUD log fix)

The log thread is back to ~7 ms a window (4 swapicons lines in the whole log).  Compared window by window with the
same P3 order reuse (rap3memo hits >= 90%, still camera), since 0.4.38's run was almost all hits and 0.4.39's mixed:

| | 0.4.37 (31 windows) | 0.4.38 (30) | 0.4.39 (15) |
|---|---:|---:|---:|
| P0 task | 8.71 us/cell | 6.58 | 6.50 |
| P3 task | 6.65 us/cell | 6.11 | 6.15 |
| game thread | 28.52 ms/picture | 27.96 | 27.98 |
| pictures a window / interval p50 | 59.1 / 33.8 ms | 56.3 / 35.6 | 58.3 / 34.1 |
| log thread | 6 ms | 65 | 7 |

Without the reuse (camera moving a little, hits <= 10%) P3 costs ~12.5 us/cell in all three builds.

## The other VIF1 sends, measured first (ovparts, 0.4.40)

The "still through the DMA entry" item (88 ms a window at DI 1:0: far mesh 46 ms in 590 sends, set-up only 8 in 295,
END block 7 in 295, program alone 5 in 118, GIF 22) is not a tag walk any more: these sends are taken at the send
(`dmawalk.c ra_send`, `rasmall.h rs_send`, `p1_send`), and the far mesh's time includes natfar drawing the block
(`kh1_natfar_block`: ~3,650 batches in 590 payloads, ~2,950 DIRECTs and their IMAGE pieces a window).  Taking them at
the game's call instead would only save the entry and the recognising, so 0.4.40 measures those first.

`kh1_dma_ovp[shape][part]` (us x 8, the walk's 1-in-8 timed sends): [0] the entry before the walk's clock (`b_kind`,
`grid_of`); [1] recognising (`bo_other`, shape tests that did not take the send); [2] `ra_shape`'s tags, MPG and
set-up read (`kh1_natmap_setup`); [3] the send's state and hand-on (raset's set-up, marks and op, a whole rasmall /
natp1call take, VIF1's end, `gs_send_done`); [4] `kh1_natfar_block`; [5] after the walk.  Window line `other VIF1
sends' parts`; host `ovparts` lines at exit.

## The GS worker's map lookups, measured first (palparts, 0.4.40)

The game waits for the GS worker ~100-180 ms a 2 s window at DI 1:0 (0.4.34-0.4.39, 4-7 waits), the worker busy
~1,300 ms.  `w_nmap` is ~180 ms of it: the map's DIRECT words ~40 ms and its payloads ~140 ms, of which ~80 ms are the
texture lookups (`prim_state` -> `tex_lookup`, one per map material, ~12 us each).  The existing parts line puts ~0 ms
in the pages' stamp and the cache's get, so the time is after the texture's answer: the palette and the ops.
`pipes.c kh1_pipes_pal_part[path][lookups, us]` splits that palette part by how it was answered: the map DIRECT's
known answer (raclut's `ra_on`), a srcop kid's palette, clutpeek, the CLUT buffer read with the bound slot the same,
read with a palette got and put (`pal_get`), or no palette.  Window line `texture lookups' palette part`.

### Console result of 0.4.40 (ovparts, palparts)

Standing still at DI 1:0, 40 windows with rap3memo hits >= 90% (logs/0.4.40/kh1.log): 58.6 pictures/window, game
27.80 ms/picture.  The other VIF1 sends: 69 ms/window (far mesh 45, set-up only 11, END 8, program alone 5); entry +
recognising + after ~11.5 ms/window (~0.2 ms/picture), natfar's draw 27 ms, the state and hand-on ~26 ms: taking them
at the game's call would save at most ~0.2 ms/picture, so it is not done.  GS worker: 1,294 ms busy, 236 of it its
frame op waiting for the GPU thread; the game waited 108 ms (5.5 waits).  Texture lookups 11,307/window, 167 ms: the
pages' stamp 23, the cache's get 65, the palette part ~24, the rest (the ops) ~55.  Map pages' lookups 7,670, 78 ms
(~10 us each); their palette is the map DIRECT's known answer (0.9 us).  The costly palette path is the read with a
palette got (1,387 lookups, 10.8 us each, 15 ms; not the map's).  In a fight (kh1.log.1) the worker's frame op waits
~190 ms/window for the GPU thread and the worst windows (game waiting 750-880 ms) are GPU-bound, not w_nmap.

### The map materials' lookups split (nmlparts, lkraw; 0.4.41)

Before keeping a map material's whole lookup answer (the plan after 0.4.40), its lookups were split.  Host DI 1:0,
7000 frames: 49,724 map lookups, 45,379 answered by the texture cache's hinted stamp hit (the get's first test: the
material's slot is already the hint), 3,933 version hits, 154 other stamp hits, 258 decodes.  The get's time is the
decodes' (775 of 869 ms on the host); the hinted hits cost about as much as the pages' stamp, the slot's scan, the
flush and the texture op each.  So a kept answer per material would leave out only the hinted get and the slot scan:
the hinted get already is that memo.  It is not built.

The Vita's 0.4.40 figure (78 ms/window, ~10 us a map lookup) is from the sampled timing, which reads the clock ~9
times inside a timed lookup (~0.7 us each), so it overstates them.  lkraw times 1 in 8 of the untimed lookups whole
with two clock reads (`pipes.c kh1_pipes_lk_raw`, window line `lookups timed whole`), map materials' and the others'
apart; nmlparts (`kh1_pipes_nml_n / _us / _gus`, window line `map lookups' parts`) gives the answer counts and the
parts on the Vita.

Console (0.4.41, logs/0.4.41/kh1.log, 54 still windows at DI 1:0): map lookups ~7,660/window, 6.0 us each timed
whole (lkraw), ~46 ms/window real (the sampled parts say ~120: ~2.5x over).  By answer: hinted stamp hit 7,212,
another stamp hit 169, version 237, hashed 42, no decode.  Scaled to the whole time, the get is ~20 ms/window, the
stamp ~8, the slot's scan ~3, the flush ~3, the texture op ~5, the palette ~9.  The other lookups (objects, effects,
HUD): ~400 x 8 = ~3,200/window at 19-24 us each, ~70 ms/window: four times a map lookup's cost.  The game waited
37-84 ms/window for the worker (1.8 waits), the worker's frame op 73-154 ms for the GPU thread.

### The other lookups by op (lkop2, 0.4.42)

lkraw's sample of the lookups that are not a map material's is split three ways (`pipes.c kh1_pipes_lk_ops / _ans /
_pal`): by the GS queue op that made them (`gsqueue.c kh1_gsq_cur_fn`, set before each op runs; addresses as the gs
worker ops line, out/vita/kh1.elf), with the ones that got and put a palette apart; by what answered the texture (the
last one's texture, the hinted stamp hit, another stamp hit, a version hit, another hashed hit, a decode, none); and by
the palette's way.  Window lines `other lookups by op` and `other lookups by answer` (x8, the sample being 1 in 8).

Console (0.4.42, logs/0.4.42/kh1.log, 53 still windows at DI 1:0; addresses from build/symbols/0.4.42/kh1.elf, the
log's minus 0x4b000): the other lookups ~3,300/window, 19.4 us each whole, ~61 ms/window: w_grec 1,823 (30.8 ms; 1,350
of them read the CLUT and got a palette, 22.8 ms), w_ppp_ref 268 (16.4 ms, 61 us each: srcop / srctex), w_native_dir
1,091 (13.8 ms), w_rbpart 111 (0.6 ms).  By answer: the last texture 3.6 us, hinted 13.4, version 29.8, hashed 20.7,
none (targets, srctex, refusals) 31.1.  The game waited 67 ms/window for the worker; the worker's frame op 171 ms for
the GPU thread.  With the map's ~46 ms, the worker's lookups are ~107 ms/window in all: each remaining cut is worth
~0.1-0.3 ms/picture of the worker and less of the game.  (rbfold in the same build: the natobj matrices' fold 142 ->
94 ms/window, natobj ops recorded 434 -> 380 ms.)

## The cells outside the view by blocks (ncblock, 0.4.43)

The natch builders cost ~122 ms a 2 s window on the Vita at DI 1:0 (~2.07 ms/picture, 0.4.42).  Split (ncparts,
host DI 7000 frames): P0's builder is all of it (its cell loop 1,106 of 1,121 ms; the sorts, the set-up and P3's
builder ~1% together).  Per picture it loops ~449 cells, ~409 in the visible set, and the clip test
(func_00107ab8) answers 2, outside, for ~357 of them (87%), inside for ~52, beyond +z for none.

`host/ovr/natch.c` ncblock (config `ncblock=`, host `KH1_HOST_NCBLOCK`; 1 the default): the cells are put in a tree
of boxes, made once a grid file (`func_00106ed0`, now in the override table, moves the file's count): each node the
box around its cells' corners, split at the median of their centres on the widest axis down to leaves of 4 cells (by
place, not by index: blocks of 16 by index culled 3% of the blocks, leaves of 16 by place 21%).  Each picture the
tree is tested from its root; a node outside marks its cells.  A node whose box's 8 corners are all beyond one of the planes the test's 2
counts (x > |w|, x < -|w|, y > |w|, y < -|w|, z < -|w|), by a margin of 1e-5 x the terms' bound, has all its cells
outside: the region beyond such a plane is convex and the cells' corners lie in the box, and the margin is ~20 times
the rounding the test's products can make.  Its cells get state 0 (the game's loop's outcome for a cell outside) with
no call.  0 every cell tested; 2 the check mode (the blocks decided, every cell tested as well, a culled block's cell
that is not 2 counted).  Window line `ncblock=`, with `natch builders' parts`.

Host DI 7000 frames, ncblock 0 / 1 / 2: hash aece6c76 in all three; the check mode compared 242,922 cells of nodes
outside, all of them 2.  The tree leaves 277,230 of the 679,684 clip tests that answer 2 untested (41%), with ~240 node
tests a picture.  The host's time (x86 emulated) does not move with it, so the Vita decides: window line
`ncblock's parts` gives the tree's ms and the clip test's own cost (1 cell in 16 timed alone, two clock reads).

### Console result of ncblock (0.4.43)

Standing still at the DI horizon (windows 45-96 of logs/0.4.43/kh1.log against logs/0.4.42/kh1.log): the builders went
from ~122 to ~142 ms/window.  At the horizon only ~26% of the clip tests answer outside (8,400 of 31,920 a window; the
host's replay had 87%), so the tree culls 1,380 of 24,900 nodes; a node test costs ~1.8 us (scalar, 44 ms/window) and a
clip test ~2.3-3.0 us (NEON, timed alone with two clock reads), so the 12,120 clips skipped save less than the tree
costs.  Even a perfect cull would save ~19 ms/window (~0.3 ms/picture) here.  ncblock is kept but off by default
(`ncblock=0`); `ncblock=1` / `2` still work.  The game thread's time went 1,650 -> 1,700 ms/window with it on.

## 0.4.44: P0's cell loop read ahead (ncpld) and the palette cache's search by kept hashes (palidx)

**Grid P2 (the clipped cells).**  The action plan's next Render A step was P2's list made natively.  The window line
`natch builders' parts` counts the cells the clip test sends to P2 (`beyond +z`): 0 in every window of the 0.4.43
runs (99 and 128 windows: the DI horizon, the walk and a battle).  P2 is left as it is until a route that has its
cells (the plan names Agrabah 8:18) shows its cost.

**ncpld (`host/ovr/natch.c`, config `ncpld=`, host `KH1_HOST_NCPLD`; 1 the default).**  P0's cell loop is ~120 ms a
window on the Vita at the DI horizon; ncblock (0.4.43) showed the clip test alone costs ~2.3-3.0 us a cell, far more
than its ~100 NEON instructions: each cell's 128 bytes of corners (4 cache lines, ~94 KiB of cells a picture) come
from memory.  ncpld asks for the cell 3 ahead (its corners, its 16-byte entry, its table words) while it tests this
one, and tests the visible set (`func_00107520`: the cell's key word AND `D_002BCC98`) in place.  A prefetch reads
only, so nothing it answers changes.  2 the check mode: the visible set both ways.  Host DI 7000 frames, ncpld 0 / 1 /
2: hash aece6c76 in all three; 854,013 cells compared, 0 differ.  The Vita's `ncblock's parts` line keeps timing the
clip test alone (1 cell in 16): its ns each against 0.4.43's ~3,000 is ncpld's effect; `natch builders' parts`'s cell
loop gives the whole.

**palidx (`host/port/palcache.c`, config `palidx=`, host `KH1_HOST_PALIDX`; 1 the default).**  The GS worker's
lookups that read the CLUT buffer and get a palette (`texture lookups' palette part`: "read, palette got", ~1,600 a
window, ~20 ms) nearly all have no kept conversion id (`cluthash` line: 1,560 of 1,619 a window; the host the same,
28,063 of 28,176), so each one goes through `kh1_palcache_get`.  Its search walked the 256 slots in order reading each
slot's hash, and a slot is ~1 KiB (its 256 entries), so each step was a cache miss.  The cache now keeps each slot's
hash and n beside the slots (`kh` / `kn`, 1.5 KiB in a row), set by the fill (the one place they change); a get looks
for its hit there first, and a miss takes the slots' scan as before (it also picks the least recently used slot).  The
first slot with the hash and the same entries is the one the old scan answered.  2 the check mode: both searches,
compared.  Host DI 7000 frames, palidx 0 / 1 / 2: hash aece6c76 in all three, 2,839 searches compared, 0 differ;
`palcache_test` passes in the three modes.  On the host most gets (~90%) are answered by the recent four slots before
the search, so palidx may move little: the window line `palidx=` counts the gets by answer (recent four, searched,
filled) and times the "read, palette got" lookups in parts (the CLUT buffer read, the bound slot's check, the palette
cache, the op put), to show where their ~12 us each go on the Vita.

### Console result of 0.4.44 (ncpld, palidx)

DI horizon standing still (windows with ≥55 P0 lists, medians; logs/0.4.44/kh1.log against logs/0.4.43-snd12 and
0.4.42): natch builders 122 (0.4.42) / 140 (0.4.43, ncblock on) -> **78 ms a window**; P0's cell loop 136 -> 74 ms; the
clip test timed alone ~3,100 -> ~2,200 ns.  ncpld saves ~44 ms a window against 0.4.42 (~0.7 ms a picture) on the game
thread.  palidx: of ~1,535 palette cache gets a window, ~1,234 are answered by the recent four and ~300 by the kept
hashes, none filled; the "read, palette got" lookups' parts (sampled, ms a window): CLUT read 12, bound check 1,
palette cache 4, op put 3.  The CLUT buffer read (pal_of: the conversion of the CLUT's entries with no kept
conversion id) is the next target.
