# The GPU's own time (hardware plan item 6, 0.0.97)

Plan item 6 of "The hardware-level performance plan (after 0.0.68's Vita run)" in [native-plan.md](native-plan.md):
the GPU thread waits for the GPU itself ~1 s a 2 s window in the Dive's effect scenes and ~0.7 s in the Destiny
Islands landscape. This note gathers what the existing Vita logs say about those waits, the change made for them
(the fragment shaders' fast form, `fastfs=`), its checks, and its Vita A/B (0.0.972, 2026-11-11).

## What the existing Vita logs say

**Where the wait is.** `gpu waits: N ms at the frame's start` is `finish_at(0)` (vitagl.c): a `glFinish` at the start
of each frame op, before the GPU thread writes the rings, the targets and the texture copies again. It is the GPU's
tail of the previous frame: the time the GPU still needed after the GPU thread had submitted its last scene. The GS
worker's frame op then waits for the GPU thread (`gs worker's frame op: ... waiting for the GPU thread`) and the game
waits for the worker, so the GPU's time reaches the picture rate.

**The Dive's fights route on 0.0.93** (ppp-native's run, `fight_en.txt` to 18,000, `rscale` 1; a 2 s window a row,
every fourth shown; `win.py` below):

| frame | pictures | GPU waits at the frame's start (ms) | fill, M px (blended) | primitive groups | game / worker / GPU thread (ms) |
|---:|---:|---:|---:|---:|---|
| 1,712 (title) | 115 | 1,605 | 165 (106) | 5,635 | 914 / 207 / 377 |
| 4,607 (the stations) | 59 | 927 | 107 (72) | 23,167 | 1,076 / 991 / 1,001 |
| 5,015 | 45 | 1,152 | 331 (305) | 11,130 | 830 / 691 / 800 |
| 5,778 | 48 | 860 | 161 (133) | 44,948 | 1,026 / 927 / 1,053 |
| 8,952 | 49 | 1,109 | 230 (200) | 13,628 | 1,052 / 863 / 843 |
| 9,426 | 60 | 0 | 39 (0) | 17,040 | 1,277 / 1,242 / 1,321 |
| 10,766 (the floor breaks) | 57 | 0 | 2,807 (36) | 144,050 | 1,813 / 1,485 / 1,455 |
| 13,136 (the Shadows) | 60 | 26 | 37 (2) | 8,729 | 693 / 796 / 932 |
| 16,863 | 42 | 963 | 355 (333) | 44,991 | 1,123 / 950 / 951 |
| 17,101 | 27 | 1,415 | 801 (787) | 20,050 | 858 / 606 / 555 |

- The waits follow the **blended** fill, not the fill: 10,766's 2.8 G px of (mostly opaque) bounding boxes wait 0 ms,
  17,101's 787 M px blended wait 1.4 s at 13.5 pictures/s. The fights themselves (13,000-16,500) are at 30 pictures/s
  with almost no wait; the effect scenes are the stations (4,200-9,000) and the finishers (16,800-17,400).
- At the title (1,712) the waits are the display's pacing (57.5 pictures/s): the scenes cannot finish before a display
  buffer is free. Windows at ~60 pictures a window (the 30 cap) are not GPU-bound either.
- A station window (5,015): ~80 3D draws a picture (3,622 in 92 3D scenes, two 3D scenes a picture), one display, one
  slot capture and one off-screen scene a picture (12 draws), ~6.6 M blended pixels a picture in bounding boxes
  (~25 times the 678 x 384 3D target), and the GPU ~25 ms a picture past the GPU thread's last submit.

**Destiny Islands' landscape on 0.0.95** (playthrough-worlds' `distart=1` run, standing, 12,000 frames): 26.5
pictures/s, ~700 ms of waits at the frame's start every window, the game thread ~1,475 ms, the worker ~1,005, the GPU
thread ~1,250 (the waits inside it). The game thread alone would give ~36 pictures/s; the GPU's tail (~13 ms a picture)
and the GPU thread's idle wait for work (~14 ms) together put the GPU near ~37 ms a picture. That log has no
`fillstat` line, so the blended share there is not known yet.

**What that much time a pixel means.** ~190 M blended pixels a second at the stations is far below the SGX543MP4+'s
fill (4 cores at 222 MHz). The pixels are expensive, not many: every textured fragment of the generated shaders
(shadergen.c, renderer-spec 4.13 "Session 127") runs the GS's integer steps in floats, ~20 vector statements of which
about half are floors (two USSE instructions each), and reads its texel from a coordinate the shader computes
(`tc.xy / tc.zz`, then `* u_gltex.xy` from vgl_shader.h's adapter): a dependent read, which the SGX cannot issue before
the shader runs (a non-dependent read is fetched by the iterator while the fragment waits for its slot). A particle
sprite's shader (tex rgba8 modulate tcc stq, pre-scale 3 2 0) is:

```
r0 = floor(col * 255.0 + 0.5);
r1.xy = tc.xy / tc.zz;
r2 = KH1_SAMPLE(r1.xy);                     // tex2D(tex, r1.xy * u_gltex.xy): dependent
r2 = floor(r2 * 255.0 + 0.5);
r4.xyz = floor(r2.xyz * r0.xyz * 0.0078125);
r4.xyz = min(r4.xyz, 255.0);
r4.w = floor(r2.w * r0.w * 0.0078125);
r4.w = min(r4.w, 255.0);
r6.xyz = r4.xyz * r4.www;
r6.xyz = r6.xyz * 0.0078125;
r6.xyz = r4.xyz * 0.0 + r6.xyz;
r6.xyz = floor(r6.xyz * 1.0 + 0.5);
r4.xyz = clamp(r6.xyz, 0.0, 255.0);
r7.xyz = r4.xyz;
r7.w = floor(r4.w * 1.9921875 + 0.5);
r7.w = min(r7.w, 255.0);
ocolor = r7 / 255.0;
```

So the first thing to try is the cost of each pixel (all draws, the map's translucent layers too), before the
look-changing options (fewer pixels: a half-resolution effects target, capped layers).

## The change: the fragment shaders' fast form (`fastfs=`, 0.0.971)

shadergen.c writes a second form of each fragment shader when `KH1ShaderKey.fast` is set (the backend sets it; the game
side's keys are unchanged):

- **The same formulas on the 0..1 scale, without the rounding steps.** Cv x T x 255 / 128 for MODULATE (plus Av for
  HIGHLIGHT), the pre-scale Cs x (pre_a x As x 255 / 128 + pre_d) (or FIX / 128), fog as lerp(FOGCOL, C, F), the stored
  alpha As x 255 / 128 clamped. The alpha test still compares As in the GS's units, floored once (0.1.1: made from At
  and Av rounded to their bytes, as the exact form does: floored once, the Vita's GPU dropped whole triangles at
  As = AREF; docs/native-plan.md "Triangles flickering on the Vita").
- **`fastfs=2` (the default): the texel read straight from the interpolated coordinate**: `tex2D(tex, tc.xy)` for UV,
  `tex2Dproj(tex, tc.xyz)` for ST / Q (the vertex shader already passes Q in `tc.z`, 1 for UV). Only where the shader
  has no REGION_CLAMP / REGION_REPEAT step; and only for a texture at its own size: a draw that samples a target at
  another scale (`u_gltex` not 1) gets the form 1 program at the draw (vitagl.c, counted in the log line below).
- **The exact form stays** for A1B5G5R5 (its 5-bit steps), TEXA (the shader's own alpha), the frame reads (FETCH blends,
  FBMSK) and DATE. `kh1_shader_fast(key)` says which form a key gets; vitagl.c keeps one program per key and form.

The particle sprite above, `fastfs=2`:

```
r0 = col;
r2 = tex2Dproj(tex, tc.xyz);                // non-dependent
r4.xyz = r2.xyz * r0.xyz;
r4.xyz = r4.xyz * 1.9921875;
r4.xyz = min(r4.xyz, 1.0);
r4.w = r2.w * r0.w;
r4.w = r4.w * 1.9921875;
r4.w = min(r4.w, 1.0);
r6.w = r4.w * 1.9921875;
r6.w = r6.w * 1.0 + 0.0;
r4.xyz = r4.xyz * r6.www;
r4.xyz = clamp(r4.xyz, 0.0, 1.0);
r7.xyz = r4.xyz;
r7.w = r4.w * 1.9921875;
r7.w = min(r7.w, 1.0);
ocolor = r7;
```

| config | default | what |
|---|---|---|
| `fastfs=` | 2 | 0 the exact GS steps (as before 0.0.97); 1 the fast form, every texel read as before; 2 the fast form with the direct read where it can |

The watchdog's new line (beside `fillstat=`): `fastfs=N: draws with the exact fragment form A, the fast form B, the fast
form reading its texel direct C (D of a target at another scale read through the view)`.

**The look change.** A colour can differ from the exact shader's by a few steps of 255: the exact form floors each
product, the fast form does not, and a pre-scale of 2 x As doubles the colour's own difference. tests/host/shadergen_test.c
("fast") runs both forms through the CPU interpreter on 120,000 random cases (keys, colours, texels, fog, AREF, FIX):
the same discards, the same texel coordinate, the largest byte difference 6, 1.5 % of output bytes more than 2 apart.
The Vita3K captures below compare whole pictures.

### Checks

- tests/host/shadergen_test.c: PASS (38 checks), the parse sweep now over the three forms (12,288 variants, every form
  read back, `tex2Dproj` among them); tests/host/vgl_shader_test.c: PASS (13 checks: the direct `tex2D(tex, tc.xy)` is
  not rewritten to the scaled read).
- Vita3K, 0.0.971, `fight_en.txt` to 17,000, `fastfs=0` against `fastfs=2`: see "Pictures" below.

## Pictures (Vita3K)

vitaGL's `shot=` comes out black in Vita3K (the CPU reads no GPU pixels there), and a window capture timed from the
log lands a second or two apart run to run, so 0.0.972 adds `hold=F1,F2,...` (main.c, a debug switch, off by default):
the game thread stops 8 s at each frame listed and the capture is taken in that still. The script and `pdiff.py` (the
difference of two captures over the game area, the FPS counter left out) are in the session's notes folder.

0.0.972, `fight_en.txt` to 17,200, `hold=4800,5400,6200,8950,13500,16900,17100`, `fastfs=0` against `fastfs=2`
(1,920 x 1,084 window captures, so each Vita pixel is about two; differences in 0..255 per channel):

| frame | scene | mean | largest | pixels > 2 | > 8 | > 32 |
|---:|---|---:|---:|---:|---:|---:|
| 4,800 | first station, the walk tutorial | 1.24 | 136 | 12.4 % | 0.05 % | 0.012 % |
| 5,400 | the station's light | 1.78 | 8 | 39.6 % | 0 | 0 |
| 6,200 | the sword's pedestal | 1.30 | 29 | 12.9 % | 0 | 0 |
| 8,950 | the staff's lines ("The power of the mystic.") | 2.22 | 32 | 71.1 % | 0 | 0 |
| 13,500 / 17,100 | the Shadows | (another moment) | | | | |

- The station pictures are the same to the eye; the difference is a step or two over the dark gradients and the
  light (the fast form does not floor its products, so a colour may come out a step brighter), and single pixels on
  Sora's outline at 4,800 (the alpha test's edge: As compared from the unrounded vertex colour).
- From the fights on the two runs are at different moments (Sora's attack and the Shadows' places differ, the HUD is
  up in one): the fight's state drifts between Vita3K runs, so those pairs say nothing about the shaders.
- In the `fastfs=2` run 80.5 % of the draws read their texel direct, 7.3 % take the fast form with the computed read
  (clamps, regions; 168 draws of a target at another scale), 12.2 % keep the exact form (A1B5G5R5, TEXA, frame reads).
  No shader failed to compile or link in Vita3K (`kh1-vgl: shader compile failed` / `link failed`: none).

Captures in the notes folder (`gpu-fill-shots/`): `v3k-0.0.972-fastfs0-F.png`, `v3k-0.0.972-fastfs2-F.png` and
`v3k-0.0.972-diff-x8-F.png` (the difference times 8).

## The Vita A/B (0.0.972, 2026-11-11)

Six runs of 0.0.972 on the Vita (`tools/vita/hw_run.sh`, `renderer=native fps=1`), one config line apart:
`fight_en.txt` to frame 18,000 with `fastfs=0`, `fastfs=2`, `fastfs=1` and `fastfs=0 rscale=0.75`, and the Destiny
Islands landscape (`distart=1`, standing, to 12,000) with `fastfs=0` and `fastfs=2`. Logs in each run's
`build/hw/<run>/kh1.log` (not in Git); `win.py` reads them a window at a time. Below, a row is 1,000 frames: pictures
a second, the GPU waits at the frame's start as a share of the time, and fillstat's blended pixels a window (M).

**Destiny Islands landscape** (frames 5,000-12,000 standing; the rows are all alike):

| | pictures/s | waits | blended M a window |
|---|---|---|---|
| `fastfs=0` (the 0.0.96 shaders) | 26.8 | 36 % (~720 ms a window) | 26 |
| `fastfs=2` (the default) | **30.0** | **1.2 %** (~25 ms) | 29 |

The landscape reaches the 30-picture cap: the GPU's waits there were the fragment shaders' cost.

**The Dive's fights** (`fight_en.txt`; the 30-picture rows are the fights, the 60-picture rows before frame 3,000
the title and menus):

| frames | `fastfs=0` | `fastfs=2` | `fastfs=1` | `fastfs=0 rscale=0.75` |
|---|---|---|---|---|
| 1,000-2,000 (60/s) | 55.3 / 58 % | 56.3 / 2.4 % | 56.3 / 3.2 % | 57.3 / 1.6 % |
| 2,000-3,000 (60/s) | 47.2 / 64 % | 57.5 / 22 % | 58.0 / 50 % | 59.9 / 3.0 % |
| 4,000-5,000 | 27.1 / 42 % | 27.3 / 12 % | 27.3 / 12 % | 29.4 / 4.8 % |
| 5,000-6,000 | 23.9 / 44 % | 26.7 / 19 % | 27.7 / 22 % | 29.6 / 20 % |
| 6,000-7,000 | 28.2 / 33 % | 29.6 / 4.7 % | 29.2 / 6.8 % | 30.0 / 3.1 % |
| 7,000-8,000 | 27.7 / 29 % | 28.3 / 5.6 % | 28.9 / 6.2 % | 30.0 / 2.0 % |
| 8,000-10,000 | 29.1 / 16 % | 29.7 / 3.5 % | 29.7 / 3.4 % | 29.9 / 3.0 % |
| 12,000-16,000 | 29.3 / 9.7 % | 29.6 / 1.2 % | 29.6 / 1.2 % | 29.8 / 0.5 % |
| all after frame 1,000 | 30.6 / 24.8 % | 31.7 / 6.6 % | 31.9 / 9.0 % | 32.7 / 4.4 % |

(pictures a second / waits.) The runs drift apart by a few hundred frames late in the pad (the finisher falls at
~16,000 in `fastfs=0`, ~17,200 in `fastfs=2`), so the finishers are compared window by window:

| the finisher's heaviest windows | pictures a 2 s window | waits a window | blended M a window |
|---|---|---|---|
| `fastfs=0` | 28-33 | 1,335-1,463 ms | 690-800 |
| `fastfs=2` | 39-45 | 971-1,190 ms | 1,026-1,099 |
| `fastfs=1` | 38-42 | 1,086-1,238 ms | 1,009-1,064 |
| `fastfs=0 rscale=0.75` | 40-45 | 1,010-1,181 ms | 538-613 |

What it says:

- **Fill-bound, and the pixels were expensive.** The fast form cuts the waits to a quarter over the whole pad
  (24.8 % to 6.6 %) and clears the landscape; `rscale=0.75` (0.56 times the pixels) does about the same for the waits
  (4.4 %). In the finisher both give ~40 % more pictures (~15 to ~21 a second) and the GPU still waits ~1 s a window:
  there the blended layers are the cost whatever each pixel costs.
- **The direct read helps.** `fastfs=2` against `fastfs=1` is even in most rows, and 22 % against 50 % of waits in the
  heaviest 60-picture stretch (frames 2,000-3,000); in that stretch the direct read halves what the fast math leaves.
  So the SGX takes `tex2D(tex, tc.xy)` / `tex2Dproj(tex, tc.xyz)` straight from the varying as non-dependent reads.
- **Draw shares on the Vita** (`fastfs=2`): the fights 80.5 % direct, 7.0 % fast, 12.5 % exact; the landscape 58.3 %
  direct, 25.6 % fast, 16.1 % exact; 169 draws in the whole fight run read a target at another scale through the view.
- **A one-time compile.** The fast forms are new shaders, so the first run with them compiles each as it first appears
  (windows with 0.6-1.6 s of program setup, 12 s over the fight run against 1 s with `fastfs=0`). vitaGL keeps them in
  its disk cache (`ux0:data/kh1/shaders-vitagl`): the next run with `fastfs=2` set up the same intro scenes in 15 / 8 /
  36 ms against 592 / 701 / 818 ms. A player meets the hitch once per scene after installing, as with any new shader.
- No compile or link failures; the only Shader Compiler output is "unreferenced local" warnings (the fast form's
  unused `r` registers).
- **Not measured:** Traverse Town (no pad reaches it in this tree) and `rscale=0.75` together with `fastfs=2`.

`fastfs=2` stays the default; `fastfs=0` keeps the exact shaders for comparisons.

**Next:** the finishers stay GPU-bound at ~1 G blended pixels a window. Only the options that change the picture are
left for them: a half-resolution effects target, emitters merged per draw, a cap on overlapping full-screen layers.
Each needs a switch and Vita3K captures, as here. The other suspect from before (vitaGL's STORE_DEPTH_STENCIL loading
and storing the D32 + S8 surface every scene) is not what the waits follow: they follow the blended pixels.

`win.py` (one line a watchdog window: frame, pictures, the waits by kind, fillstat, the threads) is in the session's
notes folder; any of these logs reads with it.
