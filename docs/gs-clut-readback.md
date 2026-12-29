# The CLUT readback wait (Second District, 2026-11-23)

## What the logs show

In 0.0.211's Traverse Town Second District (w3r2), the GS worker waits ~849 ms a window for the GPU thread, which is
busy the whole window. Its submit is 1,461 ms. Of that, **622 ms is `gpu waits ... for CLUT readbacks` (48, one a
picture)**, and `gpu ops: pal readback 625 ms`.

Every room has about one CLUT readback a picture that `rbcache` cannot keep, because the target was drawn since.
Each waits for the scene that last drew its target (`vitagl.c` `KH1_GXM_PAL_READBACK`, `wait_scene` at 2). When the
GPU runs a picture behind, that wait is the rest of the picture before.

Per-window averages:

| room | readback wait |
|---|---|
| island (w1r5) | 24 ms |
| Darkside (w1r8) | 193 ms |
| Second District (w3r2) | 262 ms average, 622 in a heavy window |

[disney-castle-gpu.md](disney-castle-gpu.md) found the same readbacks in Disney Castle: two CLUTs (alpha ramps) at
CBP `0x0000` / `0x0002` in the display target, read every picture with the same entries.

## rbstale (config `rbstale=`, default 1)

A CLUT read back with the same 256 entries 4 times in a row (keyed by target, CBP, key and size) is taken from the
palette buffer that holds them, with no wait. The streak breaks in two ways:
- **Later check, no wait.** Once the GPU is past the scene that take would have waited for, the four blocks are read
  and hashed. A different hash makes the next readback wait and read. That covers a real change, and a later scene
  drawing over those pixels since.
- **Forced read.** Every 8th take waits and reads as before.

A read whose entries differ ends the streak. On a change, the CLUT can be one picture late. With the forced reads,
it is at most 7 pictures late if the later checks never ran.

The log line is `rbstale=1: N CLUT readbacks taken ... with no wait, N checked after (N differed), N forced reads`.
Compare `gpu waits ... for CLUT readbacks` against 0.0.211.

The host has no vitaGL backend, so the Vita is the check: the picture (fades, the HUD's ramps) and the waits.

## 0.0.212 on the Vita (2026-11-23, Second District with the Guard Armor fight)

w3r2, 119 windows, against 0.0.211:

| | 0.0.211 | 0.0.212 |
|---|---|---|
| fps | 25.3 | 26.5 |
| readback waits a window | 262 ms (28) | 155 ms (19) |
| GPU thread submit | 1,248 ms | 1,095 ms |
| game waits for the GS worker | 625 ms | 471 ms |

No check differed, and no picture fault was reported.

Window by window the split is clear:
- **Quiet stretches:** ~14-16 reads and ~100 taken a window, with waits near 0.
- **The Guard Armor fight:** 60-120 *reads* a window and 0 taken. The CLUTs change every picture, so no streak forms.
  The waits come back, up to 440 ms.

Those CLUTs are animated, and `rbstale` cannot take them. To know whether the GPU draws them or the CPU uploads them
into the target (which the CPU could read without the GPU), the next run uses `fdump=15000,900,30` in config.txt.
That writes each readback's CBP, target and blocks, every 15 s from frame 15,000 (backup `config.txt.bak-prefdump`).

## The fight's CLUTs (fdump, 0.0.218, 2026-11-24)

`fdump=11000,600,10` on the Vita caught ten pictures of the fight. Every readback in them is one of two CLUTs, both in
the display target (FBP 0, FBW 8):
- **CBP `0x0000` (slot 200):** blocks at (0,0) (8,0) (0,8) (8,8).
- **CBP `0x0002` (slot 202):** blocks at (0,8) (8,8) (16,0) (24,0).

They are the same two CLUTs as in Disney Castle ([disney-castle-gpu.md](disney-castle-gpu.md)). There they held alpha
ramps; in the fight their entries are the picture's top-left pixels (alpha 0x80, dark RGB), so they change every
picture. Each picture reads them once, during the 3D target's scene, and `rbcache` keeps them for the ~8 more readbacks
of that picture. Each read waits for the scene that last drew the display target, the picture before, so the CPU
stops overlapping the GPU. In 0.0.218 the fight's windows ran 45-50 pictures (of 60) with 300-990 ms of these waits.

**rbdisp** (config `rbdisp=`, default 0): a readback from the display target reads its blocks as the memory holds them
then, with no wait for the scene that last drew it; only the wait for the ring's next palette buffer stays. The entries
can be the picture before's, or part of it. In Disney Castle a wrong slot 114 never changed the picture (#257), so these
CLUTs' entries may not reach the screen. The `rbstale=` log line counts `rbdisp`'s reads. Check the fight's waits and
pictures, and its look, against 0.0.218.

## 0.0.219 on the Vita (rbdisp=1, 2026-11-24)

The fight's last 70 windows against 0.0.218:

| | 0.0.218 | 0.0.219 |
|---|---|---|
| pictures a window (of 60) | 51.2 | 52.2 |
| CLUT readback waits | 304 ms | 0 (98 reads with no wait a window) |
| waits at the frame's start | 22 ms | 201 ms |
| waits for uploads into targets | 98 ms | 248 ms |
| GPU thread submit / of it waiting | 1,258 / 424 ms | 1,275 / 449 ms |

The readback wait is gone, but the same time is now spent waiting at the frame's start and for the CPU's uploads into
the off-screen target. The total wait barely moved, so the GPU itself is the limit in the fight: whatever sync point
comes first waits for it. Next run: `gputime=1`, to see which scenes take the GPU's time (the off-screen passes, 264
scenes and ~900 draws a window, each scene loading its colour and depth, are the first suspect).

## gputime=1 in the fight (0.0.219, 2026-11-24)

The GPU is busy ~2,000 ms of each 2 s window in the fight, so it is the limit. The 3D target takes 1,100-1,200 ms of
that, ~23 ms a picture (10-20 ms before the fight).

The fight's pictures each open the 3D target ~5 times (200-300 3D scenes a window against 60 before it). A dump of one
picture (0.0.218's fdump) shows why. Each shadow, of Sora and each piece of the Guard Armor, is:
1. an off-screen scene (3a00, 256 x 256, colour and depth loaded),
2. a slot capture scene (3600, 256 x 192, loaded),
3. a 3D target scene of **one draw** that loads the 678 x 384 colour and depth and stores them again.

Only the first 3D scene (~150 draws) and the last (~50) are real. The four one-draw scenes between them each cost a
full load and store of the 3D target. The next step to look at: keep the 3D target's scene open across the shadows,
which needs each shadow's off-screen and slot buffers kept apart (they are reused within the picture) so their scenes
can run before the 3D scene.

The user saw slight texture faults in this run (rbdisp=1). rbdisp reads the display's pixels with no wait, so it is the
likely cause; it gained ~1 picture a window, the GPU being the limit. Back to rbdisp=0 on the Vita.

The reorder already exists: `shcopy=` ([shadow-copies.md](shadow-copies.md), 2026-11-16). It copies each capture but
the last into a target of its own, so `hoist` can put every shadow's passes ahead of the 3D scene. It has been off
since the 0.0.158 pair, where the GPU thread's CPU work was the limit and the GPU had room. The fight is the case that
doc left it for: the GPU busy the whole window. Next run: 0.0.219 with `shcopy=1` (rbdisp=0, gputime=0). Compare the
fight's pictures a window, its 3D scenes a picture (~5 before), and the `shcopy=1` watchdog line's checks (more than 5
captures in a frame is check 2).

## Where the GPU thread's time goes in the fight (0.0.233, 2026-11-27)

Room 3:2 (Second District with the Guard Armor fight), 91 windows of 0.0.233's log, means a window. The GPU thread runs
1,556 ms of CPU a window (`threads`), at 54.6 pictures; with `recthread=0` that is the recording (705 ms of wall time)
and the submit (1,027 ms of wall time, ~86 frame ops). The GS worker waits 466 ms a window for it in its frame op.

**The submit by op** (`gpu ops:`, ms a window and calls):

| op | ms | calls | what |
| --- | --- | --- | --- |
| draw | 295 | 11,933 | ~25 us a draw, vitaGL's own work per draw |
| begin | 205 | 798 | of it ~189 ms the flushes of pending uploads into the scene's own target (`upstamp=` line: 105 flushes, 189 ms) |
| texture | 100 | 9,531 | ~10 us a bind |
| pal readback | 91 | 928 | 80 of it the `gpu waits ... for CLUT readbacks` (15 waits, ~5 ms each: the display target's two CLUTs above) |
| end | 87 | 798 | `glFlush` and the fences, ~110 us a scene |
| target upload | 44 | 4,232 | the uploads noted (`pend_add`), not written |
| the rest | ~205 | | programs, uniforms, the vertex copy, the passes' bookkeeping |

**By pass** (`gpu passes`, submission time): 3D 439 ms (62 scenes, 10,570 draws), off-screen 212 ms (245 scenes, 870
draws), slot capture 162 ms (245 scenes, 245 draws), other 39 ms (192 scenes), display 20 ms. Each picture draws ~4.5
shadows, and each shadow is an off-screen scene (~3.5 draws), a slot capture scene (one draw) and (`shcopy=1`) a copy:
~1.7 ms of the GPU thread a shadow, ~410 ms a window. The 3D target is ~1 scene a picture now (shcopy's hoist works).

**The shadows' scenes are mostly the uploads into their targets.** At each shadow scene's begin the CPU writes the
blocks pending in its own target: ~20,200 blocks a window (slot capture 11,900, off-screen 8,250) in 133 ms
(`uploads into targets written by the CPU`, ~6.6 us a block), and pendgpu draws another ~8,900 through its staging copy
and an extra GXM scene each (`vglBindSharedDepthBuffer` marks the framebuffer dirty, so its copy is a scene of its own).
`upstamp` already leaves ~29,000 blocks a window out (the target still holds them); the rest it cannot leave out,
because each shadow's draws go over the blocks the game uploaded before it. Those uploads are the same images every
time: `small uploads on the gs worker` counts ~530 16 KiB and ~50-100 64 KiB uploads a window, all but a few unchanged.

## pendkeep (config `pendkeep=`, default 1; 2026-11-27)

The CPU converts each such block once, into a **kept copy** of the target (a target of the same size, never drawn
into), and records the id it was written with (upstamp's three words, `kh1_gsmem_snap_id`, and CT24). A pending block
whose id a kept copy already holds at its place is not written at all: it becomes a quad from that copy. The quads are
drawn as the scene's **first draws** (no blend, depth, stencil or scissor; `state_reset` after), so they cost no extra
GXM scene the way pendgpu's copy does. Up to 4 copies a target (`PK_N`), made only when every made one is still read
by a scene in flight; a block no copy holds is written into the least recently used copy the GPU is done with, then
drawn from it. With no free copy, the flush goes the way before (pendgpu, or the CPU after a wait).

Where it applies (`vitagl.c` `pend_keep_target`, `pk_draw`, `pk_pay`; the flush in `pend_flush_sel`):
- only the flush at a scene's begin for its own target (`pend_site` 1), every pending block of it whole and inside
  (since #520 also with others: "pkpart" below);
- not for a scene with a CLUT readback, a blit, an upload into a target, or a bind of its own target (any of those
  could see the target before the quads); not for a target at another resolution scale (as pendgpu);
- upstamp's and pendunder's tests run first, as before: a block the target holds is left out the same way;
- if the scene does not begin after all (the shared depth allocation fails), the blocks are written by the CPU after
  the target's last scene (`pk_pay`), and the next begin does the same for anything left.

The target's memory and the kept copies are both only written by the CPU when no scene in flight uses them, and the
copies' pixels are the same `pend_px` values the CPU would write, sampled at texel centres with GL_NEAREST (pendgpu's
own copy, `pend_gpu_draw`). The pictures should not change.

`pendkeep=0` is the path before exactly (the hook returns before touching anything). **`pendkeep=2`** compares every
block about to be drawn from a copy with the words it stands for (the frame copy's, or its source's rows) and counts,
logs (the first 16: `kh1-vgl: pendkeep check`) and writes again a block that differs.

The log line, a window:
`kh1-vita: pendkeep=1: N blocks drawn from a kept copy with no CPU write, N written into a copy, in N flushes (N quads,
N ms on the GPU thread); left to the path before: N flushes no copy was free for, N with a block not whole or outside,
N scenes that see their target; N copies made so far, N blocks written after all (the scene did not begin); check mode
(pendkeep=2) so far: N compared, N differed`.

**What to look for on the Vita (0.0.234, the fight):** the `pendkeep` line's "drawn from a kept copy" near the ~20,000
blocks `written by the CPU` was in 0.0.233, with "written into a copy" small (only new contents); the line `uploads into
targets written by the CPU` falling from 133 ms toward 0, the `upstamp=` line's flush time from ~189 ms, and `gpu ops:
begin` from ~205 ms; `uploads into targets the GPU wrote (pendgpu=1)` should fall too (fewer extra copy scenes). The
gain is GPU-thread time, ~150 ms a window at best of the 1,556; the shadows' pictures (Sora's and the Guard Armor's)
must look as before. A run with `pendkeep=2` once: "differed" must stay 0. CDRAM: each copy is the target's size
(256 x 256 and 256 x 192 here, ~250 KiB each, at most 4 a target); watch `vitaGL memory free`.

Not done here (the rest of the 1,556 ms): the draws themselves (295 ms, vitaGL's per-draw work), the CLUT readback
waits (80 ms; rbdisp=1 removed them but showed texture faults in 0.0.219), and the shadows' three scenes each (fewer
scenes a shadow, shadow-copies.md's last paragraph). The host has no vitaGL backend, so `pendkeep` is checked by the
Vita toolchain's compile and the host selftest only.

## 0.0.234 on the Vita: pendkeep works, the GPU thread does not fall (2026-11-27)

Room 3:2, 93 windows, means a window, 0.0.233 → 0.0.234: pictures 54.6 → 54.7; GPU thread 1,561 → 1,555 ms; CPU writes
into targets 133 → 20 ms; `gpu ops: begin` 205 → 180, draw 295 → 304, pal readback 91 → 100; pendkeep 18,098 blocks a
window from kept copies (5,234 quads), 4 written into a copy, check 0. No visual problem reported. pendkeep's own timer
(the pass over the blocks in `pend_keep_target`, not the quads' drawing) was **95 ms**: the writes went, the per-block
work stayed.

**Is the submit GPU-bound? No.** `gpu: 1,017 ms submitting (97 ms of it in 19 waits for the GPU)`; `framewait`: 42 of
55 frames submitted while the frame before was still drawing, yet waits for it ~3 ms. The GPU keeps up; the thread is
CPU work. Threads (CPU a window): game 1,219 (core 0), GS worker 1,106 (core 1, with sound mix 415 beside it), GPU 1,555
(core 2; 1,758 ms of wall time: recording 722 + submit 1,036, ~200 ms preempted). Core 3 is refused to the app.

Where the 1,555 ms go (0.0.234, ops resolved on its ELF: recording ops at offset 0x39000, `r_frame` = 81148501):

| part | ms a window | count | note |
| --- | --- | --- | --- |
| recording: `r_nat_dir` (native draws) | 468 | 8,878 | the joins' tests and joins 212, batcher and new commands 119, records' assembly 73, fold 30, matrices 22 |
| recording: `r_prim_c` / `r_state_c` / `r_strip_c` / `r_nat_dend` | 112 / 54 / 39 / 31 | | the GS path |
| submit: draw | 304 | 12,586 | ~24 µs each |
| submit: begin / end | 180 / 95 | 862 scenes | begin holds pendkeep's 95 and the quads; ~16 scenes a picture |
| submit: pal readback | 100 | 922 | ~80 of it waiting for the GPU (108 read, the rest kept) |
| submit: texture / target upload / programs / uniforms | 97 / 45 / 15 / 8 | | |

By pass (submission time): 3D ~440, off-screen 214 (265 scenes), slot capture 140 (265), shcopy's copies 44 (213),
display 20. A scene with one draw and no uploads (the copies) costs ~0.2 ms; the slot capture's ~0.33 ms more each and
the off-screen's ~0.5 ms more are their uploads (the flushes: `upstamp`'s line, 108 flushes 158 ms a window) and their
draws.

The joins' 6,976 "after another command" refusals a window are 6,762 CLUT commands between two draws: a palette slot
change with no GPU work (the slot already holds it). Those draws cannot join while a draw binds one palette
(`vglTexturePalettePointer`); the palette cache already keys slots by their entries, so the slots differ in content.
Joining them needs the palette chosen in the shader (an index texture plus a palette row), a larger change left out
here.

## pkmemo (config `pkmemo=`, default 1; 2026-11-27, for the VPK after 0.0.234)

The pending blocks of the slot capture and the off-screen buffer are the same ones with the same ids every frame (one
flush each a frame: 108 a window, ~500 blocks each, ~1.46 ms a flush with the tests). `vitagl.c pk_replay`: a pendkeep
flush that went the whole way is kept per target (the blocks in pending-list order, each one's id and CT24 bit, the copy
it was drawn from, and the quads per copy). The next flush of that target replays it when:

- the target's pending blocks are the kept ones, in the same order, each whole, not `pendlazy`-suspect, with the same id;
- every copy the quads read has had no id changed since (`PkCopy.gen`: bumped by a write into the copy, its ids reset
  for a new size or place, a copy made again, or pendkeep=2's check clearing one);
- the target has the same FBP, FBW and size.

Then the only per-block work is clearing the block's pending bit and owing it (`pk_owed`, for `pk_pay` if the scene does
not begin); the quads are the kept ones, drawn by `pk_draw` as before. Anything else goes the whole way and keeps the
new result.

With pkmemo on, pendkeep's flushes also leave out `ps_test` / `ps_store` (upstamp, pendunder): every block of the target
is drawn from a copy, including the ~26,000 a window pendunder left out under the capture's sprite (the sprite keeps
only red's lowest bit, and the quad puts the right words in every bit, so the pixels are the same). The target's held
blocks are forgotten as they are drawn over (`ps_forget_block`), so a later flush through the path before writes them.
The first frame writes those blocks into a copy once; after that they are hits.

- `pkmemo=0`: pendkeep as in 0.0.234. `pkmemo=2`: each replayed block is checked first: the copy must hold its id at
  its place, and with `pendkeep=2` too its pixels must be its words; a failure is counted, logged (`kh1-vgl: pkmemo
  check:`), and the flush goes the whole way.
- Log, each window: `kh1-vita: pkmemo=N: R pendkeep flushes replayed (B blocks with no per-block work), K kept from the
  whole way; not replayed: D other blocks or ids, G a copy or the target changed; Q ms drawing pendkeep's quads; check
  mode (pkmemo=2) so far: C blocks checked, X not held by their copy`.
- The host has no vitaGL backend: compile-checked with the Vita toolchain only.

**What to look for on the Vita:** `pkmemo` R near pendkeep's flushes (~108 a window) and D / G small; pendkeep's
`ms on the GPU thread` from ~95 to ~15; `pendkeep`'s "written into a copy" a few hundred blocks once (the first frames),
then ~0; `gpu ops: begin` down by about the same; `Q ms drawing pendkeep's quads` (new: the quads' cost, which pkmemo
does not change). The shadows must look as before. One run with `pkmemo=2 pendkeep=2`: X must stay 0. Expected gain
~80 ms a window of the GPU thread (~5 %); with `upstamp`'s other flushes it is at most the 158 ms the flushes take.

## pkpart: blocks uploaded in part (config `pkpart=`, default 1; #520)

**The cost.** `pend_keep_target` gave a target's whole flush back to the CPU when one pending block was not whole. In
world 2 room 5's last shot three such blocks sent ~230 off-screen blocks a picture to the CPU (2.35 ms of 37 on the
console, 0.8.303). The CPU's way also waits for the target's last scene when the GPU still has it. On the 0.8.312
console:

| run | refused flushes | CPU writes in those windows | waits for the off-screen target's own scene |
| --- | --- | --- | --- |
| di3 | 1,899 | 1,276 ms | 9 (23 ms) |
| tt-2 | 717 | 900 ms | 16 (89 ms) |
| f8-1 (`goto=1,8,20`) | 1,397 | 6,093 ms | 235 (1,194 ms) |

By the code, only a refused flush, or one no copy is free for, can make that wait: the kept copies' way waits for nothing.

**Which upload.** In the shot each one is an 8 x 2 PSMCT32 upload with BW 1: the 16-colour palette of a particle
effect's picture. The sender is `func_00180b40` (`decomp/src/ppp/pppsys.c`, named by `gsprov=1`), which puts the palette
where the effect's own pictures are, from BP 3d40 up. The game reuses that memory as an off-screen target (fbp 1d0,
256 x 256), so the palette covers words 0-15 of a block of it (seen at BP 3d60, 3d64, 3d68, 3d80, 3da4, 3da8, 3dc0 and
3de0). Of the uploads of that frame and the one before, only the palette's held the block, so no whole upload overlaps
it. A 256-colour palette from the same function is 16 x 16, four whole blocks. Traverse Town, di3 and f8 have the same
upload, one block a picture (tt: BP 3d88 and 3dc8; di3: 3d70 and 3d90; f8: 3d60, 3da0, 3dc0 and 3de0).

**What happens now.** A block uploaded in part goes by the kept copies too:

- Its uploaded words are written into the copy, and its quads cover those pixels alone (`pk_rects`: an 8 x 2 CLUT is one
  quad).
- Its id is a hash of those words, their places and the format (`pk_ident`). The frame copy's id names the whole block,
  so it changes when other words of the block do.
- `pkmemo` keeps such a block in its list with that id. A replay hashes the words again, so another CLUT in the same
  place makes the flush go the whole way.
- If the scene does not begin, `pk_pay` writes the same words only (`pk_owed_m`).

The rest stays the CPU's, block by block, while the others of the flush still come from the copies:

- the upper-bits formats (`pendhi`: they change a part of each pixel);
- a shape of more than 8 rectangles, or more than 64 such blocks in a flush;
- a block over the target's edge.

These are left pending, and the rest of `pend_flush_sel` writes them before the scene begins, after the wait it always
made for them. So a mixed flush never waits where the old one did not.

**The order of the writes** does not decide any pixel. A block is in the pending list once, with one mask that every
upload of it adds to, and its words come from the frame copy, which holds the frame's last state. Two blocks of one
target never share a pixel. So the CPU's blocks and the quads can come in any order, as long as both come before the
scene's own draws.

**Why whole blocks only before.** The commit (c1e6e848) and the text above give the rule and no reason. Two follow from
the code: the ids name whole blocks, and a block left to the CPU needs the wait, which the old path had already.

**Check.** `pkpart=2` works out the target's pixels twice, over a marker: as the CPU would write every pending block, and
as the flush gives them (the blocks it left, then the quads from the copies). Every pixel is compared, for replayed
flushes as well. `pkpart=3` is the check's own test: a block uploaded in part is drawn as if whole, and the check must
report it. `pkpart=0` is the path before.

**The log lines.**

- Each window: `kh1-vita: pkpart=1: N pendkeep flushes with blocks uploaded in part: P of those from kept copies, L blocks
  left to the CPU; blocks the CPU wrote into targets: display .., 3D .., slot capture .., off-screen .., others ..; check
  mode (pkpart=2) so far: C flushes compared, D differed (X pixels)`. Only this line counts the CPU's own writes by
  target. The older `written by the CPU (pendfast=1)` line's blocks include pendkeep's.
- `kh1-vgl: pkpart: game frame F: target .. block .. is pending in part (words .., format ..); in upload ..`: the uploads
  of this frame and the one before that hold the block (48 lines at most). With `gsprov=1` it names the game code too.

**Counts on Vita3K** (one VPK, whole runs, 2026-12-26; counts and pictures, no speed):

| route | off-screen blocks written by the CPU, `pkpart=0` / `1` | refused flushes | blocks uploaded in part, from copies / left | waits for the target's own scene | pendkeep's quads |
| --- | --- | --- | --- | --- | --- |
| the shot's route (`goto=2,5,6`, `snd=0`) | 61,397 / 419 | 644 / 0 | 1,842 / 0 | 5 / 0 | 185,878 / 225,438 |
| di3scene (`natvbjoin=0`) | 108,242 / 0 | 1,835 / 0 | 1,807 / 0 | 8 / 0 | 226,396 / 322,354 |
| tt | 79,290 / 697 | 795 / 0 | 779 / 0 | 16 / 0 | 275,582 / 344,611 |
| dj | 0 / 0 | 0 / 0 | none | 0 / 0 | no such block there |

- **What is left** (419, 697) comes by flushes that never reach pendkeep: its own count of blocks left is 0. The slot
  capture's CPU blocks are the same on both sides (1,040 and 1,916).
- **In the shot** the CPU wrote 202-250 off-screen blocks a picture, now none. 28 blocks a picture are written into a
  copy: the pictures and palettes that did change.
- **More blocks are drawn than were written.** The CPU's way left out blocks the target still held (`upstamp`, 81-97 a
  picture in the shot); pkmemo's flushes have no such test. They cost quads and no CPU write.
- **Check:** `pkpart=2` compared 2,844 flushes in the shot's route, 4,404 in di3scene and 3,032 in f8 (`goto=1,8,20`),
  0 differed. `pkpart=3` in the shot's route (4,000 frames) reported all 219 flushes that had such a block, of 1,004
  compared.
- **Pictures** with the switch on and off: di3scene 4 of 4 the same, tt 4 of 4, dj 3 of 3. In the shot frame 7440 is the
  same. At 7460-7520 the pictures differ by up to 9 of 255 levels, and so do two runs with `pkpart=0` (up to 8). One of
  those two is the same as the `pkpart=1` run at 7480, pixel for pixel. So the shot itself is not the same in each run,
  and its later frames can only be compared by the check.
- **Counters** (di3scene, tt and dj against batch 129 and `pkpart=0`): `gpu.gsreads` falls (di3scene 12,063 to 10,417 in
  frames 3300-7200, tt's walk 450-495 to 188). `gs.snap.pages` moves inside its known spread, and nothing else moves by
  more than 2 %. In dj `gpu.gsreads` is 28 against 24 in frames 3300-3900: both runs read 16, 4-8 and 8 blocks, and a
  log window's edge falls elsewhere.
- **Memory:** the off-screen target's blocks now change in most pictures, so it takes more of its four kept copies
  (256 KiB each): 6 copies made in the shot against 3.

**Owed on the console:** `pkpart=1` against `pkpart=0`, twice a side, on di3new, on the shot's route (`goto=2,5,6` with
#438's pad file), and on `goto=1,8,20` (f8) and tt, where the waits are. Read the `pkpart=` line (off-screen CPU blocks
near 0), `uploads into targets written by the CPU` (ms), the `scene begin (own) for off-screen` waits, `gpu ops: begin`,
pendkeep's `ms on the GPU thread`, pictures a second and `vitaGL memory free`. Expected from #438's numbers: about
0.5 ms a picture in di3 and 2 ms in the shot; in f8 the wait as well, if the GPU thread is what limits it.

## Joins across palette changes: census first (2026-11-29, for the VPK after 0.0.235)

0.0.235 (Wonderland 4:1 / 4:3 / 4:4 / 4:5) confirmed pkmemo: ~100-110 flushes replayed a window, pendkeep's quads
30-34 ms, `gpu ops: begin` 76-79 ms, GPU thread ~1,150-1,230 ms, ~60 pictures a window. The fight (3:2) was not
played again.

The next lever named above is joining the native draws that a CLUT command keeps apart (6,762 a window in the fight;
`natvb CLUT boundary`: all no-ops, all a changed slot). The existing counter only asks whether the draws are state
compatible when the slot is the *same*, so it says nothing about how many of the changed-slot ones would join if the
palette were chosen in the shader. What decides the work:

- **P8 or P4.** A palette in the shader reads the texture's indices raw. P8 reads as a `U8` view of the same texels
  (swizzled or linear, the same layout). P4 has no 4-bit GXM format: it would read `U4U4U4U4` texels and pick the
  nibble, a different shader.
- **Bilinear.** The GXM P8 sampler filters after the palette lookup. In the shader, a bilinear sample is four index
  reads and four palette reads and the lerp; point sampling is one of each.
- **Matrix slots shared with the draw before** (`natvboverlap`, `natvbmap`'s own matrices). A palette per run would
  ride on the matrix slot (a per-slot palette row in a second uniform array, read in the vertex shader by the vertex's
  matrix index): two runs sharing a slot with different palettes cannot be joined that way.

`cmdbuf.c vb_clut_boundary` now counts, for a single no-op CLUT command with a changed slot, the draws that pass every
`vb_join` state check but the palette's (same texture slot, batch key, cull, skin, pass, a native draw before), and of
them the 4-bit, the bilinear and the matrix-sharing ones. Log, each window:
`kh1-vita: paljoin census: N native draws kept apart by a palette change alone (P of them 4-bit, L bilinear, S sharing
matrix slots with the draw before)`. Counters only: nothing joins differently, no switch.

**The build after the census** (`paljoin=`), sized by it:

1. Palettes in one 256 x 256 RGBA texture (`pal[i]` its row i; 256 KiB): the palette cache's slots are the rows.
2. A vitaGL entry (fork, `custom_shaders.c`) binding an alias of a cache texture with format `U8` (its texels, its
   swizzle) on a second sampler, and the palette texture on a third.
3. A shader variant (shadergen.c): the vertex shader passes `u_pr[mi]` (the run's palette row by matrix slot), the
   fragment shader reads the index then the row; bilinear by hand only if L is large.
4. `vb_join` across a single no-op CLUT command when the texture slot is the same and no matrix slot is shared, the
   command's per-slot rows recorded; the submit uploads `u_pr` with the matrices.
5. Check mode: the joined draw split back into its runs with the GXM palette (the old way) on a sampled frame.

If N is mostly P4 or S, the plan changes (P4: the nibble shader; S: give each run its own matrix copies).

## 0.0.236 in the fight: two regimes, and the census (2026-11-30)

Room 3:2, 138 windows. `paljoin census` is 0 a window in the fight (6 nonzero windows in the whole log): the draws on
both sides of the CLUT boundaries differ in more than the palette, so joins across palette changes are not a lever.

The mean `gpu waits ... at the frame's start` of 138 ms a window (0.0.234: 5) is not spread over the fight. Those
waits are `wait_scene(frame_last[1])` (framewait=0: the frame before last), and they fall in two regimes:

| windows | frame-start waits | pictures | scenes / draws a window | GPU thread run |
| --- | --- | --- | --- | --- |
| 78 CPU-bound (waits < 50 ms) | ~6 ms | 56.4 | 887 / 12,856 | 1,556 ms |
| ~25 GPU-bound (lines 50,495-58,654 of the log) | 350-940 ms, ~38 waits | 43-60 | ~570 / ~7,500 | ~920-1,100 ms |

The GPU-bound stretch is one fixed camera (`view: eye 166 -47 651`, fov 30.03 against 53-65 elsewhere), 44 pictures a
window, `gpu: 1,581 ms submitting (1,090 ms of it in 44 waits for the GPU)`: the GPU needs ~45 ms a picture there and
the CPU sits idle. Its log has `dlsro`'s 44 read-only depth scenes and `fastfs`'s 44 draws of a target at another scale
read through the view (one a picture each), and every frame captures into more than one shadow slot. Which scene costs
the GPU there needs `gputime=1` (the per-kind `gpu time:` line) on that camera.

In the CPU-bound windows nothing moved from 0.0.234: GPU thread 1,556 ms; submit 992 (draw 302 for 12,856 draws,
begin 120, end 98, texture 107, pal readback 109 with 98 of it the readback waits, target upload 47); recording 723
(`r_nat_dir`'s joins 217, batcher 117, assembly 73). pkmemo's gain is in begin (180 → 120).

## rbgpu (config `rbgpu=`, default 1; 2026-11-30, for the VPK after 0.0.236)

The CLUT readback waits are the one wait in the CPU-bound windows: ~19 a window, ~5 ms each, ~98 ms. They are the
display target's two CLUTs (CBP 0x0000 / 0x0002, its top-left pixels, a new picture's each time), read during the 3D
scene, each waiting for the scene that last drew the display (the picture before). rbdisp=1 removed the wait by reading
stale pixels and showed texture faults (0.0.219).

`vitagl.c rbg_make`: the GPU draws the CLUT into a palette buffer of its own, a 16 x 16 RGBA target whose 256 texels
are the palette (stride 16, 64-byte aligned, checked at the first use), as 32 quads of 8 x 1 texels from the display's
texture at texel centres (nearest), in `rb_entries`' entry order, alpha times 128 / 255 through the UI program's tint
(`vgl_ui.c kh1_vgl_copy_tris_tint`; `kh1_blend_load_alpha` rounds `a * 128 / 255` to the nearest and is never at a
half, so the two agree). The GPU draws it after the display's last scene in its own order, so the entries are the ones
the wait would have read.

- When: at a scene's begin, before its target is bound (`rbg_hoist`, so no scene is broken), for each readback in the
  scene whose source is the display target, not the scene's own target, with no uploads pending, all four blocks
  inside, and no blit or upload into it earlier in the scene; at most 4 a scene (8 buffers). A readback with no scene
  open is drawn at the readback.
- The readback takes the buffer (`rb_idx` = RB_RING + x, so the draws' `rb_used_g` marks it) when the display's write
  version is still the one drawn (`rbg_find`); later readbacks of the same CLUT and version take it too. Anything else
  goes the way before (rbcache, rbstale, the wait and read).
- A buffer is drawn again only once the draws that bound it are done (`rb_used_g`, normally long done).
- `rbgpu=0`: the path before exactly. **`rbgpu=2`**: each readback that takes a GPU-drawn buffer also waits and reads as
  before and compares the 256 entries (a wait, so slower); a difference is counted and logged (the first 16: `kh1-vgl:
  rbgpu check:`).
- Log, each window: `kh1-vita: rbgpu=N: H display CLUTs drawn by the GPU at a scene's begin, W with no scene open; U
  readbacks took them with no wait; left to the wait and read: O (...), F no buffer; check mode (rbgpu=2) so far: C
  compared, X differed`.
- The host has no vitaGL backend: compile-checked with the Vita toolchain only.

**What to look for on the Vita (the fight, CPU-bound windows):** `gpu waits ... for CLUT readbacks` from ~98 ms to ~0,
H ~19 a window, U the ~19 plus the readbacks rbcache kept before (~900), O and F 0; pictures up by ~2-3 a window where
the GPU thread is the limit. The colours must look as before (rbdisp's faults were here). One run with `rbgpu=2`: X must
stay 0. If F is nonzero from the start, the 16 x 16 target is not 64-byte aligned or not stride 16: tell me.

### 0.0.237: rbgpu never drew (palette alignment), fixed

In the Guard Armor fight every window logged `0 display CLUTs drawn ... ~990-1062 no buffer`; the readback waits stayed
(126 ms a window). The buffer was made, but its check refused it: a GXM palette must start on a 64-byte boundary
(the readback ring and the palette cache are `vglForceAllocAligned(64, 1024)`), and vitaGL places a texture's data
on 16 bytes only (`MEM_ALIGNMENT`), so `p->mem & 63` was never 0 for the 16 x 16 target and every make failed, with
no log (no allocation had failed). CDRAM fragmentation had nothing to do with it.

Now the target is 16 x 17 and the palette starts at its first 64-byte boundary, texel `off` = 0, 4, 8 or 12. The
entries are drawn as 64 quads of 4 x 1 texels (entry e at texel off + e; a 4-texel piece never crosses a row since
off is a multiple of 4), and `pal_rbs[RB_RING + x]` is `mem + off`. A make that still fails logs once:
`kh1-vgl: rbgpu: no palette buffer (mem ..., stride ...)` or `kh1-vgl: rbgpu: no depth binding for the palette
buffer`. What to look for is unchanged: the `rbgpu=1:` line's drawn/taken counts near the readback count and `no
buffer` 0, the CLUT readback waits near 0, and one run with rbgpu=2 with 0 differed.

### Where `rbgpu=2` can be used

On the console only. On Vita3K the CPU does not see what the GPU drew: it reads a GPU-drawn palette back as 0, so the
check reports differences with any build. The same holds for `blitgpu=2`. A 0 or a nonzero X there says nothing.

## rbgsrc: the palette's source is marked as used (config `rbgsrc=`, default 1, #498)

**The race.** A target's `used` names the last scene that drew or sampled it, and a CPU write into the target waits for
that scene. `rbg_make`'s scene samples the source target but did not set the source's `used`. The palette is drawn at
the next scene's begin, so on the GPU it comes after that target's own last scene. An upload into the source after that
waited for the older scene alone, and could write the texels before the GPU had read them for the palette.

The writes into a target's pixels, and what each waits for:

| write | waits for | palette's draw still pending with `rbgsrc=0`? |
| --- | --- | --- |
| `pend_flush_sel`, the CPU's part (scene begin, texture bind, CLUT readback, blit, store, present) | the latest `used` of the flushed targets | yes |
| `pend_flush_old` (blocks held a whole frame) | the same | yes |
| `bl_split` (an upload over a block held across a blit) | the target's `used` | yes |
| `pk_pay` (pendkeep's quads with no scene) | the target's `used` | yes |
| the CPU's blit | `used` of source and destination | yes |
| `ps_pay` (pendunder's draw not made) | the target's `used`, which is the open scene's number | no: that scene is after the palette's |
| `pend_gpu_target`, `pend_keep_target`, `blit_gpu` | nothing: the CPU writes a staging copy, the GPU draws it | no: the GPU works in order |
| `target_make`, `target_atlas` (memory freed and made again) | `finish_at`: every scene | no |

- `rbg_hoist` leaves out a source that is written *earlier* in the scene, or has uploads pending. It does not look at
  writes *after* the palette.
- The alpha-only uploads (`pendhi`, #497) are partial blocks in `pend_write`, reached only through the first four rows.
  `pend_gpu_target` refuses partial blocks and pendkeep leaves these to the CPU, so they always take the CPU's way.
- A scene that draws into or samples the target after the palette sets `used` again, which closes the window.

**The fix.** `rbg_make` sets the source's `used` to the palette's scene. `rbgsrc=0` is the path before. A flush at a scene's
begin with only whole blocks then takes pendgpu's copy scene in place of a wait, as for any target still in use.

**The counter**, each window, in both settings: `kh1-vita: rbgsrc=N: A CPU writes into a target last used by a palette's
scene, B of them before the GPU had drawn it (1: waited, T us; 0: the race), G uploads by the GPU's copy instead`. A does
not depend on GPU speed. T covers `pend_flush_sel`'s waits only. The first 8 of B are logged with their target.

**Measured on Vita3K** (2026-12-25). A is what counts here, since Vita3K's GPU timing is not the console's:

| route | palettes drawn | A | B | G |
| --- | --- | --- | --- | --- |
| tt, `rbgsrc=1` / 0 | 4,078 / 3,990 | 0 / 0 | 0 / 0 | 0 / 0 |
| dj, 1 / 0 | 1,648 / 1,682 | 0 / 0 | 0 / 0 | 0 / 0 |
| storm (`goto=1,5,14`), 1 / 0 | 4,211 / 4,183 | 0 / 0 | 0 / 0 | 0 / 0 |
| di3scene, 1 | 4,086 | 0 | 0 | 0 |
| gummi, 1 | 4,170 | 0 | 0 | 0 |

So no such write happened on these routes, and the switch costs no wait there. To test the path, a diagnostic build (not
kept) uploaded a block into the source right after every 32nd palette on dj: 33 of 33 writes came before the palette was
drawn. With `rbgsrc=0` none waited; with 1 all did, 5.5 ms each on Vita3K.

## presuse: the present's draw is waited for (config `presuse=`, default 1, #510)

**What the present samples** (`kh1_vita_gxm_present`):

| path | target sampled | can a CPU write overtake it? |
| --- | --- | --- |
| direct (`present=1`, the default), any screen mode, wide screen, the mod menu's redraws | the display target itself | yes |
| the `shown` copy (`present=0`) | `shown` | no: its only writer, `kh1_vita_gxm_latch`, first waits for every scene (`finish_at`), the last present's too |
| a movie | the movie's own textures | not a target |

**The race.** The present's quad is drawn in the screen's own scene, which `vglSwapBuffers` ends: one vitaGL fence later
than the display target's last scene (`Target.used`). Nothing named that fence, so in the next frame a CPU write into the
target waited for `used` alone. What the swap and the frame's start wait for does not close the gap:

- `sceGxmDisplayQueueAddEntry` waits only while two flips are pending (three buffers). It does not wait for the GPU to
  draw the entry just added.
- The screen's scene takes the back buffer's sync object, so the GPU may start it only once that buffer has left the
  screen. The present can therefore stay pending well after the target's last scene is done.
- A frame's start waits for the last scene of the frame *before last* (`framewait=0`). `framewait=1` waits for everything
  and has no race.

The writes are the ones in the "rbgsrc" table. Its first five rows can overtake the present too, as can two rare ones:
`pend_keep_target`'s overflow and the marker of `pendunder=2`. The last three rows cannot, for the reasons given there.
Once the frame begins a scene on the display target, `used` is later than the present and the old wait is enough. So the
window is a write before the frame's first display scene, or in a frame that has none.

**The fix.** A frame first notes the fence of the present before it (`pres_fence`). A CPU write into that target waits for
the fence if the present was the target's last use (`pres_wait`). Where the GPU's copy is allowed (a scene's begin with
whole blocks, a blit outside a scene), it is used in place of the wait. The present takes no scene number, so reads of the
target and the waits at a frame's start are unchanged. `presuse=0` is the path before.

**The counter**, each window: `kh1-vita: presuse=N: A CPU writes into a target last used by the present, B of them before
the GPU had drawn it (1: waited, T us; 0: the race), G by the GPU's copy instead`. A + G does not depend on GPU speed. The
first 8 of B are logged with their target.

**Measured on Vita3K** (2026-12-25), `presuse=1`: tt (60 windows), dj (41) and the storm (`goto=1,5,14`, 78) have A, B and
G at 0 in every window. No such write happens on these routes, so the switch adds no wait there.

To test the path, two diagnostic builds (not kept) uploaded a block into the display target at the start of every 32nd
frame on dj, the second right after an extra present of its own. Vita3K's GPU timing is not the console's; the figures show
only that the code lets the write through and that the fix makes it wait:

| build | `presuse=` | A | B | waited |
| --- | --- | --- | --- | --- |
| write at the frame's start | 1 / 0 | 28 / 27 | 0 / 1 | nothing to wait for / no |
| write right after a present | 1 / 0 | 15 / 15 | 3 / 2 | 13.2 ms in all / no |

## Stealth Sneak (Deep Jungle tz12, 0.0.265; config `rbgall=`, `natp19=`, `natp20=`, 2026-12-08)

**What the log shows.** `logs/0.0.265/kh1.log`, the fight (room 5:11, windows 162,124-164,645): 14-19 pictures a
second, where the windows around it run at 30. A slow window (163,562) against a fast one (165,247):

| | slow | fast |
| --- | --- | --- |
| CLUT readbacks (ops) / taken by rbgpu / waited | 588 / 560 / **28 (1,027 ms)** | 0 waited |
| scenes a window: 3D / slot capture / off-screen | 400 / 400 / 130 | |
| `vu1` P20 (translated) | **2,970 runs, 393 ms** | 0 |
| threads: game / GS worker / GPU | 1,015 / 909 / 898 ms | |
| `[O4] natobj not a P18/P11/P15 part` | 270 (~10 a picture: the cloaked parts) | 0 |

Two costs, each enough to keep the fight under 30: about one waited readback a picture (~37 ms each), and the
chameleon's see-through parts run as translated VU1 microcode on the game thread (P20 ~393 ms a window).

**The readback.** rbgpu (above) drew only CLUTs read from the display target. These are not: renderer B's default
texture state (mdlgs `func_0015f388`: TEX0 `0x2006E005DD313600`, TBP0 0x3600 PSMT8 TBW 4, CBP **0x3700**, CLD 1) and
each part's texture upload (`func_0015f8c8`: the image at 0x3600, the CLUT at 0x3700) land in the pages of the slot
capture target (FBP 0x1B0, 256 x 192, blocks 0x3600-0x3BFF, the shadow captures' target: 15 a picture here). Once the
GPU has drawn those pages, a CLUT load at 0x3700 is a readback (`cmdbuf.c clut_cmd`: `cpu_pages` false, `tgt_at` the
slot), and rbgpu left it to the wait. In this fight the slot is drawn every picture, so the wait is every picture.

**`rbgall=1` (default; `vitagl.c`):** rbgpu for a readback from any target kind, not only the display (`rbg_ok`). The
GPU draws the 256 entries from the source target's texture into the palette buffer at the reading scene's begin, in
GPU order after the slot's last scene, so the entries are the ones the wait would read; nothing else changes (the same
refusals: the scene's own target, uploads pending, a blit or upload into the source earlier in the scene, a block
outside, more than 4 a scene). `rbgall=0`: the display alone, as before. Check mode is rbgpu's: `rbgpu=2` waits, reads
and compares every buffer taken (the message now names the source's kind). The first 8 readbacks from a non-display
target that still wait are logged: `kh1-vgl: CLUT readback waited and read: CBP .... in target kind K (FBP, FBW,
w x h, pending), rbgpu N rbgall N`. Each window:

    kh1-vita: rbgall=1: CLUT readbacks by their target (taken from the GPU's buffer / waited and read): display U / W,
    3D U / W, slot U / W, off-screen U / W, CLUT pass U / W, other U / W

**P19 / P20 native (`natp19=`, `natp20=`, default 1; `vu1_draw_rest.h`).** renderer-spec 2.3: when an object script
sets a part's bit in `o->x394` (commands 136 / 137), the part draws with P19 (its box inside the guard band: no
clipping) or P20 (with the clip test), which write screen-mapped texture coordinates: `S = (x/w - 2048) / 512 + 0.5`,
`T = (y/w - 2048) / 384 + 0.5`, `Q = 1`, and the colour 0x80 x 4 (the part shows the bound texture stretched over the
screen: the see-through look). The native form (`ndr_1920_build`) reads the run's records from VU memory (as P11's:
8-qword matrix records into slots 0 / 1 / 2, 3-qword vertices), projects each vertex with the VU's operation order and
writes P18's payload (P19) or P11's (P20) with `t = (S w, T w, w)`, so the shader's projective lookup gives the
screen-linear S, T the GS path gives. P20's clip test (the triangle is dropped, ADC, when any vertex has `w < 1` or S
or T outside 0..1: CLIPW against 0.5 of S - 0.5, T - 0.5) is kept: such a vertex gets matrix index 0xFFFF, past the
run's, so natdraw.c leaves out every triangle using it. The back face goes to the GPU's cull as P11's / P18's.
`KH1_HOST_NATPCHECK=1` compares each vertex (the position after the payload's matrix, S/Q, T/Q, the colour, F) and
each triangle against the program's own kicks.

**Host check.** The fight cannot be reached from the card's saves on the host (save 11 + `goto=5,11,30` loads
xa_tz_3000, not the chameleon's xa_tz_3020: story progress). The proxy: tz12 with the player's parts forced to P19 /
P20 by a pad line, `fx parts MASK` (host/null/pad.c; MASK into `o->x394` every frame; MASK bit 31 also sets
`o->x370` bit 49 so the box test is skipped and the parts take P20).

- P19 (`fx parts 0xffffffff`, 6,000 frames): 80,655 runs, 4,399,518 vertices: **0 positions, 0 colours, 0 ST, 0 F,
  0 counts differ**; triangles the program draws: 1,108,513, all drawn natively (program only 0); 1,292,459 more
  that the program drops as back faces go to the GPU's cull; by the screen-space winding
  rule natdraw.c's order gives, 2,371,143 triangles agree with the program's back-face ADC and 9,296 (0.4%) do not
  (not inspected; P18's native form, the same cull, is on by default).
- P20 (`fx parts 0xbffffcff`: bit 31, no 0x100 / 0x200, 6,000 frames): 80,655 runs, 4,399,518 vertices: **0
  positions, 0 colours, 0 ST, 0 F, 0 counts differ**; triangles the program draws: 1,108,204, all drawn natively
  (program only 0); 409 dropped by both (the clip test: off the screen or w < 1); the winding rule agrees on
  2,371,071 and not on 9,777.
- `KH1_HOST_NATP19=0 KH1_HOST_NATP20=0` puts them back on the translated program. The island route never runs P19 /
  P20 (its `gsq digest` lines are below).

**The look against the PS2.** The see-through parts are meant: the PS2 draws them with P19 / P20 (the screen-mapped
texture), so the chameleon turning translucent is the game's effect, not a fault. What the texture is: renderer B's
default TEX0 (0x3600 PSMT8, CLUT 0x3700) or the part's own upload, sampled at screen positions. Where 0x3600 holds
the slot capture's pixels, the PS2 reads them as 8-bit indices through the CLUT at 0x3700; the port's draws that
sample a target bind its RGBA texture and ignore PSMT8 and the palette (`SET_TEXTURE` with `c->src`), so the colours
inside the cloak can differ from the PS2's (a smooth copy of the capture instead of a remapped one). Not changed
here: it needs a picture from the console or the PS2 to compare first.

**The 3D splits (~15 scenes a picture).** They are the slot captures between 3D draws (15 a picture: one per shadow
caster). shcopy (docs/shadow-copies.md) would keep the 3D scene open, but it refuses frames with more than 9 captures
(check 22, `SHCOPY_MAX 8`): "frames left alone by check: 22 x27, at most 15 captures into one slot in a frame". The
copy target's key holds k in 4 bits, so up to 16 would fit; raising it is a separate change (not in this one).

**What to look for on the Vita (the fight):**
- `rbgall=1:` line: the slot's U near its readbacks (~28 a window), W ~0; `gpu waits ... for CLUT readbacks` from
  ~1,000 ms to ~0. No `CLUT readback waited and read` lines (if there are, they name the kind and why).
- `natp-rest=...: P19 N / 0, P20 N / 0 (D vertices dropped off the screen)`: N ~3,000 a window, the `vu1` P20 time
  ~0 and the game thread down by ~400 ms a window.
- Pictures a second back towards 30 in the fight. The cloak must look as in 0.0.265.
- One run with `rbgpu=2`: 0 differed. `rbgall=0` / `natp20=0` / `natp19=0` restore the 0.0.265 paths one by one.

### The cloak's look and cost (0.0.266, 2026-12-08; config `cloakalpha=`, `grabjoin=`, `grabcanvas=`)

0.0.266 took the readbacks away (the CLUT fix above). The cloak phase was still slow (~21 pictures a second,
docs/shadow-copies.md "The cloak's grabs": one 3D scene a cloaked part) and looked wrong: "a mirror", reflecting
rather than showing what is behind the boss.

**The look: the parts' alpha (`cloakalpha=1`, default; `vu1_draw_rest.h`).** The part draws with TEX0 on the slot
(CT32 128 x 128, TCC 1, MODULATE) and ALPHA 0x44, `(Cs - Cd) As + Cd`, with P19's colour 0x80 x 4. On the PS2 the slot
holds the grab, alpha At ≤ 0x80, so As = 0x80 and the part draws the grab itself: the blurred scene behind it.

A GPU target keeps GS alpha 0x80 as 255 (blend.c `kh1_blend_store_alpha`). A draw sampling the target reads that
texel back as 0xFF, so As came out ~2.0. The shader's pre-scale (`pre 1,0`: Cs x As / 0x80) then drew twice the grab,
clamped, with nothing of Cd: white and shiny over the sky.

On the host's gxmcheck picture (the proxy, frame 3,302), Sora's cloaked pixels against the frame with no cloak:

| | pure white pixels | mean difference |
| --- | --- | --- |
| cloakalpha=0 | 1,112 of 1,133 | 104.7 |
| cloakalpha=1 | 0 | 22.7 (the grab's blur) |

With cloakalpha=1, P19 / P20's colour alpha is taken x 128 / 255 (`kh1_blend_load_alpha`'s rounding, 0x80 -> 0x40),
so As is the target's 0x80 again. P19 / P20 draw only this effect, and their texture is always the slot's grab.
`natpcheck` compares the colour against the program's with the same change. `cloakalpha=0` keeps the program's
colour. The GS path (`natp19=0` / `natp20=0`) is not changed and still looks as before. *Since 2026-12-29 (#564) every draw
that samples a target reads its alpha back in the shader (`tgtalpha=1`, docs/target-snapshots.md), the GS path's too, and
this patch of the vertices' alpha is for `tgtalpha=0` alone.* `grabcanvas=1` puts the grab
on the canvas's columns, so the parts read the scene at their own place (above).

**What to look for on the Vita** (the cloak windows):

- `grabjoin=1: G screen grabs ..., J joined (dropped)`: J ~ G - pictures, 3D scenes ~2-4 a picture, pictures ~60 a
  window.
- `shcopy=1:` copying the shadows (no check 22).
- The `natp-rest` line ends `cloakalpha=0 (tgtalpha=1)`: the shader reads the grab's alpha back, and this patch is off.
- The boss shows the scene behind it, blurred.
- One run each with `grabjoin=0` and `grabcanvas=0` restores the old path for that switch. The old white look needs
  both `tgtalpha=0` and `cloakalpha=0`; with `tgtalpha=1`, `cloakalpha=` changes nothing.

## The palette animations on the CPU (config `clutcpu=`, default 1; 2026-12-28, #413)

**The report.** Every chamber of Monstro was black: only the characters and the HUD showed, at a low rate. These are the
rooms whose map animates palettes (the map files' own tables, read from the disc). On the console 12:5, 12:7, 15:6, 8:16
and 8:17 were seen black; 16:14 was only entered after 15:6, and was right:

| map | animations | rooms |
| --- | --- | --- |
| pi00_04 | 12 | 12:5 to 12:10, Monstro's chambers |
| ew00_02 | 9 | 16:14, End of the World |
| pc00_07 | 2 | 15:6, Hollow Bastion |
| al00_07 | 1 | 8:16 and 8:17, the end of the Cave of Wonders |

**What the game does** (`texanim.c` `func_00102118`; decomp/docs/renderer-spec.md 4.13). The room uploads its CLUTs
once, from block 0x3E00 up. In each picture, after the room is drawn, every animation cross-fades two palettes into its
own CLUT: two sprites into FRAME 0x1F0, the CLUTs' pages, with FBMSK `FF000000`, so the CLUT keeps the alphas the room
gave it. The next picture's room reads the blend. Nothing else in the game draws at 0x1F0.

**The cause.** The recorder took these sprites as a pass on a GPU target of its own (`KH1_RT_CLUT`). A pass gives *all*
its target's pages to the GPU (`cmdbuf.c` `new_pass` clears `cpu_pages`), so from then on every CLUT in them was read
back from the target. vitaGL makes a new target as zeros, and the room's uploads were never in it:

- the CLUTs that nothing animates came back as zeros;
- the animated ones came back with their colours, but with alpha 0, since the passes do not write alpha.

An `fdump` of room 12:5 on the console shows it in all 17 palettes it lists: ten of zeros, seven with alpha 0.

Only the *first* such map after a start was black. Once the target exists, a room's CLUT uploads are written into it as
well (`kh1_cmd_upload`), so 16:14 after 15:6 was drawn right. 12:7 after 12:5 stayed black, because it is the same map
file and nothing is uploaded again. The waits were there either way: a read-back waits for the scene that drew the
target.

**`clutcpu=1`** (`gsregs.c` `gs_kick`). The GS memory model already draws these sprites as the GS does, blend and FBMSK
included, so GS memory holds every palette. The recorder is no longer told of them: no pass, no page that changes hands,
and each CLUT load takes the ordinary path from GS memory. A sprite the model refused would be counted and left out, and
its palette would stand still; recording it would take the pages again. `clutcpu=0` is the path before.

Filling the target from GS memory when a pass takes its pages would give the right colours too, but it would keep the
read-backs and their waits.

**The line**, each window: `kh1-vita: clutcpu=N: A palette cross-fade sprites kept from the GPU, B of them refused by
the GS memory model (their palettes stood still)`. A is two a picture for each of the map's animations, and 0 in a room
with none, where the recorder is told of every sprite as before. B should be 0.

**Host test.** `cmdbuf_test`'s `clutanim` puts still and animated CLUTs in the same pages, as the first such room after
a start, and replays the recorded list as a GPU does. Every palette a draw binds must be the GS's. On the code before,
18 of 30 are wrong; with `clutcpu=1` none is.

**Measured on Vita3K** (2026-12-28, `wide=1`, one build, `clutcpu=0` / 1). The counters are of 300 frames with the
player standing in the room; the waits and fills are of the whole stay, for each of the log's frames (the game draws a
picture every second one):

| room | draws | scenes | pipe.sets | clut.readbacks | waits a frame | palettes filled a frame |
| --- | --- | --- | --- | --- | --- | --- |
| 12:5, first | 22,512 / 19,050 | 1,936 / 1,636 | 9,741 / 6,153 | 7,948 / 2,400 | 1.6 / 0 | 0.02 / 3.5 |
| 15:6, first | 19,200 / 18,900 | 1,800 / 1,500 | 7,950 / 7,350 | 7,050 / 2,400 | 0.8 / 0 | 0.02 / 0.3 |
| 16:14, after 15:6 | 23,199 / 20,622 | 1,885 / 1,585 | 11,323 / 8,735 | 10,016 / 2,356 | 2.2 / 0 | 0.07 / 2.0 |
| 8:17, first | 17,293 / 17,293 | 2,100 / 1,800 | 6,900 / 6,600 | 4,950 / 2,400 | 0.4 / 0 | 0.02 / 0.06 |

- The read-backs that stay, 8 a frame, are the HUD's alpha ramps in the display target. `rbgpu` takes them with no wait.
- With 1 all four rooms have their walls and floors, and no sprite was refused. (The bars at both sides of 8:17 are
  #414's.) 16:14 looks as it does on the console with the old path after 15:6.
- The palettes move: 60 frames apart, the openings in 12:5 and the crystals in 16:14 have other colours, while the
  walls beside the crystals are the same to the pixel. 15:6 and 8:17 differ too, but lights and the heat sway move there.
- Vita3K does not read back what the GPU drew, so its pictures with 0 are wrong for a reason of its own. The console's
  pictures of 0.8.322 are the ones that show the fault.
- 12:7, 8:16, 16:14 as the first room and `wide=0` were not run.

**On the Vita before the fix** (0.8.322): 820 ms in 277 waits a 2 s window in 12:5, and 987 ms in 265 waits in 16:14
after 15:6. The fix has not run there yet, so what the palettes cost with it is not measured. They need no new memory:
they take slots of the palette cache, at most 1 KiB a fill.

**What to look for on the Vita:** each of the four maps as the first jump after a start (`goto=12,5,8`, `15,6,23`,
`16,14,14`, `8,17,57`), with the walls drawn and `gpu waits ... for CLUT readbacks` near 0; the `clutcpu=` line with B at
0; `rbgall=1`'s `CLUT pass 0 / 0`. `clutcpu=0` brings the old path back.
