# Vita-native action plan: every PS2 function mapped to the Vita hardware

Date: 2026-11-12. Branch `feat-vitaGL` at `3b6b76a` (main `290f25d` merged).
Design document: no code, VPK or hardware run was produced with it. It
reconciles the three bottlenecks raised in the 2026-11-12 brief (P2/P3 z-plane
hand-back, 5-bone P13 runs, the `811086a1` / 57 MiB texture window) with the
existing evidence, and orders the remaining native work on the Destiny Islands
heavy-horizon benchmark.

Baseline documents (read before changing anything below):
[30 FPS roadmap](destiny-islands-30fps-hardware-roadmap.md),
[hardware audit](hardware-performance-audit-2026-11-11.md),
[native-plan.md](native-plan.md) ("For ggdrn", "Stage 6 closed", "Stage 7"),
[native-renderer.md](native-renderer.md), [gpu-fill.md](gpu-fill.md),
[VITAGL-MIGRATION.md](VITAGL-MIGRATION.md).

> **Update (same day, hardware):** the [live view A/B](destiny-islands-live-views-0.0.107.md)
> found every P2/P3 hand-back caused by vertices behind the eye, not the far
> plane; a per-picture 256×256 loose-texture reconversion (TBP 0x3600); and a
> waterfall-view GS-worker sync (283 ms per window). These outrank N1's
> far-plane clamp and N2 on the Destiny Islands views measured.

## 1. Benchmark and budget

Benchmark: the heavy horizon view on Destiny Islands (save load, approach,
stationary windows), as in the hardware audit and roadmap P0. A second,
separate route is the beach after the event (`di3_vita.txt` + `goto=`), where
the z-plane hand-back was observed. Never mix the two in one number.

| Quantity (0.0.103 control, diagnostics off) | Now | 30 FPS budget |
| --- | ---: | ---: |
| Pictures/s | 13.55 | 30 |
| Game thread CPU / picture | 62.2 ms | ≤ 33.3 ms (−46 %) |
| GS worker CPU / picture | 48.3 ms | ≤ 33.3 ms (−31 %) |
| Graphics thread CPU / picture | 69.9 ms | ≤ 33.3 ms (−52 %) |

The bottleneck is CPU work on three cores, not GPU fill. Every item below is
judged by how many ms/picture it removes from one of these three threads.

## 2. Corrections to the brief's premises

| Brief | What the evidence says | Consequence |
| --- | --- | --- |
| "z-plane rule sends P2/P3 to the interpreter, 880 ms / 2 s" | True on the **beach after frame 35,889** (world 1 room 0), not a constant of the horizon. `nd_23_build` (`host/port/vu1_draw.h:1299`) hands a batch back when any vertex is past the far plane (`far_seen`, since 0.0.41) or behind the eye. Near-plane crossings are already clipped natively (`natp23clip`, 0.0.39). Which rule fires per batch is **not yet measured on the Vita** (`natp23diag=1` exists, never run there). | N1 below: measure first, then far-plane depth clamp. No interpreter bypass "by command buffer": the native payload path already exists; only the rejection rule is the problem. |
| "5-bone vertices fall back to the CPU" | `natvb13=2` (Vita default since 0.0.29) GPU-skins runs of ≤ 4 bones, 98 % of runs. The residual are runs containing a 5-bone vertex: 52–88 ms per 2 s play window on the beach, ~240 runs/window in the Dive. They are parsed and summed on the game thread every frame. | N2 below: a third GPU form (5 bones). Expected gain is modest (≈ 25–35 ms/s of game thread), not a frame-rate fix on its own. |
| "811086a1: 57 MB of PS2 textures converted at runtime" | `811086a1` is `pipes.c r_frame` (0.3.0 log, code base 0x8100f000). The 57,344 KiB were **14 shown frames × a 4 MiB 1024×1024 CT32 3D target** mis-classified as a loose texture by `cmdbuf.c sampled()` (columns not clamped). Fixed by `tgtclamp=1` (Stage 7, merged in `290f25d`). Stationary windows show 0 texture-cache decodes. Textures are already kept in compact GXM formats (`P4_ABGR`, `P8_ABGR`, `U1U5U5U5_ABGR`, `U8U8U8U8_ABGR`) with GXM palettes, never expanded (`host/vita/vitagl.c:256`). | N3 below: no 57 MiB problem remains to solve. The remaining texture/target costs are the Stage 7 list (CLUT loads, texanim copies, target uploads/readbacks), all CPU-side. |
| "Strictly libgxm, no vitaGL" | The port moved its backend to vitaGL in 0.0.4 (`VITAGL-MIGRATION.md`); `host/vita/gxm.c` is the historical direct-GXM backend, excluded from the Vita link. The hot path `vglDrawElementsPackedKH1` already ends in `sceGxmDraw`; shaders are our own Cg (`shadergen.c`), compiled once and cached; attribute layouts come from `kh1_vertex_gxm_attrs` (`vertex.h:196`). The roadmap's P5 allows a direct-GXM command-segment prototype **only after** P1–P4 and a bounded A/B. | Every GPU-side design here (Cg, `SceGxmVertexAttribute` layout, texture formats) is backend-independent and is written to the GXM contract. Replacing vitaGL wholesale is not an action item; it removes no PS2 packet work. |

## 3. Discarded or already-measured directions (do not repeat)

- Separate recording thread (`recthread=1`, 0.0.57: 15.8 → 10.2 FPS).
- Moving GS work onto the graphics thread as the island fix (`gsworker=0`,
  Stage 7 test: throughput fell).
- SAFE_DRAW off with the generic layout cache (0.0.40/41: geometry errors, slower).
- `natp13w=1` (P13 parse on the GS worker): beach 14.2 → 12.1 pictures/s.
- `natvb13=3` (single 88-byte form): no gain over `natvb13=2`.
- Joining draws across CLUT boundaries: 0.0.99 found zero safely redundant boundaries.
- Equal matrix-overlap joins (0.0.97): no stationary coverage.
- Resolution A/B/A (audit): no observed benefit at current cache state.
- Generic opaque depth prepass; replacing alpha test with blending.
- Renderer A object chains natively (Stage 6 closed: ~5–10 ms/window, not worth it).
- Global fast-math in game logic.

## 4. PS2 subsystem → Vita mapping (status and next step)

| PS2 function | Vita implementation today | Native gap | Plan item |
| --- | --- | --- | --- |
| DMA/VIF walk (`dmawalk.c`) | C walk, sampled clocks (`clocksmp`), `hudmemo` | Walk itself ≈ 5–8 % of game thread; the rest is native renderer work inside it | P2 segments (roadmap) |
| VU1 P0 (map opaque) | Native payload, `natgrid*` replay, `natvb` cache | Per-cell checks/hand-offs; index-cache pressure | Roadmap P1 (done, unmeasured gain), P2a (0.0.106) |
| VU1 P2/P3 (map translucent / scroll) | Native + `natvb3` cache, near-plane CPU clip | **Far-plane and behind-eye batches → interpreter** | **N1** |
| VU1 P12 (lit) | `natvb12` lit GPU variants | — | — |
| VU1 P13 (skinned) | `natvb13=2`: ≤ 4 bones GPU-skinned | **5-bone runs parsed every frame**; hit path ~10 µs/hit | **N2**, then hit-path work (Stage 6 item 2) |
| VU1 P18 | cached | — | — |
| VU0 builders (b3870 etc.) | Native C/NEON kernels (`vu0r_*`) | Coverage per scene, not a frame-rate lever so far | P5 |
| GS registers / queue | GS worker thread + ordered model | 48 ms/picture | Stage 7 list, roadmap P4 |
| GS textures (GS-memory swizzle) | `texcache.c` + `texkey` source keys, compact GXM formats | Stationary: 0 decodes | **N3** (no conversion work), optional swizzled-layout GPU experiment at P6 |
| CLUT | `palcache.c`, kept CLUTs, readback ring | ~100 ms/window CLUT loads; 16–18 readbacks/picture | **N3-b** |
| Render targets / frame copies | FBOs, deferred uploads, DATE via stencil | Hundreds of target uploads/picture, ~22 scene pairs | Roadmap P4 |
| Draw submission | vitaGL packed path → `sceGxmDraw`, partial uniform rows | ~24 µs/draw, hundreds of draws/picture | Roadmap P2/P5 |
| Presentation | `vglSwapBuffers`, game pacing | — | P6 cadence gate |

## 5. N1 — P2/P3 batches past the far plane drawn natively (beach route)

### 5.1 Gate: measure the rule split first (no new VPK)

`natp23diag=1` already exists (`host/port/z23diag.h`, called from `vu1.c`). On
the currently installed package, add to `ux0:data/kh1/config.txt`:

```
natp23diag=1
```

Run the beach route after the event (the user's 0.2.0/0.3.0 location: world 1
room 0 after frame ~35,889, or `goto=1,3,10` for room 3) and the heavy horizon.
Read the `natp23diag` watchdog line: batches by rule (behind the eye, past the
far plane with z/w histogram, past the near plane, screen w ≤ 0, too many
vertices), with the clip matrix and fog.

Decision:

- **Far plane dominates** → implement 5.2.
- **`w ≤ 0` / screen `w ≤ 0` for whole batches** → the camera matrices after the
  event are wrong or the batch spans the eye; 5.2 does not apply. Behind-eye
  vertices must stay on the program (the VU's `CLIPW` uses |w|, the GS shows
  what the program emits).
- **Too many vertices (`nv > Z23_MAX` = 160)** → raise `Z23_MAX` and the `z23`
  scratch (stack/static size) with a test.

### 5.2 Implementation: far-plane depth clamp instead of hand-back

Facts this rests on:

1. The P2/P3 program clips only at z ≥ −w, x and y (five calls, `find_vu1.py
   --disasm 3`); it never clips at the far plane. 0.0.41 sent far batches back
   because the GPU **did** cut them at z = w (Destiny Islands water: holes in a
   checker).
2. The native vertex shader already has both depth behaviours
   (`shadergen.c:592–688`): with `mi` bit 7 (`KH1_NAT_LIN`) z is left for the GPU
   to clip at 0 and w (P0's semantics); without it z is clamped to [0, w] (the
   GS's). Bit 7 also selects screen-linear colour/UV (`ocol × w`), so it cannot
   simply be cleared for P2/P3.
3. Matrix indices are `< KH1_NAT_MATS` (32) plus home, so `mi` bits 5–6 are free
   (`u_m[128]` = 32 matrices). Verify in `natdraw.c` that no producer sets bit 6
   before using it.

Design (new switch `natp23far=1` default on, `natp23far=0` = 0.0.41 behaviour;
watchdog counters: batches drawn with far clamp, vertices clamped, per program):

- `host/include/platform/natdraw.h`: `#define KH1_NAT_FARC 0x40u` (a vertex whose
  clip z is clamped to ≤ w while keeping screen-linear interpolation).
- `host/port/vu1_draw.h nd_23_build`: when `kh1_vu1_nd23_far` is on, a vertex with
  `cw > 0 && ws > 0 && cz > cw` no longer returns `why = 1`; it sets a batch flag
  `farc = 1` and is drawn. Drop `far_seen` from the near-clip rejection so a batch
  with both a near and a far vertex is near-clipped by `z23_clip` and far-clamped
  by the shader. Keep `!(cw > 0)` and `!(ws > 0)` as hand-backs. Pass the flag in
  the payload header (`ob[1][1]` is currently 0) so `natdraw.c put0` ORs
  `KH1_NAT_FARC` into every vertex's `mi`. F (fog) is unchanged: it is computed
  from `ws`, which is valid for far vertices.
- `nd3_box_in_m` / `nd3_verts_in` (natvb3 cached entries): accept `cz > cw` under
  the same switch. Cached map entries read map variants (`KH1_VERT_MAP`), which
  are only ever P2/P3, so those shaders can clamp the far plane unconditionally
  when the switch is on (no per-vertex bit needed in GPU-resident entries). Pass
  the switch as a shader define variant or as `u_m[4 mi + 4].z` (that row is
  `(A, B, 0, 0)`, `.z` is unused today): 1.0 = clamp.
- `host/port/shadergen.c`, native branch: extract bit 6 after bit 7 and choose
  the depth output. Equivalent Cg of what the generator must emit:

```cg
// r1.x = round(mi * 255); lin = bit 7, farc = bit 6, matrix row = rest * 4
float lin  = step(128.0, r1.x);  r1.x -= 128.0 * lin;
float farc = step(64.0,  r1.x);  r1.x -= 64.0  * farc;
// map variants: farc = max(farc, u_m[(int)r1.x * 4 + 4].z);
float zc = clamp(clip.z, 0.0, clip.w);                 // GS path: GS clamps Z
float zf = min(clip.z, clip.w * (1.0 - 1.0 / 1048576.0)); // P2/P3: no far cut, near still GPU-clipped
opos.z = lerp(zc, lerp(clip.z, zf, farc), lin);
```

  Three extra ALU ops per vertex on native variants only. The `1 − 2^−20` margin
  keeps a clamped vertex strictly inside the GPU's z ≤ w clip test after the
  DF32M depth store.

Verification:

- `tests/host/shadergen_test.c`: the interpreter runs the generated shader for
  `mi` with bits 6/7 combinations; z out equals the three formulas above.
- New `tests/host/vu1p23far_test.c` (or extend the vu1 P2/P3 test): random P2/P3
  batches straddling the far plane; with `natp23far=1` 0 hand-backs, payload
  vertices equal to the reference except the flag; with 0, hand-backs as before.
- Host image check, the stand-in with the Vita's float depth:
  `KH1_HOST_GXM_DF32=1`, `tests/host/pads/beach_still_vita.txt` and the post-event
  beach route, `natp23far=1` against `natp23=0` (the interpreter is the
  reference). Accept only if the water area shows no 0.0.41 checker holes and the
  `zlift` decal band is unchanged.
- Vita A/B on the beach route (`natp23far=1` / `0`, alternating, ≥ 3 windows each):
  `natp23=1:` line (`handed back (z planes)` → ~0), `vu1 programs` P2/P3 time,
  game-thread ms, pictures/s.

Expected: the ~880 ms per 2 s window of P2/P3 interpreter time on the
post-event beach becomes native payload work (the pre-event frames of the same
room drew natively at ~30 pictures/s). On the horizon the effect equals the
hand-back count there (0.3.0 log: 210–1,360 P3 batches per window on the islands),
and it also removes the decal pop/seam caused by batches switching path.

## 6. N2 — P13 5-bone runs GPU-skinned (form 3)

The precise file list is the one in `native-plan.md` "Stage 6 closed", item 1.
Design choices fixed here:

### 6.1 Vertex layout (104 bytes, 4-byte aligned)

```c
/* vertex.h: KH1_VERT_SKIN5 variants, KH1GpuVertSk4 + the fifth bone */
#define KH1_VTX_SKIN5_STRIDE 104
typedef struct {
    f32 x, y, z, w;          /*  0 pos  (bone 1 pre-weighted, w = weight) */
    f32 s, t, q;             /* 16 tc                                      */
    u8 rgba[4];              /* 28 col                                     */
    u8 f, mi, mi2, mi3;      /* 32 fog, matrix indices 1-3 (mi: LIN bit)   */
    f32 x2, y2, z2, w2;      /* 36 pos2 */
    f32 x3, y3, z3, w3;      /* 52 pos3 */
    f32 x4, y4, z4, w4;      /* 68 pos4 */
    u8 mi4, mi5, pad[2];     /* 84 mi4, mi5 (KH1GpuVertSk4's pad[0])       */
    f32 x5, y5, z5, w5;      /* 88 pos5 */
} KH1GpuVertSk5;
_Static_assert(sizeof(KH1GpuVertSk5) == 104, "KH1GpuVertSk5");
```

The first 88 bytes are byte-identical to `KH1GpuVertSk4`, so `put_sk_all`
writes form 2 and appends `mi5` / `pos5`. 104 rather than the 108 estimated in
native-plan: `mi5` uses the existing pad byte.

### 6.2 GXM attributes (13 of 16)

Vertex-stream: one stream, `stride = 104`, `indexSource =
SCE_GXM_INDEX_SOURCE_INDEX_32BIT` for joined cached draws (as the four-bone
variants since 2026-11-07). Attributes as `kh1_vertex_gxm_attrs` must emit them
(regIndex found by name, `sceGxmProgramParameterGetResourceIndex`):

```c
/* vertex.c kh1_vertex_attrs: the five-bone additions after the four-bone list */
{ "mi5",  85, KH1_VFMT_U8N, 1 },
{ "pos5", 88, KH1_VFMT_F32, 4 },
/* GXM side, as gxm.c / vitagl.c build them from KH1VtxAttr */
SceGxmVertexAttribute a = {
    .streamIndex    = 0,
    .offset         = 88,
    .format         = SCE_GXM_ATTRIBUTE_FORMAT_F32,
    .componentCount = 4,
    .regIndex       = sceGxmProgramParameterGetResourceIndex(
                          sceGxmProgramFindParameterByName(prog, "pos5")),
};
SceGxmVertexStream s = { .stride = KH1_VTX_SKIN5_STRIDE,
                         .indexSource = SCE_GXM_INDEX_SOURCE_INDEX_32BIT };
```

`KH1_VTX_ATTRS` 11 → 13, `KH1_VERT_VARIANTS` 42 → 49 (`KH1_VERT_SKIN5` = 42, map
and lit indices unchanged by appending the block at the end, which avoids
renumbering the existing shader cache). The GXP cache keys must include the
variant count so stale cached programs are not loaded. Appending breaks every
open-ended range test, which must become bounded: `shadergen.c:553`
(`map = index >= KH1_VERT_MAP` → `&& index < KH1_VERT_SKIN5`, and `skin` /
`skin4` must include the new block), `vitagl.c:1321` (`nb` = 5 for skin5),
`vitagl.c:2133` (map-only loop), `gxmrec.c:166` (`k->skin == 5` →
`KH1_VERT_SKIN5`), `kh1_vertex_stride`, `kh1_vertkey_str`.

### 6.3 Shader (generated by `shadergen.c`)

Inputs `mi5 : TEXCOORD10`, `pos5 : TEXCOORD11`; the existing bone loop
(`shadergen.c:616`) runs `b < 4` for skin5. Equivalent Cg:

```cg
float4 clip = mul_row(u_m, mi,  pos)  + mul_row(u_m, mi2, pos2)
            + mul_row(u_m, mi3, pos3) + mul_row(u_m, mi4, pos4)
            + mul_row(u_m, mi5, pos5);
// mul_row(m, i, p): float4(dot(m[4i], p), dot(m[4i+1], p), dot(m[4i+2], p), dot(m[4i+3], p))
```

Register budget: five `float4` inputs plus four scalars and three temporaries
(r2 sum, r4 index, r5 product) — the four-bone variant already compiles with
the same temporaries; the fifth bone adds inputs, not live temporaries.
`u_m[128]` stays a memory-backed uniform buffer indexed dynamically, as today.
If the Vita Cg compiler rejects `TEXCOORD10/11` as vertex inputs, pack `mi4/mi5`
into one `float2` attribute (`U8N × 2` at offset 84) and keep 12 attributes.

### 6.4 Learning and checks

- `vu1_draw.h nd13_core`: `nb > 4` → `nb > 5` for `all`; `KH1_NAT_ALLB_VQ` 5 → 6
  (the fifth position) and five 6-bit indices in qword 0's fourth word.
- `nd13_learn`: `x->maxb > 4` → `> 5`, form 3 when `maxb == 5`; forms 1/2
  unchanged so existing joins are not disturbed.
- `natdraw.c`: `sk_size`, `put_sk_all`, `kh1_natvb_learn13sk`, `kh1_natvb_check13sk`
  for `fm == 3`; `cmdbuf.c vb_join` joins only equal strides (already).
- Tests: `vu1p13vb_test.c` already generates up to 5 bones; with form 3 its
  5-bone runs must hit the third time, check mode must find 0 differences, and
  a flipped bit must be caught. `shadergen_test.c`: layout/stride of form 3 and
  the five-bone sum through the interpreter. `gxm_mock.c` parameter list.
- Vita A/B: `natvb13=2` with the form-3 switch (`natvb13sk5=1` / `0`), beach route:
  `P13 runs parsed` → near 0 in play windows, `nd_13` parse ms (52–88 → < 10).

## 7. N3 — texture and palette pipeline: what is left

### 7.1 What does not need doing

- Runtime conversion of the 57 MiB window: fixed by `tgtclamp` (Stage 7).
- Expanding P4/P8 to RGBA: never done; GXM samples `P4_ABGR` / `P8_ABGR` with a
  palette directly (`vitagl.c format()`).
- Offline unswizzle of PS2 textures at build time: textures reach the port as
  GIF uploads into the GS-memory model at runtime; the decode is keyed by
  source (`texkey`) and stationary windows decode nothing. An offline pack
  would only shorten first-sight hitches on room load, which is not the
  benchmark's bottleneck. Revisit only if a hitch log shows decode time.

### 7.2 N3-b — CLUT loads and readbacks (GS worker / graphics thread)

Stage 7 measured ~100 ms/window of CLUT loads from GS memory and 16–18 palette
readbacks per picture. Plan, in the roadmap P4 dependency style:

1. Instrument each readback: source target, rectangle, bytes, consumer and
   whether a CPU decision reads the result (sun/lens-flare path).
2. Where only the GPU consumes the palette, keep the palette as a GXM palette
   in GPU memory written by the GPU (render the CLUT rows into a 256×1 or 16×1
   `U8U8U8U8_ABGR` target and bind that memory as the texture's palette
   through `vglTexturePalettePointer`, which already borrows a mapped palette).
   No CPU round trip, no fence wait.
3. Keep the CPU readback where a CPU consumer exists; do not defer it.

### 7.3 Optional GPU-side experiment (roadmap P6, only after CPU stages fit)

Textures are created `SCE_GXM_TEXTURE_LINEAR` (`vitagl.c:287`). For 8/16/32-bpp
power-of-two textures (all PS2 TW/TH are powers of two), `SCE_GXM_TEXTURE_SWIZZLED`
improves texture-cache locality on SGX when minified. vitaGL already ships the
swizzlers (`third_party/vitaGL/source/utils/texture_swizzler.h`:
`SwizzleTexData8Bpp/16Bpp/32Bpp`). Apply in `texture_store` after the band
conversion, into the same `vglForceAllocAligned(16, bytes, GL_TRUE)` CDRAM
block; keep P4 linear (no 4-bpp swizzler, nibble order). A/B with GPU timing
(`gputime=1`) on the horizon; accept only on measured GPU completion time, since
today's bottleneck is CPU.

## 8. Order of work

| # | Item | Thread relieved | Gate |
| --- | --- | --- | --- |
| 0 | `natp23diag=1` on beach + horizon (config only) | — | rule split known |
| 1 | N1 far-plane clamp (`natp23far`) | game | 0 far hand-backs, image parity vs interpreter, FPS A/B |
| 2 | Roadmap P1/P2a hardware A/B (0.0.105/0.0.106 code, unmeasured) | graphics | per roadmap |
| 3 | N2 five-bone form 3 | game | parses → ~0, tests, A/B |
| 4 | Roadmap P2 persistent map segments | game + GS + graphics | per roadmap |
| 5 | N3-b GPU-resident palettes / readback dependencies (roadmap P4) | GS + graphics | bytes and readbacks removed, image checks |
| 6 | P13 hit path (~200 ms/window at ~15,000 hits) | game | Vita sampled split |
| 7 | Roadmap P5 (direct GXM segment prototype) and P6 (GPU, swizzled textures) | graphics / GPU | bounded A/B |

Every runtime change keeps an off switch, is on by default for Vita testing,
logs coverage counters, and is accepted only on alternating hardware windows on
the same route and save.
