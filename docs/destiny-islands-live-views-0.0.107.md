# Destiny Islands live view A/B on 0.0.107 (2026-11-12)

User-guided hardware session, VPK 0.0.107 (vitaGL backend), `natp23diag=1`,
`natvb13=2`, `wide=1`, `rscale=1.0`, ARM 444 MHz. Logs read over Vitacompanion
FTP at each checkpoint the user announced (no continuous polling); copies in
`build/hw/live-2026-11-12/kh1-{2..8}*.log` (ignored). World 1 room 0 unless
noted; the user stood still for ≥ 20 s per view. Values are per 2 s watchdog
window (pictures shown in the window ÷ 2 = FPS). Parsed with a per-window
table (shown, thread ms, gpu ops, vu1 programs, natp23diag).

## Results

| View | FPS | Game / GS worker / graphics ms | Game waits for GS worker | Loose textures converted | 3D draws | Target uploads | P3 handed back (all "behind the eye") / P3 VU1 ms |
| --- | ---: | --- | --- | --- | ---: | ---: | --- |
| Save, room 1 | — | 1,508 / 1,313 / 1,799 | — | — | — | — | 894 / ~195 |
| Heavy horizon (stationary) | 14.0 | 1,655 / 1,235 / 1,920 | 0 | 0 | ~15,200 | ~8,050 | 224 / ~30 |
| Facing the waterfall | 21 | 1,515 / 990 / 1,450 | **283 ms, 84 (2 per picture)** | 0 | ~8,860 | ~4,080 | ~504 / ~180 |
| Turned away (same spot) | 21 | 1,755 / 1,115 / 1,888 | 0 | **10,752 KiB (1 per picture)** | ~13,500 | ~6,770 | ~966 / ~185 |
| Sky | 21 | 1,750 / 1,130 / 1,918 | 0 | **10,752 KiB** | ~13,900 | ~7,350 | ~1,020 / ~195 |
| Ground | 29.5–30.5 | 1,640 / 1,000 / 1,450 | 0 | 0 | ~8,900 | ~4,800 | ~710 / ~150–330 |

GPU waits in submission stay at 0–12 ms per window in every view: the GPU is
not the limit; all differences are CPU-side.

## Findings

1. **P2/P3 hand-backs are "behind the eye", never "past the far plane"**, in
   every view of this session (rooms 1 and 0). The far-plane clamp of the
   [action plan](vita-native-action-plan.md) N1 does not address them; the
   relevant change is native homogeneous clipping of batches with `w ≤ 0`
   vertices (Sutherland-Hodgman at z ≥ −w already removes them; the hand-back
   exists only for the VU's `CLIPW |w|` semantics). Its interpreter cost is
   ~30 ms per window at the horizon and 150–330 ms near the waterfall/ground.
   The post-event beach (0.2.0 log, far plane suspected) was not reproduced.
2. **One 256×256 CT24 texture is reconverted from GS memory every picture** in
   the turned-away and sky views (`kh1-loose: TEX0 20113600 00000006`, TBP
   0x3600, TBW 4, PSM 01; GS memory reports no target on its pages). ~245 ms
   per window of "texture" on the graphics thread, which is at 94–96 % in those
   views. Same class as Stage 7's 57 MiB case (fixed by `tgtclamp`). Next step:
   identify the writer of TBP 0x3600 each frame (GS-path draw or CPU upload);
   if it is render-to-texture, sample the target instead of converting.
3. **Facing the waterfall, the game thread blocks on the GS worker twice per
   picture** (283 ms per window, 0 in every other view). Candidate:
   `PlatGsExecStoreImage` (`host/null/gsimage.c:497`, full `kh1_gsq_sync`),
   which the code notes as the Destiny Islands sun's per-frame store; other
   sync sites (`load_image` above `LOAD_HERE`, `gs_send_done`) are possible.
   Not attributed: the log has no per-site wait counter. Proposed diagnostic:
   count waits and ms by sync site in the `gs worker:` line.
4. **The ground view reaches the 30 FPS cadence** with ~8,900 draws, ~4,800
   target uploads, no loose conversion and no game waits; the 21 FPS views add
   ~5,000 draws, ~2,500 target uploads and either finding 2 or finding 3.
5. P13 had 0 runs in these views; the five-bone item (N2) does not apply here.

## 0.0.108 on hardware (`loosesame=1`)

Same spot, same save. Sky: 0 loose conversions (46 per window read back
equal), `gpu ops: texture` ~245 → ~164 ms, graphics thread ~1,918 → ~1,825 ms,
pictures 41–43 → 45–46 per window (~21 → ~23 FPS) with ~3,000 more 3D draws
per window than the 0.0.107 sky capture (camera not identical). The remaining
texture time is mostly the GS-memory read kept to prove equality. The `KiB`
figure of the new counter averages 128 per hit because a small loose texture
(under 256 texels, counted as 0 KiB) hits alongside the 256×256 one.

Facing the water (the side the 0.0.107 "waterfall" view showed): ~22.5 FPS,
no loose conversions, and the game waits for the GS worker ~290 ms per window
(~89 waits, two per picture): finding 3 is tied to that direction, not to the
waterfall itself.

## Diagnostic for finding 3: waits by caller (next build, 0.0.109)

`host/null/gsqueue.c`: `kh1_gsq_sync` / `kh1_gsq_wait` record their return
address (noinline) and `q_wait_tail` adds each actual wait's count and µs to an
8-entry table by that address (0 = the queue's own room waits). A sync that
finds the worker already done costs nothing extra. New watchdog line after
`gs worker:`:

```
kh1-vita: gs worker waits by caller: <pc> <ms> ms (<waits>); ... <n> not placed
```

Resolve `<pc>` with the same build's ELF: subtract the log's `image: code`
base, add 0x81000000, then `arm-vita-eabi-addr2line -f -e <elf>`. Always on
(no switch): it only runs on waits. Checked: `gsqueue_test` (both modes) in the
32-bit Docker image; `gsqueue.c`, `main.c` and `vitagl.c` compile for the Vita.

## 0.0.109 on hardware: the caller is the sun's lens flare

Facing the water: `gs worker waits by caller: 8114ec43 277–317 ms (90–92)`,
the only caller. With the log's code base 0x81068000 that is ELF 0x810e6c43,
`PlatGsExecStoreImage` (`gsimage.c:497`, the `kh1_gsq_sync` before the read).
The game caller storing a depth PSM there is the lens flare's occlusion count,
`pppKeLnsLpDraw` (`src/ppp/kelnscls.nostrict.c:366`): it stores the Z24 box
around the sun (`zbp`, PSM 0x31) and counts the pixels under the sun's depth.

On the port that read never sees GPU depth: the Vita's store hook handles only
CT32/CT24 targets, and the GS model answers 0 (the farthest) for every depth
pixel a draw marked (`gsimage.c`, session 102; `tests/host/flare_test.c`
"drawn Z: all visible"). The ~3 ms wait per store only makes the model's
drawn bits current; only a CPU upload into the Z box could dim the flare.

## Change for finding 3: `zstorefast` (next build, 0.0.110)

`host/null/gsimage.c PlatGsExecStoreImage`, config `zstorefast=` (host
`KH1_HOST_ZSTOREFAST`), default 1: a store of a depth PSM (with the GS queue
on) is answered all farthest (zeros) at once, without waiting for the worker.
One store in 16 still takes the old path, and its pixels that are not 0 are
counted. Watchdog line:

```
kh1-vita: zstorefast=1: N depth stores, F answered all farthest without the GS worker; C checked against the model, D of them not all farthest (P pixels)
```

Acceptance: D = 0 over gameplay facing the sun (the fast answer equals the
model's), game-thread waits for the GS worker ~280 → ~20 ms per window, and the
flare's look unchanged. If D > 0, the model held uploaded depth there and
`zstorefast=0` restores the exact path. Checked: `gsimage_test`, `flare_test`,
`storeread_test` (Docker, 32-bit; the queue is off in these tests, so they
check the exact path is unchanged); Vita compile of `gsimage.c`, `main.c`,
`gsqueue.c`.

## 0.0.110 on hardware: `zstorefast` exact, the GPU is next

Facing the water, per 2 s window:

| Run | Pictures | Game waits for GS worker | Graphics thread waits for GPU | GPU queue occupied (`gputime=1`) | Game / graphics thread |
| --- | ---: | --- | --- | --- | --- |
| 0.0.109 | 44–45 | ~280 ms (90) | 4 ms | — | 1,510 / 1,420 |
| 0.0.110 | 44–45 | ~155 ms (15–19) | 579 ms (44) | — | 1,630 / 1,420 |
| 0.0.110, `gputime=1` | 44 | — | ~460 ms (44) | ~1,805 ms (90 %) | 1,665 / 1,535 |
| 0.0.110, `gputime=1 rscale=0.75` | 47–48 | ~50 ms (6) | 0 ms | ~1,340 ms (67 %) | 1,700 / 1,665 |

- `zstorefast`: 84–85 of 90 depth stores fast per window, every checked store
  (≈ 30) all farthest: the fast answer equals the model's.
- Removing the sync exposed the GPU in this view: the graphics thread waits
  for it at each frame start and the GS worker's frame op waits ~938 ms for the
  graphics thread. Remaining game waits: the 1-in-16 checks (~22 ms each now,
  a full backlog) and `put_frame`'s ordinary frame-end wait.
- `gputime=1` on the vitaGL backend reports only the fence-polled queue
  occupancy (`gpu busy:`); the per-kind `gpu time:` line stays 0 there.
- `rscale=0.75` (≈ 56 % of the 3D pixels) removes the GPU wait and lifts the
  view to ~23.8 FPS; then the CPU threads bind again (game ~85 %, graphics
  ~83 %, P3 interpreter 150–290 ms per window). So pixel fill is a real but
  bounded cost here (~+8 %); the CPU work must fall too. The device config was
  restored to `rscale=1.0`, `gputime` off.

## Change for finding 1: `natp23eye` (next build, 0.0.111)

`host/port/vu1_draw.h nd_23_build`, config `natp23eye=` (host
`KH1_HOST_NATP23EYE`), default 1. A P2/P3 vertex behind the eye (`w <= 0`)
that is also behind the program's near plane (`z < -w`) no longer hands the
batch to the interpreter: it joins the 0.0.39 near-plane path (`z23_clip`,
Sutherland-Hodgman at `z >= -w`, colour/ST interpolated, F from each new
point's own w), exactly as `natp0near` does for P0/P4 (native-plan.md,
"Fault 1": the program draws nothing of a triangle wholly behind that plane).
Guards: a vertex behind the eye but not behind the plane, a NaN, a far-plane
vertex, more than 160 vertices, or a clipped point with `w <= 0` or screen
`w <= 0` still hands the batch back. `natp23eye=0` restores the old rule. The
`natp23clip=` watchdog line now adds `natp23eye=1: of them with a vertex
behind the eye P2 n, P3 n`.

The islands' P3 clip matrices from `natp23diag` have `z = w − 2000`, so every
behind-eye vertex is behind the near plane (`z + w = 2w − 2000 < 0`) and the
plane lies at `w = 1000`.

Checked (32-bit Docker): `vu1rest_test` with a new `p23eye` case (3,000
batches mixing points in front with points behind the eye on a `z = w − 2`
matrix: none handed back, every strip triangle still drawn wholly in front,
298,002 clipped points all at or past the plane with `w > 0`, the old rule
with `natp23eye=0`), 1,064,487 checks, 0 failed; `natgrid_test`,
`vu1p23vb_test` (0 differ), `vu1p13vb_test`, `vu1chain_test`, `vu1one_test`.
`vu1.c` and `host/vita/main.c` compile for the Vita; `host/null/main.c` in
Docker. Not yet compared as images against the interpreter on the host
(needs the user's Destiny Islands save): judge the sea, the shoreline decals
and the sky on the Vita with `natp23eye=1` / `0`.

### 0.0.111 on hardware

Facing the water: P3 handed back 0 (748 batches a window clipped here, all
with a vertex behind the eye; `natp23diag` re-tests 0), P3 VU1 time 100–290 →
44–53 ms, game thread ~1,650 → ~1,440 ms per window. Pictures unchanged at
44–45 per window: the view is GPU-bound (graphics thread ~341 ms waiting for
the GPU, the GS worker's frame op waiting for the graphics thread). The user
saw no change in the sea, the shoreline decals or the sky.

Status after 0.0.108–0.0.111: findings 1–3 are fixed on the CPU side; the
next limit in the water/sky views is GPU time, which the vitaGL backend does
not split by pass. Next measurement: per-pass GPU cost (the `KH1_DEEP_PROFILE`
build or a pass-level fence timer).

## GPU time by target kind on vitaGL (next build, 0.0.112, `gputime=1`)

`host/vita/vitagl.c`: at each recorder `KH1_GXM_END_SCENE` (after its
`glFlush`) the scene fence it got (`vglGetSceneFence`) is tagged in a
1,024-entry ring with the scene's target kind, draw count and submit time. The
`gputime=1` poll thread (now every 0.1 ms) walks the fences that completed and
charges each `poll time − max(previous completion, its submit)` to its kind in
the existing `gpu time:` line (display, Z as colour, movie, 3D target, slot
capture, off-screen, CLUT pass, other, `?` for scenes vitaGL ended on its own),
plus the 1–2-draw scenes. Several fences completing within one poll share that
interval evenly; `gpu busy:` now also counts them. Limits: completion-to-
completion time, not shader time; vertex work of the next scene overlaps the
current one's fragments on a TBDR GPU; opt-in only (polling costs a little
FPS). Compiles for the Vita; no host test covers it.

### 0.0.112 on hardware: where the GPU time goes

Same spot, `gputime=1`, per 2 s window:

| View | Pictures | GPU busy | 3D target | display | `?` | slot capture | off-screen | GS-path fill (blended) |
| --- | ---: | ---: | --- | --- | --- | --- | --- | --- |
| Water (P3 native) | 44 | ~1,840 ms | ~1,380 ms / 102 scenes (~31 ms a picture) | ~185 | ~153 | ~62 | ~50 | 132 M (103 M) |
| Ground | 60 | ~1,590 ms | ~985 ms / 138 scenes (~16 ms a picture) | ~255 | ~164 | ~75 | ~108 | 287 M (250 M) |
| Water, `natp23=0` | 44 | ~1,600 ms | ~1,250 ms / 58 scenes (~28 ms a picture) | ~187 | ~100 | ~30 | ~35 | 246 M (220 M) |

- Outside the 3D target the cost per picture is about the same in both views
  (~10 ms). The water view's extra ~15 ms a picture is all in the 3D target.
- It is not the GS path's blended fill (the ground has 2.4× more of it at half
  the 3D cost). With `natp23=0` the P2/P3 layers move onto the GS path and add
  ~117 M blended pixels per window (bounding boxes, an upper bound): ~2.7 M
  per picture, about 10× the 678×384 target, at a GPU cost close to the native
  path's. The sea's translucent P2/P3 layers are the GPU cost.

## Change: swizzled cached textures, `texswz` (next build, 0.0.113)

Hypothesis (not yet measured): those layers sample their textures strongly
minified toward the horizon with no mipmaps; a LINEAR layout then reads a new
texture-cache line for most texels, a swizzled (Morton) one keeps 2D
neighbours together. The change keeps every texel and the image; only the
memory order differs.

`host/vita/vitagl.c texture_store`, config `texswz=` (default 1): RGBA8,
A1B5G5R5 and P8 cache and loose textures from 8×8 to 256×256 texels are
converted whole in cached RAM, reordered by `host/port/texfmt.c
kh1_texfmt_swizzle`, copied once into the GPU block and set up
`SCE_GXM_TEXTURE_SWIZZLED`. P4 and larger textures stay LINEAR. Watchdog line
`texswz=1: N textures stored swizzled (ms)`.

Layout check: `tests/host/texswz_test.c` (in `port_selftest.sh`) compares the
function byte for byte with a transcription of vitaGL's `SwizzleTexData1x1`
(the loop vitaGL itself uses to fill `SCE_GXM_TEXTURE_SWIZZLED` data, rows on
the even Morton bits, squares of min(w, h) along the longer side) for all
182 power-of-two shapes from 8 to 1024 per side (4-byte texels up to 256×256),
and checks the result is a permutation: PASS. `texfmt_test` unchanged (PASS);
`vitagl.c`, `main.c`, `texfmt.c` compile for the Vita. If textures appear
scrambled on the device, the layout assumption is wrong: `texswz=0`.

### 0.0.113 on hardware (`texswz=1`)

Facing the water, `gputime=1`: pictures 44 → 47–48 per window (~22 → ~23.8
FPS); 3D target ~31 → ~28.7 ms of GPU a picture with ~11 % more 3D draws
(10,700 vs 9,600, camera not identical). 27 textures swizzled at load (64 ms in
all), then 2–5 per window. Still GPU-bound (~460 ms of graphics-thread waits).
The user saw every texture normal: the layout assumption holds. Next GPU step:
check whether the sea's P2/P3 layers repeat the same geometry (several
batches per cell with identical positions); if so, draw them in one pass with a
multi-texture shader so each pixel is shaded and blended once.

### Correction: the heavy "water" view is the small waterfall by the shack

The user clarified that the view called "facing the water" / "waterfall" above
is the small waterfall next to the Seaside Shack; facing the open sea the frame
rate does not drop and the GPU has headroom. The measurements stand; read "the
sea's P2/P3 layers" above as **the waterfall's P2/P3 layers**, translucent and
close to the camera (hence also the batches with vertices behind the eye that
`natp23eye` now clips).

### Offline survey of the room's mesh B (`di00_01.bin`, user's disc)

`tools/vu/amesh_survey.py` plus a scratch script (counts only, not committed):

- 535 cells with mesh B, 634 P2/P3 batches, 6,763 vertices.
- **No batch repeats another's positions** within a cell (exact or same x/z
  footprint at another height); 12 identical across cells. The layers are
  distinct stacked meshes (UV-scroll flags 14, 1, 2 hold 97 % of the strip
  area), so fusing "the same geometry in one pass" does not apply.
- Textures: 549 of 606 TEX0 writes are **PSMT4 512×256 atlases** (8 bit H for
  the rest); 536 of 606 CLAMP writes are **REGION_REPEAT MINU=127 MAXU=0**:
  each layer repeats the atlas's first 128 columns. On the GPU that is the
  shader's REGION_REPEAT taps (computed coordinate: a dependent read, no
  direct read with `fastfs=2`), over a 4-bit LINEAR texture that `texswz`
  does not cover (P4 stays linear).

## Change: REGION_REPEAT tiles from a repeated texture, `regtile` (next build, 0.0.114)

Instead of a smaller sub-texture (which would need the texture coordinates
rescaled per draw), the backend binds a texture of the **source's own size
and format** whose texel (x, y) is the source's (x & MINU, y & MINV). With the
GPU's REPEAT wrap the sampled texel is then exactly the GS's
`(c & MINU) | 0`, also for bilinear taps across the tile seam, so the
coordinates, the shader's coordinate path and the image stay the same and the
read becomes direct (`fastfs=2`).

- `host/port/sampler.c kh1_sampler_of`: with `kh1_sampler_tile` set, an axis
  that is REGION_REPEAT with fix 0 and mask `2^k − 1`, `8 ≤ 2^k <` the side, is
  marked `tile`, `addr REPEAT`, no shader step, provided the other axis needs no
  shader step either. Off on the host (`gxm.c` has no tile texture); the Vita
  sets it from `regtile=` (default 1).
- `host/port/texfmt.c kh1_texfmt_tile`: builds the repeated texture from the
  cached texture's GPU bytes (P4, P8, A1B5G5R5, RGBA8; linear or swizzled
  source), output LINEAR. `kh1_texfmt_swizzle_at` added for swizzled sources.
- `host/vita/vitagl.c tile_texture`: 32 entries keyed by (source texture, its
  store version, masks), made on first use and after each store of the
  source, then bound in place of the source (the palette is applied to it as
  before). A tiled draw that samples a render target cannot use a tile
  texture; it is counted (`tiled draws over a target`) and samples the target
  whole. The survey found no such case in the room's mesh B.
- Watchdog: `regtile=1: N tile textures made (ms), M bound again; K tiled draws
  over a target`; startup prints `regtile=`.

Checked (32-bit Docker): `sampler_test` runs its full mode-pair sweep (every
pair of the 13 axis modes, point and bilinear, taps inside and outside the
texture) a second time with tiles on, port tap = GS tap everywhere, plus
eligibility checks (27 checks, PASS); `texswz_test` builds 4,116 tile textures
(P4/P8/CT16/CT32, linear and swizzled sources, 8–512 × 8–256, every
power-of-two mask) and compares every texel with the source at
`(x & mu, y & mv)`, and checks `kh1_texfmt_swizzle_at` (8,834 checks, PASS);
`cmdbuf_test` (120), `drawstate_test`, `shadergen_test`, `texfunc_test` PASS.
`vitagl.c`, `main.c`, `sampler.c`, `texfmt.c`, `drawstate.c`, `cmdbuf.c`
compile for the Vita.

### 0.0.114 on hardware (`regtile=1`)

Facing the waterfall, `gputime=1`, per 2 s window: ~1,960 tile textures bound
(none rebuilt after load, 0 tiled draws over a target); direct texel reads
~5,600 → ~8,600 draws, computed-coordinate draws ~3,900 → ~1,700; 3D target
~28.7 → ~27.6 ms of GPU a picture; pictures 47–48 → 48–49 (~24.5 FPS); still
GPU-bound (~468 ms of graphics-thread waits). The user saw the waterfall
unchanged. The texel read was a minor share: the waterfall's cost is its
translucent coverage (layers × pixels), each layer shaded and blended.

Next, in the user's order: (1) read the waterfall layers' exact fragment
shader (`shaderstat=1`, 0.0.115: per window, the programs with the most P2/P3
map draws and the most draws overall, with their shadergen keys and form);
(2) half-precision fast fragment shaders behind a switch; (3) the waterfall's
layers drawn into a half-resolution buffer and composited (not the whole
game's resolution).

### 0.0.115 on hardware: the waterfall's shader (`shaderstat=1`)

Per window facing the waterfall, the P2/P3 map programs: #1 1,410 draws (94 K
vertices) `tex p4 modulate tcc stq fog lin fast direct discard-fail greater`;
#2 188 draws, the same with P8; #3 94 draws, P4 with `clamp-u clamp-v` (fast
form, computed read). So the layers already run the cheapest form with a
direct read (`regtile`); no frame fetch or programmable blend. They alpha-test
with `discard` (ATST GREATER): removable exactly only when AREF is 0, the blend
is the plain one and neither depth nor destination alpha is written, which
this log does not show. Elsewhere, program "all #5" (799 draws, 278 K
vertices) is the exact form with a frame read and FBMSK (`fetch-mask fbmsk
00000001`): expensive per pixel, not the waterfall's, a later target.

### Change: half-precision fast fragment form, `fasthalf` (next build, 0.0.116)

`host/port/shadergen.c regs_fast` (config `fasthalf=`, Vita default 1, host
default 0): the fast form declares r0, r2, r4, r6, r7 (colour after the divide
by w, texel, texture function, fog colour, output) `half4`, run at FP16 by the
SGX; r1 (texel coordinate), r3 and r5 (the alpha test's byte steps, which pass
2048 where FP16 stops being exact, and fog's divide) and all inputs stay
float, so every divide by w and coordinate stays in float. The exact form is
untouched. Expected difference: within the fast form's existing ~1/255 colour
tolerance; the alpha test's rounding margin (half a step) covers FP16's error
at alpha ≤ 1 (0.125 step). New shader texts compile once on first use (vitaGL's
disk cache), so the first visit after installing may hitch.

Checked: `shadergen_test` gains `fast_half` (half4 / float4 split, exact form
unchanged; the interpreter runs the statement table, so precision itself is
only observable on the device): 43 checks, PASS. Compiles for the Vita.

### 0.0.116–0.0.117 on hardware: `fasthalf`, then translucent draws removed

- `fasthalf=1` (0.0.116): picture unchanged (user); 3D ~27.6 → ~26.9 ms a
  picture with ~10 % fewer draws in that capture: no gain beyond noise. Kept on.
- `skipblend` (0.0.117, diagnostic, `vitagl.c`: translucent 3D draws not sent):

| Facing the waterfall, per 2 s window | Normal (0.0.116) | `skipblend=2` (map P2/P3 layers) | `skipblend=1` (every translucent 3D draw) |
| --- | --- | --- | --- |
| Translucent 3D draws skipped | 0 | ~1,420 | ~8,000 of ~10,800 |
| 3D target GPU | ~26.9 ms a picture | ~27.1 ms | **~13 ms** |
| Graphics thread waiting for the GPU | ~474 ms | ~448 ms | **0 ms** |
| Pictures | 49–50 | 47–48 | **48** |
| Game / graphics thread | ~1,600 / ~1,500 ms | ~1,660 / ~1,540 ms | ~1,705 / ~1,685 ms |

The map's translucent layers are **not** the GPU cost (the `natp23=0`
bounding-box estimate above overstated them). All translucent 3D draws together
are ~14 ms of GPU a picture, most of them outside the map (objects, characters,
effects). Removing them all frees the GPU but the view stays at ~24 FPS: the CPU
threads then bind (~85 % each; the skipped draws are still recorded). So 30 FPS
here needs CPU work as well as GPU work; the half-resolution plan for the map
layers is dropped. The device config was restored (no `skipblend`, no
`gputime`).

## Change of method: cost by subsystem, cut at the source (0.0.118)

`skipblend` removed only the GPU submission, so the CPU stages that build,
walk, transform and record those draws kept running. The next measurements
cut whole subsystems before the DMA walk (diagnostics, off by default, the
picture is wrong with them):

- `skipmap=1` (`host/null/dmawalk.c kh1_dma_walk`): the map grid's six chains
  (meshes A and B, `grid_of`) are not walked: no VIF, VU1/native replay, GS
  worker or recording for the map.
- `skipobj=1` (same place): renderer B's header, program and mesh sends
  (`b_kind`: characters and objects).
- `skipppp=1` (`host/port/ppp.c func_00181b30`): the particle/effect draw not
  run, its builders and sends included.
- Watchdog: `skipmap=… skipobj=… skipppp=… (diagnostics): N map grid sends, M
  renderer B sends, K effect draws left out`. Host: `KH1_HOST_SKIPMAP`,
  `KH1_HOST_SKIPOBJ`, `KH1_HOST_SKIPPPP`.

The game logic that builds those packets still runs; what a cut removes is the
subsystem's cost from the walk to the GPU, i.e. what a native renderer for it
could save at most. Checked: `dmawalk_test`, `ppp_scope_test` (-Wall -Werror)
PASS; compiles for the Vita. Plan: horizon and waterfall views, baseline then
each cut alone, one restart per config.

### 0.0.118 on hardware: the heavy horizon's budget by subsystem

Same save and spot, stationary, one restart per config; per picture (2 s
window ÷ pictures), the steady windows:

| ms a picture | Pictures / 2 s | Graphics thread | Game thread | GS worker |
| --- | ---: | ---: | ---: | ---: |
| Baseline 0.0.118 | 30 (15 FPS) | 66 | 59 | 43 |
| `skipmap=1` | 37 | 51 | 48 | 36 |
| `skipobj=1` | 39 | 46 | 45 | 36 |
| `skipppp=1` | 34 | 56 | 49 | 33 |
| **Map's cost** | | **~15** | ~11 | ~7 |
| **Renderer B (characters, objects) cost** | | **~20** | ~14 | ~7 |
| **Effects (PPP) cost** | | **~10** | ~10 | ~10 |
| Left (frame overhead, 2D, shadows, uploads) | | ~21 | ~24 | ~19 |

Each cut also changes the others' pace, so the rows are estimates, not exact
shares. The graphics thread binds (99.6 % busy in the baseline): ~33 ms a
picture recording (the PS2 command translation) and ~34 ms submitting. Of the
"left" part, scene begin/end, palette readbacks and ~290 target uploads a
picture take ~13 ms (`gpu ops`).

Reaching 33 ms on the graphics thread needs about −33 ms a picture: a native
map renderer (most of ~15), a cheaper renderer-B path (part of ~20) and the
roadmap's P4 target/palette work (part of ~13) together; none alone suffices.
Device config restored after the runs.

All map files share one format (`<ww>00_<nn>.bin`: grid cells with mesh A/B
REFs, far meshes), so a native map renderer would serve every room; special
cases (the 0x11 sphere map, animated cells, other worlds' fog) would stay on
the emulated path until covered. A survey of every map file comes before the
design.

Waterfall view over the session: ~21 FPS (0.0.107) → ~24.5 FPS (0.0.114), image
unchanged. Remaining exact-image levers there are small; 30 FPS in this view
likely needs a quality choice (e.g. the waterfall's layers at reduced
resolution) or GPU clock headroom, which are the user's decisions.

## Change for finding 2: `loosesame` (0.0.108)

Why the texture is loose. TBP 0x3600 is FBP 0x1B0, the slot-capture target
(`target.c kh1_target_id`), whose pages also receive renderer B's streamed
textures and, as the frame's last large upload, a 256×256 CT32 image with the
same bytes every drawn frame (`vita-build.md`, "What the Dive uploads"). The
texture cache refuses textures over a target's pages, and `cmdbuf.c sampled()`
refuses the target because uploads landed after its last draw, so the draw
reads GS memory through `vitagl.c loose_texture`. The pages' stamp moves every
frame (the streams overwrite them, the large upload restores them), so the
stamp-keyed loose slot converted and rewrote 256 KiB of identical texels into
GPU memory every picture.

Change (`host/vita/vitagl.c loose_texture`, config `loosesame=`, default 1):
after the GS-memory read, the texels are compared in full (`memcmp`, no hash)
with a CPU copy of that slot's last conversion; when equal, the GPU copy is
kept and only the stamp is updated. Copies are kept for textures up to 256×256
texels and 2 MiB in all; larger ones convert as before. `loosesame=0` restores
the old behaviour. The read itself remains (needed to prove equality); the
conversion, the band copy into GPU memory and the in-place rewrite of a texture
the GPU may still be sampling are removed.

Log: the watchdog's `loose textures:` line now reads `N converted (K KiB);
loosesame=1: M read back equal to their GPU copy, not converted (K KiB)`, and
the startup prints `loosesame=`.

Validation so far: `vitagl.c` and `main.c` compile with vitasdk and the Vita
target's defines. No host test covers `vitagl.c`'s loose path, and no hardware
run yet. Hardware A/B to run: the sky / turned-away views, `loosesame=1` and
`0`, alternating; read the `loose textures:` line, `gpu ops: texture` ms, the
graphics thread's ms and pictures per window, and check the sky visually.

## Graphics thread: the per-draw cost split (0.0.121, `drawsplit=1`)

0.0.120 at the horizon (`natmap=2`): the graphics thread is the limit at ~66 ms
a picture (54 at `skipmap`), half recording, half vitaGL calls; `draw` alone is
307 ms a window for 20,377 draws (~15 µs each, ~10 ms a picture). The GS
worker's `w_gpu_frame` (927 ms a window) is the worker waiting for that thread.
See `native-map-renderer.md` "Before step 3".

0.0.121 adds a diagnostic, off by default:

- `vitaGL` fork (`custom_shaders.c` `vglDrawElementsPackedKH1`): one packed
  draw in ~8 (a hashed call counter, not a fixed phase) timed by phase into
  `vgl_kh1_split_us[5]`: scene + fragment program, textures, vertex program
  (patch lookup + set), uniforms, stream + `sceGxmDraw`.
- `vitagl.c`: for sampled packed draws, the port's part (from the command's
  start: state, `uni4`, matrices, attributes) and the whole call; every draw
  counted by kind: map variants from GPU memory, other native from GPU memory,
  vertex ring (GS path).
- Watchdog: `drawsplit=1: draws map M, other native N, ring R; packed draws
  sampled S: port P us, call C us; in the call (V sampled): scene+frag, textures,
  vertex program, uniforms, stream+draw` (means in µs).

Decision rule for the next cut: the largest phase gets the change (state kept
across draws in the fork, uniforms not copied, or fewer draws by joining), with
the per-kind counts saying which draws to join first.

### 0.0.121 on hardware (horizon, `natmap=2`, per 2 s window, ~15 pictures/s)

| | per window | per packed draw (µs, mean of ~1,970 samples) |
| --- | --- | --- |
| draws: map / other native / ring | 4,410 / 11,400 / 2,790 | |
| port's part (from the command's start to the call) | | **8.5** |
| the fork's call | | **9.0** |
| — scene + fragment program | | 0.85 |
| — textures | | 0.73 |
| — vertex program (patch lookup + set) | | 1.21 |
| — uniforms | | 1.79 |
| — stream + `sceGxmDraw` | | 2.72 |

(The phases add to 7.3 of the call's 9.0 µs: the rest is the timers and the
call's own checks.) ~15,800 packed draws × 17.5 µs ≈ 277 of the `draw` op's
309 ms a window. The port's part is as large as vitaGL's, so it is split next.

0.0.122 splits the port's part (`drawsplit port part:` line): checks and
scene marks; program + pipeline + stencil + cull; texture bind + the 4-float
uniforms; the matrices and their rows; attributes + index buffer. It also counts
over every draw how often `glUseProgram`, `pipeline()` (6–7 GL calls),
`stencil()` and the cull change.

### 0.0.122 on hardware: the port's part split

| port's part of a packed draw | µs (mean, ~2,100 samples a window) |
| --- | --- |
| checks and scene marks (from the command's start) | 1.6 |
| program + pipeline + stencil + cull | 1.3 |
| texture bind + the 4-float uniforms | 2.4 |
| **the matrices** (`matdedup`'s compare, `glUniform4fv`, the copy kept for the next compare) | **5.2** |
| attributes + index buffer | 1.1 |

(The extra timers make the part read 11.6 µs against 0.0.121's 8.5.) State
changes over ~20,000 draws a window: program 3,600, pipeline 3,400, cull 2,400,
stencil 120. Matrices: 7,800 uploads and 9,800 kept a window, ~800 bytes per
upload (`vertex rows`: 8.5 MiB a window). The matrices phase is memory traffic:
an upload reads the block three times (compare, vitaGL's copy, the kept copy)
and a kept draw once; vitaGL then copies the rows again into the draw's buffer
(its 1.6 µs "uniforms").

**Size of the per-draw lever.** All packed draws are ~11 ms of the graphics
thread's ~66 ms a picture; the matrices ~3 ms of it. Cutting the matrices'
copies to one is worth ~1–2 ms a picture. Per-draw work alone cannot bring the
thread to 33 ms.

**The three threads per picture (0.0.122, horizon):** game ~55 ms, GS worker
~34 ms of work (+ ~31 ms waiting for the graphics thread), graphics ~66 ms
(recording ~33 + vitaGL submission ~33, in series on core 2). 30 FPS needs
each under ~33 ms.

## Game thread (2026-11-13, after item B step 1)

Per game frame (the vblank handler's call; a picture every two), from the
`split:` lines at the horizon (2 s windows):

| run | game frames | DMA walks | waiting for the GS worker | the rest (the game's code) |
| --- | --- | --- | --- | --- |
| 0.0.118 base | 60 | 16.0 ms | 1.8 | 15.6 |
| 0.0.118 `skipmap` | 74 | 11.1 | 0.2 | 15.7 |
| 0.0.118 `skipobj` | 78 | 9.1 | 0.2 | 16.4 |
| 0.0.118 `skipppp` | 68 | 12.1 | 2.1 | 15.3 |
| 0.0.122 (`natmap=2`) | 61 | 11.8 | 4.2 | 16.8 |

The game's own code stays at ~15.5–16.8 ms a game frame whatever is drawn, and
the walks are ~24 ms a drawn frame. A full-speed game (60 frames, 30 pictures
a second) has 16.7 ms a frame for both together. Two parts:

1. **The walks off the game thread** (`dmaasync`, the walker thread). 0.0.19
   tried it (`dmaasync=2`) and turned it off in 0.0.20: ~30 `SyncPath(0)` waits
   a drawn frame each waited for the whole queue, the sound shared the walker's
   core, and with a frame of delay some model texture / CLUT buffer was read
   after the game rewrote it. First test now (config only, 0.0.123):
   `dmaasync=1` (the vblank waits for its own frame: no frame of delay, so not
   the texture risk), `dmacore=3`, `sndcore=1`, `recthread=0`.
2. **The game's own code**: pcprof on the current build at the horizon, then
   overrides (native-plan.md stage 9; the last ranking is Traverse Town's).

### `dmaasync=1` on the Vita (0.0.123, horizon, `recthread=0`)

14–14.5 pictures a second (15 without). Per 2 s window: game thread 1,060 ms
CPU (1,632 before) but 308 ms waiting at 2,946 `SyncPath(0)` and 554 ms for the
frame before; walker 883 ms CPU, 1,550 wall on core 3 (~720 preemptions: the
system's core); graphics thread 1,981 ms (100 %: still the limit); sound on
core 1 beside the worker. The walks leave the game thread, but the picture rate
is the graphics thread's.

**The whole budget.** At ~14.5 pictures the four cores do ~5,450 ms of CPU a
2 s window (game ~1,060, walker ~880, GS worker ~1,080, graphics ~1,980, sound
~450): ~188 ms of CPU a picture. 30 pictures a second gives 4 × 33 = 133 ms a
picture with perfect packing (less in practice; core 3 is shared with the
system). So moving work between cores (item B, `dmaasync`) can reach ~18–20
pictures at best; 30 needs the total work a picture cut by ~40 %, mostly the
graphics thread's recording + submission (~66 ms) and the walks (~24 ms).

Config restored to 0.0.122's (`recthread=0`, `dmaasync` off, `sndcore=3`).
