# The GPU thread's uploads into targets (`pendsame=`, `pendunder=`)

Kept out of `docs/native-plan.md`, which is at the repository's 512 KiB limit for one file
(`tools/check_no_assets.sh`). 2026-11-15, `feat/target-uploads`, VPK 0.6.70-0.6.77; config.txt `pendsame=`,
`pendunder=`; host `KH1_HOST_PENDSAME`, `KH1_HOST_PENDUNDER`, `KH1_HOST_PENDLAZY`.

**Measured on the Vita (2026-11-15, VPK 0.6.76 = this branch with main through #91; `build/hw/pr93-*` in the main
checkout; nine runs through `tools/vita/hw_run.sh`, the owner's config plus `renderer=native fps=1 wide=1
skipscenes=0`). Both changes are correct on the hardware and make it slower, so both are now off by default
(`pendsame=0`, `pendunder=0`; `=1` turns each on).**

Means of the watchdog's 2 s windows lying wholly inside a stretch (the method gives PR #90's 0.6.0 figures 25.1 /
24.0 / 18.7 from its logs). Two runs each, alternating; ms are of a 2 s window:

| Traverse Town | First District (4,450-5,700) | pause menu (5,745-6,095) | busier view (6,560-6,950) | 3,000-7,000 |
| --- | --- | --- | --- | --- |
| pictures/s, both on | 25.0 / 25.0 | 24.0 / 24.0 | 18.2 / 18.1 | 24.1 / 24.0 |
| pictures/s, `pendsame=0 pendunder=0` | **25.7 / 25.7** | 24.0 / 24.0 | **18.8 / 18.7** | 24.5 / 24.5 |
| pictures/s, `pendunder=0` alone (one run) | 25.0 | 24.0 | 18.3 | 24.1 |
| GPU thread ms, on | 1,549 / 1,545 | 450 / 449 | 1,757 / 1,756 | 1,314 / 1,311 |
| GPU thread ms, off | 1,506 / 1,507 | 448 / 450 | 1,707 / 1,722 | 1,274 / 1,273 |
| submit ms, on | 1,186 / 1,191 | 1,684 / 1,682 | 1,030 / 1,025 | 1,172 / 1,173 |
| submit ms, off | 1,147 / 1,141 | 1,681 / 1,682 | 988 / 980 | 1,115 / 1,116 |
| CPU's target-upload ms, on | 259 / 260 | 0 | 256 / 262 | 202 / 204 |
| CPU's target-upload ms, off | 257 / 256 | 0 | 230 / 229 | 179 / 179 |
| slot-capture blocks written, on | 8,568 / 8,584 | 0 | 7,154 / 7,105 | 5,232 / 5,222 |
| slot-capture blocks written, off | 52,919 / 52,989 | 0 | 38,894 / 38,358 | 36,236 / 36,177 |
| off-screen blocks written, on / off | 3,741 / 7,510 | 0 | 7,396 / 13,348 | 3,347 / 6,230 |

- **On is 0.7 pictures/s slower in the First District and 0.5-0.6 in the busier view, in both pairs** (runs repeat
  to 0.1, so this is real, not noise); 0.4-0.5 over frames 3,000-7,000. The pause menu and the save's room (29.6 on,
  29.6 / 29.7 off) do not change: within noise. Against PR #90's 0.6.0 baseline (25.1 / 24.0 / 18.7) the off runs
  of this build read 25.7 / 24.0 / 18.8, the on runs 25.0 / 24.0 / 18.2.
- **Why.** The blocks are left out as counted on Vita3K (the capture writes a sixth of its blocks), but a block left
  out costs what a written one did. One First District window: off, 62,328 blocks flushed in 259 ms (4.2 us a
  block); on, 11,962 written and 47,771 not written in 247 ms (4.1 us a block looked at). The test reads the block
  from the frame copy (0.9-1.2 us) and compares it with the kept words, where the write converted and stored it
  (2.0-2.5 us), and the two come out the same a block (where the compare's time goes was not split further). On
  top come the kept copy's own store for each block written, the draws' forgetting and
  `pendunder`'s look at each scene: the GPU thread does 40-50 ms more a window, not less. The estimate below
  (45-70 ms saved) was wrong: it priced a block left out at nothing.
- **`pendunder` adds nothing to `pendsame` in time**: with it off the capture writes 29,264 blocks a window
  where both on write 8,568, at the same 25.0 pictures/s and the same GPU thread (1,545 ms).
- **`subtime=1`, defaults (on), First District**: "begin: target uploads" 367 ms a window (359 scenes), "target
  upload: block list" 27 ms, frame-start wait 277 ms. PR #90's 0.6.0 table has the same step at 240 ms with the
  cuts absent, so the step grew under `subtime`'s own timing as well.
- **Destiny Islands** (`distart=1 frames=9000`, frames 6,000-9,000, one pair): 30.0 pictures/s both ways (the cap);
  GPU thread 1,327 ms on against 1,287 off, the CPU's target uploads 226 ms against 162, capture blocks written
  3,963 against 46,144. The same loss, hidden by the cap.
- **Check modes, `pendsame=2 pendunder=2`, Traverse Town** (the run is slow by design: 12.6 pictures/s): **793,012
  kept blocks compared with the target's pixels, 0 differed; 869,568 blocks' held bits compared, 0 differed;
  869,568 marked blocks read after their scene, 0 with a marker pixel left; 0 written after all.** This is the
  check Vita3K could not make (it does not show a draw in a target's memory): both changes are exact on the
  hardware.
- Every run: `frames: stop` reached, the owner's files restored after the batch (config.txt 147 bytes).
- **What it leaves.** The uploads are still 257 ms a window of the GPU thread in the First District. A cut has to
  avoid reading the block at all: know from the GS side that a block's words did not change since the target last
  got them (a stamp per block set by the GS ops that write it), which `pendstamp` tried at the wrong place (below).
  Not done here.

The rest of this file is the work as written before the Vita runs; its estimate and its "default 1" are superseded
by the above.

Continues the two sections on the submit. **No run on the Vita in this round** (another session owns it): times are
read from the Vita logs of PR #81 / #84 (0.5.21, `subtime=1`) and main's 0.5.0 run (build/hw/main-0.5.0-tt), counts
and pictures are from Vita3K, and the checks that need a target's real pixels are from the host's software
rasteriser. The Vita A/B this needs is listed at the end. Scratch: the worktree's build/tu/ (out of Git): `run.sh` /
`run_ng.sh` (one Vita3K run, with / without `goto=3,0,0`), `agg3.py LOG LO HI` (the new lines per picture),
`hrun.sh` (one host run), `cmp.py`.

**What is left of the uploads into targets after `pendskip`, `pendlazy` and `pendmemo`, ranked** (Traverse Town,
`tt_vita.txt`; Vita ms of a 2 s window from PR #84's step table, First District / busier view; counts a picture from
Vita3K, 0.6.70, frames 4,450-5,700 / 6,560-6,950):

| | Vita ms a window (0.5.21) | a picture (Vita3K) | why it happens | what was done |
|---|---|---|---|---|
| 1. block writes (`pend_write`), all at a scene's begin for its own target since `pendlazy` | 215 / 183 as frame-start flush + scene begin; ~180 / ~150 with `pendlazy` (PR #81: -36) | 894 / 903 blocks: slot capture 767 / 774, off-screen 127 / 129 | below | `pendsame`, `pendunder`: 225 / 130 left |
| 2. block lists (`pend_add`) | 92 / 140 before `pendmemo` (the lists now replayed; not measured on the Vita since) | 69 / 73 uploads, 3,160 / 3,682 blocks pended (256 more outside the target) | every upload into a target's pages pends its blocks | left: a replayed block is five stores |
| 3. frame-start flush | 122 / 108 before `pendlazy` | 0 blocks (`pendlazy` moved them into row 1) | | nothing left |
| (the CLUT readback's walk) | 120 / 112 before `pendskip` | 843 / 517 flushes a window return at once | | nothing left |

Where the writes are asked for, a picture: scene begin for its own target 894 / 903; scene begin for a target it
samples, a texture bind inside a scene, a CLUT readback, the frame's start, blits and the present: 0. In the pause
menu (5,745-6,095) 36 uploads a picture pend 2,452 blocks and **none is written** (nothing draws into or samples
those targets while the menu is up; its shrunk field is the one 256 x 192 upload PR #84 found).

**Why the uploads happen** (`fdump=5000`, one field frame: 67 uploads):
- *Slot capture (0x3600, 256 x 192), 35 uploads a picture.* The game's texture stream: each object's texture is
  loaded at the slot's origin just before its draws (128 x 128: 9, 128 x 64: 7, 64 x 64: 9, 16 x 16 CLUTs: 3, one
  256 x 256, one 256 x 192, ...). None is meant for the target: the texture cache reads them from GS memory. The
  slot's pages are also where each shadow's sprite is drawn (the capture), so the port owes the target those words.
- *Off-screen buffer (0x3A00, 256 x 256), 35 uploads a picture.* CLUTs (16 x 16: 30 in the frame; 48 x 48: 2;
  192 x 64: 1) staged in the pages the shadow casters are drawn into.
- Avoided, merged, smaller, deferred, drawn direct: *deferred* they already are (`pendlazy`); *merged* they are too
  (a block pended by five uploads is written once); *drawing the source directly* does not apply (no draw wants
  them in the target); *smaller* and *avoided* are the two changes below, at the grain of a GS block (8 x 8
  pixels).

**The fact both changes rest on.** A pending block is written with the words the frame copy of GS memory holds,
the frame's last state, whatever point of the frame its upload came at (the GPU thread never sees GS memory as it
was mid-frame). So the same block is written with the same 64 words each time it is pending in a frame, and with
the words of the picture before whenever the same texture was the last through the slot.

**New: `pendsame`** (default 1; 0 = as before; 2 = with its check; 3 = the check with the draws' forgetting left
out). Per target and block the backend keeps the words last written whole (8 KiB a page of the target, allocated
when first written) and whether the target's pixels still are those words. A pending whole block whose words
compare equal is not written. A block is forgotten where a draw could have changed it: every block the draw's
scissor rectangle touches (vitaGL's scissor is exact: the mask bit, not the tile-grained region clip alone); a blit
into the target or a target made again forgets all; a partly written block is forgotten. The GPU's own copy of
pending blocks (`pendgpu`) leaves the same blocks out, and a flush whose every block is held makes no copy scene
and no wait. Vita3K, a picture: **284 / 288 blocks not written (capture 222 / 224, off-screen 62 / 64), 609 / 615
written**: every block written is then drawn over (forgotten 610 / 615), the ones under the shadow's sprite.

**New: `pendunder`** (default 1; 0 = off; 2 = with its check). The capture's sprite (128 x 128 or 196 x 162 of the
256 x 192, scissored to that) is drawn with FBMSK 0x00000001 through the frame read (fetch 2): it keeps red's
lowest bit of the target and replaces every other bit. A held block that a draw with kept bits M goes over is no
longer forgotten but held *under M*: its pixels still are its words in the bits M (a draw that keeps nothing, or
not all of M, forgets it). A pending block held under M, with the same words, is not written when the scene about
to begin on its target starts with a draw that
(a) covers every pixel of the block: six vertices that are two triangles making a rectangle (each has three of its
corners, the two lack opposite ones), the block inside it by a pixel or more and inside the scissor rectangle; no
depth buffer, no stencil, no blend, no alpha test or discard, the whole colour mask, depth within 0 .. 1, target
scale 1;
(b) keeps no bit outside M;
(c) has nothing read the target between the scene's begin and the draw (only programs, uniforms, the region,
texture uploads and textures other than the target itself).
With the write the pixel becomes the word and then (sprite & ~M) | (word & M); without it, it becomes
(sprite & ~M) | (pixel & M), and the pixel's bits M are the word's: the same. If that first draw is not made after
all (one of the backend's skipped draws) the blocks left out are written at that point (`paid` on the log line: 0
in every run). Vita3K, a picture: **385 / 480 more blocks not written; 225 / 130 written** (capture 161 / 66: the
ring of blocks on the sprite's edge and a texture's first time; off-screen 64 / 64).

| a picture (Vita3K) | First District | busier view |
|---|---|---|
| blocks written, 0.6.0's defaults | 894 | 903 |
| with `pendsame` | 609 | 615 |
| with `pendsame` and `pendunder` | 225 (-75 %) | 130 (-86 %) |

**Estimate of the Vita time saved, and its basis.** Main's 0.5.0 Vita log in Traverse Town samples the write of a
whole block: 1.3 us reading it from the frame copy, 2.4 us converting and storing it into GPU memory, 3.3-3.5 us
a block over the whole flush. PR #84's windows have 43.9 / 30.2 pictures, so 39.2 K / 27.3 K blocks were written a
window (PR #81 counted 39 K) and 29.4 K / 23.3 K of them are now kept. A kept block still costs a compare of its
256 bytes with the kept words (the read from the frame copy stays, a second read of cached memory is added), so
what a kept block saves lies between the store alone less the compare (~1.5 us) and the store (2.4 us): **about
45-70 ms a window in the First District, 35-55 ms in the busier view**, of a submit of ~1,000 ms there and of the
~180 / ~150 ms these writes cost. Each block still written pays one 256-byte copy more (9.9 K / 3.9 K a window,
~3 ms). Where the GPU thread is the limit (the busier view: ~60 of 62 ms a picture) that is 2-3 % of the picture
time. Not measured: this is arithmetic on an older build's sample, and the frame copy's reads have changed since
(kept blocks copied when read, notes); the Vita A/B below is what settles it.

**Tried and removed: a compare once a GPU frame** (0.6.72, `pendstamp`: a block compared with the frame copy
earlier in the same GPU frame taken as the same without a second compare). Vita3K: **0 blocks** in either stretch
took it: a block is pending at most once in a GPU frame here. Not in the tree.

**Looked at and left.**
- *The off-screen buffer's 64 blocks a picture*: CLUTs under the shadow casters, which are drawn with the same
  FBMSK (they are held under it) but as native meshes with a depth buffer: no covering draw to prove.
- *The capture's edge ring*: the blocks the sprite's rectangle covers only in part (a 128 x 128 sprite at
  (64, 64): 60 of its 256 blocks; more for 196 x 162, whose rectangle starts at pixel 30). Skipping them needs
  the write of only the uncovered pixels: a partial write, the slow path.
- *The pended blocks' bookkeeping* (3,160 / 3,682 `pend_block` calls a picture, replayed from `pendmemo`'s
  lists): not timed on the Vita since `pendmemo`; `subtime=1`'s "target upload: block list" step in the A/B below
  says whether it is worth a per-upload shortcut.

**Evidence, and what it does not cover.**
- *Vita3K cannot see a draw in a target's memory.* The read-back checks (`pendsame=2`: every kept block's pixels
  against its words; `pendunder=2`: the kept bits, then a marker in the other bits that the covering draw must
  replace) read the target's memory, and in Vita3K a target the GPU drew into does not come back to guest memory:
  `pendsame=3` (no forgetting at all, which must leave stale blocks) reported 0 of 1,196,249 kept blocks different, and
  `pendunder=2` found its marker still in every one of 669,908 blocks after their scene. So in Vita3K those two
  counts say nothing about draws (0 of 538,948 and 0 of 669,908 kept blocks differed in the bits compared, which
  only shows the CPU's own writes are consistent). **On the Vita the target's memory is the GPU's surface, and
  the same check modes are real there** (run 4 below).
- *Vita3K pictures* (what it does show: the picture the GPU makes from CPU writes and draws together). Window
  captures inside `hold=4600,5200,5760,6400,6900`, defaults against `pendsame=0 pendunder=0`, compared pixel by pixel (the fps
  counter left out), between runs whose room jump landed on the same frame (it lands on 2,836 to 2,844 from run
  to run, as PR #84 found). **First District: 0 pixels differ at all five holds (the field with its shadow passes,
  and the pause menu at 5,760)**, with 0.6.73 (the clean build of this tree; jump at 2,837: one default run against
  two off runs) and with 0.6.71 (the same vitagl.c; jump at 2,836); 0.6.73's second default run jumped at 2,836
  and equals 0.6.71's default and off runs of that frame at 5,760 and 6,400. **The save's own room (no `goto`;
  End of the World, 0.6.71): 0 pixels at all five.** Every run: `7000 frames: stop`, 0 skipped draws, `pendunder`
  paid 0.
- *After main was merged in (#80, #88, #90; VPK 0.6.74, vitaGL `8284ffd`)* both were run again. Vita3K: the default
  run and a `pendsame=0 pendunder=0` run with the same jump frame (2,837) differ by 0 pixels at all five holds; seven
  runs, each `7000 frames: stop`. Host, a full rebuild: Traverse Town 74 hash lines and Destiny Islands 60, identical
  on and off (444,524 / 214,632 blocks kept, 303,884 / 415,968 kept under a covering draw, 0 paid).
- *The host's software rasteriser* (tests/host/gxm_mock.c under host/vita/gxm.c, where a target's memory is what
  the draws left). gxm.c carries the same two changes (`KH1_HOST_PENDSAME`, `KH1_HOST_PENDUNDER`), and for these
  runs `pendlazy` as vitagl.c has it (`KH1_HOST_PENDLAZY=1`: no frame-start flush, and a scene's begin writes only
  its own targets' blocks; default 0, gxm.c as it was), without which no block is still pending at a capture's
  begin. Routes: Traverse Town's First District (`tt2_en.txt`, `KH1_HOST_GOTO=3,0,0`, 5,600 frames) and Destiny
  Islands (`shop_en.txt`, `KH1_HOST_GOTO=1,3,10`, world 1 room 3, 4,600 frames), `KH1_HOST_VITALIKE=1`, a picture
  every 151st frame from 3,000 (`KH1_HOST_GXM_HASH=1`: the display and the 3D target hashed).
  - *Pictures on and off* (`KH1_HOST_PENDSAME=2` with `pendunder` on, against `KH1_HOST_PENDSAME=0
    KH1_HOST_PENDUNDER=0`): **Traverse Town 18 pictures (frames 3,019-5,586), Destiny Islands 11 (3,019-4,529):
    every display and 3D target hash identical** (half of them are a 30 fps room's repeat frames, whose hash is
    the targets as the frame before left them). In the "on" runs 444,524 / 214,632 blocks were kept by `pendsame`
    and 303,884 / 415,968 under a covering draw; the check compared **748,408 / 630,600 kept blocks with their
    target's pixels (in the bits held): 0 differed**; 0 paid.
  - *The covering draw* (`KH1_HOST_PENDUNDER=2` with every frame rasterised over a stretch: the marker): over
    frames 3,985-4,000 of Traverse Town and 3,485-3,500 of Destiny Islands **1,372 / 3,360 blocks were marked and
    read after their scene: 0 with a marker pixel left**; two longer stretches (4,000-4,030, 3,600-3,630) printed
    no failure either (their counts fall after the last counter line).
  - An earlier pair with gxm.c's own flush order (every pending block at a scene's begin, so only `pendsame` is
    reached): 5 and 4 pictures identical, 110,394 / 95,640 kept blocks compared, 0 differed.
- Not covered: fights with particle textures streamed through the slot (the Dive's put path, `pendgpu`'s copy
  scene: the code path is the same test, exercised in Vita3K only when a target's scene is still in flight), the
  other worlds, and anything on the real GPU.

**The Vita runs this needs** (VPK 0.6.73 is this branch; each pair alternating, twice):
1. Traverse Town, `tt_vita.txt`, `frames=7000 renderer=native fps=1 wide=1`: defaults against `pendsame=0
   pendunder=0`. Read the GPU thread's ms, the submit's ms and pictures/s in the First District (4,450-5,700) and
   the busier view (6,560-6,950), and the "uploads into targets written by the CPU" line (ms and blocks).
2. The same pair once with `subtime=1` (the "begin: target uploads" and "target upload: block list" steps).
3. One switch at a time: `pendunder=0` against the defaults (what `pendsame` alone gives).
4. **`pendsame=2 pendunder=2` once on the same route**: the `pendsame` line's "kept blocks compared ... differed"
   and the `pendunder` line's "held bits ... differed" and "marker pixel left" must all be 0 (the marker run draws
   garbage if the covering test is wrong, so it is its own picture check; it waits for the GPU at every kept
   block, so its speed says nothing).
5. Destiny Islands, `distart=1 frames=12000`, frames 6,000 on: defaults against `pendsame=0 pendunder=0`.
6. By eye with the defaults: shadows under the party in the First District and on the beach, a fight with magic,
   the pause menu opened and closed.

## pendid: a held block known by its source's identity, with no read (2026-11-15, port branch `feat/precomputed-draws`, VPK 0.0.153, config `pendid=`)

The cut the section above names ("know from the GS side that a block's words did not change ... without reading
it"). At the horizon (0.0.152, `pendsame=0`) the CPU's target uploads are `begin: target uploads` 209 ms + block lists
27 ms a window (slot capture 35,842 blocks, off-screen 5,236), ~12 % of the graphics thread.

- **gsmem.c:** each frame-copy note (`snapsrc`: a block whose bytes wait in a source, renderer B's model data by
  `texsrc`) gets an identity, `snp_key[b]`: the source address, row and format with the binding's sample and tag (a
  model loaded again at the same address is bound again with another sample). It survives a reader decoding the note
  (the copy's words are then the source's) and goes when the page is copied from GS memory again.
  `kh1_gsmem_snap_src_key(b)`, 0 for a block whose words are the copy's own. Every format, not only CT32 (renderer B's
  textures are mostly T8 / T4, which `pendsrc`'s `kh1_gsmem_snap_src32` does not give).
- **vitagl.c (`pendid=1`, with `pendsame=1`):** `ps_store` keeps a written block's identity (`ps_kp`) instead of its
  256 bytes (`ps_ok | 16`), and `ps_test` holds such a block when the copy's block has the same identity: no frame-copy
  read, no decode, no compare. A block with no identity keeps its words as before. `pendid=2` is the check: the words
  kept and compared as before, every matching identity counted (`pendid_bad`: it said the same, the words differed).
- Log: `pendid=N: written kept by identity, held by it, identity moved; check mode: matched compared, differed; the same
  words with no identity`.

Vita runs: first the check (`pendsame=1 pendunder=1 pendid=2`), then the A/B against 0.0.152's `pendsame=0`.

**0.0.153 at the horizon, the check (`pendsame=1 pendunder=1 pendid=2`):** exact: **42,237 identities that matched
compared with the words, 0 differed** (the picture right, the user). But they cover too little: a window holds ~31,700
blocks (pendsame 14,867, slot capture 12,320 / off-screen 2,547; pendunder 16,800) and only **~1,500 a window have an
identity**; **30,170 a window are the same words with none**. Their words are GS memory's own: the source blocks
were stored into GS memory before the take (a reader, the texture cache, read them), or came from uploads not bound to
a source (texsrc binds 1,238 uploads a window). As it is, pendid saves ~5 % of the compares: not worth turning on.

**What would cover them:** gsmem.c already keeps a version a block (`blk_ver`, set by `STORED` with every store of
whole words); an unchanged upload taken by its sample stores nothing and leaves it. The frame copy could keep each
copied block's version, and the identity of a block with no source be its version: the same version, the same words.
The pixel-level stores (`TOUCHED` alone: lines 276-367, 754) would have to bump the block's version too. Not done.

**pendid, second step (0.0.154): the copied block's content version.** gsmem.c's `blk_ver` already is a content
version: a store that changes bytes takes `ver_now` (`STORED`, `st32_was`, the band uploads, local copies, kept and
source blocks), one that puts the same bytes back keeps it. The frame copy now keeps each copied page's 32 versions
(`snap_bv`) and moves `ver_now` on at each take, so any store after the copy leaves a newer version.
`kh1_gsmem_snap_src_key` answers a source note's key as before, else the copied version's: the same key, the same
words. The Vita check again (`pendsame=1 pendunder=1 pendid=2`): the matched identities should now be most of the held
blocks, 0 differing; then the speed A/B with `pendid=1` against `pendsame=0`.

**0.0.154, the check:** exact again (217,103 identities compared with the words so far, **0 differed**), but only
~4,000 a window matched, ~26,000 the same words with none. The slot's blocks pass several textures a frame (A, B, ...)
and end it on the same bytes as the frame before, so their version moves each frame. **0.0.155:** the copy also keeps
each block's content hash where gsmem.c has it (`blk_h0 / blk_h1` while `blk_hok`: the whole-block uploads hash as
they store; any store that changes a byte clears it), and the identity is the source note's key, else the content
hash, else the version.

**0.0.155, the check:** **~31,300 identities matched a window (951,237 so far), 0 differed; 0 the same words with no
identity**: every block pendsame / pendunder hold is now known by its identity. Next the speed run (`pendid=1`).

**0.0.155, the speed run at the horizon (`pendsame=1 pendunder=1 pendid=1`, `subtime=1`) against 0.0.152
(`pendsame=0`), the last windows of each:**

| | 0.0.152 | 0.0.155 pendid=1 |
| --- | --- | --- |
| pictures a 2 s window | 35 (17.5 a second) | **37 (18.5 a second)** |
| `begin: target uploads` | 207 ms (578 scenes) | **150 ms** (610) |
| `target upload: block list` | 27 ms | 24 ms |
| submit a frame | 31.8 ms | 29.5 ms |
| threads: game / gs worker / gpu | 1,741 / 976 / 1,961 ms | 1,790 / 1,091 / 1,959 ms |

pendid: ~10,000 blocks a window written (their identity kept), ~33,000 held by identity with no read, 0 whose identity
moved. **+1 picture a second**, the picture right (the check run before it: 0 differed). Less than the 150 ms
estimated: what is left (~150 ms for ~43,000 blocks looked at) is the written blocks (~10,000) and the per-block
bookkeeping of the held ones; not split further yet.

**Defaults (2026-11-16):** `pendsame=1 pendunder=1 pendid=1` on the Vita (vitagl.c). The host's stand-in (gxm.c,
for the picture checks) keeps its own defaults and has no pendid.
