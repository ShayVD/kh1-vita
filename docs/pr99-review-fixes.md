# PR 99 (native map chain C2 / C3 / C4 by default): the review's fixes, host and Vita results

2026-11-16, branch `feat-c2-c3-texture-map`, VPKs 0.7.110 (main merged in, first fixes) and 0.7.112 (the tree as
pushed). Follows `docs/native-map-renderer.md` (C1-C4) and `docs/main-merge-2026-11-15.md`.

**State: the native map chain stays on by default** (`natmap=3 natmapc2=5 natsetup=1 natmapc4=1`), checked on the
host and on the Vita: 0 bad DMA sends, the picture whole, the same pictures a second as with it off. **`drawrep` is
off by default** (no gain measured). **C4 did not do what the PR said before this change**; it does now (below).

## What changed

| # | Finding | What was done |
| --- | --- | --- |
| 1 | `decomp` pinned at `1e27b02` (branch) against `4baa8ab` (main) | `origin/main` (#96-#104) merged in; `decomp` at kh1-decomp main `bf2bf0cd` (the merge of #252), which has both as ancestors (`git merge-base --is-ancestor`) |
| 2 | `drawrep=2` in code, "off by default" in the PR text | default **0** (`host/vita/vitagl.c`); measured below. `drawrep=2` / `1` in config.txt turn it on. The config comment and `docs/gpu-thread-0.0.140.md` say so |
| 3 | C4: a batch's `clwl` recorded at its MSCNT | recorded at the batch's first word (`kh1_natmap_cell`). The maps' batches do have the shape UNPACK, STCYCL, UNPACK...: the first unpack is one qword, so the cycle did not change what it wrote; right now by construction |
| 3b | **found while checking 3**: C4 walked a cut batch without its vertices | see "C4" below |
| 4 | natjc's lookup timing and the watchdog's `natjc lookups` / `picture gaps` lines always on | behind `jclook=1` and `picgaps=1` (config.txt), both off by default: no clock read, no line |
| 5a | `natmapc2=3` left `natsetup` at 0 unless tag 2 was reached | `nm_c2_unchk()` restores it at tag 2, at the chain's end and before the next chain |
| 5b | C3 queued tag 2's PATH1 mark before `kh1_vu1_map_tag2` could refuse | the mark is put by `kh1_vu1_map_tag2` itself, after the unpack and before the MSCNT (where the walk puts it), only when the tag is taken |
| 5c | snap2: `snap_c` flipped before a copy that can fail | the flip is undone when `snap_marked()` fails. (Snapping is switched off for good at that point, so nothing read the wrong copy; done for consistency) |
| 5d | C4's cut batches counted twice in `kh1_grid_batches` | `kh1_natmap23_cell` returns the batches it drew; the walk counts the cut ones |
| - | `dmawalk_test` did not link with `gcc -m32` since #104 (`kh1_natgrid_memo*` missing from `tests/host/vu1_none.c`; CI has no `-m32`, so it skips the test) | stubs added |

Every finding was real. 5c had no effect in practice; 3 had none on the maps' own data.

### C4: a cut batch was walked as its MSCNT alone

A map cell's batch is, in every map looked at, `UNPACK (GIF tag), STCYCL 3/1, UNPACK positions, colours, ST, DIRECT
(TEX0 / CLAMP), MSCNT`. `kh1_natmap_cell` started "the batch's own words" after the last DIRECT, because natmap sends
the texture group's DIRECT itself. With the DIRECT between the unpacks and the MSCNT, those words were the MSCNT
only: C4 ran the VU program for a cut batch on whatever the VU memory held, without the batch's vertices. In 8 map
files (Destiny Islands, Traverse Town, Disney Castle, Deep Jungle: `di00_01 di00_03 tw00_01 tw00_03 dc00_01 dc00_03
dh00_01 dh00_03`) 8,494 of 13,893 mesh A batches and 3,284 of 3,411 mesh B batches have that shape.
`natmap_test`'s C4 check only asked that the words end in an MSCNT, so it passed.

The first fix on this branch refused such batches (their cell walked whole, as `natmapc4=0`); VPK 0.7.110 was
built that way, and its logs show C4 idle: **0 cells drawn batch by batch in every run, 546 cells a window walked
whole** on the island. The second fix is the real one:

- `KH1NatMapBatch` has two runs of words: `w0..w1` from the batch's start to its DIRECT, `w2..w3` from after the
  DIRECT to after its MSCNT, each with the STCYCL its first word finds (`clwl`, `clwl2`). A DIRECT before the
  batch's first unpack moves the start, as before. Two DIRECTs back to back are one run left out. A batch with
  separate DIRECTs has no words of its own (`w0 == w1`) and its cell is walked whole.
- `kh1_natmap23_cell` walks both runs of a cut batch (`kh1_natmap_walk_words` twice), after the group's DIRECT.
- `tests/host/natmap_test.c`: the made-up stream checks both runs and their STCYCLs, a batch of the shape UNPACK,
  STCYCL, UNPACK, MSCNT, two DIRECTs back to back, two separate DIRECTs; on real map files the C4 check compares
  each walked run with the batch's (the DIRECT left out of the middle) and prints the shapes' counts.

What PR 99's C4 put on the screen before this was not looked at (no build of the PR's head was run here).

## Host

- `tests/port_selftest.sh` in the `kh1-host-tc` container (gcc -m32): **PASS** on the pushed tree, with
  `natmap_test`, `gsfast_test` (both forms) and `dmawalk_test`. The memory card test (`ps2mc_test.py`) was left out:
  it fails in that container on main too (32-bit `readdir` under qemu), and runs in CI.
- `natmap_test` on the 8 map files above: 792 checks, 0 failed; C4: 174 cells, 72 cut batches walked as 144 runs of
  words, 120 stubs handed over.
- Picture hashes (`kh1-arm-gxm` under qemu-arm in `kh1-armx`, `KH1_HOST_VITALIKE=1 KH1_HOST_NATP0NEAR=0
  KH1_HOST_GXM_HASH=1`), the defaults against `KH1_HOST_NATMAP=0 KH1_HOST_NATMAPC2=0`, the pushed tree's code:

| route | hashes | differing | the pictures that differ |
| --- | --- | --- | --- |
| Traverse Town (`tt_vita.txt`, `GOTO=3,0,0`, 7,000 frames, every 251st from 3,011) | 32 | 8 (4 display, 4 3D target) | the three display pictures dumped: 4, 13 and 5 pixels of 303,744 |
| Destiny Islands (`shop_en.txt`, `GOTO=1,3,10`, 4,600 frames, every 201st from 2,612) | 20 | 6 (3 display, 3 3D target) | 3, 16 and 30 pixels |

  The hashes are not equal, so the picture is not bit for bit the walk's. Every differing picture that was dumped
  differs in a handful of single pixels spread over the picture (edges), none in a region. The same hashes come out
  with C4 refusing every batch (the first fix) and with C4 walking them (the second): **C4 itself changes no pixel
  on either route**. GS memory and register digests: 0 of 140 and 0 of 92 differ. The native map had no host
  picture comparison before (`docs/native-map-renderer.md`: "Not done"); whether these pixels come from the room's
  vertices or the draw order was not traced.
- Cells left to the walk on the host: Traverse Town P3 2,670 of 85,253 before the second fix, **7** after; Destiny
  Islands 5,596 of 127,434, **56** after.

## Vita

Nine runs in three batches of three, all through `tools/vita/hw_run.sh`; every run reached its last frame with
**0 bad DMA sends**; `config.txt` is the owner's 147 bytes again after each batch and the screenshot files were
removed from the card. Logs: `build/hw/pr99-*` in the main checkout.

**The route.** `tests/host/pads/tt_vita.txt` loads the card's newest save, which on this card is on Destiny Islands
(world 1 room 1, the Seaside Shack, then room 0, the island). It is the route of `docs/dma-walks-2.md`'s Vita runs,
whose "save's room / First District" rows are therefore this shack and island too. Traverse Town's First District
was reached with `goto=3,0,0` on the same pad.

Means over the watchdog's 2 s windows; the windows a `shot=` picture stalls (about 5 s each) are left out.
`game` = the game thread's ms of a 2 s window.

| run (VPK) | setting | shack 3,030-4,070 | island walk 4,450-5,700 | busier view 6,560-7,000 |
| --- | --- | --- | --- | --- |
| 0.7.21, `dw2-tt-on1` (main before this merge) | defaults | 29.9 /s, game 1,211 | 29.4 /s, game 1,904 | 20.8 /s, game 1,913 |
| 0.7.110 | defaults (C4 idle, `drawrep=2`) | 29.8 / 1,185 and 29.9 / 1,170 | 29.6 / 1,889 and 29.5 / 1,875 | 20.8 / 1,887 and 21.4 / 1,918 |
| 0.7.110 | `natmap=0 natmapc2=0 natmapc4=0 drawrep=0` | 29.9 / 1,219 | 29.3 / 1,905 | 20.7 / 1,916 |
| 0.7.110 | `drawrep=0` | 29.7 / 1,183 | 29.5 / 1,879 | 21.5 / 1,913 |
| **0.7.112 (as pushed)** | **defaults** | **29.8 / 1,170** | **29.7 / 1,875** | **21.0 / 1,874** |
| 0.7.112 | `natmapc4=0` | 29.7 / 1,180 | 29.6 / 1,878 | 21.0 / 1,874 |

The busier view has two or three windows a run. In it the graphics thread is the limit (1,916-1,983 ms of 2,000 in
every run), which is why the picture rate does not move with the map's settings.

- **The native map chain against the walk** (0.7.110): the same picture rate; the game thread 16-34 ms a window
  lower on the walk and in the shack, the DMA walks 583 against 614 ms on the island walk and 813 against 948 in the
  busier view (grid P3 263 against 378).
- **C4** (0.7.112, on against off): 13,674 cells drawn batch by batch and 28,855 cut batches walked over the run,
  **0 cells walked whole** (off: 13,675 walked whole, 4.9 s of walking over the run); the game thread 1,875 against
  1,878 ms on the island walk, the same in the busier view. The picture at frame 6,961 is **pixel for pixel the
  same** with C4 on and off (678 x 448, 0 pixels differ). C4 is right now and costs nothing; it is not a gain on
  this route, because main's `natp23eye=0` (#97) sends the cut batches to the VU program either way.
- **`drawrep`** (0.7.110, 2 against 0): 29.5 against 29.5 pictures a second on the walk, 21.4 against 21.5 in the
  busier view; the graphics thread 1,791 against 1,815 and 1,916 against 1,968 ms. The two default runs of the same
  build read 1,791 and 1,817, 1,916 and 1,983, so that difference is inside the spread of two equal runs. No gain
  shown: default 0. (Its code needs the vitaGL fork's `fed409c`, which sits directly on the fork's `master`; the
  fork was not touched here.)
- **Destiny Islands from the menu** (`distart=1 frames=12000`, 0.7.110, defaults): 29-30 pictures a second in 56
  of the 63 windows from frame 5,129 on; the other 7 are the two screenshots' stalls. Game thread 1,151 ms.
- **Traverse Town, First District** (`goto=3,0,0`, defaults), 0.7.110 and 0.7.112:

| frames | 0.7.110 | 0.7.112 |
| --- | --- | --- |
| 3,200-4,450 | 28.9 /s, game 1,654 | 28.8 /s, game 1,661 |
| 4,650-5,400 | 23.8 /s, game 1,442 (550 ms waiting for the GS worker) | 23.8 /s, game 1,449 (544 ms) |
| 5,400-6,950 | 27.3 /s, game 1,680 | 27.4 /s, game 1,673 |

  P3 cells walked whole over the run: 3,830 (638 ms) on 0.7.110, **70 (8 ms)** on 0.7.112, with 3,760 cells drawn
  batch by batch. No `natmap=0` run was made in Traverse Town on the Vita.

**The picture.** Screenshots (`shot=`) were fetched from six runs and looked at: the island and the First District
are whole in all of them, with the native map on and off.

![the island, 0.7.112, defaults, frame 6,961](img/pr99-island-0.7.112.jpg)
![Traverse Town's First District, 0.7.112, defaults, frame 6,961](img/pr99-tt-0.7.112.jpg)

The black shape under the player in the water is in the `natmap=0` picture too (0.7.110, frame 6,701); it is not
this branch's.

## Not done, not verified

- The PR's head (`b2889ada`) was not built or run: what its C4 drew for a cut batch is read from the code and the
  maps' shape, not seen.
- The host pictures differ from the walk's in single pixels; their cause was not traced.
- Traverse Town on the Vita has no `natmap=0` run and no busier view like the island's; its figures are the
  defaults' only.
- `natmapc2=3`'s restore (5a), C3's refused tag 2 (5b) and snap2's failed copy (5c) are paths the runs here do not
  take (check mode, a VIF code still taking words, no memory); they were changed by reading, not exercised.
- `drawrep` was measured on the island route only.
