# The game thread's tables: the walk by kind and the game's own code (road-to-30 steps 4 and 9), 2026-11-16

Ticket 7 of [vita-run-2026-11-16.md](vita-run-2026-11-16.md) (on `feat/run-triage`): road-to-30 steps 4 and 9 are
measurements first. This note gives what existing logs and the host can give, and prepares the Vita batch that fills
the rest. Branch `feat/game-thread-tables`, VPKs 0.8.170 (regular) and 0.8.171 (`KH1_FNPROF=1`).

**State.** The walk by kind is in for every stretch the ticket names, from existing Vita logs and from the batch
below (run on the Vita on 2026-11-16). The game's own code is ranked on the Vita (0.8.171, `fnprof`) and the builders
timed (0.8.170, `vu0rtime=1`): at the island the model builder `b3870` is 3.2-5.1 ms a picture and the skeleton
~6; in the First District renderer B's meshes (5.6-7.7) and the skeleton (~4) lead. No cut is built: no row over 2 ms
a picture has a cheap cut (see "Rows over 2 ms a picture").

## Which place each log is

`tests/host/pads/tt_vita.txt` loads the card's newest save. On the owner's card that save is on **Destiny Islands**
(world 1 room 1, the Seaside Shack; the route walks out to room 0, the island, at frame ~4,284). Every Vita run of
`tt_vita.txt` without `goto=` since at least 0.5.52 is therefore the island, not Traverse Town (pr99-review-fixes.md
"The route" says the same for 0.7.x). This holds for:

- road-to-30 section 1's "TT" rows taken from runs without `goto=` (0.6.x: NP:5157-5195, GF:231-234, TU:78), and
  step 4's and 9's "busier view, frames 6,560-6,950": **that view is the island** (world 1 room 0), the room of
  section 6's Destiny Islands horizon (section 6's figures are the owner's hand runs at the beach, 17.5-18.5
  pictures/s; the scripted view is 18-21 pictures/s with both threads at 1,880-1,940 ms).
- dma-walks-2.md's "busier view" and "First District" tables (0.6.76, 0.7.21).
- stage 9's on-console profile (native-plan-stages-8-9.md, 0.5.52 "TT": room changes at 2,535 to world 1 room 1 and
  4,285 to world 1 room 0).

Traverse Town's First District is reached by the same pad with `goto=3,0,0` (room 0 from frame ~2,840): the 0.7.110 /
0.7.112 runs of pr99-review-fixes.md (`pr99-ttg-on`, `pr99-ttg3-on`) and the owner's 0.8.0 play run (world 3 room 0,
frames 24,891-27,601). Traverse Town has no stretch with the island's two full threads: its scripted First District
runs at 27.8-29.0 pictures/s.

## The walk by kind (Vita, existing logs)

`tools/vita/walkkind.py LOG --range NAME:FIRST-LAST` (new) groups a log's watchdog windows by frame range (or with
`--rooms` by room) and prints the means of the `split:`, `threads:`, `walk by kind`, `walk senders` and (with
`vu0rtime=1`) the builders' lines; windows under 20 pictures (a `shot=` stall, a load) are left out. All figures are
means of 2 s windows; "/pic" is ms a picture (ms a window over the window's pictures).

| | TT First District walk, 3,200-4,450 | TT First District, 5,400-6,950 | TT First District **played** | island walk, 4,450-5,700 | **island busier view** (DI horizon's room), 6,560-7,000 |
| --- | --- | --- | --- | --- | --- |
| log (build) | `pr99-ttg3-on` (0.7.112) | `pr99-ttg3-on` (0.7.112) | `run-2026-11-16` (0.8.0), w3 r0 | `pr99-tt3-on` (0.7.112) | `pr99-tt3-on` (0.7.112) |
| windows; pictures/s | 11; 29.0 | 14; 27.8 | 24; 23.1 | 11; 29.2 | 6; 20.4 |
| game thread (CPU) | 1,631 (28.1/pic) | 1,658 (29.8) | 1,590 (34.4) | 1,819 (31.1) | **1,884 (46.1)** |
| GPU thread (CPU) | 1,593 (27.5) | 1,554 (28.0) | 1,668 (36.1) | 1,698 (29.0) | **1,935 (47.4)** |
| split: DMA walks | 686 (11.8) | 622 (11.2) | 728 (15.7) | 607 (10.4) | 679 (16.6) |
| split: the rest (the game's code, wall clock) | 1,061 (18.3) | 1,148 (20.7) | 1,013 (21.9) | 1,350 (23.1) | 1,283 (31.4) |
| game thread CPU minus walks (arith.) | 945 (16.3) | 1,036 (18.6) | 862 (18.7) | 1,212 (20.7) | 1,205 (29.5) |
| split: vblank wait / GS worker wait | 184 / 71 | 174 / 57 | 138 / 127 | 41 / 3 | 12 / 28 |
| walk: renderer B mesh (VU1 in it) | **309 (227), 5.3/pic** | **302 (219), 5.4** | **389 (321), 8.4** | **129 (101), 2.2** | **200 (151), 4.9** |
| walk: renderer B header + program | 73, 1.3 | 67, 1.2 | 64, 1.4 | 41, 0.7 | 60, 1.5 |
| walk: map, opaque (grid P0) | 110, 1.9 | 56, 1.0 | 81, 1.8 | 121, **2.1** | 65, 1.6 |
| walk: map, translucent (grid P3; VU1 in it) | 36 (9), 0.6 | 41 (14), 0.7 | 60 (15), 1.3 | **192 (91), 3.3** | **193 (132), 4.7** |
| walk: other VIF1 (renderer A, shadows) | 84, 1.4 | 85, 1.5 | 64, 1.4 | 69, 1.2 | 86, **2.1** |
| walk: GIF | 71, 1.2 | 70, 1.3 | 70, 1.5 | 53, 0.9 | 71, 1.7 |

The island's busier view in two more runs: 0.7.21 (`dw2-tt-on1`, 21.0/s): walks 834 (19.9/pic), the rest 1,158, grid
P3 288 (6.9/pic), grid P0 137 (3.3), B mesh 190 (4.5), other VIF1 89 (2.1); 0.7.110 (`pr99-tt-on`, 21.2/s, 5
windows): walks 556, grid P3 162 (3.8/pic), B mesh 163 (3.8). The busier view is 5-6 windows a run, so a row moves
by ~30 % run to run.

What the table says:

1. **Traverse Town's walks are renderer B's meshes**: 302-389 ms a window, 5.3-8.4 ms a picture, and 70-80 % of it
   is "VU1 in it", the VU1 programs' native forms run inside natone's hand-over (the walk phases line: `Bm` data 325 of
   which the hand-over 318 in a 0.8.0 First District window). The map is small there (P0 56-110 after `natgridmemo`,
   P3 36-60). Played, B's meshes are 26 % above the scripted run (389 against 309; the party follows the player).
2. **The island's walks are the map's translucent layer and renderer B**: grid P3 192-193 ms (3.3 and 4.7 a picture),
   B mesh 129-200. P3 is dma-walks-2.md's named next candidate (its checks and hand-offs, ~176 ms, are what a kept
   list would cut).
3. **The game's own code is the larger half everywhere**: 862-1,212 ms a window of CPU (16-30 ms a picture), against
   607-728 of walks. In Traverse Town it is 16-19 ms a picture; in the island's busier view 29.5. It is ranked below.
4. In the play run the First District's "rest" is not higher than in the scripted runs (1,013 against 1,061-1,148);
   its 23.1 pictures/s against 27.8-29.0 is the GPU thread (1,668 against 1,554-1,593) and the B walk. (The triage's
   1,724 / 802 / 1,055 are medians of the same windows; these are means.)

## The game's own code, ranked

Two sources, both rankings only (neither gives the Vita's ms a picture):

**On the host stand-in** (the ARM build under `qemu-arm-static`, `host/null/pcprof.c`'s `KH1_HOST_PCPROF`, the game
thread's pc every millisecond of its CPU time; `tools/host/pcprof_ra.py`, a return address's samples counted as its
callee's). The binary is PR #99's ARM build (decomp `bf2bf0cd`, the pin of this branch); the route is `tt_vita.txt`
with the Vita stand-in's switches (`KH1_HOST_VITALIKE=1`, native renderer, `NATVB13=2`). The host's memory card is
not the owner's: without `goto` its save is **End of the World** (world 16 rooms 29 and 28), not Destiny Islands, so
the island has no host profile here; with `KH1_HOST_GOTO=3,0,0` it is Traverse Town's First District from frame
2,838, as on the Vita. qemu emulates each VFP / NEON instruction, so float code weighs more than on the A9, and on the
host the game thread spins in `pool_wait` (the GS worker under qemu is slower than the Vita's; 15 % of the samples):
read the order, not the share.

The game's own code only (the walk, renderer A / B, the port's GS path, libc, `pool_wait` left out:
`--exclude '^(?!func_|ovr_func_|kh1c_func_|sce|kh1_vu0rn_|vu0_|PlatVu0)'`); share of all the game thread's samples:

(The First District's host run, `KH1_HOST_GOTO=3,0,0` sampling 3,200-6,950, was stopped at frame 3,600 with no
samples written: the shared VM gave it ~300 frames an hour. Its ranking is the batch's `gt-tt-prof`.)

| End of the World room 28 (frames 4,450-6,979, 27,141 samples; the game's own code 42.7 %) | share | what |
| --- | --- | --- |
| func_00162c5c | 5.24 % | a 4x4 product (NEON override since stage 9), the skeleton build's |
| func_0015fd20 | 3.16 % | mdlgs: a model's bone matrices into its packets |
| func_00162cd0 | 2.48 % | P21: a bone's angles to its matrix (NEON override) |
| sceVu0MulMatrix | 2.26 % | libvu0 (NEON) |
| kh1_vu0rn_func_001b3870 | 2.15 % | the model builder's native form (`vu0rtime`'s b3870) |
| func_00162848 | 1.55 % | a point through a matrix (NEON override) |
| kh1_vu0rn_func_001b8198 | 1.39 % | the sprite builder's native form (`vu0rtime`'s b8198) |
| func_00164768 | 1.07 % | motion: the skeleton's pass |
| the next 30 (libvu0's vector helpers, objmotion, ppp, the script VM, collision) | 0.15-0.85 % each | |

**On the Vita, older** (stage 9's `fnprof` run, 0.5.52, frames 3,000-7,000 of `tt_vita.txt` without `goto`: the
Seaside Shack and the island, with their loads; native-plan-stages-8-9.md called it "TT"). 91,639 samples of the game
thread; re-ranked with today's `tools/vita/fnprof.py`. The game's own rows: `func_001b3870` 6.40 % (the model
builder, then not native), `func_0015fd20` 3.37 %, `func_001636d0` 3.14 % (the skeleton's IK pass), `func_00180ab8`
2.70 % (pppsys), `func_00164768` 2.29 %, `func_00162cd0` 2.11 %, `func_00162c5c` 1.70 %, `func_001b8198` 1.47 %,
`func_0010c4b0` 1.43 % (fldtext), `func_001627d0` 1.19 %; the rest of the table is the walk (`dma_walk`, `nd_out`,
`vif_*`), `kh1_host_vblank`, `PlatCdRead` (the loads) and clip8.

What the two agree on: **the game's own code is a flat list**. Its largest single rows are the model builder
(`func_001b3870`, 2-6 %) and the skeleton's matrix math (`func_00162c5c`, `func_00162cd0`, `func_00162848`,
`func_001636d0`, `func_00164768`, `func_001627d0`: ~10 % together both on the host and on the 0.5.52 Vita), and their products are
already NEON overrides (stage 9) and the builders native forms (vu0r); stage 9 found no NEON conversion left. At the island's busier view (1,884 ms of game-thread CPU
for 41 pictures a window), 6.4 % would be ~120 ms a window, ~2.9 ms a picture (arith., 0.5.52's share on 0.7.112's
thread time). The Vita batch below replaced these estimates: the model builder is 3.2-5.1 ms a picture at the
island, and the skeleton taken as a whole (not any one function) is the largest row of the game's own code.

## The Vita batch's results (0.8.170 / 0.8.171, 2026-11-16)

Run at the owner's request: each build's `eboot.bin` put on the Vita with `hw_run.sh --put-eboot` (read back
identical), then `tools/vita/gt_batch.sh PART=time` and `PART=prof`; `config.txt` restored (147 bytes). Logs in
`build/hw/gt-*/kh1.log` (out of git). Room changes as expected: world 3 room 0 at 2,838 with `goto=3,0,0`, world 1
room 0 at 4,280 without.

**The walk by kind and the builders** (0.8.170, `vu0rtime=1`; ms a window, ms a picture):

| | First District 3,200-4,450 | First District 5,400-5,700 | island walk 4,450-5,700 | island busier view 6,560-7,000 |
| --- | --- | --- | --- | --- |
| windows; pictures/s | 11; 26.4 | 4; 25.0 | 11; 29.1 | 5; 21.6 |
| game thread (CPU) | 1,522 (28.8) | 1,696 (33.9) | 1,846 (31.7) | 1,904 (44.1) |
| GPU thread (CPU) | 1,602 (30.3) | 1,660 (33.2) | 1,666 (28.6) | 1,886 (43.7) |
| split: DMA walks / the rest | 634 / 983 | 688 / 1,081 | 524 / 1,451 | 680 / 1,307 |
| walk: B mesh (VU1 in it) | **294 (224), 5.6** | **386 (274), 7.7** | **133 (102), 2.3** | **204 (151), 4.7** |
| walk: grid P0 | 70, 1.3 | 26, 0.5 | 72, 1.2 | 86, 2.0 |
| walk: grid P3 (VU1 in it) | 58 (8), 1.1 | 42 (5), 0.8 | **149 (100), 2.6** | **174 (104), 4.0** |
| walk: other VIF1 / GIF | 80 / 67 | 78 / 74 | 76 / 50 | 88 / 66 |
| **builder b3870** (the model builder, in "the rest") | 33, 0.6 | 44, 0.9 | **187, 3.2** | **221, 5.1** |
| builder b8198 (the sprites) | 50, 1.0 | 58, 1.2 | 81, 1.4 | 80, 1.8 |
| the builders' GIF sends (in theirs) | 15 | 15 | 44 | 53 |

The walk table repeats the existing logs within run-to-run noise. The builders were never timed on the Vita
before: **the model builder `b3870` is 3.2-5.1 ms a picture at the island** (a sixth to a quarter of "the rest")
and under 1 in the First District.

**The game's own code on the Vita** (0.8.171, `fnprof`; share of the game thread's running samples; "ms/pic" is the
share times the game thread's ms a picture of the 0.8.170 run, arith., and the instrumented build weighs small
functions more, so read it as an estimate):

| row | First District (3,200-~5,700, 53,272 samples) | island walk (31,392) | island busier view (14,533) |
| --- | --- | --- | --- |
| the skeleton (motion: `func_001636d0` IK, `func_00164768`, the products `func_00162c5c` / `00162cd0` / `00162848`, `func_001627d0`, `func_00267e90`, `func_001655e0`) | ~14 %, **~4.2** | ~18 %, **~5.7** | ~14 %, **~6.1** |
| `func_0015fd20` (mdlgs: a model's bone matrices into its packets) | 7.4 %, **~2.1** | 3.6 %, ~1.1 | 6.7 %, **~3.0** |
| `func_001b3870` (the model builder; `vu0rtime` above gives its real ms) | 1.4 %, ~0.4 | 6.7 %, **~2.1** | 6.2 %, **~2.7** |
| `clip8` (from `func_00107ab8`, three points' clip test) | 5.9 %, ~1.7 | 4.3 %, ~1.4 | 3.3 %, ~1.4 |
| `func_001b8198` (the sprite builder) | 2.1 %, ~0.6 | 2.3 %, ~0.7 | 1.6 %, ~0.7 |
| the particles (`func_00180ab8`, `func_00180b40`, `func_00182ec0`, `vu0_apply`) | ~5 %, ~1.5 | ~2.5 %, ~0.8 | ~2.9 %, ~1.3 |

The rest of each table is the port's own walk and renderer (`nd_out`, `bd_draw`, `dma_walk`, `vif1_feed`,
`kh1_natmap23_cell`), which the walk-by-kind table already measures.

**A stop in the First District on 0.8.170 / 0.8.171.** In both `goto=3,0,0` runs the pictures stop at the 4,140th
(frame ~5,700): from there the frame count runs on at 60 a second with the vblank wait at ~1,990 ms a window, no
sends and no picture, to the run's end. 0.7.112's `pr99-ttg3-on` drew on to 6,961 on the same route. The tables
above stop there (the "5,400-6,950" stretch has 4 windows). Cause (docs/tt-route-skipscenes.md): the route, not
the port. The card's config held `skipscenes=0` for this batch (1 for 0.7.112's), so the pad's START at 5,700, in the
arrival event, opened the game's event pause instead of the port's skip; hw_run.sh now pins `skipscenes=1` for pad runs.

## Rows over 2 ms a picture, and their steps

Over 2 ms a picture in at least one stretch of the table above, and what they become in road-to-30 (steps 13-15):

| row | where, ms a picture | what would cut it | cheap? | step |
| --- | --- | --- | --- | --- |
| walk: renderer B mesh | TT 5.3-8.4, island 2.2-4.9 | 70-80 % of it is the VU1 programs' native forms inside natone's hand-over (the vertices transformed and listed per mesh). The objects renderer (native-objects-renderer.md, O4 / O5, `natobj=2`) draws B's parts from a kept plan instead of a stream; it is written, off by default, and has never run on the Vita | no: a track of its own; its first Vita run is in the batch (`PART=natobj`) | 13 |
| walk: grid P3 (the map's translucent layer) | island 3.3-4.7 (0.7.21: 6.9); TT 0.6-1.3 | a kept list for P3, per run between two walked cells, each batch still tested against the picture's planes (dma-walks-2.md "Not done": its checks and hand-offs, 176 ms a window, are what it cuts) | no: a new list form, not `natgridmemo`'s | 14 |
| the game's own code: the model builder `func_001b3870` | **island 3.2-5.1 (`vu0rtime`, 0.8.170)**; First District 0.6-0.9 | its native form exists (`vu0rn`); its GIF sends are 44-53 ms of it; what is left inside it is not ranked | no: needs a profile inside the native form | 15 |
| the game's own code: the skeleton (motion) | ~4.2 First District, ~5.7-6.1 island (fnprof, 0.8.171, est.) | the products are NEON overrides already; the IK pass `func_001636d0` and `func_00164768` are C | no | 16 |
| the game's own code: `func_0015fd20` (bone matrices into a model's packets) | ~2.1 First District, ~3.0 island busier (est.) | its packets are what renderer B's walk then reads; the objects renderer (step 13) plans the same matrices | no; with step 13 | 13 |
| walk: grid P0 / other VIF1 | island walk 2.1 / island busier 2.1 | P0 is already a kept list (`natgridmemo`); other VIF1 is renderer A and the shadows | borderline; no step | - |

**No cut is built here.** None of the rows has a cut that is both obvious and cheap: the two largest walk rows are tracks with
their own documents, and the game's own code's large rows (the skeleton, the model builder) are spread over many
functions whose inner products are already NEON or native forms. The
ticket's numbers say why the order matters: in the First District the walks are 11-16 ms a picture and B's meshes are
half of them; at the island the game's own code is 21-30 ms a picture and the walks 10-17.

## The Vita batch (how it was run, and how to repeat it)

Two builds from this branch (`make vpk`, decomp `bf2bf0cd`, vitaGL `2b5f7389`), the same code; only 0.8.171 is
instrumented:

| VPK | built with | for |
| --- | --- | --- |
| `build/VPK/KH-Vita-0.8.170.vpk` | `make vpk RELEASE=0.8.170` | the tables with the builders' ms (`vu0rtime=1`), and the optional `natobj=2` run |
| `build/VPK/KH-Vita-0.8.171.vpk` | `KH1_FNPROF=1 make vpk RELEASE=0.8.171` (`-finstrument-functions`) | the `fnprof` rankings; symbols in `build/symbols/0.8.171/kh1.elf` |

`tools/vita/gt_batch.sh` runs them with `tools/vita/hw_run.sh` (which installs nothing and refuses unless the Vita's
`eboot.bin` is the named VPK's) and always ends with `hw_run.sh --restore`. Pad `tests/host/pads/tt_vita.txt`, each
run `frames=7000 renderer=native fps=1 wide=1`:

| part (VPK) | run | config.txt lines added | what it fills |
| --- | --- | --- | --- |
| `PART=time` (0.8.170) | `gt-tt-time` | `goto=3,0,0 vu0rtime=1` | the First District's walk by kind and split with the builders' ms |
| | `gt-isl-time` | `vu0rtime=1` | the same for the island (walk 4,450-5,700, busier view 6,560-7,000) |
| `PART=prof` (0.8.171) | `gt-tt-prof` | `goto=3,0,0 fnprof=1 fnprofstart=3200 fnprofend=6950` | the First District's ranking |
| | `gt-isl-prof` | `fnprof=1 fnprofstart=6560 fnprofend=7000` | the busier view's ranking (step 9's frames) |
| | `gt-islwalk-prof` | `fnprof=1 fnprofstart=4450 fnprofend=5700` | the island walk's ranking |
| `PART=natobj` (0.8.170, optional) | `gt-tt-natobj` | `goto=3,0,0 natobj=2 shot=6900,100,1` | B's meshes drawn by the objects renderer, one picture to look at |

Reading them:

```
tools/vita/walkkind.py build/hw/gt-tt-time/kh1.log --range fd-walk:3200-4450 --range fd-late:5400-6950
tools/vita/walkkind.py build/hw/gt-isl-time/kh1.log --range isl-walk:4450-5700 --range busier:6560-7000
tools/vita/fnprof.py build/hw/gt-tt-prof/kh1.log --elf build/symbols/0.8.171/kh1.elf --top 40
tools/vita/fnprof.py build/hw/gt-isl-prof/kh1.log --elf build/symbols/0.8.171/kh1.elf --top 40
```

Check first that the room changes are the expected ones (`grep "room change" kh1.log`: world 3 room 0 at ~2,838 with
`goto`; world 1 room 1, then room 0 at ~4,284 without). Then the table above gets a column per run with the
`vu0rtime` rows (b3870, b8198, the others, and their GIF sends: these are inside "the rest"), and the profile section
the 0.8.171 rankings; an instrumented build runs slower, so its rows are shares, and the 0.8.170 runs give the ms. A
row of the game's own code over 2 ms a picture (share x the game thread's ms / pictures) becomes a step in
road-to-30.
