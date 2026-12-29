# The waterfall pool: the GPU's fill (2026-11-17)

Destiny Islands' waterfall pool (in the water, by the splash and the shine) runs at 12-16 pictures/s on the Vita
(0.0.168). The cave next to it, with mist, runs at 30. The CPU cores are at 30-57% there.

> **The fill numbers below were wrong, and are corrected (2026-12-26, #527).** Until then `fillstat` added up bounding
> boxes, also the part outside the target. At the pool that is about **seven times** the pixels: ~46 M a picture was
> really ~7 M. Every "M px a window" in the sections from 2026-11 is such a box sum, marked "(boxes)". What it changes
> and what stands is in ["The fill counted again"](#the-fill-counted-again-2026-12-26-527) at the end.

## What the logs say (0.0.168, `gputime=1`, `fillstat=1`)

| place | pictures/s | GPU busy (ms of 2 s) | of it the 3D target | GS path's fill, M px a window (blended) (boxes) | CLUT readback waits |
| --- | --- | --- | --- | --- | --- |
| before / the cave | 30-60 | 600-1,200 | 125-690 | 67-172 (5-110) | 0 |
| the waterfall pool | 12-14 | **~2,000** | **~1,800** | **1,120-1,340 (1,100-1,320)** | 1,300-1,500 ms (one a picture) |

- **The GPU is full.** The 3D scene costs it ~65 ms a picture, with ~170 draws a picture.
- **The CLUT readback is not the cause.** Each one waits for the scene that drew its target (vitagl.c
  `KH1_GXM_PAL_READBACK`), so it waits for the GPU's work queued before it. In other places 57 readbacks a window cost
  3 ms.
- **The effects' fill is far above the rest of the island's**, almost all of it blended: ~1,200 primitives a picture
  (PPP's spray, the mist, the water's shine). The boxes said ~11 times a window. By area, a picture under the falls
  has ~10 times the pixels of one at the cave's door, and ~38 times the blended ones.
- `rscale=1` is already the PS2's own size. The GS drew this at speed, and the SGX does not. The shaders are already
  the fast form (`fastfs=2`: 2,620 of 3,079 draws read their texel direct).
- PPP's CPU side is lighter at the pool (3,288 sends a window against 15,106 on the beach).

## The two tests

1. **Fewer pixels:** `rscale=0.75` (~56% of the pixels). If the pool goes well above 14, the cost is the fill. The fix
   is then fewer pixels only where the effects are heavy (a dynamic scale, or the effects drawn at a lower size).
2. **Cheaper pixels:** `fxcheap=1` (0.0.169, diagnostic, off by default; vitagl.c `program_of`). The GS path's blended
   draws get the cheapest fragment shader their texture allows: no alpha test (`discard`), no fog, no TEXA, no region
   clamp, the texel read straight. The picture is wrong. The frame rate against `fxcheap=0` at the same place is the
   ceiling of any shader saving on those draws.

## Test 1 on the Vita (0.0.168, `rscale=0.75`)

| at the pool | pictures/s | GPU busy (ms of 2 s) | GS path's blended fill, M px a window (boxes) |
| --- | --- | --- | --- |
| `rscale=1` | 12-14 | ~2,000 | 1,100-1,320 |
| `rscale=0.75` | **21-26** | ~1,950-2,000 | 610-880 |

The pictures nearly doubled and the GPU stays full, so the pool is bound by the effects' pixels. The owner's pictures:
in the water by the splash 21, jumping above it 29.

**Correction (2026-12-26):** this section also said that the fill fell to ~56%, as the scale says, and that 30 would
need about 0.6 of the size. Neither holds. The ~56% compared windows with different numbers of pictures. A picture
went from ~46 M (boxes) to ~14-17 M, about a third, so this run also looked at a lighter view, and part of its gain
is the view's. That the fill is the limit rests on `skipblend=1` instead (30 with no translucents, below).

## The plan (agreed 2026-11-17)

Next: test 2 (`fxcheap=1`, 0.0.169) tells how much of the cost is the shader. A measurement then splits the effects'
fill into particles with alpha 0 and the textures' transparent edges. The steps below are taken in order, each
measured at the pool before the next:

1. **Skip invisible particles.** A draw whose every vertex has alpha 0 under a blend where alpha 0 changes nothing
   (and no depth or alpha write) is not sent to the GPU. The picture is identical. Measure their share first.
2. **Particle trimming.** Each effect texture's alpha is read once, and the sprite is drawn as a tight polygon around
   its visible part instead of the whole quad. Automatic for every effect, the picture exact; usually 30-50% fewer
   pixels.
3. **Effects at a lower size.** PPP's batches are drawn into a half-size target (with a reduced depth for their test)
   and composited over the scene in one pass. Only the effects lose resolution: ~4x fewer of their pixels. Only blends
   that composite (alpha, additive).
4. **The effect redrawn.** The worst cases (this splash) replaced by a ready animation on one texture or by little
   geometry. Manual per effect, changes the original art, and needs finding the effect in PPP's data: the last resort.

If test 2 shows a large share in the shader, a cheaper exact shader for these draws (e.g. no `discard` where it
changes nothing) is added beside step 1.

## Test 2 on the Vita (0.0.169, `fxcheap=1`, `rscale=1`)

| at the pool | pictures/s | GPU busy (ms of 2 s) | GPU a picture | GS path's blended fill, M px a window (boxes) |
| --- | --- | --- | --- | --- |
| `fxcheap=0` (0.0.168) | 12-14 | ~2,000 | ~75 ms | 1,100-1,320 |
| `fxcheap=1` | **18-23** | ~2,000 | ~50 ms | 1,000-1,860 (more pictures) |
| `rscale=0.75` (test 1) | 21-26 | ~2,000 | ~45 ms | 610-880 |

The fragment shader is about a third of the effects' cost: the same pixels cost ~33% less with the cheapest shader
(10 programs changed). The rest is the blended fill itself. Seen in the owner's pictures, the splash looks close to
right with `fxcheap=1`. So most of what it drops (alpha test, fog, TEXA, region clamp) changes little there. A cheaper
**exact** shader for these draws is worth doing, next to the plan's step 1. To know which of the four cuts carries the
gain, `fxcheap` can take them one at a time.

## Next measurements (0.0.170)

- **`fxcheap` a cut a bit:** 1 no alpha test, 2 no fog, 4 no TEXA, 8 no region clamp; 15 all (0.0.169's `fxcheap=1`).
  One run at the pool for each of 1, 2, 4 and 8 tells which cut carries the ~33%.
- **`fillstat` measures the invisible particles** (the plan's step 1). These are blended groups whose every vertex has
  alpha 0, with MODULATE, a GS blend with C = As and D = Cd, no frame read and no depth write. The colour stays as it
  was. The line gives their pixels and groups, and how many of them write the frame's alpha. The GS writes As there
  unless FBMSK keeps it, so those few need a look before they are skipped.

## `fxcheap=1` on the Vita (0.0.170): the alpha test alone

| at the pool | pictures/s | GPU a picture |
| --- | --- | --- |
| `fxcheap=0` (0.0.168) | 12-14 | ~75 ms |
| `fxcheap=1`, no alpha test only | **18-20** | ~53 ms |
| `fxcheap=15` (0.0.169), all four cuts | 18-23 | ~50 ms |

**The alpha test (`discard`) is almost all of the shader's share.** Fog, TEXA and the region clamp together add
little, so the runs with 2, 4 and 8 can be skipped. On the SGX, a `discard` costs the fragment its early-out paths
whatever the pixel. A shader that writes alpha 0 for a failing pixel instead of discarding it leaves the colour as it
was under a C = As, D = Cd blend. It differs only in the frame's alpha (the GS keeps it, the GL draw would write
there), unless FBMSK or the frame's format keeps the alpha.

**Invisible particles (the plan's step 1):** 40-230 M pixels (boxes) a window of the pool's ~1,800 M blended (2-12%;
by area 1-7%), ~1,500 groups a window (~40 a picture). Every one of them writes the frame's alpha by its pipe. A small step, and only exact
where their alpha test already rejects them (then they draw nothing on the PS2 either).

Next: what the effects' draws use (the alpha test's compare and reference, AFAIL, FBMSK's alpha, the frame's format,
whether a later draw reads the frame's alpha). That decides when the `discard` can go with the picture exact.

## The discard measurement (0.0.171, `fillstat=1`)

`kh1-vita: fillstat discards:` splits the GS path's blended groups whose shader discards (the alpha test fails) by
what an alpha-0 output in place of the `discard` would change:

- **nothing:** the blend keeps the colour at alpha 0 (C = As, D = Cd, no frame read), no depth write, one draw, and
  the frame's alpha is not written;
- **only the frame's alpha:** the same, but the draw writes the frame's alpha;
- **more:** a depth write, a second draw (AFAIL), or a blend that does not keep the colour.

Of the first two, it also counts the tests that fail only at alpha 0 (GREATER 0, NOTEQUAL 0, GEQUAL 1). The line ends
with the groups that read the frame's alpha (a C = Ad blend, a frame read, DATE). If none read it at the pool,
the "only the frame's alpha" share is safe there too.

### What it found at the pool (0.0.171)

| per 2 s window at the pool | M pixels (boxes) | groups |
| --- | --- | --- |
| blended, all | 520-1,180 | ~42,000 |
| discarding, changing nothing without the discard | 0 | 0 |
| discarding, changing only the frame's alpha | **517-1,183 (~99%)** | ~42,000 |
| of those, failing only at alpha 0 | all of them | all of them |
| discarding, needing more | 0 | ~28 (one a picture) |
| groups reading the frame's alpha | | ~56 (two a picture) |

Almost every pixel of the splash is drawn by a draw that discards. Its test fails only at alpha 0 (GREATER 0,
NOTEQUAL 0 or GEQUAL 1), under a blend that keeps the colour at alpha 0. **Without the discard the colour is
identical.** The only difference is that a failing fragment writes alpha 0 into the frame's alpha, which the PS2 leaves
as it was. Two groups a picture read the frame's alpha. Whether they read it under the splash decides if that
difference shows. A switch (`fxnodiscard`) drops the discard for exactly these draws, and a look at the two readers
tells the rest.

## `fxnodiscard` (0.0.172, off by default)

`fxnodiscard=1` (drawstate.c `kh1_drawstate_of_rm`) draws without the discard every blended draw that meets all of
these:

- its alpha test fails only at alpha 0 (GREATER 0, NOTEQUAL 0, GEQUAL 1);
- the GS blend's C is As and D is Cd, with no frame read;
- no depth write, one draw, no DATE.

The colour is the same pixel for pixel. A failing fragment writes alpha 0 into the frame's alpha where the draw
writes it and the GS would leave it.

New line: `fillstat alpha readers` gives the groups that read the frame's alpha by kind (C = Ad blends, frame reads,
DATE draws, whether by a set-up or, since `datefetch=1`, in their own shader) and their pixels, plus how many draw states `fxnodiscard` made. The run at the pool needs `fxnodiscard=1`
against 0. It checks the frame rate (expected near `fxcheap=1`'s 18-20) and that the picture is the same, and the
readers' line tells whether the frame's alpha under the splash is read.

### `fxnodiscard=1` on the Vita (0.0.172)

| where | pictures/s | GPU busy (ms of 2 s) | game / GPU thread (ms) | blended fill, M px a window (boxes) |
| --- | --- | --- | --- | --- |
| the pool, `fxnodiscard=0` (0.0.171) | 13-15 | ~2,000 | ~900 / ~600 | 520-1,180 |
| the pool, `fxnodiscard=1` | **18-20** | ~2,000 | | 1,700-2,000 (more pictures) |
| around the waterfall (approach, cave) | 19-26 | 1,300-1,650 | **~1,720-1,780 / 1,460-1,880** | 17-50 |

- It does what `fxcheap=1` did, with the colour exact. The pool went from 13-15 to 18-20, and the "only the frame's
  alpha" discards are 0 now (the switch takes them all).
- The frame's alpha readers at the pool are frame reads (fetch shaders): ~150 groups and ~5.5 M pixels a window
  (~4 groups a picture). Whether they read the alpha under the splash is not known from the counts. The owner's
  look at the picture decides.
- **Around the waterfall** the drop is not the effects. The fill is small there, and the game thread and the GPU
  thread are both near full. That is Destiny Islands' known CPU limit (`game-thread-tables.md`).
- **In the pool** the GPU is still full: the effects' fill. The plan's steps 2 (trimming) and 3 (the effects at a
  lower size) are what is left there.

### Correction: looking at the waterfall from afar is the waterfall too (0.0.172)

The owner's report: the frame rate falls whenever the camera faces the waterfall, even from afar. One window at 30
(frame 4,140, facing away) against one at 19 (frame 4,379, facing it), both outside the pool, a picture each:

| per picture | facing away (60 / 2 s) | facing the waterfall (38 / 2 s) |
| --- | --- | --- |
| renderer B model draws | 4 | **34** |
| renderer B parts | 20 | 97 |
| native draws (GPU transform) | 367 | **1,860** |
| triangles | 12 K | **52 K** |
| map P3 cells | 86 | 285 |
| GS path strips (gsconv) | 0 | 239 (1,890 triangles) |
| game thread: DMA walks | 6.8 ms | **24 ms** |
| GPU thread: recording | 13 ms | **39 ms** |
| GS path blended fill (boxes) | 0.35 M px | 0.9 M px |

So from afar the cost is the waterfall's **geometry**: many model draws, ~4x the triangles and 5x the native draws a
picture. It loads the game thread (walks) and the GPU thread (recording), not the GPU's fill. Up close the fill of
its splash comes on top. The earlier "it is Destiny Islands' CPU limit" was wrong: the CPU limit is reached because of
what the waterfall adds. Next: `objstat=1` facing it from afar, to see which models those are, whether they move, and
whether they repeat.

## `objstat=1` run (0.0.172): the four phases

The owner's run: 20 s close to the waterfall, 20 s with the camera and Sora moved away, then 20 s on the horizon facing
it and 20 s there facing away (Sora still).

| phase | pictures/s | game / GPU thread (ms of 2 s) | GPU busy | model draws a picture | native draws a picture | triangles a picture |
| --- | --- | --- | --- | --- | --- | --- |
| close (the pool) | 18-20 | ~1,150 / ~790 | **~2,000** | 6 | 476 | 15 K |
| close, moved away | 25-26 | **~1,730** / ~1,040 | ~1,000 | 14 | 810 | 19 K |
| horizon, facing it | **19** | **~1,780 / ~1,760** | ~1,390 | **34** | **1,900** | **53 K** |
| horizon, facing away | 27 | **~1,710** / ~1,400 | ~1,270 | 22 | 1,150 | 30 K |

Per picture on the horizon, facing it against facing away:

- game thread 48 ms against 32 (the game's own code 31 against 20, the DMA walks 23 against 17);
- GPU thread 22 ms of frame commands against 13.

Facing it adds P11 model chains (~7 a picture, none facing away) and the P0 program's VU1 work (41 ms a window
against 2).

Three different limits:

1. **Close: the GPU's fill** (the splash). `fxnodiscard` took a third of it. Trimming and the effects at a lower size
   are left.
2. **In view from afar: the CPU.** The waterfall's models and its game-side logic add ~16 ms of game thread and ~9 ms
   of GPU thread a picture. Both threads reach the limit (19).
3. **Elsewhere on the island:** the game thread alone at ~1,700-1,730 (25-27), the known limit.

The largest single share in view is the game's own code (+11 ms a picture). A profile of the game thread facing the
waterfall would name the functions (the effect's update, the models' animation).

## `fnprof` facing the waterfall and facing away (0.0.173, `KH1_FNPROF=1`)

The same ELF and place on the horizon. Run A (frames 5,400-7,200) faced the waterfall the whole window, 1,926 native
draws and 53 K triangles a picture. Run B (7,200-9,000) faced away from frame ~7,400 on, ~970 draws and 27 K
triangles. The save starts facing it. The game thread: 53 ms a picture against 34 (the instrumented build). Per
function, ms a picture (share of running samples x the game thread's ms a picture):

| function | facing | away | added |
| --- | --- | --- | --- |
| `func_001b3870` (VU0 builder b3870, vu0_render_2, GS path) | 2.88 | 0.09 | **+2.79** |
| `func_0015fd20` (renderer B: a model's bone matrices into its packets) | 5.19 | 3.18 | **+2.01** |
| `bd_draw` + `nd_out` (renderer B's native hand-over) | 4.64 | 2.85 | +1.78 |
| the DMA walk (`dma_walk`, `kh1_dma_walk`, `bs_run`, `vif1_feed`, `vif_word`, `chain_walk`, `null_dma_walk`) | 7.15 | 4.25 | +2.90 |
| `func_001b8198` (VU0 builder b8198, sprites) | 0.87 | 0.03 | +0.83 |
| `kh1_vu1_map_tag2` (the map's P0 set-up) | 0.74 | 0.36 | +0.38 |
| `mdldraw_neon` | 1.08 | 0.71 | +0.37 |
| clipping (`n8_clip1`, `n8_clip2`, `n3_bytes`) | 0.55 | 0.00 | +0.55 |
| `func_0019d020`, `func_0019c838`, `func_0019d4d8`, `func_00182ec0` | 0.77 | 0.03 | +0.74 |
| PPP (`pppStepPrograms`, `kh1_dma_ppp_eligible`) | 0.27 | 0.00 | +0.27 |

The waterfall's own code is the two VU0 builders: **b3870 (+2.8 ms) and b8198 (+0.8)**, almost absent facing away.
b3870 builds GS path geometry (the 239 strips a picture `gsconv` saw facing it) and b8198 sprites. On top of them come
more renderer B models in view (+3.8 ms with their walk) and the walk of what the builders send. Next: whether
b3870's output repeats from one picture to the next (the same strips with only the texture scrolling), which would
let it be kept instead of built and walked each picture.

## `b3870rep` (0.0.174, opt-in)

`b3870rep=1` (vu0r.c `b3870_rep`) compares each b3870 call with the call at the same place in the picture before. It
checks the same model, then four things:

- the vertices: the list at prm +56 or the model's own, `LH(model +18)` of them, 16 bytes as floats (flag 0x400) or 6;
- the parameters: prm's 80 bytes without its pointers;
- the matrices: 64 bytes at prm +32 and at +68;
- all of these together.

The vu0r line ends with `b3870rep: N calls, C with the same model ...`. b3870 projects on the CPU, so its output
repeats only where all four do (a still camera and a still model). If the model and the vertices repeat while the
matrices do not, the geometry could be kept on the GPU and projected there, like renderer B's native path. If the
vertices change too, the water's shape is animated on the CPU each picture.

### What `b3870rep` found (0.0.175, the four phases)

| phase | b3870 calls a picture | same model at its place | vertices same | parameters same | matrices same | all same |
| --- | --- | --- | --- | --- | --- | --- |
| close, facing it | ~23 | ~93% | **100% of those** | ~0.7% | ~15% | 0 |
| close, facing away | ~1.5 → 0 | | | | | |
| horizon, facing it | ~21 | ~96% | **100%** | **0%** | ~19% | 0 |
| horizon, facing away | 0 | | | | | |

b3870 runs only with the waterfall in view: 0 calls facing away, in both places. Each call's model and vertices are
the same as the picture before's: the geometry is fixed. But with the camera and Sora still, the parameters change
every picture, and the matrices in ~4 of 5 calls. So it is not scenario 1 (the output never repeats). It is scenario
2 with something animated per picture, in prm (texture offsets for the flow? the colours?) and in the models'
matrices. A GPU-side b3870 would keep the vertices and take those per picture. Before that, which of prm's words
change has to be known (and +52, "the return value", may be an output, not an input).

`b3870rep` refined (0.0.176): the vu0r line also gives, among the calls compared with the picture before's, how many
changed each matrix (+32, +68) and how many changed each of prm's 20 words, by offset. A word never listed did not
change. The prm layout (vu0r_native.c): +0 flags, +4 the projected table, +8/+9 a TEX1-ish pair, +12/+14 the texture
offsets, +16/+20 the texture's size, +24/+28 the colour scale and offset, +32 the matrix, +36/+40/+44 the lighting
matrices, +52 the return value, +56/+60 the vertex and normal lists, +68 the z matrix.

### What changes each picture (0.0.176, horizon facing it, camera and Sora still)

Of ~800 calls a window compared with the picture before's (out of ~830):

| field | changed | share |
| --- | --- | --- |
| the matrix (+32's and +68's 64 bytes; they change together) | ~650 | ~81% |
| +16, +20 (the texture's "size" pair in the layout, likely the ST scroll) | ~670 / ~730 | ~83% / ~90% |
| +24 (the colour scale) | ~555 | ~69% |
| +48 (not named in the layout) | ~650 | ~81% |
| the pointers +32 / +44 / +68, and +72 | ~150-165 | ~20% |
| +0 flags, +4, +8, +12, +28, +36, +40, +52, +56, +60, +64, +76 | 0 | 0 |

The vertices never change. The water's pieces move: four in five matrices change with the camera still. Its texture
scrolls (+16/+20) and its colour scale changes (+24). All of that is a few dozen bytes a call. A GPU-side b3870 is
viable: each model's vertices (and normals) kept in GPU memory once, and per call only the matrix, the scroll, the
colour scale and +48 as uniforms. The vertex shader projects, the GPU clips. It has to reproduce b3870's lighting
(flag 0x40, the light matrices), its texture coordinates, its culling (prm flag 0x10) and its per-command GIF state.
It is a project of the size of renderer B's O4, aimed at the game thread's ~2.8 ms (b3870) plus the walk of its
~240 GIF sends a picture, and the GPU thread's recording of its strips.

## Defaults (0.0.181, 2026-11-18)

`fxnodiscard=1` and `b3870gpu=1` are the Vita's defaults (host/vita/main.c `config`; `=0` turns either off; the host
stays at 0). The owner's runs showed both pictures right (0.0.172 and 0.0.180). The diagnostics stay opt-in:
`fxcheap`, `fillstat`, `gputime`, `objstat`, `b3870rep`.

## Viability tests (0.0.182, 2026-11-18): translucents off, at half size, only near

The owner's question: would drawing the translucent effects less (not at all, at half resolution, or only near
Sora) pay? These are three diagnostics in one build, each a config line. The picture is wrong with any of them on.

1. **Off:** `skipblend=1` (vitagl.c, from 2026-11-12). Every translucent draw on the main target is not sent. This is
   the ceiling of any translucent saving.
2. **Half size:** `fxhalf=1` (vitagl.c). The same draws go into a viewport of half the target's width and height:
   a quarter of their pixels, squeezed into its corner. That is the fill a half-size effects buffer would cost,
   without its composite pass.
3. **Only near:** `fxnear=D` (cmdbuf.c, b3870mesh.c). A blended, perspective-textured GS path group whose vertices all
   lie farther than D (its Q = 1/w below 1/D), and a b3870gpu payload whose model's nearest vertex is farther than D,
   is left out. The `fxnear` line's histogram (blended STQ groups by their nearest w) chooses D; any `fxnear > 0`
   writes it, so `fxnear=1000000` measures without leaving anything out.

Run 1: `skipblend=1 fxnear=1000000`. Run 2: `fxhalf=1`. Run 3: `fxnear=D`, with D from run 1's histogram (the
game's units; 5 m to be found there). Each run is the four phases.

### Run 1 (0.0.184, `skipblend=1`): every translucent left out

| phase | pictures/s (run 1) | before (0.0.180, translucents on) | game / GPU thread (ms of 2 s) |
| --- | --- | --- | --- |
| close, facing the waterfall | **30** | 18-21 | ~1,690 / ~1,320 |
| close, facing away | 30 | 25-30 | ~1,400 / ~1,000 |
| horizon, facing it | **22.5-23** | 20-21 | ~1,760 / ~1,590 |
| horizon, facing away | 30 | 27 | ~1,500 / ~1,000 |

- **Close up, the translucents are the whole drop:** without them it is 30. Fill is the limit there, as measured.
- **On the horizon, they are not:** without them it is 23, because both threads stay at the limit (the CPU's models,
  walk and game code).
- **Distances** (the fxnear histogram, blended STQ groups by their nearest w): close up, almost all are under 250 to
  500. On the horizon, ~5,100 groups a window under 250 (near the camera) and ~980 over 4,000 (b3870's waterfall
  payloads). "Only near" with D ~1,000 would cut the horizon's waterfall, where fill is not the limit, and none of the
  close-up ones, where it is.

### Run 2 (0.0.184, `fxhalf=1`): the translucents at a quarter of their pixels

| phase | run 2 (half size) | run 1 (off) | translucents on |
| --- | --- | --- | --- |
| close, facing the waterfall | **23-25.5** (game thread ~1,730) | 30 | 18-21 |
| close / horizon, facing away | 30 | 30 | 25-30 |
| horizon, facing it | 20.5-21 (both threads ~1,740-1,780) | 22.5-23 | 20-21 |

Close up, a quarter of the effects' pixels takes back about half the drop (18-21 → 23-25.5). The game thread then
leads at ~1,730, in a view with more geometry than run 1's (35-38 K triangles a picture against 16 K). On the horizon
it changes nothing: that view is CPU-bound. A real half-size effects buffer would add its composite pass (one
full-screen draw a picture) to this.

### Run 3 (0.0.184, `fxnear=1000`): the translucents only near the camera

| phase | run 3 (only near) | translucents on |
| --- | --- | --- |
| horizon, facing the waterfall | 20.5-21 (~930 far groups left out a window: the waterfall gone) | 20-21 |
| close, facing it (in the pool) | 20.5-22 (nothing left out: all near; game ~1,100, GPU thread ~680) | 18-21 |
| on the way between (some effects far) | 25-27.5 | |

As run 1's distances said: on the horizon the waterfall vanishes and the frame rate does not move (that view is
CPU-bound). Close up nothing is left out (every effect is near) and the GPU's fill stays the limit, with both threads
idle half the time.

## What the three runs decide

- **Only near (a draw distance): not worth it.** It removes the effects where they cost nothing and keeps them where
  they cost everything, and it changes the art.
- **Half size: worth it, close up.** A quarter of the pixels took the pool from 18-21 to 23-25.5, about half the
  ceiling (30 with no translucents at all). A real half-size effects buffer (the effects drawn into a quarter-size
  target with a reduced depth copy, then composited) is the plan's step 3, and the next build.
- **The horizon is CPU:** 20-23 whatever the translucents do. The next gains there come from the game thread (renderer
  B's models in view, the walk, b8198) and the GPU thread's recording, not from the effects' pixels.

The diagnostics stay (`skipblend`, `fxhalf`, `fxnear`), off by default.

**Correction (2026-11-18):** run 2's comparison above does not hold. Its 23-25.5 windows were another view: 35-38 K
triangles a picture, game-thread bound. Only ~4 s of the log looked like the pool (28.5-29). The owner saw no change
in the game with `fxhalf=1`. Half size is **not shown to pay**, and it is not pursued. Of the three, only run 1 is a
clean result: close up, the translucents are the drop (30 without them); on the horizon they are not (23).

## `dmaasync=2` on 0.0.184 (2026-11-18): the walk on core 3

The owner's question: move the game thread's port work to another core. `dmaasync=2` (0.0.19, off since 0.0.20) walks
the DMA sends on a walker thread on core 3, up to a frame behind the game. It also moves the sound to core 0.

- **The first minute, horizon facing the waterfall:** the game thread fell from ~1,760 to ~950-1,250 ms of 2 s, and
  the walker took ~820-1,100 on core 3. But the frame rate stayed at 18-21, because the GPU thread became the limit
  (~1,750-1,840).
- **Then it broke:** from frame ~4,580 on, 7-8 pictures/s with the GPU thread at ~1,998 of 2,000 ms. The owner's
  pictures show a renderer B model torn apart (parts from the wrong data) and garbage textures over Sora, Riku and the
  sky.
- So the walk a frame behind the game is not safe with today's features (natvb's and objtex's caches, the native
  paths). The owner's overlay reading is right too: the load moved between cores, it did not shrink.

Verdict: off (`dmaasync=0`). Even working, it would only have handed the limit to the GPU thread. The GPU thread's
recording (fewer, joined draws) is the next target.

## The fill counted again (2026-12-26, #527)

### What `fillstat` counted, and counts now

Until #527 the counter added up each primitive's bounding box in the target's pixels:

- the part of a box **outside the target** counted too. Close to the splash the sprites reach far outside the screen;
- a group of triangles (a strip) counted as one box around all of it, whatever part of the box they fill;
- a group under 1,024 pixels counted as nothing.

Now it adds up the area of each triangle inside its target and scissor ([DEBUG.md](DEBUG.md), "How much of the screen
the draws cover"). It is still an upper bound of the GPU's work: a pixel that the depth test rejects counts.

### The pool, both ways

Vita3K, the save's Destiny Islands (`goto=1,0,2`), `b3870gpu=0 fxnodiscard=0 atfree=0`, the draws of 0.0.168. The same
pad script ran on the build before the change and on the one after it. All 13 window captures of the two pairs of runs
are byte-identical, so both counted the same pictures. K pixels (1,024) a picture; a screen is 254.

| place (x, z) | primitives | boxes, blended | area, blended | boxes / area | area, all | screens |
| --- | --- | --- | --- | --- | --- | --- |
| the cave's door (-596, 1431) | ~210 | 1,640 | 180 | 9.0 | 790 | 3 |
| in the pool (-34, 1427) | ~1,150 | 18,700 | 3,950 | 4.7 | 4,560 | 18 |
| in the pool (33, 1470) | ~1,460 | 20,200 | 4,450 | 4.5 | 5,070 | 20 |
| in the pool (85, 1451) | ~1,770 | 13,500 | 4,190 | 3.2 | 4,880 | 19 |
| in the pool (143, 1469) | ~1,640 | 20,900 | 4,930 | 4.2 | 5,610 | 22 |
| **under the falls (140, 1746)** | ~1,780 | **49,400** | **6,950** | **7.1** | **7,640** | **30** |

**Under the falls is the page's own place**, or one like it: the boxes there read what the Vita's logs read (0.0.168:
1,100-1,320 M a window of 24-28 pictures, ~46 M a picture). Those logs were not found any more, so the match is by
that number and by the invisible primitives (~40 a picture then, 45 now), not by a position.

The ratio is not constant (3 to 9 here), so an old number cannot be converted.

### What draws it

Under the falls, by texture and blend (`gsfill=`), of ~7,600 K pixels a picture:

| share | triangles a picture | what |
| --- | --- | --- |
| **60%** | 131 | texture 0x3600 (256 x 256, the puff sheet that makes the beach's haze), alpha blend |
| **16%** | 77 | the same texture, additive |
| 10% | ~1,300 | the falls themselves (b3870's models: 0x3bc0, 0x3ba0 and others, 128 x 64) |
| 5% | 8 | 0x37c0 (128 x 64), additive |
| 3% | 2 | 0x3b20 (128 x 64), additive, the whole screen |
| 3% | 32 | the clear |

So the cost is ~210 large, soft **mist** sprites: three quarters of the fill, at ~28 K pixels a triangle. The spray and
the shine, which this page named, are a small part. With today's keys (`b3870gpu=1`) the falls are native draws and
leave the count: 6,840 K pixels are left, and the two mist groups are the same to the pixel.

### What stands and what changes

- **Stands: close up, the fill is the limit.** It rests on the GPU's busy time and on `skipblend=1` (30 pictures/s with
  no translucents), not on the boxes.
- **Stands: `fxnodiscard`.** By area too, ~99% of the blended pixels discard only at alpha 0. The switch took a picture
  from 67-77 to 50-56 ms of GPU with no less fill (47-50 M of boxes a picture against 17-45).
- **Stands: invisible particles are a small step.** 1-7% of the blended area.
- **Stands: the far view is bound by the CPU** (its threads' times; its boxes were not counted again).
- **Changes: a pixel there costs about seven times what the boxes implied.** ~7 M pixels in 65-75 ms is ~0.1 billion a
  second, not ~0.7. A budget of pixels a millisecond taken from the old numbers is seven times too generous. This is
  an estimate: the times are the Vita's (0.0.168, before `fxnodiscard`), the pixels are Vita3K's.
- **Changes: test 1's arithmetic** (~56% of the fill, 0.6 of the size for 30) is withdrawn, as said there.
- **Changes: what to work on.** The mist (0x3600) is three quarters of the pixels, not the splash's spray and shine.
  Trimming (the plan's step 2) can only take a sprite's empty texels: the part outside the screen, which the boxes
  counted, never cost the GPU anything.
