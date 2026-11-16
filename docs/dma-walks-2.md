# The DMA walks in Traverse Town's busier view: the opaque map chain from a kept list (`natgridmemo`)

2026-11-15, branch `feat/dma-walks-2`, VPK 0.7.20 (0.7.21 once main was merged in, with #98's `framewait=0`). Follows PR #62 (`clocksmp`, `hudmemo`) and the plan's DMA
sections.

**State: on by default, checked on the host, in Vita3K and on the Vita** (0.7.21, one run a setting: grid P0 233 ->
140 ms a window in the busier view, 145 -> 81 in the First District; check mode 1,514 chains compared, 0 differed).
The second pair of Traverse Town runs and the Destiny Islands pair were left out to keep the console time short.

## What the walks do per picture in the busier view

From the two default runs of 0.6.76 on the Vita (`build/hw/pr93-tt-on1`, `-on2`; `tt_vita.txt`, frames 6,560-6,950,
18.1-18.2 pictures/s, 36 pictures a 2 s window). Existing log lines only (`split:`, `walk by kind`, `walk senders`,
`grid chains`, natgrid's lines); no new timers. ms of a 2 s window, the two runs:

| part of the walks | ms | what it handles a window |
| --- | --- | --- |
| all | 889 / 864 | |
| map, translucent layer (grid P3) | 232 / 229 | 37 chains, 6,900 cells, 10,000 batches; ~57 ms of it VU1 for the ~480 cells a z plane cuts |
| map, opaque (grid P0) | 224 / 222 | 37 chains, 4,500 cells, 45,000 batches, 19,500 texture packets |
| renderer B's meshes | 205 / 196 | 2,330 chains, ~145 ms of it natone's hand-over |
| other VIF1 (renderer A's objects, shadows) | 85 / 84 | ~590 sends |
| GIF | 73 / 68 | ~3,750 sends |
| renderer B's headers and programs | ~67 | 2,330 each |

The map is half of the walks. natgrid's own split of its replay (both chains together): checks ~130 ms, hand-offs
~68, flushes and runs ~104.

What is repeated unchanged from the picture before: natgrid's plan line shows the opaque chain's batches coming in
the same order as the flush before in 146 of 275 chains in this stretch (53 %; the camera turns here), 95 % in the
First District walk (frames 4,500-5,500: 479 of 497), about 80 % in the save's room, and every chain on Destiny Islands
from frame 5,500. On those pictures the replay found each of the ~120 cells in its table, walked its items, checked
its texture packets, held ~1,230 batches and ~540 texture packets, grouped them by texture state, compared the plan
entry by entry and copied the batches out in the plan's order: to hand on exactly the DIRECTs and entries of the
picture before, in the same order.

## The change: `natgridmemo`

`natgridmemo=1` (default; config.txt `natgridmemo=`, host `KH1_HOST_NATGRIDMEMO`; `0` = the path before; `2` = check
mode). Code: `host/port/natgrid.c` (`kh1_natgrid_memo_chain`, `cm_cell`, `cm_store`), one call in
`host/null/dmawalk.c` at the opaque chain's first cell.

natgrid keeps the list one run of replayed cells handed on: the cells (address, length, sampled hash), where each
texture packet's words are and their recorded copy, and the flush's output (each texture state's DIRECT, its
batches' entries and `tw` in the order handed on, the DIRECT handed on last, the STCYCL left). Four lists are kept,
by the run of cells; a fifth replaces the one used longest ago.

At the chain's first cell the walk asks for the list of the chain's run of cells (the REF tags' addresses and
lengths). When there is one, it is handed on (the DIRECTs by reference, the PATH1 counts, `kh1_vu1_grid_draw_run`
for each group, as the flush does) and the cells' tags are skipped. Before that it checks everything a replay
checks that can change under a kept list:

- each cell's sampled hash on the frames `natgridhash` takes it (and every frame for 60 frames after a room change
  or a disc read), every texture packet's words against the recorded copy every time;
- the chain's key (vf31, F), natgrid's generation, natdraw.c's count of dropped map entries (what the cells' pins
  are trusted under), and a count that moves whenever any cell is recorded, pinned again or found changed.

Any of them not so, no list for these cells, P0 not ready: the replays as before, and their flush is kept as the new
list when every cell of the run was replayed from trusted pins and held in one flush. Not used with `natp0near`'s
bit 4 (a per-batch near-plane test; off on the Vita), `natmap`, `natmapc2`, or natgrid's sort / plan / pin / chain
switches off.

Still done per picture on a hit: the tags read (120), the texture packets compared (540), 1 cell in 8 hashed, and
`kh1_vu1_grid_draw_run`'s stubs (each entry gets its sequence number).

Log (a window on the Vita, the run on the host): `natgridmemo=1: N P0 chains handed on from a kept list (cells,
batches), lists kept; replayed instead: no list for the cells, a stale list, a cell's words changed, P0 not ready;
check mode: compared, differed`.

## Checked

- **Unit test** `tests/host/natgridmemo_test.c` (in `tests/port_selftest.sh`): 300 made-up chains through the
  walk's call, the events handed on (every DIRECT, every batch with its state and `tw`, in order) compared with
  `natgridmemo=0`: 2,558 chains from a list, all the same; a list refused and kept again after a texture packet's
  word changed, a sampled word changed, entries made again, the key changed; other runs of the same cells; four
  lists at once; check mode 300 compared, 0 differed. `natgrid_test` and `natgridplan_test` pass.
- **Host, GS digests** (x86 host in the kh1fast VM, `KH1_HOST_VITALIKE=1 KH1_HOST_NATP0NEAR=0` as the Vita):
  Traverse Town (`tt_vita.txt`, `GOTO=3,0,0`, 7,000 frames) 140 of 140 digests the same on against off;
  Destiny Islands (`shop_en.txt`, `GOTO=1,3,10`, 4,600 frames) 92 of 92. Chains handed on from a list: 1,190 of
  1,920 (105,269 cells, 352,698 batches) and 826 of 945.
- **Host, check mode** (`KH1_HOST_NATGRIDMEMO=2`): 1,190 and 826 chains compared, 0 differed.
- **Host, picture hashes** (`kh1-gxmcheck`, on against off): see "Picture hashes" below.
- **Vita3K** (0.7.20, `tt_vita.txt` with `goto=3,0,0`, 7,000 frames): on reaches the end, 0 bad DMA sends, 1,193
  chains from a list (107,119 cells, 359,161 batches), 343 lists kept; check mode 1,299 compared, 0 differed. 0.7.21
  (main merged in), on: reaches the end, 0 bad DMA sends, 1,366 chains from a list, 381 lists kept.

## Host figures, before and after

The x86 host runs under qemu-i386 in a VM other sessions share, so its wall-clock walk lines are not usable (the
same binary's `grid P0` line read 9.1, 16.4 and 26.7 s over three runs of one route, with the untouched `grid P3`
moving the same way). Two figures that do not depend on the VM's load:

- **natgrid's own work for one chain** (scratch benchmark on `natgrid_test.c`'s stubs: 120 cells, 9 batches and 5
  texture packets a cell, 40 texture states, 3,000 chains, CPU time, three rounds): **573 / 612 / 597 µs with
  `natgridmemo=0`, 254 / 288 / 316 µs with 1** (-52 %). The stub draws (1,080 events a chain) are in both.
- **The game thread's profile** (`KH1_HOST_PCPROF`, Traverse Town frames 3,000-7,000): `kh1_natgrid_replay` and
  `kh1_vu1_grid_draw_run` 2.13 % of the samples off, natgrid's functions 1.01 % on. The on run kept far fewer
  samples (13,327 against 69,624), so this is a rough share only.

Neither is a Vita time; the Vita's are in "The Vita runs" below.

## Picture hashes

The host's GXM mock (`KH1_HOST_GXM=N KH1_HOST_GXM_HASH=1`, the Vita's renderer in software) hashes the display
target and the 3D target every N frames; `natgridmemo=1` against `natgridmemo=0`, the same binary, `KH1_HOST_VITALIKE=1
KH1_HOST_NATP0NEAR=0`:

| route | frames hashed | hash lines | differing |
| --- | --- | --- | --- |
| Traverse Town (`tt_vita.txt`, `GOTO=3,0,0`, 7,000 frames) | every 251st from 3,011 to 6,776 (16) | 32 | **0** |
| Destiny Islands (`shop_en.txt`, `GOTO=1,3,10`, 4,600 frames) | every 201st from 2,612 to 4,421 (10) | 20 | **0** |

The 32 and 20 hashes are all distinct from one another (the pictures move). In the same runs the GS digests differ
in 0 places, and the on runs handed on 1,190 (Traverse Town) and 826 (Destiny Islands) chains from a list.

## The Vita runs (0.7.21, 2026-11-16)

Three runs of `tt_vita.txt` (`frames=7000 renderer=native fps=1 wide=1`), one a setting, logs in
`build/hw/dw2-tt-on1`, `-off1`, `-check`: all reached 7,000 frames with 0 bad DMA sends; config.txt restored (147
bytes). Means per stretch, ms of a 2 s window, `natgridmemo=0` -> `1`:

| stretch | pictures/s | game thread | DMA walks | grid P0 | grid P3 | natgrid's checks / hand-offs / runs |
| --- | --- | --- | --- | --- | --- | --- |
| save's room | 29.9 -> 29.9 | 1,240 -> 1,211 | 620 -> 585 | 99 -> 63 | 263 -> 263 | 87 / 33 / 47 -> 71 / 25 / 44 |
| First District | 28.6 -> 29.5 | 1,908 -> 1,904 | 632 -> 565 | 145 -> 81 | 210 -> 207 | 104 / 51 / 78 -> 74 / 32 / 72 |
| busier view | 19.7 -> 20.3 | 1,919 -> 1,915 | 1,014 -> 931 | 233 -> 140 | 323 -> 337 | 142 / 75 / 102 -> 120 / 56 / 99 |
| frames 3,000-7,000 | 28.3 -> 28.6 | 1,469 -> 1,465 | 631 -> 611 | 120 -> 85 | 213 -> 223 | 87 / 41 / 60 -> 72 / 30 / 57 |

- **Grid P0: -40 % in the busier view (-93 ms a window), -44 % in the First District (-64 ms), -36 % in the save's
  room.** The on run handed 1,504 chains on from a list (391 had no list for their cells, 47 a stale list, 0 a
  changed word).
- **Check mode** (`natgridmemo=2`): 1,514 chains compared with their list, **0 differed**.
- The DMA walks as a whole: -83 ms a window in the busier view, -67 in the First District. Pictures/s: +0.6 and
  +0.9; one run a setting, so these are small against what a second run could move (0.6.76's two default runs
  agreed within 0.1). The game thread stays full in both stretches (1,904-1,919 ms of 2,000): the time P0 gave back
  went to the rest of its work, and to more pictures.
- Grid P3 is untouched and moved 323 -> 337 (358 in the check run) in the busier view: that spread is the run-to-run
  noise of a four-window stretch.

Not run (kept short at the user's wish; `FULL=1 build/dw2/vita_batch.sh` runs all seven): the second on / off pair
and the Destiny Islands pair.

## Not done, and what the Vita runs decide

- **The translucent chain (grid P3, ~230 ms).** Its cells replay one at a time with a z-plane test for each batch,
  and the ~13 cells a picture that a plane cuts are walked, which ends the run of replayed cells each time. A kept
  list for it has to be per run between two walked cells and still test every batch against this picture's planes.
  With `natgridmemo` on, natgrid's `checks / hand-offs / flushes and runs` line is mostly P3's: that split on the
  Vita says whether such a list is worth writing (the checks and hand-offs are what it would cut, not the runs).
  The on run's answer: in the busier view the checks and hand-offs left are 120 + 56 ms a window, nearly all P3's (of
  its 337), so a list for P3 has about as much to cut as this one did; it is the next candidate.
- **The 47 % of busier-view chains whose cells changed** are replayed as before. A list per cell (not per chain)
  would cover them, at less gain a cell.
- `natmap` (the native map, off by default) removes the map's replay altogether, but its pictures are not the same
  as natgrid's (PR #80's review: one pixel in Traverse Town, the near-shore water at the beach), so it is not what
  this change turns on.
