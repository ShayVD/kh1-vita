# Traverse Town's First District: the wait at the frame's start, the map's region windows (`framewait=`, `regmap=`)

2026-11-15, `feat/first-district-gpu`, VPK 0.7.33. config.txt `framewait=`, `regmap=`, `tilemb=`; host `KH1_HOST_REGMAP`,
`KH1_HOST_REGTILE`. "The plan" is `docs/native-plan.md`; its sections are named in quotes. Figures marked *host* are
the GPU stand-in's (tests/host/gxm_mock.c, the ARM build under qemu); figures marked *Vita* are from logs of the
real console, with the run named.

## What limits the First District

"0.6.0 on the Vita" left the First District at 25.1 pictures/s (26.2 with main's later merges) with the GPU thread's
window full: recording 797 ms, submit 1,199 ms, 407 of the submit waiting at the frame's start for the GPU to finish
the picture before. Four changes that cut only the GPU thread's CPU work (#83, #85, #86, #93) moved nothing: the wait
grew by what they saved.

The existing logs say why. A picture on the GPU thread is three stretches, one after the other (Vita,
`build/hw/pr93-tt-off1`, the First District's 11 windows, main's defaults; ms a picture at 51.4 pictures a window):

| stretch | ms a picture |
| --- | --- |
| recording the next frame's commands (R) | 16.2 |
| the wait at the frame's start, `finish_at(0)`: a `glFinish` (W) | 6.1 |
| the submit's own work (S) | 16.7 |
| **the period** | **38.9** (25.7 pictures/s) |

The GPU gets the picture's work late: the submit first sends the shadow passes (small), and the 3D scene's first
part is handed over only when its last draw is submitted, about 10 ms into the 16.7; its later parts and the display
copy follow at the end. From there the GPU needs until the end of the next frame's wait: (16.7 - 10) + 16.2 + 6.1 =
~29 ms. So the period is not R + S (32.9 ms, which would be 30.4 pictures/s): it is the 10 ms before the hand-over
plus the GPU's 29 ms, and the GPU thread stands still for W while, 20 ms earlier, the GPU stood still for the first
10 ms of the submit. Cutting R makes W longer by the same amount (#83's result exactly: 91 ms a window off the
recording, 85 more of waiting). Cutting the GPU's 29 ms, or not waiting, is what moves the picture rate.

Two things follow, and they are this branch's two changes:

1. **The wait itself is not needed** (`framewait=0`, below): what it protects can be protected piece by piece, and
   then the GPU's 29 ms run beside the next frame's recording and submit. The period becomes the larger of R + S
   (32.9 ms) and the GPU's whole picture (~30 ms).
2. **The GPU's time has to come down with it**, or the GPU becomes the limit one step later. The count below says
   where its fragments go.

## What the GPU is given in a First District picture (host)

`tt_vita.txt` with `KH1_HOST_GOTO=3,0,0` (the First District from the card's save), Vita-like, 678 x 384 for the 3D
target and 678 x 448 for the display; two pictures, frames 4,768 (four shadows: 15 scenes on the host) and 5,270
(three shadows: 12 scenes). `tools/host/filltable.py` on a `KH1_HOST_GXM_CALLS=1` run, the draws grouped by what they
are. Pixels are the fragments a draw's triangles cover inside the scissor.

| what | frame 4,768: draws | pixels | share | frame 5,270: draws | pixels | share |
| --- | --- | --- | --- | --- | --- | --- |
| the display copy (3D target to the display, 678 x 448, opaque) | 1 | 303,744 | 15.7 % | 1 | 303,744 | 18.3 % |
| 3D: the clear (flat, writes Z) | 1 | 260,352 | 13.5 % | 1 | 260,352 | 15.7 % |
| 3D: the sky (5 native draws, P8, blended, no depth) | 5 | 260,352 | 13.5 % | 5 | 260,352 | 15.7 % |
| 3D: the shadows' sprites (the ground under each character again, sampling the slot; 98 % of it discarded as transparent) | 4 | 258,913 | 13.4 % | 3 | 77,427 | 4.7 % |
| **3D: the map, alpha-tested, texture read through a REGION_CLAMP window** | 44 | **239,966** | 12.4 % | 38 | **405,716** | 24.4 % |
| 3D: the map, alpha-tested, through a REGION_REPEAT window | 15 | 208,486 | 10.8 % | 6 | 2,593 | 0.2 % |
| 3D: the map, alpha-tested, a plain texture | 1 | 5,304 | 0.3 % | 6 | 25,890 | 1.6 % |
| 3D: the HUD (P4 / P8, blended) | 24 | 112,026 | 5.8 % | 24 | 112,026 | 6.7 % |
| 3D: blended models and map layers | 131 | 85,466 | 4.4 % | 94 | 65,960 | 4.0 % |
| 3D: effects on the GS path (the lamps' glows) | 11 | 16,921 | 0.9 % | - | - | - |
| the shadow passes: off-screen buffer, 256 x 256 (frame read for FBMSK 1) | 52 | 99,682 | 5.2 % | 44 | 82,065 | 4.9 % |
| the shadow passes: the copies into the slot, 256 x 192 (frame read) | 4 | 80,904 | 4.2 % | 3 | 64,520 | 3.9 % |
| **the picture** | 293 | **1,932,116** | | 225 | **1,660,645** | |

Beyond the fragments: each shadow after the first ends the 3D target's scene and begins it again (the shadows share
the off-screen buffer and the slot; cmdbuf.c's `hoist` moves the first pair ahead of the 3D scene), a store and a load
of 260,352 pixels of colour and of depth each time. Frame 4,768 loads 1.76 M pixels of colour for its 1.93 M shaded.
On the Vita the First District's later windows have three shadows a picture: 3.3 scenes of the 3D target, 3 of the
slot capture, 3 off-screen and the display's, 10.3 scenes a picture (`pr93-tt-off1`, `gpu passes`).

What the count says:

- **Nothing is hidden work that a deferred GPU skips.** The stand-in now also counts what a tile-based deferred
  renderer would shade (`kh1-gxm-tbdr`): of the 3D scene's 1,062,223 covered pixels it shades 912,199 (the 150,024
  that fail depth are the map's own, rejected before shading); the clear's 260,352 are all shaded because the sky is
  blended over every one of them.
- **The map's pixels are the largest class and nearly all of them (448,000 of 454,000 in one picture, 408,000 of
  434,000 in the other) read their texture through a region window.** A REGION_CLAMP window makes the shader divide
  ST by Q itself, clamp the coordinate and read the texel from the computed coordinate (a dependent read); a
  REGION_REPEAT window that is not a tile at the origin makes it compute four taps. "The fragment shaders' fast
  form" (docs/gpu-fill.md) measured what the dependent read costs on the Vita: Destiny Islands' landscape 26.8 ->
  30.0 pictures/s when the plain textures got the direct read (`fastfs=2`). The windows never got it. On the Vita
  `regtile=1` already draws the repeat windows that are tiles at the origin from a tile texture (every repeat
  window of these two pictures is one: masks 127 and 255, fix 0), so there the class left is the clamp windows:
  240,000 and 406,000 pixels, 12 % and 24 % of the picture's fragments.
- **The sky's blend does nothing**: its source alpha is 255 at every one of its 260,352 pixels (the new `alpha
  lo..hi` of a draw's line). Drawn opaque it would hide the clear under it (two opaque layers: the clear's 260,352
  flat pixels are then never shaded). Not done here: it needs a proof a frame that the palette's and the cached
  vertices' alpha are all 0x80 or more, which is the palette cache's and natvb's ground; the pixels it saves are
  the cheapest kind (flat).
- **The shadows' sprites shade 77,000-259,000 pixels to write 1,400-7,000.** They are the ground's own polygons
  drawn again with the slot's texture projected; outside the shadow the clamp window returns a transparent texel and
  the alpha test discards it. They sample a render target, so no mapped copy applies. A scissor from the projected
  window would cut them; not done here.
- **The display copy and the present are two full-screen passes** (303,744 pixels, then the 960 x 544 quad). Merging
  them changes the picture (one resampling instead of two, and the present samples the display target unfiltered):
  left, as in docs/gpu-fill-2.md.
- **The 3D scene's splits** are the one large item that is not fragments: 2.3 more scenes of the 3D target a picture
  on the Vita, each a load and a store of colour and depth, 260,352 pixels each way. Removing them needs each shadow's
  copy of the slot kept apart (a target of its own for each capture), so that every shadow pass can go ahead of the
  3D scene; see "Left".

## The wait at the frame's start left out (`framewait=0`; 1 = as before)

host/vita/vitagl.c. The frame op began with `finish_at(0)`, a `glFinish`: every scene of the frame before done, so that
the vertex ring, the palettes, the textures and the targets could be written again. With `framewait=0` the frame
before may still be drawing while a frame is submitted; never the one before that (its last scene's fence is waited
for at the frame's start, which is normally long done: one frame in flight at most, as the recorder's rings and
natjc's kept lists already allow for). What the wait protected is protected piece by piece:

| what the CPU writes that the GPU reads | with `framewait=0` |
| --- | --- |
| the vertex ring (4 MiB, the frame's GS path vertices and joined indices) | two buffers taken in turn: the one a frame fills was last read by the frame before last |
| natvb's entries (the cached runs' GPU memory, reused once the GPU has read the frames that named them) | `kh1_natvb_publish` gets the number of the newest frame whose scenes are known done: the frame before's when its last fence is done at the frame's start, else the one before that |
| a palette slot filled (`PAL_FILL`, 1 KiB the GPU reads in place) | a wait for the last scene whose draws bound that slot, when it is one of the frame before's (`pal_used`); a slot a draw of the same frame bound is never filled again (cmdbuf.h) |
| a texture stored (`TEX_UPLOAD`, a loose texture), a tile texture or mapped copy made, the one CLUT read-back buffer of `rbjoin=0` | `need_idle`: a wait for the frame before's last scene, which is what the frame-start wait gave them |
| a target's pixels written by the CPU (the uploads into targets) | as before, a wait for that target's last scene (`pend_flush_sel`), or at a scene's begin the GPU's own copy from a staging target with no wait (`pendgpu`, already used once a picture). The staging targets are a ring of 8 a target (3 before): with two flushes a picture the third came back to one the frame before still read |
| CLUT read-backs (`rbjoin`'s ring of 8), blits, snapshots, stores, the shots, a target made again | their own waits for their own scenes, as before |
| the uniforms, the matrices, the present's and the staging copies' vertices | vitaGL copies them at the call (GXM's rings, its per-swap pool of three) |

The counters: the `gpu waits` line's first figure is now the waits left at the frame's start plus `need_idle`'s; the
new `framewait=` line says how many frames were submitted with the frame before still drawing and the waits that
were made for it, by reason; a `vitaGL memory free` line gives the room the second ring came out of. If the second
ring cannot be allocated the backend falls back to `framewait=1` and says so.

What is exact and what is not: the calls, their order and their data are the same; only when the CPU's writes happen
relative to the GPU's reads changes, and each write waits for the last read of what it overwrites. So the pictures
are the same by construction, not by a comparison: neither the host's stand-in (it runs gxm.c, and draws a frame
before the next begins) nor Vita3K (it gives no time between a submit and its drawing that a race could show in)
can show a missed case. The Vita's pictures can (`shot=`), and the list above is the review.

## The map's region windows from mapped copies (`regmap=1`; 0 = as before)

host/port/sampler.c `kh1_sampler_remap_of`, host/port/texfmt.c `kh1_texfmt_remap`, host/vita/vitagl.c `tile_texture`;
gxm.c makes the same copies on the host's stand-in (`KH1_HOST_REGMAP`, `KH1_HOST_REGTILE`).

The GS applies a region to each tap's texel: REGION_CLAMP reads texel c clamped to MIN .. MAX, REGION_REPEAT reads
(c & MASK) | FIX. The port's shader did REGION_CLAMP by clamping the coordinate (ST divided by Q in the shader, a
clamp on each axis, then a read at the computed coordinate), and REGION_REPEAT by wrapping the coordinate and reading
once, which is the GS's rule for a point sample but blends across the window's seam for a bilinear one. `regtile`
(2026-11-12) took the repeats that are a tile at the origin out of the shader: a second texture of the same size
whose texel x is the source's x & MASK, read with the GPU's repeat.

`regmap` does that for every region axis of an indexed texture (PSMT8, PSMT4: the map's atlases). The copy's texel
(x, y) is the source's texel at the GS's rule for x and for y (`kh1_sampler_axis_map`: x clamped to MIN .. MAX, or
((x & MASK) | FIX) & (n - 1)), and the GPU reads it with its own clamp to edge or repeat. A tap at c then reads the
copy's texel c clamped to 0 .. n - 1 (or c & (n - 1)), and the rule of that is the rule of c, because MIN .. MAX lies
inside 0 .. n - 1 and the mask and fix lie below n: every tap gets the texel the GS names, with the GPU's own bilinear
weights between them. The draw's sampler has no shader step left, so its pipeline is a plain texture's and the fast
form reads the texel straight from the interpolated coordinate (`tex2Dproj`, shadergen.c's fast 2): no divide, no
clamp, no dependent read.

- **Which draws**: a draw state whose texture is PSMT8 or PSMT4 and whose sampler has a shader step, unless a
  full-screen packet's u stretch is in force (cmdbuf.c scales the draw's s and the shader's region then; its state
  keeps the shader's step, pipes.c `state_of`). A render target is never sampled as an indexed texture, so the
  shadows' sprites (CT32, the slot) keep the shader's clamp.
- **The copies**: per (texture entry, its store, both axes' rules), 192 entries within `tilemb=` MiB (8). The First
  District picture of frame 4,768 binds 37 of them, 2.4 MiB (P4 512 x 256 and P8 256 x 256: 64 KiB each). A copy is
  made the first time its window is drawn (the source's bytes read back once, mapped in cached memory, written once)
  and again only when its source is stored again; the least recently used one makes room, never one a draw of the
  frame bound; a draw that finds no room binds the source itself and is counted (`regmap ... no room`: its texels
  outside the window are then the atlas's).
- **The log**: `regmap=1: N binds of a tile at the origin, N of another repeat window, N of a clamp window; the most
  copies held ...; N binds found no room`, and `regtile`'s line with the copies made and their ms.

## Checked

**Unit test** (x86 `-m32`, the kh1-host-tc container; tests/port_selftest.sh's `sampler_test`, 37 checks): the sweep of
every pair of wrap modes, point and bilinear, at every 1/16 texel from 4 texels left of the texture to 4 past it,
again with every region axis a mapped copy (alone and with regtile's tiles): the port's sample is the GS's in every
case. And the copies themselves: more than 200 of them over P8, P4 and RGBA8 texels, every tap from 3 texels left to 3 past
read with the GPU's clamp or repeat is the source's texel at the GS's rule (0 wrong).

**The host's pictures** (the ARM stand-in under qemu, `tt_vita.txt` with `KH1_HOST_GOTO=3,0,0`, Vita-like; gxm.c makes
the copies a bind):

| compared with the shader's steps (`KH1_HOST_REGMAP=0 KH1_HOST_REGTILE=0`) | whole picture, frame 4,768 (260,352 pixels of the 3D target) | route, a picture every 251 frames from 3,000 to 6,950, every 4th pixel each way |
| --- | --- | --- |
| clamp windows mapped (`KH1_HOST_REGMAP=2`) | **identical** (hash `8a50e32e` both) | **all 32 hashes the same** |
| every window mapped (`KH1_HOST_REGMAP=1 KH1_HOST_REGTILE=1`, the Vita's defaults) | 495 pixels differ, 207 of them by one step of 255, the largest by 16 | 17 of 32 hashes differ; the clamp-heavy picture of frame 5,270 and the pause menu's are the same |

So the part this branch adds on the Vita, the clamp windows, is the same picture to the byte on the stand-in. The
495 pixels are the repeat windows': they lie on thin lines, the seams of the cobbles' and walls' tiles, where the
shader's single read blends the window's last texel with the atlas's next one and the copy blends it with the
window's first, as the GS does (shadergen.c's own note on its REGION_REPEAT step). On the Vita those windows are
tiles at the origin and `regtile=1` has drawn them from copies since 2026-11-12; `regmap` adds the same for a repeat
window with a fix, of which these pictures have none.

What the stand-in does not show: it interprets the shaders' exact forms with float bilinear weights. On the Vita a
clamp-window draw moves from the fast form with its own divide and clamp to the fast form's direct read
(`tex2Dproj`), as every plain texture did with `fastfs=2`: the texels are the same, the GPU's own divide and filter
weights may round a filtered value one step of 255 the other way. That is the difference `fastfs=2` already has
against `fastfs=1`; the Vita's `shot=` pair below is its measure for these draws.

**Vita3K** (`tt_vita.txt` with `goto=3,0,0`, `renderer=native fps=1 wide=1 frames=6400`, held for window captures
at 4,800 / 5,300 / 5,790 / 6,300; build/ff/v3k/ in the worktree):

- VPK 0.7.30 (`framewait` only): the defaults and `framewait=1` both ran to the end, 0 skipped draws. With the
  defaults 108-121 of each window's ~120 frames were submitted with the frame before still drawing; waits left: 0
  before a palette fill, 0-1 a window before a texture store (6-15 ms, at a room's load), none other.
- VPK 0.7.31 (both): the defaults and `regmap=0` ran to the end, 0 skipped draws, no shader or link error. With
  the defaults a window binds 1,130-1,430 clamp windows and 280-720 tiles from copies; the most copies held over the
  save's room and the First District is 89 (5.7 MiB), 0 binds found no room. The draws in the fast form with
  a computed read fall from 3,360 a window to 840 (the shadows' sprites, the HUD's and effects' other forms), the
  direct ones rise from 9,960 to 12,540.
- The captures: the First District at 4,800 and the room at 5,300 are whole in every run (walls, cobbles, signs,
  characters, HUD). The runs are not the same frame for frame (the room's load lands on 2,839-2,843), so they are
  not compared pixel for pixel. Vita3K's milliseconds are its JIT's: none is read here.
- VPK 0.7.32 (the ring taken past the last point a frame can be given up at, natvb's number kept with the frame):
  the defaults and both off ran to the end, 0 skipped draws. vitaGL's free memory late in the run: 13.8 MiB of
  CDRAM and 9.7 MiB of main with the defaults (5.7 MiB of copies held, the second ring's 4 MiB), 20.7 and 13.8
  with both off. The copies' default room is 8 MiB for that reason (VPK 0.7.33, the same sources otherwise; one
  Vita3K run of it with the defaults).

## The estimate made before the Vita runs, and its basis

- `framewait=0`: the period falls from 38.9 ms to the larger of R + S (32.9 ms) and the GPU's picture (about 30 ms:
  the 29 ms from the 3D scene's hand-over plus the first shadow pair), if nothing else binds. The GS worker then
  waits less for the GPU thread and the game less for the worker; the game thread's own work a picture is 32.3 ms
  at 25.7 pictures/s (1,662 ms a window), so it is as near the limit as the GPU thread. **25.7 -> 29-30 pictures/s
  in the First District** is the arithmetic; three threads and the GPU all within 10 % of the period make the
  figure soft. More staging copies by the GPU (the slot's and the off-screen buffer's uploads at their scenes'
  begins find the target still read by the frame before) add small quads to those scenes and take no CPU wait.
  Where the GPU thread already does not wait (the save's room, the pause menu since `bgkeep`, the busier view):
  nothing.
- `regmap=1`: 240,000-406,000 of a picture's 1.66-1.93 M fragments lose a divide, two clamps and the dependent read.
  The only measured price of that read is `fastfs`'s on Destiny Islands (26.8 -> 30.0 pictures/s over the whole
  landscape); no figure for the First District is claimed. With `framewait=1` it should show as a shorter wait at
  the frame's start (the GPU's 29 ms shorter); with `framewait=0` as headroom. CPU: a copy costs about what a
  texture store does, once a window a room.

## On the Vita (2026-11-15, VPK 0.7.33, four runs)

**Correction (2026-11-16): these four runs are Destiny Islands, not Traverse Town.** `tt_vita.txt` without
`goto=3,0,0` loads the card's newest save, the Seaside Shack; the logs read `world 1 room 1` at frame 2,535 and
`world 1 room 0` at 4,285, and no world 3. Read "First District", "the save's room", "the pause menu" and "the
busier view" below as the island's walk, the shack, the pause menu on the island and the island's horizon. The
Traverse Town A/B is in [owed-vita-checks.md](owed-vita-checks.md)'s batch (with `goto=3,0,0`).

`build/ff/vita_batch.sh` through `tools/vita/hw_run.sh`, 21:36-22:05, logs in `build/hw/0.7.33-tt-*` of the main
checkout; the owner's config plus `renderer=native fps=1 wide=1 skipscenes=0`, `tt_vita.txt frames=7000`. One run a
setting (earlier runs of one setting repeat to 0.1-0.2 pictures/s). Means of the watchdog's 2 s windows inside a
stretch (`build/ff/ffstat.py`); ms are a window's.

First District (frames 4,450-5,700):

| setting | pictures/s | wait at the frame's start | recording / submit | GS worker waits for the GPU thread | game waits for the worker | run clocks game / worker / GPU thread |
| --- | --- | --- | --- | --- | --- | --- |
| both off (`framewait=1 regmap=0`: main's behaviour) | 25.8 | 278 | 835 / 1,168 | 1,020 | 162 | 1,674 / 909 / 1,530 |
| `regmap` alone (`framewait=1`) | 26.5 | 265 | 853 / 1,150 | 967 | 102 | 1,713 / 931 / 1,546 |
| `framewait=0` alone (`regmap=0`) | **28.5** | **0** | 938 / 1,038 | 524 | 18 | 1,852 / 991 / 1,695 |
| the defaults (both) | **28.2** | **0** | 940 / 1,000 | 379 | 17 | 1,855 / 975 / 1,679 |

The other stretches, pictures/s (both off / `regmap` alone / `framewait=0` alone / the defaults): the save's room
29.6 in all four (the cap); the pause menu 44.1 / 43.3 / 43.6 / 43.9 (no wait there since `bgkeep`: noise); the
busier view 18.7 / 18.8 / 19.1 / 19.2.

- **`framewait=0`: the First District from 25.8 to 28.2-28.5 pictures/s, the wait at the frame's start from 278 ms a
  window to 0.** 40-44 of a window's 56-57 frames were submitted with the frame before still drawing; no wait was
  made before a palette fill or a texture store in any stretch. The uploads into targets the GPU copies itself rose
  from 52 to 66-77 a window (13,400 to 19,400-25,000 blocks), the CPU's from 259 to 300 ms, as expected. The busier
  view gains 0.4 (its 36-47 ms of waiting gone).
- **What limits the First District now is the game thread**: its run clock is 1,852-1,855 ms of each 2,000 (1,674
  before), and it waits 17-18 ms a window for the GS worker (162 before). The GPU thread runs 1,679-1,695 ms. The
  estimate above said 29-30 and named this limit; the game thread's 32.3 ms a picture became 32.9 at the higher rate.
- **`regmap`: +0.7 pictures/s while the GPU thread waited for the GPU (26.5 against 25.8, the wait 265 against 278),
  nothing once it does not** (28.2 against 28.5: one run each, 0.3 the other way, at the edge of the runs' spread).
  With the wait gone the GPU is not the limit, so cheaper fragments do not show; the submit's own work reads 38 ms a
  window lower with it (1,000 against 1,038). It binds 2,146 clamp windows and 3,306 tiles a window from 63 copies
  (4.0 MiB of 8), 0 binds without room; vitaGL's free CDRAM reads 8.5 MiB with it and 11.0 without. It stays on by
  default as GPU headroom that shows no picture-rate gain in the default configuration: a judgement, as `fragcut`'s
  was. 0 skipped draws in all four runs.
- The console afterwards: `--restore` run, the owner's `config.txt` byte-identical to before (147 bytes, sha1
  9d708274...); the app on the card is 0.7.33 (`hw_run` uploaded the whole app: the card held 0.7.0).

## Vita runs still owed

**Run on the console, 2026-11-17** (VPK 0.8.180; [owed-vita-checks.md](owed-vita-checks.md) "On the Vita"). The
pictures: `regmap=0` is pixel-identical to the defaults at the pause menu and in the First District. Real First
District (`goto=3,0,0`, two runs each, agreeing to 0.1): the defaults 28.85 / 22.65 pictures/s against both off
28.3 / 20.15 in the stretches 3,200-4,450 and 4,450-5,700, so **+0.55 and +2.5 (+12 %)**. The heavier stretch's gain
is all `framewait=0`'s (`regmap=0` alone: 22.8), and most of the lighter stretch's is `regmap`'s (`regmap=0` alone:
28.4). With both off, the GPU thread waits 555 ms a 2 s window at the frame's start; with the defaults, 2-3 ms. The
island holds 29.9 either way. `gputime=1`: the 3D target is 70-75 % of the GPU's busy time and step 3 leaves it as
it was (1,181 against 1,169 ms a window): the gain is the wait it removes. `hoist=0` adds 50-70 ms of 3D target a
window and no change in pictures/s. The by-eye play is still the owner's. The list below is the earlier state.

Updated 2026-11-16 (ticket 8 of the 0.8.0 run's triage; [owed-vita-checks.md](owed-vita-checks.md), one batch on
VPK 0.8.180 with steps 1 and 6):

1. The pictures. **Done since**: pr99-review-fixes.md's console pictures of the First District with these defaults
   (0.7.110 / 0.7.112, `goto=3,0,0`, frame 6,961) are whole; the owner's 0.8.0 play run (defaults, End of the World
   to Traverse Town) reported nothing broken, though nobody was looking for these faults; Vita3K's pairs on 0.8.180 are
   in owed-vita-checks.md. **Left**: `tools/vita/owed_checks.sh pictures` (`shot=5900,1060,2` with the defaults twice
   and with `regmap=0`, compared by `tools/vita/ppmcmp.py` against the defaults' own run-to-run floor), and the owner's
   look by eye (its list is in owed-vita-checks.md).
2. The A/B in Traverse Town itself (the 0.7.33 runs were the island, above): `owed_checks.sh speed` runs both off
   twice in the First District (`goto=3,0,0`) against the `pictures` part's two default runs, and Destiny Islands
   (`distart=1 frames=12000`) with the defaults and both off. `framewait=1` alone is dropped from the list.
3. `gputime=1` with the defaults, with both off and with `hoist=0`: `owed_checks.sh gputime` (optional, 3 runs).

## Left

- **The 3D scene's splits** (2.3 a picture in the First District with three shadows): each shadow's capture into the
  slot given a target of its own (a copy of the slot after the capture, by the GPU: the copy shader of `bgkeep`),
  the sprites of that shadow bound to it, and then every shadow pair goes ahead of the 3D scene as the first already
  does (`hoist`). It is the recorder's and gxmrec's ground (cmdbuf.c `hoist_ok`'s rule that the 3D pass samples no
  target the group draws; the uploads between the pairs go with their group as now). `gputime=1 hoist=0` on the
  Vita prices one split before it is built. **Built (2026-11-16): `shcopy=1`, [shadow-copies.md](shadow-copies.md);
  the Vita runs are owed.**
- **The shadows' sprites**: a scissor from the projected clamp window (77,000-259,000 pixels a picture, 98 %
  discarded).
- **The sky drawn opaque** where its alpha is 0x80 throughout (it is, in both pictures): the clear under it is then
  hidden.
- **`regmap` for PSMT8H textures** (7 of the 46 windows of frame 4,768, under 11,000 pixels): left out because a
  render target can be sampled that way.
- With the wait gone the First District's limit is the game thread (1,855 ms of 2,000, the DMA walks in it), with the
  GPU thread 9 % behind it: R + S is 34.4 ms a picture at 28.2 pictures/s. The uploads into
  targets (252 ms a window, 4.9 ms a picture) are the upload-stamps session's; the candidates of "The GPU thread's
  recording in Traverse Town" stand.
