# The GPU's fill: the pause menu's background kept, the frame copy's shader (`bgkeep=`, `fragcut=`)

Moved out of `docs/native-plan.md`, which had reached the repository's 512 KiB limit for one file
(`tools/check_no_assets.sh`). 2026-11-14/15, `feat/gpu-fill-2`, VPK 0.6.81 (0.6.83 after the merges of main);
config.txt `bgkeep=`, `fragcut=`; host `KH1_HOST_BGKEEP`, `KH1_HOST_FRAGCUT`. "The plan" below is
`docs/native-plan.md`; its sections are named in quotes.

"Traverse Town's waits" left one stretch whose limit is the GPU itself: the pause menu over the First District, 21.7
pictures/s with the GPU thread asleep 30.9 ms of each 46 waiting for the GPU to finish the picture before. This
section counts what the GPU is given in a picture there and in the busier view, pixel by pixel, removes what can go
without changing the picture, and says what the count rules out. **Nothing here was run on the Vita until the runs of "On the Vita" near the end** (another
session has the console): the pixel counts and the picture checks are the host's GPU stand-in's, Vita3K ran the
build, and the gain is an estimate whose basis is given.

**The count** (step 1). `fillstat=` added up bounding boxes then (triangle areas since #527, [DEBUG.md](DEBUG.md)): no pass,
no draw kind, nothing for the native draws, and a box is not the pixels (a window of the busier view reads 37-52 M
pixels of boxes, 12-20 M blended, for 32 pictures; the count below is 1.8 M pixels a picture, 0.64 M blended). So
the count is made where pixels are: the host's stand-in for sceGxm (tests/host/gxm_mock.c, the `kh1-arm-gxm` binary)
rasterises a picture's every draw, and with `KH1_HOST_GXM_CALLS=1` now prints a line a draw: the pixels its
triangles covered inside the scissor, the ones its shader discarded, the ones that failed depth, the ones it wrote
that left colour, depth and stencil as they were, and the blended or alpha-tested writes of earlier draws of the
scene that it covered opaquely (work a tile renderer has done by then). `tools/host/filltable.py RUN.log [--frame F]
[--md]` joins those lines with the frame's calls (each line names its call) into a row a scene, a row a draw kind
(the pipeline's text) and the largest draws. The stand-in takes gxm.c's list, which leaves out a few draws vitagl.c
makes (a scene sampling its own target, a few native vertex variants: 23 of the busier view's 272, counted as 0).
The route is `tt_vita.txt` with `KH1_HOST_GOTO=3,0,0` (the First District from the card's save, the pad's START at
5,700), Vita-like (`KH1_HOST_VITALIKE=1`), 678 x 384 for the 3D target and 678 x 448 for the display.

A pause-menu picture (frame 5,813; 114 draws, 2 scenes), before:

| scene | draws | pixels | targets' worth | blended | opaque | discarded by the shader |
| --- | --- | --- | --- | --- | --- | --- |
| display, 678 x 448 (the frame copy) | 1 | 303,744 | 1.00 | 0 | 303,744 | 0 |
| 3D target, 678 x 384 | 113 | 4,113,137 | 15.80 | 3,594,553 | 518,584 | 172,745 |
| **the picture** | 114 | **4,416,881** | | 3,594,553 | 822,328 | 172,745 |

and its 3D scene by draw (the first eight are the background, drawn the same every picture while the menu is up):

| draw | pipeline | pixels |
| --- | --- | --- |
| the clear (96 vertices, 16 strips, writes Z) | flat, opaque | 260,352 |
| the shrunk field, 256 x 192 stretched to the target (capture.c's copy, loaded back every frame) | CT24 texture, opaque | 258,232 |
| its blur: 8 sprites, each the whole target, alpha 32-64 | CT24 texture, Cs x As + Cd x (1 - As) | 2,065,856 |
| four tints, each the whole target (darken, lighten, darken, a 50 % black) | flat; two subtract, one adds, one blends | 1,041,408 |
| the pattern over it (3 sprites, half its texels transparent) | P4 texture, additive, alpha test | 260,352 |
| the bars and the windows' panels (4 draws) | flat, blended | 120,986 |
| text, icons, cursors (26 draws) | P4 / P8, blended, alpha test | 82,509 |
| the three characters (75 native draws) | P8, fog, depth | 23,442 |

So the menu is one thing: **3.89 M of the 4.11 M pixels are a background that does not change**, 3.37 M of them
blended one layer over the other (13 of the 15 layers), which a tile renderer cannot leave out: it shades a blended
fragment when it arrives. Nothing in the picture is hidden work in the other senses looked for: no draw has every
pixel discarded, depth-failed or written unchanged (0 of 114), no opaque draw covers earlier blended or tested writes
(0 pixels), no draw is scissored out, no pass runs twice.

A busier-view picture (frame 6,643 of the same route; 272 draws, 12 scenes):

| scene | draws | pixels | targets' worth | blended | alpha-tested | opaque | discarded | failed depth |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| display (the frame copy) | 1 | 303,744 | 1.00 | 0 | 0 | 303,744 | 0 | 0 |
| three shadow passes, off-screen 256 x 256 | 44 | 82,061 | 0.30-0.67 | 0 | 10,877 | 71,184 | 0 | 1,305 |
| three shadow copies into the slot, 256 x 192 | 3 | 64,520 | 0.33-0.65 | 0 | 0 | 64,520 | 0 | 0 |
| 3D target, the room (cleared, depth) | 184 | 1,062,305 | 4.08 | 349,882 | 452,071 | 260,352 | 65,237 | 136,537 |
| 3D target, four more scenes (a shadow each, the effects, the HUD) | 40 | 294,063 | 1.13 | 294,063 | 0 | 0 | 139,726 | 1,471 |
| **the picture** | 272 | **1,806,693** | | 643,945 | 462,948 | 699,800 | 204,963 | 139,313 |

The 3D target's draws by kind: the clear 260,352; the sky (5 native draws, blended, no depth) 260,352; the map's
alpha-tested opaque draws (79 native draws) 452,071, of which 136,537 fail depth; the shadows' sprites (they sample
the slot; 3 draws) 152,035, of which 147,471 are discarded as transparent; the lamps' glows (8 additive sprites)
91,266, half discarded; the HUD (24 draws) 112,026. 14 draws have no effect at all (27,538 pixels: map pieces wholly
behind others, known only once rasterised); no opaque draw covers earlier blended work.

That is a quarter of the menu's pixels, and the Vita's own log agrees that the GPU is not this stretch's limit: the
0.5.0 run waited 0-4 ms a 2 s window for the GPU there (the menu: 1,322), and "Traverse Town's waits" names the GPU
thread. What a picture there does cost the GPU beyond its fragments is the scenes: the 3D target is ended and begun
again for each shadow after the first (the shadows share the off-screen buffer and the slot, so their passes cannot
all go ahead of the room's scene: cmdbuf.c's `hoist` moves the first), each a store and a load of 260,352 pixels of
colour and of depth: 1.39 M pixels loaded in this picture against 1.81 M shaded. On the Vita the 0.5.0 log has 2.3 3D
scenes a picture (`rbjoin` joins the palette read-backs' splits that the host's list still has). That is the
recorder's and the submit's ground (the uploads into the slot's pages between the scenes are what makes it hard), so
it is named here and left.

**What was cut** (step 2). Each on by default with an off switch; both are in host/port/gxmrec.c, the walk from the
frame's commands to the calls a backend makes, so vitagl.c and the stand-in's gxm.c get the same list.

1. **The unchanged background kept** (`bgkeep=1`; 0 off, 3 with a line a change of plan). When the leading draws of
   the 3D target's first scene are the same as the frame before, they are drawn once into a target of their own and
   one opaque copy of it replaces them from the next frame on. "The same" is a hash, a draw at a time, of what
   decides its pixels: its batch key (pipelines, sampler, scissor, target), its draw state, its 64 bytes of uniforms,
   its vertices (the 29 bytes of each that are not padding), and for the texture entry and the palette slot it
   binds, the frame each was last filled in (a `TEXTURE` or `CLUT` command of the list; a palette read back from a
   target in the same frame rules the draw out). A draw can be kept when it depends on nothing but itself: a GS path
   draw of triangles with its vertices in the ring, one pipeline, no depth or stencil test, no frame read, no target
   sampled; the first must cover the whole target opaquely (every pixel and channel defined: sprites whose columns
   or rows join across it, checked edge to edge), and a kept draw may write depth only as one value over the whole
   target (the clear's), which the copy then writes too. The run ends at the first draw that cannot be kept, is cut
   back to its last draw that covers seven eighths of the target (the bars, text and cursors after it are left to
   the frame: a cursor moved does not drop the background), and is worth keeping from three targets' worth of
   pixels. After four frames with the same run, the frame's list ends with one more scene: the kept draws again, into target index 31 (`KH1_GXM_KEEP_TGT`: sized and scaled as the 3D
   target, no depth, not found by the lookups by kind), placed last because every texture entry and palette the
   draws bind is by then as they found it (neither cache refills an entry a draw of the frame uses). The backend says
   whether it drew that scene (`keep.made`); from the next frame, while the leading draws still hash to the kept
   ones, they are replaced by `set_texture` (the kept target, whole: `wtex` 2, s and t over its own size), one
   `set_programs` and a six-vertex draw whose vertices the list carries (`keep.v`; the backend puts them past the
   frame's own in its copy of the vertex ring). The copy's fragment shader is new: `KH1_TFX_COPY` (shadergen.c),
   `ocolor = tex2D(tex, tc.xy)`, the texel as it is in every channel. A DECAL sprite would not do: a target's stored
   alpha is on the 0x80 scale (blend.h), and no texture function of the GS's writes it back unchanged. When the hash
   stops matching the kept background is dropped in that frame (the frame is drawn whole, as before) and the next one
   waits for four steady frames again, and longer each time one lasts less than 30 frames (4, 8, ... 128 frames), so
   a background that changes every few frames is not drawn twice for nothing. When more leading draws have settled
   than are kept, the longer run is kept in its turn while the shorter one is still copied (the menu fades in: its
   clear, field and blur are steady 20 frames before its tints are, and were kept alone at first: 2.52 M of the
   3.89 M pixels). A list that does not begin the 3D target afresh (an empty or repeated frame, the rest of a frame a
   store split) leaves the kept background and the comparison as they are. A frame with no room for the six
   vertices, a recorder with all 32 targets in use, or a backend that never set `keep.on` (the recorder's own count
   of calls, the tests) gets the plain list.
2. **The frame copy's shader** (`fragcut=1`; 0 off, 2 below). The copy of the 3D target to the display, 303,744
   pixels of every picture the game draws, samples it as a CT24 texture, so its shader is the TEXA one, which
   vitagl.c's fast form does not take: 18 statements, four of them `floor`, to make an alpha that the display's
   colour mask then drops, and to multiply the texel by a vertex colour of 0x80 (that is, by one). A GS path draw
   that writes no alpha, does not blend, test alpha, fog or read the frame, takes its alpha from TEXA, and is DECAL
   or MODULATE with 0x80 in every vertex's R, G and B, is given the DECAL key with no TEXA step instead: the same
   colour bytes. When the texture is point sampled the backend picks that key's fast form (the read and the output,
   once the moves are folded). When it is filtered, as the frame copy is, the exact form of it (10 statements, two
   `floor`): a filtered texel is not a whole byte, the exact form rounds it itself and the fast form would leave
   that to the GPU's store, which may round a tie the other way; so `fragcut=1` asks for the exact form
   (`KH1GxmCall.exact`) and the bytes stay the same on any GPU, and `fragcut=2` (opt-in: it can move a pixel one step
   of 255 where a filtered value is exactly half way) lets the fast form take those too.

Not cut, with the reason: **draws with no effect** (none in the menu; in the room they are map pieces behind
others, which the depth test already rejects before shading, and which the CPU cannot know without rasterising);
**draws under a later opaque one** (0 pixels in both pictures: the game clears and then draws back to front);
**alpha test off where it cannot fail** and **blend off where As is always 0x80** (the map's draws and the sky: they
need each texture's and each cached vertex run's alpha range, which is the texture cache's and the map renderer's
code; with the room not limited by the GPU it buys nothing measurable now); **the scenes' splits** (above);
**the display copy merged into the present** (one resampling instead of two: it changes the picture).

**The fill after** (the same pictures; the menu's from the counts above, the kept draws replaced by the copy's
260,352 pixels):

| a picture | pixels before | after | blended before | after |
| --- | --- | --- | --- | --- |
| the pause menu: the 3D target | 4,113,137 (15.80 targets) | **487,289** (1.87) | 3,594,553 | **226,937** |
| the pause menu: with the display's copy | 4,416,881 | **791,033** (-82 %) | 3,594,553 | 226,937 |
| the busier view | 1,806,693 | 1,806,693 | 643,945 | 643,945 |
| the frame copy's shader, both pictures (303,744 pixels; the copy is filtered) | TEXA, exact: 18 statements, 4 `floor` | DECAL, exact: 10 statements, 2 `floor` (`fragcut=2`: the fast form, the read and the output) | | |

**Checked on the host.**

- Unit tests (x86 `-m32` in the kh1-host-tc container; both in tests/port_selftest.sh's list). `cmdbuf_test`'s new
  `bgkeep` (101 checks in all): 63 frames of a clear, four blended sprites over the whole target, a tint, a small
  textured sprite and a sprite that moves every frame, each frame's commands walked by a list with the kept
  background on and by one without and each replayed from its calls alone into a target that starts as garbage:
  **0 pixels differ in any frame**, while the first list keeps the two steady commands once and copies them from the
  next frame on, keeps the three once the tint settles (a copy in every frame meanwhile), drops the kept background
  in the frame a sprite's colour changes and keeps the new one, draws whole frames with `bgkeep=0`, and keeps it
  through lists that draw nothing. `shadergen_test` (45 checks): `fragcut` (8 keys, 72,000 cases, a third of them
  filtered texels: the DECAL key's exact form gives the colour bytes of the key it replaces in all of them; so do its
  fast forms under the interpreter's rounding) and `copy` (12,288 cases: the copy shader's four bytes are the
  texel's, in the exact and both fast forms; only an RGBA8 texture read by UV has one).
- The stand-in's pictures, the cuts on (the defaults) against `KH1_HOST_BGKEEP=0 KH1_HOST_FRAGCUT=0`, the ARM binary
  under qemu-arm, Vita-like, hashes of the display and the 3D target (alpha included). Every pixel of a picture
  through the shader interpreter is ~0.3 ms under qemu on the shared VM (the menu's two frames: 54 minutes), so
  these compare every 4th pixel each way and the two rows and columns at each edge (`KH1_HOST_GXM_SPARSE=4`, new:
  each such pixel computed as ever), except the one picture below that is whole. The stand-in rasterises only a
  picture's frames; the keep scene is now rasterised in whatever frame it falls (it would else copy a target never
  drawn).
  - Traverse Town, `tt_vita.txt` + `KH1_HOST_GOTO=3,0,0` to 6,950, a picture every 251 frames from 3,000:
    **the 28 hashes the same** (14 pictures to frame 6,274, 7 of them with draws: the save's room, the
    First District at 4,266-5,270, and the pause menu at 5,772 and 6,023, 107 draws against 114; the run was stopped
    by the machine's load before its last two pictures). The build before the kept run could grow (the same cuts,
    the first 3 layers kept) ran the route whole: **32 hashes the same**, the busier view's at 6,525 among them
    (249 draws). Its counts: 2 kept backgrounds made in the menu (3 draws at 5,710, 8 at 5,724), 377 frames copied,
    dropped when the menu closes at 6,102; 9,866 draws given the DECAL shader, every one in its exact form (the
    frame copy is filtered). One thing seen: as the menu closes the first three layers are steady while the tints
    fade out, so they are kept once more for 15 frames (one scene of 2.5 M pixels spent); the wait before the next
    then doubles.
  - The pause menu closer up, a picture every 17 frames from 5,745 to 5,813 (every 8th pixel): the 10 hashes the
    same, 107 draws against 114. The trace (`bgkeep=3`): 3 of the 19 leading draws kept at frame 5,710 (the clear,
    the field, the blur: 2.52 M pixels; the tints were still fading in), all 8 at frame 5,724 (3.88 M), copied from
    the frame after each, nothing dropped.
  - One pause-menu picture whole (frame 5,813, every pixel): **not finished**. The reference without the cuts took 54 minutes (display
    `2c541354`, 3D target `cb8a9b8a`); the run with them had not reached the frame after eight hours on the
    machine as loaded as it was, and was stopped. The whole-picture check is the unit test's (every pixel of its
    128 x 32 window, 63 frames) and the sparse ones above.
  - Destiny Islands' beach, the same pad with `KH1_HOST_GOTO=1,3,10`: **the 22 hashes to frame 5,521 the same** (5 pictures with draws, 191-241
    draws each), and all 32 to 6,776 in the build before; nothing is kept there (0 kept backgrounds), 7,998 frame
    copies in the exact DECAL form.
- What the host does not show: the stand-in runs gxm.c and the shaders' exact forms. vitagl.c's own part (the kept
  target's view scale, the six vertices in its ring copy, the copy program in the fast form, the frame copy's
  program choice) is Vita3K's below and the Vita's.

**Checked in Vita3K.**

VPK 0.6.81 on vitagl.c, `tt_vita.txt` with `goto=3,0,0`, `renderer=native fps=1 wide=1 frames=6400`, held 8 s at
5,600 / 5,790 / 5,900 / 6,050 / 6,300 for window captures (build/gf/v3k/ in the worktree): the defaults with
`bgkeep=3`, `bgkeep=0 fragcut=0`, and `fragcut=2`. All three ran to the end with 0 skipped draws and no shader or
link error (the copy program and the DECAL ones compiled). With the defaults the trace reads: 7 of 18 leading draws
kept at frame 5,728 (the emulator returns zeros for the capture's read-back, so its menu has no blur: clear, field,
four tints, pattern, 1.78 M pixels), copied from 5,729 to 6,106 (377 frames, 6 draws a picture left out: the
`bgkeep` line's 21-57 frames a window), dropped once when the menu closes. `fragcut`: 15-20 draws a window, all in
the exact form; with `fragcut=2` the same draws in the fast form. The pictures: the menu at 5,790 is whole (the
panels, the list, the three characters, the table, the bars) in all three. The runs are not the same frame for
frame (the room's load lands on 2,836, 2,846 and 2,839), so the captures are not compared pixel for pixel: at 5,790
the defaults and the cuts-off run differ only inside the box of the three animated characters, the background, bars
and text outside it byte for byte the same. Vita3K's milliseconds are its JIT's: none is read here.

**The estimate, and its basis.** In the 0.5.0 Vita log the menu's window is 43 pictures in 2,002 ms (46.5 ms a
picture), the GPU thread asleep 1,322 ms of it waiting for the GPU at the frame's start (30.7 ms a picture) with
its own submit (8.6 ms a picture) running beside the GPU's work: the GPU is busy the whole period, so a picture's
4.42 M pixels and the present's 0.52 M (the 960 x 544 quad from the display target, not in the list) cost it about
46 ms, 9.4 ms a million. At that price the 0.79 + 0.52 M pixels left cost ~12 ms, and less if a blended pixel costs
more than an opaque one (the kept ones were nearly all blended; what is left is 17 % blended). Every thread's own
work a picture is under 33.3 ms there (game 14.7 ms, GS worker 23.4, GPU thread 14.9, each its run clock over 43
pictures), so the menu should go **from 21.7 pictures/s to the 30 the game asks for**, the GPU thread's wait for the
GPU from 30.7 ms a picture to about none. The frame the background is kept in costs one extra scene of 3.89 M
pixels (~36 ms, once a menu). In the field `fragcut` takes 8 of the frame copy's 18 statements and two of its four
`floor` (with `fragcut=2` all but the read and the output) off 303,744 pixels of the ~2.3 M a picture shades with the
present: a few per cent of the GPU's time where the GPU is not the limit (it waits 0-4 ms a window in the busier
view, ~170 in the First District since `zstore`), so no pictures/s are claimed for it; it is headroom for the
stretches the other sessions' cuts move onto the GPU.

**On the Vita (2026-11-15, VPK 0.6.83: this branch with main at `99bec2e8` merged).** Eight runs through
`tools/vita/hw_run.sh`, logs in `build/hw/0.6.83-*` of the main checkout; the owner's config plus `renderer=native
fps=1 wide=1 skipscenes=0`; Traverse Town is `tt_vita.txt frames=7000`, settings alternated, two runs each. Means of
the watchdog's 2 s windows inside a stretch (the reading of "0.6.0 on the Vita"; it gives that section's 25.1 / 24.0 /
18.7 from `0.6.0-tt-base-1`). Pictures/s, and in brackets the `gpu waits` line's ms a window at the frame's start:

| stretch (frames) | 0.6.0 | defaults, run 1 / 2 | `bgkeep=0` 1 / 2 | `fragcut=0` 1 / 2 |
| --- | --- | --- | --- | --- |
| the save's room (3,030-4,070) | 29.8 (57) | 29.5 (52) / 29.6 (47) | 29.6 (49) / 29.6 (48) | 29.7 (45) / 29.8 (44) |
| First District (4,450-5,700) | 25.1 (408) | 26.2 (268) / 26.1 (275) | 26.3 (292) / 26.1 (277) | 26.1 (303) / 26.1 (299) |
| **the pause menu (5,745-6,030)** | 24.1 (1,520) | **43.2 (0) / 43.2 (0)** | **25.0 (1,506) / 25.0 (1,507)** | 43.6 (0) / 43.7 (0) |
| the busier view (6,560-6,950) | 18.7 (147) | 19.1 (43) / 19.1 (35) | 19.0 (46) / 19.2 (39) | 19.0 (44) / 18.8 (42) |

(The menu is read to 6,030 because the second default and second `bgkeep=0` run write a picture at frame 6,050,
which holds the game for seconds; to 6,095 the runs without it read 43.4 with the defaults, 25.0 with `bgkeep=0`,
43.7 / 43.8 with `fragcut=0`.)

- **`bgkeep`: the pause menu from 25.0 to 43.2 pictures/s, both runs, and the GPU thread's wait for the GPU at the
  frame's start from ~1,507 ms of each 2 s window to 0.** The menu is not capped at 30 (a picture a game frame, and
  the game's frames come faster there), so the gain is larger than the estimate above, which stopped at 30. The
  `bgkeep` line: 2 kept backgrounds made as the menu fades in, 0 dropped while it is up, 7 draws a frame left out;
  at the close 1 more made and 2 dropped (the wasted scene named above). With the GPU out of the way the menu's
  threads run 1,758 (game) / 1,036 (GS worker) / 1,707 ms (GPU thread) of a window against 1,144 / 859 / 793: the
  limit there is now the game thread and the GPU thread.
- **`bgkeep` elsewhere: nothing, within noise** (First District 26.2 / 26.1 against 26.3 / 26.1, the busier view
  19.1 / 19.1 against 19.0 / 19.2; runs repeat to 0.1-0.2). Nothing is kept outside the menu.
- **`fragcut`: no gain measured.** First District and the busier view are within noise of `fragcut=0`; the GPU wait
  in the First District reads ~28 ms a window lower with it (268 / 275 against 303 / 299), which is at the edge of
  the runs' spread (`bgkeep=0`, which has `fragcut` on: 292 / 277). In the pause menu `fragcut=0` reads 0.4-0.5
  pictures/s **higher** in both runs (43.6 / 43.7 against 43.2 / 43.2), small but repeated, and not explained here:
  the menu is no longer GPU-limited, so it is not the shader's cost on the GPU. `fragcut` stays on by default as a
  cut of GPU work that shows no picture-rate gain; that is a judgement, not a measurement.
- **The picture.** `shot=6050,1,1` with the defaults and with `bgkeep=0` (the display 678 x 448 and the 3D target
  678 x 384, as PPMs): every pixel of the kept background is the same in both. The 7,595 (display) and 6,304 (3D
  target) pixels that differ all lie inside Sora's animated model in the menu (his pose runs on the clock, and the two
  runs reach frame 6,050 at different times: 43 against 25 frames a second), plus one digit of the menu's play-time
  clock in the 3D target. So the two pictures are not the same moment and this is not a whole-picture identity; it is
  one for everything `bgkeep` draws.
- **Destiny Islands** (`distart=1 frames=12000`, one run each): defaults 29.0 (frames 4,000-12,000) / 30.0 (from
  6,000), both cuts off 29.2 / 30.0; 0.6.0 read 29.3 / 30.0. One pair, 0.2 apart in the loading stretch: not told
  from noise.
- Against 0.6.0 the other stretches' differences (First District +1.0, the busier view +0.4) are main's merged work,
  not this branch: they are the same with the cuts off.
- The console afterwards: `--restore` run, the owner's `config.txt` byte-identical to before the batch (147 bytes,
  sha1 9d708274...); the app on the card is 0.6.83.

**Vita runs still owed** (the first, the second's `bgkeep=0` half and the Destiny Islands pair of the fifth are
done above; the list as written before them; `tt_vita.txt frames=7000 renderer=native fps=1 wide=1 waitprof=1`, the settings
alternated, two runs each, read per stretch with `waitprof.py`):

1. VPK 0.6.81, the defaults against `bgkeep=0 fragcut=0`: pictures/s and the `gpu waits` line's wait at the frame's
   start in the pause menu (frames 5,745-6,095; expected 21.7 -> ~30 and ~1,320 -> under 200 ms a window), and the
   `bgkeep` line there (expected: 2 kept backgrounds made as the menu fades in, ~40 pictures a window copied, 7 draws and ~3.5 M
   pixels left out a picture). The First District and the busier view: no change beyond noise.
2. The same with `bgkeep=0` alone and with `fragcut=0` alone, for each cut's own share.
3. `fragcut=2` against the default: the `gpu waits` line in the menu and the save's room (the frame copy in the fast
   form), and a look at the picture (it may differ by one step of 255 at single pixels).
4. By eye, on the console: the pause menu opened and closed several times in the field, the cursor moved, the
   sub-menus entered (the background must be the field as it was when START was pressed, never an older one), a save
   point's menu, a shop, and a cutscene's letterbox (a kept background there would show as a stale picture).
5. Destiny Islands (`distart=1 frames=12000`) and a fight (`fight_en.txt`), the defaults against the cuts off: no
   change where nothing is kept; the `bgkeep` line's dropped count stays near zero.
