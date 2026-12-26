# Disney Castle rooms 0 and 3: the heavy GPU windows (#222)

The owner's hand-played Vita run (2026-11-19, VPK 0.8.226, `sndcore=1`; `runtime/hw-manual-20261119-di2/kh1.log`)
holds 30 pictures/s in most of Disney Castle's opening rooms (world 2 room 0, the courtyard where Donald walks to the
throne room, frames 11,967-16,246; world 2 room 3, the library, 16,246-20,263). In a few 2 s windows it drops to
23-25/s. This page says which GPU work makes those windows heavy, what was cut, and what is left.

A note on reading the log: the lines that follow a `watchdog ... frame F` line are the window that ends at F (its
pictures are this watchdog line's `shown` less the one before's). An earlier version of this page said "starts at F";
#438 checked it on three console logs. The table below may therefore name a window by the frame one window (2 s) late.

## Two kinds of heavy window

| window (frames) | pictures | what is heavy | GPU thread: submit (of it waiting for the GPU) | readback waits | loose textures converted |
| --- | --- | --- | --- | --- | --- |
| 12,341-12,462 | 36 | the GPU thread's CPU: a 512 x 512 loose texture converted every picture | 638 ms (103) | 103 ms | 14 (14 MiB) |
| 12,462-12,570 | 46 | the same | 1,223 ms (73) | 73 ms | 36 (36 MiB) |
| 14,235-14,355 | 54 | the GPU: extra shadow chains (3 3D-target scenes a picture) | 1,366 ms (994) | 975 ms | 3 |
| 14,355-14,475 | 61 | the GPU: the same | 1,809 ms (1,474) | 1,474 ms | 6 (0 KiB) |
| 19,674-19,794 | 46 | the GPU: five 3D-target scenes a picture | 1,566 ms (959) | 920 ms | 0 |
| 19,794-19,916 | 58 | the GPU: the same | 1,559 ms (968) | 930 ms | 0 |
| a quiet window (14,595-14,715) | 60 | none: 777 ms of vblank wait | 427 ms (0) | 0 | 0 |

### 1. The still picture's 512 x 512 texture (12,104-12,690)

Right after the room loads, the scene shows `image/dc_001.rgb` (786,432 bytes: a 512 x 512 CT24 picture). The game
samples it at TBP `0x0e00` as a 512 x 512 PSMCT24 texture (`kh1-loose: ... TEX0 64120e00 0000000e`). Those pages
are a render target's in GS memory (`GS memory's target for its pages 1`), so the texture cache never takes it: it
is a loose texture, read out of GS memory on the GPU thread whenever its pages' stamp moves. The stamp moves every
picture, so each picture read 1 MiB out of GS memory, converted it and wrote it into GPU memory: `gpu ops: texture
1,075 ms (180)` in 12,462-12,570, ~30 ms a picture of the GPU thread's CPU, and the GS worker and then the game
thread wait for it (game waits 1,563 ms for the GS worker).

`loosesame` (0.0.108) skips the conversion when the texels read back equal to the last conversion, but keeps a copy
only for textures up to 256 x 256. **Tried and dropped here:** a `loosebig=1` that kept copies up to 512 x 512 found
the texels different every time in the Vita3K route (frames 3,373-3,600: 101 conversions, 0 read back equal; over
the whole run 3 of 138 conversions saved). The bytes really change each picture, so a compare cannot help. The
texture lies in the display's pages (TBP `0x0e00`, page 112 of the display at FBP 0; `GS memory's target for its
pages 1`), which the port's GPU draws and GS memory does not follow; whether the game means the display's GPU pixels
there (then the texture should be the display target's, with no conversion at all) is the next question to answer.

### 2. The shadow chains (14,235-14,475, 19,554-19,916, 20,156)

Each character's round shadow is drawn by a chain of three scenes (Vita3K, `fdump=`, the `dc_scene_en.txt` route
below):

1. the off-screen buffer (`0x3a00`, 256 x 256, its own depth): the character drawn from above (3-4 draws);
2. the slot capture (`0x3600`, 256 x 192): one 6-vertex draw that samples the off-screen buffer into the region
   (30, 30)-(226, 192);
3. the 3D target (`0x1a00`, 678 x 384, depth main): **a new scene for one draw**, the shadow, sampling the slot
   capture; colour and depth loaded and stored.

The off-screen buffer and the slot capture are reused by every chain, so the 3D target's scene has to end for each
one. A quiet picture has one chain (2 3D scenes a picture: the main scene and the one shadow). The heavy windows have
2-4 more, each a full 678 x 384 colour and depth load and store on the tiled GPU for one small draw:

| window | 3D-target scenes a picture | slot captures | off-screen | draws a picture |
| --- | --- | --- | --- | --- |
| quiet (14,595) | 2.0 | 1.0 | 1.0 | 117 |
| 14,355 | 3.0 | 2.0 | 1.0 | 44 |
| 19,674 | 5.0 | 4.0 | 3.0 | 216 |
| 20,156 | 3.0 | 2.0 | 1.0 | 223 |
| Vita3K route, 10,945-11,306 (room 3) | 4.6 | 3.6 | 2.8 | 97 |

The draw counts go *down* in 14,355 while the GPU time goes up: the cost is the scenes, not the draws.

**The CLUT readbacks are the symptom, not the cause.** Every picture ends with 14 CLUT readbacks from the display
target (slots 47 / 48, later 114 / 115; `rbcache` reads 2 and keeps 12). Each waits for the scene that last drew the
display, which is this picture's display copy, queued behind the whole picture before. In a quiet window the GPU
has long finished it (0 waits); when the GPU runs a picture behind, the GPU thread waits there for the rest of the
frame before (1,474 ms in 54 waits, ~27 ms each, in 14,355-14,475: the GPU thread's own CPU is 576 ms of the 2 s).
Taking the readbacks away would move the wait, not remove it.

**Target uploads are not it either.** ~20 a picture (5,903 in 14,101-14,400) is what every room does (the
characters' textures streamed into the slot capture's pages, CLUTs at the CLUT target's origin): 21-23 ms a window
on the GPU thread, `upstamp` / `pendunder` already leave most blocks unwritten (38,772 by their id in 14,355).

## The CLUT readbacks read the wrong place for one slot (fixed, #257)

`fdump=` prints each readback's CBP. The 14 a picture are two CLUTs: CBP `0x0000` (slot 115) and CBP `0x0002`
(slot 114), both in the display target (FBP 0, FBW 8). Before #257 the backend (`vitagl.c` `KH1_GXM_PAL_READBACK`)
read the 16 x 16 entries from the target's origin whatever the CBP, so slot 114 got slot 115's entries, and
`rbcache` then took the two as the same read.

**The GS rule.** A 16 x 16 CT32 CLUT is addressed with its own BW 1 (`host/null/gsmem.c` `kh1_gsmem_addr`, as its
CLUT loads use it): four 8 x 8 blocks, CBP + 0 (entries' columns 0-7, rows 0-7), + 1 (columns 8-15), + 2 (rows 8-15)
and + 3. A block number is not a linear offset in the target: block B lies in the target's page (B - FBP x 32) / 32
(FBW pages a row of 64 x 32 pixels), at block B % 32 of the CT32 page layout, which is where `pend_write` places an
upload of that block. So:

| CBP | blocks | target pixels of the four blocks |
| --- | --- | --- |
| `0x0000` (display) | 0, 1, 2, 3 | (0,0) (8,0) (0,8) (8,8): the old read |
| `0x0002` (display) | 2, 3, 4, 5 | (0,8) (8,8) (16,0) (24,0): CLUT rows 0-7 from (0..15, 8..15), rows 8-15 from (16..31, 0..7) |
| `0x3700` (slot capture, FBP `0x1b0`, FBW 4) | 0x3700 .. 0x3703 | (0,64) (8,64) (0,72) (8,72): page 8 |

**The fix** (`host/vita/vitagl.c`, `rb_blocks`): each readback reads its four blocks where the table puts them (a
block outside the target reads 0), in both the `rbcache=1` row copy (two NEON loads a block row) and the `rbcache=0`
entry-by-entry read. `rbcache` keys a kept read by the CBP and the target's key as well, and each palette buffer of
the `rbjoin` ring keeps a tag of what it holds, so the two CLUTs read in turn are each read once and then taken again
from their buffers (without the tags every one of the 14 was a read). There is no off switch: the old read was the
bug, and a switch would need a `main.c` config line, outside this change.

With `fdump=` on, each readback that runs now logs its blocks' target pixels, a few entries, a hash of the 256
entries, the hash the old origin read would have given and how many entries differ (or that it was kept, and in which
palette buffer).

**Measured** (Vita3K, counters and pictures only; `dcscene` route, `fdump=3500,500,18 hold=4000,6000,8040,9500`;
runs in `runtime/autopilot/runs/auto-257-1/`: `dc-base` the batch-39 VPK, `dc-new` 0.0.68 (the fix without the ring
tags), `dc-r2` 0.0.69 (this change); all reach their 12,500 frames, exit 0):

- Slot 115 / 48 / 210 (CBP `0x0000`) read the same entries as before (0 differ). Slot 114 (CBP `0x0002`) now differs
  from slot 115 in 236 of 256 entries (hash `f3a1d1c5` against `b6a1d1c5`), slot 209 in 245, slot 47 in 2. The
  entries are alpha ramps with RGB 0 (slot 115 entry 0 `2d000000`, slot 114 entry 0 `35000000`).
- The slot capture's readbacks at CBP `0x3700` (slots 173, 91, 113, 85; a few a 500-frame sample) moved from the
  capture's origin to page 8: 189 entries differ, most now 0.
- CLUT readbacks over the route: `dc-base` 7,778 read / 61,057 kept; `dc-new` 69,683 / 0 (no tags: every readback
  read); `dc-r2` 12,535 / 56,956 (the second CLUT is a second read a picture where `rbcache` used to keep it).
- **Pictures: unchanged** at the four holds. The Vita3K window captures of `dc-base` and `dc-r2` at 4,000, 6,000,
  8,040 and 9,500 are byte-identical, so the corrected palettes do not show in those pictures (whatever draws with
  slot 114 / 173 does not change what reaches the screen there). A wrong-palette fix may still change other moments
  of the route or other rooms; none was seen here.

## What changed

- **`dlsro=1`** (default; `dlsro=0` turns it off; `host/vita/vitagl.c`, beside `dls`): a scene that loads its depth
  (the recorder's LOAD), ends inside the frame and has no draw that writes depth or stencil (no pipeline with its Z
  write on, no DATE stencil draw) stores no depth: the buffer in memory still holds what was loaded. Exact by
  construction. The `dls=` line counts them (`dlsro=1: N of the no-store scenes load depth and write none`). It was
  meant for the shadow chains' one-draw scenes, but the shadow draw writes Z (`ztest 2 zwrite 1`, fdump), so it
  covers few scenes: 376 of ~33,000 in the route. A small cut, not the largest part.
- **`fdump=`** (diagnostic, opt-in) prints the draws of any scene of four draws or fewer (with their Z write) and each
  CLUT readback's CBP and its target's FBP and kind.
- **The `dcscene` route and two benchmark scenes** in `autopilot/config.json`: `dc_scene_en.txt` with `goto=2,0,2`
  (`cdasync=0 snd=0 scenelog=1 frames=12500`), `dc-courtyard-still` (3,600-3,900: the 512 x 512 still, `tex.kib`
  ~345 a frame) and `dc-library-shadow-chains` (10,800-11,400: 5.2 scenes a frame).

## Measured

Vita3K (counters only; Vita3K's timing is not evidence), the `dcscene` route, `fdump=3500,100,90` added. Runs in
`runtime/autopilot/runs/auto-222-1/`: `dc-base` (the batch-38 VPK), `dc-new` and `dc-new-r2` (VPK 0.8.1222, this
branch with the dropped `loosebig` still in, defaults), `dc-off` (0.8.1222 with `loosebig=0 dlsro=0`). All four
reach their 12,500 frames (exit 0), room 0 at 3,373, room 3 at 7,625, back to world 1 at 11,589 in every run.

| run | depth stores left out (`dls` no-store) | of them `dlsro` | loose textures converted (KiB) |
| --- | --- | --- | --- |
| dc-base | 17,979 | - | 138 (110,233) |
| dc-off | 18,151 | 0 | 138 (110,233) |
| dc-new | 18,363 | 376 | 135 (107,161) |
| dc-new-r2 | 18,479 | 376 | 135 (107,161) |

`perf_report.py` dc-base against dc-new: every counter the same in both benchmark scenes (one +20 % on `vu1.kicks`
at 0.03 a frame), so the route repeats and the work the game hands the GPU is unchanged: the depth stores are not
one of the 25 counters. The GPU's submit time per frame did **not** fall in any measurement that counts: the change
that could move it (fewer or smaller 3D scenes) is below.

Host runs: the change is in the Vita backend (`host/vita/vitagl.c`), which the host build does not compile, so the
host's picture hashes cannot move.

## One 3D scene for the shadows (`shring`, #256)

**What it does** (`host/port/gxmrec.c` `shr_plan` / `shr_copy`, the recorder's walk into GXM calls; config.txt
`shring=`, 1 the default, 0 off, 2 a check form). After `hoist` a frame with three shadows reads: chain 1's off-screen
and slot scenes, the 3D target's scene (its main draws and shadow 1's sprite), chain 2's scenes, a 3D scene for shadow
2's sprite, chain 3's scenes, a 3D scene for shadow 3 (the tail). With `shring` the recorder walks the same commands in
another order:

- each capture but the last is followed by a copy of the slot, whole, into a target of its own (chain k's slot
  surface: target `30 - k`, an index the recorder is not using (checked each frame), hidden from the lookups by kind like `shcopy`'s copies): one
  256 x 192 scene of one opaque draw (the `KH1_TFX_COPY` shader at one texel a pixel, no depth, no load);
- the 3D target's draws between the first capture and the tail are held back and drawn, in their order, at the start
  of the tail's scene; each held-back shadow sprite samples its chain's copy, the tail's sprite the slot itself.

So every chain's off-screen and slot scenes come first, then one 3D scene holds every shadow. The captures still draw
into the slot in the game's order: each blends over what the slot holds (`ALPHA` (Cs - Cd) x As + Cd), so a chain
cannot start a slot surface of its own without a copy of what the slot held. A frame is left as it was when a
held-back draw would read something a command it passes writes (its sampled target, texture entry or palette slot; a
sprite's copy when the slot is written between its capture and it), when a passed command touches the 3D target or its
depth, or when the 3D passes differ in size, kind or depth. A capture into the slot's pages at another width (the
339 x 192 capture of the 3D target that ends the room-3 pictures) is not a shadow's and is not counted; `shcopy`
(cmdbuf.c, off by default) gave up those frames for it (its check 3), and it rebuilt the command list (~3 ms a
picture of the GPU thread's CPU, docs/shadow-copies.md), where `shring` only changes the order of the walk.

The backend (`host/vita/vitagl.c`) reads `shring=` from config.txt itself (main.c's parser passes the key on to the
menu's, which ignores it), draws the copies (a DRAW with `keep` 2, its six vertices from `kh1_gxm_shring_v`) and logs a
line every 600 GPU frames: `shring=1: N frames with the shadow chains' sprites in one 3D scene, C slot copies, S 3D
scenes left out; frames left alone by check: ...` (check 1 a frame with no passes or a dropped list, 2 fewer than two captures, the usual,
3 more than five captures; the rest are the conditions above). `shring=2` makes the copies and binds them but leaves every draw where it was (the scenes split as
with 0): it tells a picture change from the copies apart from one from the join.

**Measured** (Vita3K, counters and pictures only; the `dcscene` route; runs in `runtime/autopilot/runs/auto-256-1/`:
`v2-on` / `v2-off` VPK 0.0.69 with `shring=1` / `shring=0`, `fdump=10990,100,4`; `b40-base` / `b40-shcopy` the batch-40
VPK with `shcopy=0` / `1`). All reach their 12,500 frames (exit 0). Per picture over frames 10,900-11,444 (seven
watchdog windows, 236-239 pictures):

| run | 3D target scenes | slot captures | slot copies (`other`) |
| --- | --- | --- | --- |
| `shring=0` | 4.33 | 3.33 | 0 |
| `shring=1` | 2.69 | 3.36 | 1.67 |

The 2.69 left are the frame's first scene (one full-screen blended draw over the picture before), the one scene
with every shadow (97 draws at frame 10,990: 92 + 1 + 4), and the scene after the 339 x 192 capture. `fdump` at
10,990 shows the order: off-screen, slot, copy (target 30), off-screen, slot, copy (29), off-screen, slot, then the 3D
target's one scene binding targets 30, 29 and 3 (the slot) in turn. Per picture this takes out ~1.6 scenes that each
loaded and stored the 678 x 384 colour and depth, for ~1.7 copy scenes that write 256 x 192 colour only. The rest of the
route joins too: frames 4,201-4,322 and 7,696-8,059 (Disney Castle) and 11,683-12,405 (Destiny Islands, where each
picture had 3.0 3D scenes and now 2.7). `shcopy=1` on the batch-40 VPK copied nothing in 10,900-11,300 (check 3 every
frame).

**Pictures.** Vita3K window captures at holds (`hold=` and a script that grabs the Vita3K window by its PID at each
`hold at frame` line) are byte-identical between `shring=1` and `shring=0` at 10,900, 11,000, 11,150 and 11,300 (also
identical to the batch-40 VPK's) and at 4,300, 7,900 and 11,900. At 12,200-12,400 (Destiny Islands, Sora's shadow at
the bottom of the screen) the red channel of a few hundred pixels under the shadow differs by 1 or 2 between any two
runs, `shring=0` against `shring=0` too (1,056 pixels at 12,300 between two `shring=0` runs of nearly the same build;
`shring=2` and `shring=1` differ from `shring=0` by the same amounts): Vita3K's own run-to-run spread there, not this
change.

**Not measured:** the GPU time. Vita3K's timing is not evidence; the hardware A/B is `shring=0` against the default in
the shadow windows of #222 (14,235-14,475, 19,554-19,916). Whether a valid region for the one-draw scenes (item 1
below) would save more cannot be read from counters either: it keeps the scenes and shrinks them, this takes them out
and adds smaller ones; with `shring` there are no one-draw shadow scenes left for it to shrink in these windows.

## What is left (the largest part)

The shadow chains' extra scenes are still there: each still loads and stores the 678 x 384 colour and loads the
depth, for one small draw. What would cut the heavy windows, none of it in this change:

1. **A valid region for the one-draw scenes.** `sceGxmBeginScene` takes a `validRegion`: only the tiles inside it are
   processed (loaded, drawn and stored). The shadow draw covers a small part of the screen, so a region from its
   bounding box would make each extra scene a small fraction of a full one. vitaGL passes `NULL` today
   (`third_party/vitaGL/source/gxm.c` `scene_reset`), so it needs a fork change (an API to give the next scene a
   region) and then the port's bounding box for the scene (the recorder has the draws' vertices).
2. ~~**One 3D scene for all the chains.**~~ Done in #256 (`shring`, below).

3. **The still's texture from the display target.** If the 512 x 512 at `0x0e00` is meant to be the display's
   pixels, binding the display target's texture there removes the 1 MiB conversion a picture (window 1).
4. ~~**The readback at CBP `0x0002`**~~: done in #257 (above).

`dlsro`'s gain is not measured and is likely small; a hardware A/B (`dlsro=0` against the default in the shadow
windows) is only worth it alongside one of the changes above.
