# A native b3870: PPP's flag-4 models projected on the GPU (design, 2026-11-17)

`func_001b3870` (vu0_render_2, "b3870") draws PPP's models with flag 4 straight to the GS. These are effect models:
at Destiny Islands, the waterfall's water. The Vita runs it as C (`kh1_vu0rn_func_001b3870`, vu0r_native.c). Each
call:

1. projects every vertex of the model on the CPU;
2. lights its normals;
3. walks its command list, culling and guard-band testing each triangle or quad;
4. writes the survivors eight at a time into the scratchpad, as screen-space GIF packets;
5. sends each batch on DMA channel 2, so the walk, the GS worker and the GPU thread carry them as GS path primitives.

This note designs the path that keeps each model's geometry on the GPU and projects it there. The measurements are
in [waterfall-fill.md](waterfall-fill.md).

## Why (what the Vita measured, 0.0.172-0.0.176)

- Facing the waterfall from the horizon, the game thread pays ~19 ms a picture more than facing away (fnprof). The
  largest single row is b3870: +2.8 ms (0.09 facing away). After it come the walk of what the builders send
  (+2.9 ms) and more renderer B.
- b3870 runs only with the waterfall in view: ~21-23 calls a picture, ~1 command a call, ~830 triangles a picture,
  ~240 channel-2 sends a picture.
- **Its input repeats.** Each call's model and vertices are the same as the picture before's (100%). What changes per
  picture, with the camera still, is small:
  - the matrix (+32 and +68 together, ~81%);
  - the texture scroll (+16 / +20: `n3_texoff`'s ST offsets, ~83-90%);
  - the colour scale (+24, ~69%);
  - +48 (~81%; not used by the native code's paths read so far).

  The output never repeats (it is screen space), so keeping the output is not enough. Keeping the geometry is.

## What b3870 computes (vu0r_native.c, the parts a GPU path must reproduce)

- **Positions:** each vertex (s16 triples, or floats with prm flag 0x400) by the matrix at prm +32 (`M24`), divided
  by w. Z comes from a second matrix at prm +68 when given (`M20`), else the first. A vertex behind the eye (w bad)
  is written as (0, 0, 0, 1).
- **Normals (`LH(model +20)` of them, unless prm flag 0x20):** each by the light matrix `func_001b99b8(prm +40,
  prm +44)`, clamped at 0, then by prm +36's matrix, clamped at 0. The result is a per-normal colour factor.
- **Light vectors (prm flag 0x40):** a different projection with four point-light distances (`TOL`). It is rarer
  and heavier. The first native version leaves it on the CPU path.
- **Each command** (byte 1: 0-7 or 32) is a list of triangles (0-3, 32) or quads (4-7). The odd types are lit, types
  2, 3, 6, 7 and 32 are textured, and each record has 3 or 4 vertex indices, normal indices, colour words and ST words:
  - **cull** (prm flag 0x10): the screen-space cross product's sign; a back face is skipped;
  - **guard band:** a primitive whose screen bounds leave the guard band (`n8_clip1`, D_003730A0's w terms) or
    cross z (`n8_clip2`) is **skipped whole**, not clipped;
  - **colour:** the record's bytes, times the lit normal for lit types, times the colour scale c848 (prm +24's bytes
    / 128), plus the offset c880 (prm +28's bytes), clamped (v19 / v20), as RGBA bytes;
  - **ST:** the record's 16-bit words plus the command's offsets (prm +16 / +20 through `n3_texoff`, by TEX0's
    width), x 1/4096, times q = 1/w (STQ);
  - **per command:** a GIF tag for its primitive (triangles, or a quad as a 4-vertex strip with the 4th's ADC
    pattern) and TEX0 (the command's words plus prm +12 / +14), after the call's header (TEST, ALPHA from
    D_0061E800 / D_0061E8B0, FBA).

## The design

Three things are reused from what is already in the port:

- renderer B's native path (natobj, O4): meshes built once into natvb's reserve, a stub payload handed through
  `nd_give`, the GS state left to the chain;
- the map's native path: `KH1_NAT_MAP_PROG` already takes a per-draw scroll;
- `kh1_nat_fold`'s uniform rows.

### G1. Facts first (opt-in counters, no picture change)

Per call: prm flags 0x400, 0x40, 0x20 and 0x10, lit and textured command types, quads against triangles, the share
of primitives the guard band skips, and the share with a vertex behind the eye. These decide what the first native
version covers. The `b3870rep` counters already give the repeat rates.

### G2. The mesh (host first)

A mesh is keyed by model address, vertex list, normal list and the command list's bytes (hashed). It is built once,
when first seen or changed, into a reserve in natvb's arena (as O4's `no_res`):

- the object-space positions as floats;
- per primitive vertex, its position index, normal index, colour bytes and raw ST words;
- per command, its triangle indices (a quad as two triangles in the GS's strip order), its type and its TEX0 words.

`natobj_test`'s model: a host test projects the mesh with the CPU math above and compares it with b3870's own output
for the DI models (`build/natobj-models`). Every triangle that b3870 writes must appear with the same vertices, colour
and STQ to the bit. That proves the extraction before any shader exists.

### G3. The draw

Per call:

- **On the CPU**, only what changes:
  - the projection matrix and the z matrix;
  - the colour scale and offset;
  - the two ST offsets per textured command (`n3_texoff`, cheap);
  - the normals' factors when the call lights, computed for that model's `LH(+20)` normals only (a few dozen; on
    the CPU at first).
- **The GS state:** the header and each command's GIF tag with TEX0 are still sent the GS way, so the worker's
  texture, alpha and test state are the game's. Only the vertex batches are replaced: one native payload a command,
  program `KH1_NAT_PPP_PROG`, its stub naming the mesh's command range and its uniform rows.
- **The vertex shader:**
  - position = `M24 x p`;
  - z from `M20 x p`;
  - the colour from the vertex's bytes, times the normal factor (lit), times the scale, plus the offset, clamped;
  - ST = (raw + offset) / 4096, with the GPU's perspective (q = 1/w is the GS's STQ).

  The fragment side is the GS path's shader for that state (the same `KH1ShaderKey`).
- **Culling:** prm flag 0x10 maps to the GPU's face culling with the GS's winding (natdraw's cull rule).

### What will differ, and the answer

- **Guard-band and near skips:** b3870 drops a primitive whole when it leaves the guard band or crosses z, and the
  GPU would clip and draw it. Option A: the vertex shader moves all three vertices of a failing primitive out of the
  view (each vertex carries its primitive's other two positions, ~24 bytes more a vertex). Option B: accept it,
  since such primitives are at the screen's far edges or behind the eye. G1's share decides. The default is A if the
  share is not ~0.
- **Rounding:** b3870 writes XYZ as 12.4 fixed point and colours through `ftoi`. The GPU is float. The host test
  bounds the difference (a pixel's sixteenth, a colour step), as natdraw's tests do.

### G4. The pair on the Vita

`b3870gpu=1` (off by default until the pair) against 0, the four phases. Expected on the horizon facing it: game
thread -2.8 ms (b3870) and most of the +2.9 ms walk of its sends, and the GPU thread's recording of ~240 GS path
primitive ops a picture replaced by ~22 native draws. Then the default, per AGENTS.md: on, with `b3870gpu=0` as the
off switch.

## Scope

b3870 is the builder of every PPP flag-4 model, not only the waterfall's. It ran 174 K calls in an early session, and
measures 0.6-0.9 ms a picture in the First District. The same path serves them all. `func_001b8198` (sprites and
trails, +0.8 ms at the waterfall, 933 K calls in that session) is a separate builder, a later candidate with the same
method.

## Order

G1 (counters) → G2 (the mesh and its host test) → G3 (the draw, flag 0x40 left on the CPU) → G4 (the pair). Each
step is measured before the next, as in the plan of [native-objects-renderer.md](native-objects-renderer.md).

## G1 in (0.0.177)

`kh1_vu0rn_g1` (vu0r_native.c) counts, and the vu0r line's `b3870 G1:` gives a window:

- calls, by prm flag: float vertices 0x400, light vectors 0x40, no lit normals 0x20, culling 0x10, and calls with lit
  normals;
- primitives looked at, and of them culled, out of the guard band (`n8_clip1`), failing z (`n8_clip2`);
- vertices projected, and behind the eye;
- commands by type.

It needs the native builder (`vu0rnat` with 0x10, the default) and no switch. One run on the horizon facing the
waterfall decides G3's scope: light vectors on the CPU or not, and guard-band option A or B.

### G1 on the Vita (0.0.177, phases 1 and 3)

| per 2 s window | close, facing it (phase 1) | horizon, facing it (phase 3) |
| --- | --- | --- |
| calls | ~890 | ~830 |
| float vertices / light vectors / lit normals | 0 / 0 / 0 | 0 / 0 / 0 |
| calls with culling (prm 0x10) | ~150 (17%) | ~152 (18%) |
| commands by type | **type 6 only** | **type 6 only** |
| primitives | ~32,500 | ~32,400 |
| culled | ~2,130 (6.5%) | ~230 (0.7%) |
| **out of the guard band, dropped whole** | **~13,000 (40%)** | 0 |
| failing z | 0 | 0 |
| vertices behind the eye | ~1,550 of ~46,000 (3.4%) | 0 |

**G3's scope is narrow.** Every call at the waterfall uses one form: s16 vertices, no lighting, and commands of
type 6 only (textured quads, unlit: colour = the record's bytes x c848 + c880, ST through the scroll). The light
vector, lit-normal and float paths stay on the CPU (a call with any of them falls back to b3870 as it is).

**The guard band is not optional.** Close up, 40% of the quads leave it and b3870 drops them whole. They are the
large sheets near the eye, invisible on the PS2. The GPU must not draw them: that would change the picture and add
fill where the GPU is already full. So option A: each of a quad's four vertices carries the quad's four object-space
positions (or the vertex shader reads them by index from a uniform-free attribute stream). The vertex shader projects
all four, takes n8_clip1's test on their screen bounds against D_003730A0's w terms, and on failure moves the vertex
outside the clip volume, so the whole quad is clipped away. A vertex behind the eye makes its quad fail, as b3870's
(0, 0, 0, 1) does. The culling flag maps to the GPU's face culling on the projected winding.

## G2 done on the host (2026-11-17)

- **`host/port/b3870mesh.c` + `platform/b3870mesh.h`:** `kh1_b3870_mesh` takes a call's model and keeps what never
  changes: the s16 positions, and each type-6 command's quads (four vertex indices, four colour words, four ST words)
  with its TEX0 words. It refuses (`KH1_B3870_MESH_FORM`) any call that is not the waterfall's form: float vertices,
  light vectors, lit normals, or another command type.
- **`kh1_b3870_ref` draws the mesh with a call's prm and the globals.** It follows `kh1_vu0rn_func_001b3870` step by
  step with the same `vu0r_v4.h` operations: the projection table, the cull, the guard band and z drops, the colour,
  the scroll's ST x 1/w, the 12.4 XYZ with the strip's ADC, eight quads a batch behind the GIF tag, and each
  command's TEX0.
- **The test (`tests/host/vu0r_native_test.c`, in `port_selftest.sh`):** 4,000 random calls of the waterfall's form
  (`gen_b3870` with `b38_only6`: s16 vertices, no light vectors or lit normals, type 6 only, any culling flag,
  half of them with any floats). Each runs the native builder with its channel-2 chains kept, then the mesh and
  the reference. Batches and TEX0s are compared qword for qword. Result: **0 of 4,000 differ** (18,229 quads drawn,
  21,805 culled, 24,123 out of the guard band or z).

The mesh holds everything the GPU needs and the reference is the exact math, so G3's vertex shader is that math in
floats. Each vertex carries its quad's four positions for the guard band and cull tests. The host test then bounds
the float shader against the reference, as natdraw's tests do. A capture of real waterfall calls on the Vita
(their models and prm) would add the game's own inputs to the random ones: `b3870cap`, before G4.

## G3a done on the host: the shader's math in floats (2026-11-17)

`kh1_b3870_gpu_ref` (b3870mesh.c) is what the vertex shader will compute, written as plain float C. Each quad is
worked from its own four corners, which every vertex will carry:

- each corner is projected (M24 x (p, 1); w <= 0 gives the builder's (0, 0, 0, 1); z through M20 when given);
- the quad's tests: the winding cross of corners 0-2 x 16 truncated >= 0, then the guard band and z against
  D_003730A0's rows;
- the colour: bytes x (+24 / 128) + (+28), clamped, truncated;
- S, T: (ST word + scroll) / 4096. The GPU's perspective does the x 1/w.

`vu0r_native_test` holds it against the exact reference on the game-shaped calls. Result: **the same quads drawn in
every case**, 12.4 X / Y within 1, RGBA identical, S / T x 1/w within 1e-5 relative. That is 16,620 drawn quads on
x86 and 17,544 on ARM (qemu, the Vita's FPU flags), 0 failures.

## G3b: the wiring (next)

1. **The vertex:** `KH1GpuVertPpp`. It carries the four corners' s16 positions (24 bytes), this vertex's corner
   (0-3), its colour word and its ST word. It is a new vertex variant `KH1_VERT_PPP` (vertex.h, vitagl.c's
   attributes). Each mesh is uploaded once into a reserve in natvb's arena, as O4's meshes are, with indices for
   two triangles a quad in the strip's order.
2. **The shader** (shadergen.c `kh1_shader_vert_cg`): G3a's math. Its uniform rows at `u_m` hold:
   - M24 folded into clip space (`kh1_nat_fold`'s mapping: the pass's scale and offsets, Z x 2^-bits);
   - M24 itself and M20 for the screen-space tests;
   - D_003730A0's three rows;
   - the colour scale and offset;
   - the command's scroll;
   - the culling flag.

   A failing quad's vertices go outside the clip volume. The colour goes to the fragment as `lin` (the GS
   interpolates it in screen space), as natdraw's textured variants do.
3. **The payload:** program `KH1_NAT_PPP_PROG`. Its header is followed by one stub per command (the mesh's index
   range, PRE / PRIM from the command's GIF tag: O4's lesson) and the uniform rows. The GS worker (pipes.c) passes it
   like natdraw's direct payloads. The GPU thread (cmdbuf.c `kh1_cmd_native`) folds the first matrix with the pass
   (`kh1_nat_fold_ppp`) and draws the range with the variant.
4. **The hook** (vu0r_native.c): when `b3870gpu=1` and the call's mesh is the waterfall's form, the builder still
   sends the call's header and each command's header the GS way (the GS state is the game's), and hands over the
   payload instead of the batches. A call of another form takes the path it takes today.
5. **Tests:** a host test draws one payload through the recorder (gxm_mock) and checks its uniforms against G3a.
   Then the Vita pair (G4).

### G3b, part 1 (2026-11-17): the vertex, the shader, the GPU mesh

- **vertex.h:** `KH1GpuVertPpp`, 64 bytes: the quad's four corners as floats, S and T before the scroll, the
  colour bytes, the corner number. It is variant `KH1_VERT_PPP` (49; `KH1_VERT_VARIANTS` 50). vertex.c gives its
  name, stride and attributes. The five-bone ranges in vertex.c, shadergen.c, vitagl.c, gxm.c and shadergen_test now
  stop at `KH1_VERT_PPP`.
- **shadergen.c:** the variant's Cg, written whole. It is G3a's math (`kh1_b3870_gpu_ref` is its C), with `u_m` rows
  0-13:
  - 0-3, the projection rows;
  - 4-7, z's;
  - 8, the guard centre and a27;
  - 9, a28, a29, the cull flag and the depth factor;
  - 10-11, the colour scale and offset;
  - 12, the scroll;
  - 13, the pass's ax, ay, bx, by.

  A dropped quad's vertices all go to (4, 4, 4, 1). The colour is x w (lin), and the texcoord is (S, T, 1, w), so
  the GPU's perspective gives the GS's STQ. vitagl.c compiles it at start (`kh1_vita_gxm_ppp_ok`; without it
  `b3870gpu` stays off). The variant is checked by shadergen_test's layout test with `KH1GpuVertPpp`'s offsets; it is
  left out of the line-form parser, being written whole.
- **b3870mesh.c `kh1_b3870_gpu_verts`:** the mesh's vertices and indices for the GPU (0 1 2, 1 2 3 a quad).

Left for part 2: the payload `KH1_NAT_PPP_PROG` and its rows filled on the GPU thread (pipes.c / cmdbuf.c), each
mesh uploaded once into natvb's reserve, the hook in b3870 (`b3870gpu=1`), and the recorder test.

### G3b, part 2 (2026-11-17): the payload, the GPU thread, the hook (`b3870gpu=1`, off by default)

- **The program:** `KH1_NAT_PPP_PROG` (101, natdraw.h). A payload has one natvb stub, form 6 (`KH1_NAT_VB_SKW(6)`:
  `KH1GpuVertPpp`), and 4 "matrices" that are the shader's rows 0-15. Its stub's first qword is the batches' GIF tag
  (PRE, PRIM 0x5C), O4's lesson.
- **The GPU thread** (pipes.c, the cached-stub branch of `r_native_op_in`): `kh1_nat_fold_ppp` (natdraw.c) copies the
  rows and writes the pass's part: row 9's w = 16 x Z x 2^-bits (b3870's Z is 12.4), and row 13 = (ax, ay, bx, by),
  `kh1_nat_fold`'s mapping. The draw is lin with no GPU culling (the shader culls).
- **The recorder:** form 6 is accepted in cmdbuf.c (`sk_stride` 64, `kh1_cmd_native_vbs` up to 6) and never joined
  (`vb_join` would shift the rows). gxmrec.c maps it to `KH1_VERT_PPP`.
- **The meshes** (b3870mesh.c `kh1_b3870_gpu_begin`): kept in natobj's reserve, which now also exists with `b3870gpu`
  on (`kh1_natobj_res_alloc`). The reserve's reset is factored out (`no_res_reset`) and counted (`kh1_natobj_res_gen`),
  so either user can lay it out again once the GPU is past its draws (`kh1_natobj_res_seq`). A mesh is keyed by
  model and vertex list and checked by a hash of its words each call, so a changed model is built again.
- **The hook** (vu0r_native.c): with a mesh, the native builder skips its projection. It sends each command's header
  as before (TEX0, the GS state), then `kh1_b3870_gpu_cmd`'s payload through `kh1_vu1_draw` instead of the
  command's batches. Any other call runs as before.
- **The log:** the vu0r line's `b3870gpu=1: N calls on the GPU (M meshes made), P payloads; as before: ... another
  form, ... no room, ... no path`.

Not checked yet: the picture on the Vita (the shader compiles at start: `the PPP vertex shader unavailable` in the
log if not), the depth (row 9's w), and the pair against `b3870gpu=0`. That is G4.

### 0.0.178 on the Vita: two bugs, and the fixes (0.0.179)

The run with `b3870gpu=1`: ~900 calls a window drawn on the GPU, the shader compiled, no draw skipped, the waterfall
right. But two other flag-4 effects went wrong:

- **The save point in the treehouse** drew as a dark square. Its glyph texture should be added (an additive effect);
  it drew opaque.
- **A large black plane at the pool** drew in front of Sora.

**Cause: order.** During a PPP draw, the channel-2 sends are batched (ppp.c `kh1_ppp_capture`) and handed over later,
so each command's header (TEX0, ALPHA, TEST) sat in PPP's batch while the payload, handed to `kh1_vu1_draw` at once,
reached the GS worker first. The payload then drew in the state of the effect before. The waterfall happened to share
its state. **Fix:** `kh1_b3870_gpu_cmd` hands PPP's batch over first (`kh1_ppp_barrier`) and lets the walker publish
its earlier jobs (`kh1_walk_sync`, as ppp.c's emit), then the payload.

**Also:** some windows read "1102 no room". A full reserve is laid out again only once the GPU is past every draw from
it, and its meshes kept being drawn, so it never was. Now (`kh1_natobj_res_full`) both users (O4's parts and b3870's
meshes) draw the old way while it is full, the GPU catches up within a picture or two, and it is laid out again. The
shader's colour input is rounded to its byte (`floor(col x 255 + 0.5)`) before the scale.

The frame rate in that run (0.0.178, `b3870gpu=1`, `b3870rep=1` still on), horizon facing the waterfall: 41 pictures a
window (20.5/s) against 37-39 (19) in 0.0.175-0.0.177. The game thread is ~43 ms a picture against ~47, and both
threads stay near the limit (game ~1,760, GPU thread ~1,600-1,700 ms). In the pool: 40-43 against 36-40. A modest
gain: b3870's projection is gone, but the walk of the other models in view and the island's game code still fill
the game thread.

### 0.0.179-0.0.180: the effects drawn over the scene, and the depth runs

0.0.179 fixed the save point. But the waterfall's effects drew over nearer scenery: a walkway, a door, leaves, Sora.
0.0.180 added a log of the commands' TEST and their Z, and `b3870gpuz=` (a diagnostic of `kh1_nat_fold_ppp`'s depth:
0 the 12.4 Z, 1 without the x 16, 2 always the farthest).

- Run 1 (`b3870gpuz=0`): the logged "TEST" (D_0061E800 / 8B0 + 48's low word) read ZTE off in every call, and the
  first quad's Z was always within 0 .. 2^24.
- Run 2 (`b3870gpuz=2`): the save point's effect and the small waterfall behind the walkway **vanished**. So these
  draws do test depth: the logged word is not TEST (that guess was wrong). And at `b3870gpuz=0` their depth was too
  near: drawn over what is in front of them.

Next: run 3 with `b3870gpuz=1` (Z x 2^-bits without the x 16). If the effects then sit behind the scenery as on the
PS2 path, the fold's 16 goes and the diagnostic switch can be removed.

**Run 3 (`b3870gpuz=1`): the picture is right.** The effects sit behind the scenery as on the PS2 path, and the save
point is right. The owner measured ~1.5 pictures/s more with the waterfall in view. So `kh1_nat_fold_ppp` now writes
Z x 2^-bits (kh1_nat_fold's scale for the other native draws), and the diagnostic (`b3870gpuz`, the TEST and Z
counts) is gone (0.0.181).

Left open:
- the log's "120 meshes made, 28 no room" in some windows: O4 and b3870 share natobj's 2 MiB reserve, and each
  reset makes them build again, so the reserve's size or a reserve of its own for b3870 is worth a look;
- `b3870gpu` stays off by default until a 0.0.181 pair confirms the picture and the ~1.5 pictures/s.

**Default (0.0.181):** `b3870gpu=1` is the Vita's default (host/vita/main.c `config`; `b3870gpu=0` turns it off; the
host stays at 0), per AGENTS.md: the owner's run 3 showed the picture right and ~1.5 pictures/s more with the
waterfall in view.

## Host profiles: `KH1_HOST_B3870GPU` (#226, 2026-11-22)

The host has no PPP shader, so `kh1_b3870_gpu_begin` refuses every call there ("no path") and host profiles ran the
builder as `b3870gpu=0`. #217's profile of `di3scene` ranked `kh1_vu0rn_func_001b3870` first at 15.3 %, while the
Vita's default `b3870gpu=1` sends about 80 % of its calls (824 of 1,014 in a window of the cutscene) to the GPU.

**The switch.** `KH1_HOST_B3870GPU=1` puts the host's stand-in for `b3870gpu=1` on (host/null/main.c). It is on by
default with `KH1_HOST_VITALIKE=1`, as the Vita's default is, and `KH1_HOST_B3870GPU=0` turns it off. Without
`VITALIKE` it is off unless asked for.

**What it does.** The stand-in matches the Vita in which calls leave the game thread and in what the game thread
still does for them:

- `kh1_b3870_host_begin` (b3870mesh.c) finds a call the Vita would draw on the GPU the way `kh1_b3870_gpu_begin` does:
  the same `kh1_b3870_mesh`, the same hash and cache, and the GPU vertices built (`kh1_b3870_gpu_verts`) into a
  scratch buffer instead of natobj's reserve.
- For each of the call's commands, the builder still sends its header, and `kh1_b3870_host_cmd` fills the payload's
  shader rows (`gm_rows`, factored out of `kh1_b3870_gpu_cmd`). The payload is not handed over.
- The host still has to project and batch such a call, because its submission and GS digests come from the batches.
  In the native builder, that part (the vertex projection, and each command's `N3_LOOP`) sits between
  `kh1_b3870_host_mark(1)` and `(0)`. On Linux with `KH1_HOST_PCPROF` set, main.c's `b3870_hide` blocks SIGPROF on the
  thread for that span. Before unblocking, it takes off any sample that came due (`sigtimedwait` with a zero
  timeout). So the span is **left out of the game thread's profile, not moved to another thread**. Its CPU time is
  counted separately (`clock_gettime(CLOCK_THREAD_CPUTIME_ID)`).

**Not modelled:**

- the Vita's "no room" refusals (natobj's reserve full: the host keeps no reserve for these meshes);
- the payload's hand-over (`kh1_ppp_barrier`, `kh1_walk_sync`, `kh1_vu1_draw`), which would change the host's
  submission.

**The log:**

- every 300 frames, the vu0r line's `b3870 host stand-in (KH1_HOST_B3870GPU=1): N calls as the Vita's GPU ones (M
  meshes made), P payload rows; as before: F another form; X ms of their projection left out of the profile`;
- at the run's end, the same totals with the samples taken off.

A small qemu-arm test (a CPU-time timer at 1 ms, with spans of 400 µs and 2 ms blocked) showed every sample due inside
a blocked span taken off, and none delivered there.

### Measured (host, ARM build under qemu, `di3scene`)

ARM Linux build of `auto/226-1` (kh1-armx, qemu-arm-static). The `di3scene` route ran to frame 7,500 with
`KH1_HOST_VITALIKE=1` and `KH1_HOST_PCPROF=3300:3900` (frames 3,300-7,200), ranked with `tools/host/pcprof_ra.py`. In
this build room 3 loads at 2,530 and the event starts at 2,543, so the window is inside the event. Logs are under the
worktree's `build/r226/`, not kept in Git.

| | `KH1_HOST_B3870GPU=0` | default (`=1` with `VITALIKE`) |
| --- | --- | --- |
| game-thread samples | 35,965 | 34,461 |
| `kh1_vu0rn_func_001b3870` | **5,856 (16.3 %)**, first after `ik_form` | **4,138 (12.0 %)**, still second |
| the Vita's game-thread part of the GPU calls | (none) | `gm_hash` 175, `kh1_b3870_mesh` 132, `kh1_b3870_host_begin` 21, `gm_rows` 5 (0.97 % together) |
| calls a 300-frame window (frame 3,600) | 3,998, all on the CPU | 3,248 taken as the Vita's GPU calls (81 %, as the Vita's 824 of 1,014), 750 as before |
| whole run | | 20,864 calls taken (266 meshes made), 11,490 refused; 2,949 ms of projection left out of the profile, 1,688 samples taken off in the window |

**The call split matches the Vita's, but the time split does not follow it.** Mapped to source lines, the builder's
samples in both runs sit in the vertex projection (vu0r_native.c's `v4_wbad` line: 2,021, then 1,669) and type 6's
`N3_LOOP` (2,521, then 1,473). Samples inside the hidden spans are all taken off, so the projection and loop samples
left in the default run come from the calls the GPU path refuses. Those are about 19 % of the calls in a window but
most of the builder's time. They are probably the large meshes over `kh1_b3870_mesh`'s limits (1,024 vertices, 1,024
quads, 16 commands) or the other forms; neither the host's counters nor the Vita's log separate the two. The Vita
refuses the same calls, so on the Vita, too, the builder keeps most of its time.

**The submission is unchanged.** #238's set (`TRACE=2 QUIET=1 GSQ=1 GSQ_CHECK=250 GPUQ=1 RECQ=1 VU1=1 VU1TR=1 NATIVE=1
WIDE=1 CLOCK=1 SUBHASH=1`, with `VITALIKE`) gives the same result with the stand-in off and on: 508,933 draws,
2,680,210 KiB of vertices, hash **`c9f2fcb6`**, and the same 30 GS digests (`tools/host/hashsum.sh`: `all=0b02bacb
memreg=ced922fa`, no frame differs). #217 recorded `b92228ef` on an older base. The builder test
(`vu0r_native_test`, ARM, 4,000 cases) passes with the stand-in on: the native builder still matches the translation
bit for bit, and 3,957 calls took the stand-in.

## Why calls are refused (#268, 2026-11-22)

#226's di3scene profile left `kh1_vu0rn_func_001b3870` at 12.0 % of the game thread with `b3870gpu=1`, from the
~19 % of calls the GPU path refused. Neither log said why.

### The counters

`kh1_b3870_gpu_begin` and the host stand-in's `kh1_b3870_host_begin` (b3870mesh.c) now leave a reason for each call,
and the native builder (vu0r_native.c) adds the call's vertices, primitives and commands to it at its end:

| reason | meaning |
| --- | --- |
| `GPU` | taken (on the host: by the stand-in) |
| `float vertices`, `light vectors`, `lit normals` | form: prm 0x400, prm 0x40, a model with normals and no prm 0x20 |
| `another type` | form: a command of a type the GPU path does not take |
| `over 1024 vertices`, `over 1024 quads`, `over 16 commands` | the mesh's limits |
| `no quads` | nothing to draw, or the GPU vertices not built |
| `reserve full` | natobj's reserve full (the Vita only) |
| `not asked` | `b3870gpu=0` and no stand-in, or no PPP shader |

The calls and work are always counted (a few adds a call). The time per reason is opt-in: `b3870why=1` on the Vita
(the process clock), `KH1_HOST_B3870WHY=1` on the host (the thread's CPU clock). For calls refused over the limits,
the line also gives the largest mesh seen and whether it would fit at 2,048 / 32, 4,096 / 64 or 16,384 / 64.

- **The Vita:** a `kh1-vita: b3870why: ...` line on the watchdog, after the vu0r line.
- **The host:** `kh1-host: frame N: b3870why: ...` at the vu0r line's cadence (the first b3870 call past each 300th
  frame), with the stand-in on or `KH1_HOST_B3870WHY=1`, and the run's totals at exit (`b3870why (the run)`).
- **The vu0r line (#269):** both the Vita's and the host's vu0r line now end with the same reasons since that line,
  for example `; b3870why: GPU 646 calls 17030 vertices 11400 quads 646 commands 13791 us, another type 119 calls ...`
  (the time only with `b3870why=1` / `KH1_HOST_B3870WHY=1`; no part when there were no calls). host/port/vu0r.c reads
  b3870mesh.c's counters with its own snapshot, so the separate line above is unchanged. That line could now go, but
  it is printed from host/vita/main.c and b3870mesh.c. The host's vu0r line buffer is 1,024 bytes (host/null/main.c),
  so on a busy window this part can be cut short there; the Vita's is 2,048.

### Measured on di3scene: one form, not the limits

**Vita3K** (0.0.68, the route's settings plus `b3870why=1`), 2 s windows during the event:

| | calls | vertices | primitives | commands | time |
| --- | --- | --- | --- | --- | --- |
| `GPU` | ~1,300 | ~72,000 | ~51,000 | ~1,300 | 18-27 ms |
| `another type` | **300** | **144,300** | **144,000** | 600 | **58-73 ms (67-83 %)** |

In windows with only the refused model in view, it is 100 % of the builder's time. `reserve full` happened in two
windows at the room's start (14 and 10 calls). **No call was refused for the limits** and none for any other reason.

**The host** (ARM build under qemu, `KH1_HOST_VITALIKE=1`, to frame 7,500): over the whole run 20,864 calls were taken
and 11,490 refused, all as `another type`. In CPU time, the refused calls were 63 % of the builder (the taken calls'
time there includes the projection the host still does for its digests, so on the Vita the refused share is higher).

**What the refused calls are.** Every one is the same shape: a 481-vertex model with two commands, one of them type 2
(textured triangles, unlit) with 480 triangles. That is a closed fan: a centre and 480 points round it. The G1
counters show that all 144,000 of a window's primitives are dropped by the guard band. In some windows all the
vertices are behind the eye; in others none are. So this model costs most of the builder's time and draws nothing in
this scene.

### The change: type 2 on the GPU path (`b3870tri`, on by default on the Vita since #292)

Type 2 is type 6's triangle version. The colour is the same (bytes x the scale + the offset, clamped), and so are ST
x 1/w, the cull (the winding of the first three vertices), the guard band and z. Only two things differ: a 32-byte
record (three colours, indices at +12, ST words at +20) and a triangle-list GIF tag (`0x902DC000`, PRIM 0x5B, NREG 9)
with no ADC. So `kh1_b3870_mesh` keeps each triangle as a quad whose fourth corner repeats its third: the same index,
colour and ST.

- **On the GPU:** the strip's two triangles are 0 1 2 and 1 2 2. The second has no area and draws nothing.
- **In the shader:** the guard-band and z tests take the min and max over four corners, and a repeated corner does
  not change them. The cull uses corners 0-2, as before.
- **The vertex layout, the shader, the payload rows and natvb's upload are unchanged.** The command's type sits in
  `KH1B3870Cmd`'s `pad`, since the header is outside this change. The payload's stub carries type 2's GIF tag, so the
  PRIM the GS has afterwards is the one the CPU path leaves.
- **The builder:** with a mesh, it steps over type 2's records at 32 bytes, not 40.
- **The reference:** `kh1_b3870_ref` writes type 2's batches as the builder does: the triangle tag, three vertices
  each, no ADC.

`b3870tri=0` on the Vita (`KH1_HOST_B3870TRI=0` on the host) refuses type 2 as before. #269 made that the default,
because in Vita3K the Dive's visible type-2 effects were not drawn with `b3870tri=1` (see "The captures" below).
**Since #292, `b3870tri=1` is the Vita's default again**: the console draws these effects (0.8.268), and Vita3K draws
none of the GPU path's draws (see "The default: `b3870tri=1` on the Vita" at the end). The host keeps it off unless
`KH1_HOST_B3870TRI=1`.

**Checked against the builder.** `vu0r_native_test`'s G2 and G3a generator gives type 2 and type 6 commands, half
each (#268 ran an uncommitted copy; #269 committed it). The test sets `kh1_b3870_tri` itself, so
`KH1_HOST_B3870TRI=0` does not turn the type-2 cases off. It fails when G2 makes no type-2 command or G3a compares no
type-2 triangle. #269, in the Linux container:

- G2: 0 of 4,000 differ (x86: 4,986 type-2 commands, 32,502 triangles), reference against the native builder, qword
  for qword.
- G3a: the float form against the exact reference, 0 out of bounds (x86: 16,118 drawn primitives compared, 8,128 of
  them type-2 triangles; ARM under qemu: 17,185, 8,568).

### The key: no mesh built per call

With type 2 taken, the host profile showed a new cost: `gm_hash` at 3.5 % and `kh1_b3870_mesh` at 1.3 %. Every call
built its mesh (480 records copied) and hashed it byte by byte, only to find it in the cache. `gm_key` now does the
form and limit checks from the command headers alone, with the same verdicts. It hashes the model's own words: the
vertex list's halfwords and the command list from start to end as 32-bit words. The mesh is built only when that key
is not the cached one.

### Result on the host (di3scene, frames 3,300-7,200, `pcprof_ra.py`)

| game thread | before (`b3870tri` absent) | type 2 taken | type 2 taken + `gm_key` |
| --- | --- | --- | --- |
| calls taken / refused (whole run) | 20,864 / 11,490 | 32,354 / 0 | 32,354 / 0 |
| `kh1_vu0rn_func_001b3870` | **12.66 %** (second after `ik_form`) | 0.47 % | **0.41 %** |
| `gm_hash` / `gm_key` | 0.29 % | 3.46 % | 1.10 % |
| `kh1_b3870_mesh` | 0.34 % | 1.31 % | (not called on a hit) |
| the rest of b3870's helpers | 0.05 % | ~0.3 % | ~0.3 % |
| **b3870 in all** | **~13.3 %** | ~5.5 % | **~1.8 %** |

The three runs were not taken under the same VM load, so compare shares, not sample counts.

**The submission is unchanged** (#238's set, with `VITALIKE`): `KH1_HOST_B3870TRI=0`, `=1` and the final build all
give hash `ac386884`, `all=0b02bacb memreg=ced922fa`, 30 digests, no frame differing. This is expected: the host
stand-in still projects and batches every call for its digests. The picture check is Vita3K's (below).

### Vita3K (0.0.69, `b3870tri=1` against `b3870tri=0`, the same build)

Work counters per 2 s window during the event, with `b3870why=1`:

| | `b3870tri=0` | `b3870tri=1` (the default until #269) |
| --- | --- | --- |
| calls on the CPU path | 300 a window (`another type`) | **0** |
| calls on the GPU path | ~1,300 | ~1,600 (all) |
| commands handed to the GPU as payloads | ~1,300 | ~1,900 |
| `PPP vertex shader unavailable` | no | no |

The windows' timings also fell (for example 69-190 ms against 16-29 ms of builder time a window), but Vita3K's ms are
not a measure.

**The pictures.** Each run had `hold=3600,4500,5400,6600`, and the Vita3K window was grabbed once a second; each 8 s
hold shows as a run of equal grabs. At 4,500, 5,400 and 6,600 the grabs of the two runs are **byte-identical PNGs**.
The refused model is in view at all three: it is the only b3870 call at 5,400, and mixed with GPU calls at the other
two. The hold at 3,600 was not caught: another worker's Vita3K window was grabbed at that time.

Two notes on the capture:

- `v3k_run.sh`'s `CAPTURE=1` waits for a `hold.req` that this game does not write.
- The game's `kh1-vita: hold at frame` line did not reach kh1.log in these runs, although the holds happened (each
  run was ~32 s longer). This is worth a look on its own.

In this scene the model draws nothing (every triangle fails the guard band), so these pictures show that taking it
changes nothing here. They cannot show that type 2 draws right where it is visible. That rests on the builder test
above: the reference matches the builder qword for qword on random type-2 commands, and the float form matches the
reference.

### Left open

- `gm_key` still hashes ~23 KiB a call for the 480-triangle model (1.1 % of the host's game thread). A cheaper
  check of an unchanged model would take the rest. For example: the model's words hashed once a picture, or the
  vertex list's address and a generation from the loader.
- On the Vita, natobj's reserve now also holds this model's mesh: 480 quads x 256 bytes ~ 120 KiB. `reserve full`
  stayed at the room's start: 14 and 10 calls with `b3870tri=1`, 14 and 15 with `b3870tri=0`.

## Type 2 where it is visible: the Dive's pedestal effects (#269, 2026-11-22)

#268's pictures could not show type 2 drawn by the GPU path, because di3scene's type-2 model draws nothing. #269
looked for a visible one in the batch logs' G1 counters. Before #268 (batch 46, `b3870tri` absent), type-2 calls went
to the CPU path, so G1 counted their primitives:

| route (batch 46, Vita3K) | frames | type-2 commands a window | G1 primitives | out of the guard band |
| --- | --- | --- | --- | --- |
| `di` (Dive to the Heart) | 5,278-5,880 | 46-121 | 7,716-13,128 | 67-2,493 |
| `di` | 12,383-12,503 | 10-24 | 2,400-5,760 | 0-240 |
| `dj` | the fight | 30-138 | 2,088-13,320 | 0-1,342 (type 4 refused there too) |
| `gummi` | the last window | 100 | 2,800 | 0 |
| `di3skip`, `di3scene` | the event | 250-305 | 0-4,800 | (#268's 481-vertex fan) |

The `di` route at frames 5,400-5,760 is the clearest: the Dive's first room, the three pedestals, where the sword /
shield / staff is shown. Its effects are b3870 models with type-2 commands, and most of their primitives pass the guard
band. Some of these models have only a type-2 command (for example 49 calls, 49 commands in one window).

### The captures: `b3870tri=1` drops the type-2 effects

Two Vita3K runs of the same build (0.0.68, `KH-Vita-0.0.68.vpk` from this branch): the `di` route's pad,
`frames=6000 hold=5400,5520,5640,5760 b3870why=1`, and `b3870tri=1` or `b3870tri=0`. The Vita3K window of each run
(found by its own `-c` config path, not the first Vita3K window) was grabbed once a second. Each 8 s hold shows as a
run of 6-7 equal grabs, and one grab from each run is compared. The counters on the vu0r line confirm the paths: with
`b3870tri=1` every b3870 call in these windows is `GPU` (apart from a few `reserve full`); with `b3870tri=0`, 14-119
calls a window are `another type`.

| hold | `shots_cmp.py` (tol 8, edge 4) | what differs |
| --- | --- | --- |
| 5,400 | within (0 px) | (no effect on screen yet) |
| 5,520 | 6.2 % of pixels | `b3870tri=0`: the blue orb over the pedestal; `b3870tri=1`: **no orb**, only the sparkles |
| 5,640 | 3.6 % | `b3870tri=0`: the white ribbons swirling round the pedestal; `b3870tri=1`: **no ribbons** |
| 5,760 | 5.0 % | `b3870tri=0`: the blue glow round the sword; `b3870tri=1`: **no glow** |

A second `b3870tri=1` run (`di-tri1b`) gave byte-identical grabs to the first at all four holds, so these runs are
repeatable and the differences come from the setting. So **the GPU path does not draw these type-2 models** (or draws
them where they are not seen). The sparkles also sit in other places between the two settings. They are b8198's
sprites, not b3870's; why the setting moves them is not known (it may be the effects' own state). The pictures are in `runtime/autopilot/runs/auto-269-1/cmp/` (`a/` `b3870tri=1`, `b/` `b3870tri=0`), and the
runs are in `di-tri1/` and `di-tri0/`.

This is not caught by the builder tests: G2 shows the mesh's reference writes what the native builder writes, and G3a
shows the shader's float form (`kh1_b3870_gpu_ref`) draws the reference's set. What these effects go through and the
tests do not is the hand-over and the GPU draw: `kh1_b3870_gpu_cmd`'s payload with the triangle-list tag
(`0x902DC000`, PRIM 0x5B), natobj's reserve, and the GS worker's `KH1_NAT_PPP_PROG` draw (host/null/pipes.c,
natdraw.c). The cause is not found. Places to look first: how the GS worker uses the payload tag's PRIM (a triangle
list where a strip was expected), the alpha state (these are additive effects; the 0.0.178 note in
`kh1_b3870_gpu_cmd`), and whether the type-2 records' vertices reach natobj's reserve.

**Until it is fixed, `b3870tri=0` is the safe setting.** `b3870tri=1` is the default since #268, and on this route it
loses visible effects. (#284 and the 0.8.268 console check later showed the loss is Vita3K's: see the end.)

## Type 2's GPU draw, looked at (#270, 2026-11-22; not solved)

#270 looked for why `b3870tri=1` loses the Dive's pedestal effects. The cause is **not found**. What it ruled out, and
the switch it left for the next look:

### `b3870dbg=` (Vita config, a diagnostic, 0 the default)

Bits act on type 2's payloads only (`kh1_b3870_gpu_cmd`), except 32's counts:

| bit | what it does |
| --- | --- |
| 1 | the payload's GIF tag is type 6's (`0xC02E4000`, PRIM 0x5C) instead of the triangle tag |
| 2 | no cull (row 9.z 0) and no guard band or z drop (rows 8.w, 9.x, 9.y = 1e30) |
| 4 | z x 16 (rows 4-7's z row x 16) |
| 8 | z forced far past the near end (row 6 = row 7 x 1e9: clamped to 1) |
| 16 | colour white (scale 2, offset 255) |
| 32 | logs, on the `b3870why` line: the vertex shader's tests emulated on the CPU on the GPU vertices and indices as written in natvb's memory, per type (commands, triangles, dropped, w <= 0, drawn, their screen x / y, z and S / T ranges); vitagl.c's PPP draws (seen, from natvb, from the ring, vertices); and the GL state of the last type-2 and type-6 PPP draw (TEX0, texture slot, palette, pipeline key, target, scissor, kz, row 13) |
| 64 | no TME in the tag (crashes Vita3K: the untextured fragment shader reads a varying the PPP vertex shader does not write) |

### What the runs showed (Vita3K, the `di` route, holds 5,400-5,760)

- **The draws happen.** With 32, every type-2 command's payload reaches vitagl.c as a natvb draw (no ring copies),
  in the same pipeline state as type 6's: `tri add/1/1 mask f z gt | p8 mod stq pre 1,0 floor`, the main target
  (678 x 384, full scissor), a texture slot and palette bound, `kz` 2^-24 and the same row 13 as type 6.
- **The geometry is on screen.** The shader's tests on the CPU pass for most type-2 triangles (for example 12,294 of
  12,432 in a window), with screen x 1,684-2,321 and y 1,810-2,194 (the GS's units, around 2,048), w > 0, z 15,000-
  75,000 (type 6's: 12,800-940,000).
- **Nothing changes the picture.** Bits 1 (the strip's PRIM), 26 (no cull or guard band, z nearest, white), and 4
  (z x 16): the holds' grabs are byte-identical to plain `b3870tri=1`, or (bit 4) still without the orb.
- **One difference found:** type 2's S and T run 1..2.4 (the effects' scroll), type 6's 0..3. Not yet followed up.
- The b8198 sparkles move between runs of different settings (for example bit 4's run against bit 1's): the game's
  effect state depends on timing, not only on b3870's output.

### Next

- Follow the S / T range: how the GS path's draw of these batches (tri0) samples S, T in 1..2 against the native draw
  (the fragment's `floor` / region repeat, the sampler's CLAMP), for example by logging the GS path's draw state and
  texcoords for the same TEX0 (`05a1313880`, `05e1313b00`).
- A frame capture of a type-2 PPP draw in Vita3K (or a RenderDoc-like dump) would show whether its fragments run
  and what the texture returns.

`b3870tri` stays off by default.

## Type 2's GPU draw, looked at again (#272, 2026-11-23; not solved)

#272 followed #270's lead (type 2's S / T in 1..2) and compared the GS path's draw of the pedestal TEX0s with the
native draw. **The texture side is ruled out, and type 2 is not the cause.** With `b3870gpu=1` this room loses type-6
effects too, so `b3870tri=0` was never a correct reference. Runs: `runtime/autopilot/runs/auto-272-1/`. The holds
(`h/<run>/h1..h4`, frames 5,400 / 5,520 / 5,640 / 5,760) come from `holds.py`, and the comparisons use
`shots_cmp.py --tol 8 --edge 4`.

### `b3870dbg=32` now also logs (Vita; the b3870why line)

- **For each PPP draw's T6 / T2 state:**
  - the sampler: the GL wrap and filter, and the draw state's WMS / WMT, address mode, region shader, tile, MIN / MAX
    and size;
  - the bound palette: its pointer, the RGB sum, the largest alpha and the entries that are not 0;
  - the draw's cull, `xi32`, `xv` and `xi`.
- **`GS [...]`:** the last GS path draw (not native) since the previous line that is textured, uses STQ and has a TEX0 of
  the pedestal family (`TEX0 hi 5 or 6`, `lo & 0xfff000 == 0x313000`). It gives the pipeline, the S/Q, T/Q, Q, x, y and
  z ranges of its vertices, the first vertex's colour, the target, the scissor, and the same sampler and palette fields.
- **`hash at draw`:** `kh1_b3870_gpu_cmd` hashes each command's indices and the vertices they name into row 12.w
  (`kh1_b3870_dbg_hash`). vitagl.c hashes the draw's own `xv` / `xi` again at the draw. The line counts, per type, the
  draws whose hash matches and those whose hash differs.
- **Bit 128** (new; type 2 only): the strip's second triangle is the first one reversed (`2 1 0`), not the
  zero-area `1 2 2`. This tests GPU culling and the degenerate triangle.

### What the runs showed (Vita3K, the `di` route)

- **Sampler, texcoords and palette are the same on both paths.** For TEX0 `05a1313880` and `05e1313b00`:
  - the GS path's draw (`b3870tri=0`, runs s0 / p0) has S/Q and T/Q 1..2 (`e1313b00`: 1.2..2.4, 1.4..2.8);
  - the sampler is `wrap rep/rep lin`, WMS / WMT 0 (REPEAT), with no region shader and no tile;
  - the pipeline is `tri add/1/1 mask f z gt | p8 mod stq pre 1,0 floor`;
  - the cache slot and the palette are the same, down to its pointer and contents (`a1313880`: rgbsum 85,680, amax
    128, 255 entries not 0; `e1313b00`: 97,920 / 128 / 256).

  The native type-2 draw (`b3870tri=1`, p1) shows all of the same. So REPEAT makes S, T in 1..2 the same as 0..1 on
  both paths, and the `floor` in the key is the blend's pre-scale rounding (`pre_floor`), not a texture step.
- **The data the GPU draws is the data built.** Every type-2 and type-6 PPP draw hashes the same at the draw as at
  the payload (q1: 0 differ in every window). Every type-2 draw has `cull 0` and `xi32 0`.
- **Not culling and not the degenerate triangle.** Bit 128 (run q128) gives the same holds as plain `b3870tri=1` (q1):
  the same `shots_cmp` numbers against s0.
- **Depth is in the same range.** The GS path's z for these draws is Q (Zint = 2^24 / w): 0.00077-0.0022 in GPU depth.
  The native draw's z x kz is 15,000-75,000 x 2^-24, which is 0.0009-0.0045.
- **The GS path draws these effects into the main target too** (rt 3, fbp 0, 678 x 384, full scissor; run t00).
- **The finding: `b3870gpu=1` loses effects with type 2 refused too.** `b3870gpu=0` (g0, t00) shows:
  - the orb with a bright flare and halo at 5,520;
  - a burst of light pillars round the pedestal at 5,640.

  `b3870gpu=1 b3870tri=0` (s0, p0) shows the orb without the flare at 5,520, and only the ribbons at 5,640:

  | holds against `b3870gpu=0` (g0) | 5,400 | 5,520 | 5,640 | 5,760 |
  | --- | --- | --- | --- | --- |
  | `b3870gpu=1 b3870tri=0` (s0) | within (0 px) | 16.1 % | 31.9 % | 8.4 % |

  - **`b3870gpu=0` repeats to the byte** across two builds (g0 against t00: 4 of 4 the same).
  - **`b3870gpu=1` does not repeat:** s0 against p0 (the same settings, two builds) differ by 6.6 / 4.2 / 4.8 %.
  - With `b3870gpu=1` the effects depend on timing. #270's "sparkles move between runs" is this.
  - (#284, below: `b3870gpu=0` does not repeat at this pedestal either, and the missing effects are the GPU path's
    draws, which Vita3K does not show anywhere.)

### So

The pedestal effects are lost by the b3870 GPU path in general, in this room: type 6 (the flare, the pillars) as well
as type 2 (the orb, the ribbons, the sword's glow). The draw's GL state, texture, sampler, palette, vertex data and
depth range match the GS path's. #272's done-when (`b3870tri=1` against `b3870tri=0`) compares two pictures that are
both wrong. The reference has to be `b3870gpu=0`.

`b3870tri` stays off by default.

### Next

- **Repeat #269's picture check against `b3870gpu=0`,** at the waterfall too. That shows whether `b3870gpu=1` (on by
  default since 0.0.181) loses effects beyond this room. If it does, the default needs a look, not just `b3870tri`.
- **Look at what is timing-dependent with `b3870gpu=1`:**
  - the game-side state of the effects (`b3870gpu=1` skips the projection; does anything read the builder's output
    or its flags, such as the scratchpad or the G1 counters, to decide what is drawn next?);
  - the payload's place in the GS stream against the frame's other channel-2 and PATH3 traffic (`kh1_ppp_barrier` /
    `kh1_walk_sync`).

  One way: compare the b3870 calls a picture (models, commands, prm) between `b3870gpu=0` and `=1` at the same frame.
  If the calls differ, the game's state diverged, and the draw is not at fault.


## `b3870gpu=1` against `b3870gpu=0`: how wide, and why (#284, 2026-11-23)

#284 repeated the fixed-frame picture check at three places, two runs of each setting, and compared the b3870 calls
per picture between the two paths. **Finding: in Vita3K, no b3870 GPU-path draw is visible anywhere.** Every effect
the GPU path takes is missing from Vita3K's picture, at the pedestal, in the Deep Jungle fight and at the Destiny
Islands waterfall. The game's effect state does not diverge. The run-to-run spread is there with `b3870gpu=0` too. So
Vita3K pictures cannot judge `b3870gpu=1`, and whether the console loses anything needs a console run.

Runs: `runtime/autopilot/runs/auto-284-1/`. `run.sh` grabs the run's own Vita3K window once a second, and `holds.py`
writes the holds to `h/<run>/h1..h4`. Stage A used `autopilot-5d391d1d.vpk`, and stages B to E used this branch's
build (`vpk/b1.vpk`, the same code with the new `b3870dbg` bits). All runs use `b3870tri=0`. The comparisons are
`shots_cmp.py --tol 8 --edge 4`, as the share of pixels that differ.

### How wide (step 1)

| place (route, holds) | `gpu=0` against `gpu=0` (the spread) | `gpu=1` against `gpu=1` (the spread) | `gpu=0` against `gpu=1` |
| --- | --- | --- | --- |
| Dive pedestal (`di`, 5,400 / 5,520 / 5,640 / 5,760) | 0 / 12.5 / 3.6 / 5.4 % | 0 / 6.6 / 4.2 / 4.8 % | 0 / **15.1-16.1 / 31.9 / 8.1-8.5** % (3 pairs) |
| Deep Jungle fight (`dj`, 3,480 / 3,600 / 3,720 / 3,840) | the same bytes | the same bytes | **2.7 / 51.7 / 9.2 / 49.4** % (3 pairs, the same) |
| Destiny Islands, `di3scene` (3,480 / 3,600 / 4,500 / 6,480) | 0 / 15.6 / 0 / 0 % | 0 / 25.3 / 0 / 0 % | 0.06 / 52-65 / 0 / 0 % |

- **Pedestal:** with `gpu=1` the orb's flare and halo (5,520), the burst of light pillars (5,640) and the sword's
  glow are missing. The pedestal is not repeatable with `gpu=0` either: two `gpu=0` runs differ by 12.5 % at 5,520,
  because the b8198 sparkles move. #272's "`gpu=0` repeats to the byte" was two runs that happened to match (a-di-g0
  is still byte-identical to #272's g0). Each setting falls into a few repeating variants: a-di-g1b matches #272's s0
  to the pixel count.
- **Deep Jungle fight:** fully repeatable in both settings. With `gpu=1` the purple glow spheres and halos round the
  boss and the party are gone, and the dark sphere shows without its glow (about half the picture at 3,600 and 3,840).
- **Destiny Islands:** `di3scene` is a cutscene, so the waterfall is only in the background of hold 1. Its 1,156 pixels
  that differ are the waterfall, dimmer with `gpu=1`. Hold 2 is a camera cut, and it changes between runs of either
  setting. Holds 3 and 4 have no b3870 model in view. The scene runs ~1,300 GPU-path calls a window, mostly out of
  view.

### What diverges (step 2): not the game's state

New opt-in `b3870dbg` bits (b3870mesh.c; 0 the default, nothing changes without them):

| bit | what it does |
| --- | --- |
| 256 | `b3870pic` line a picture: frame, calls, calls on the GPU, `reserve full` refusals, and two order-sensitive hashes: `h` over each call's model, its 80 prm bytes and both matrices, `hm` over the models and prm flags only |
| 512 | every call refused after it is traced: the CPU path under `b3870gpu=1`, the reference for 256 |
| 1024 | a GPU-path call also writes the scratchpad's vertex table as the CPU projection would |
| 2048 | a `b3870call` line a call in frames W .. W+3, W = (b3870dbg >> 16) x 8: model, prm and model flags, vertices, commands, command types, quads, first TEX0, z matrix, colour scale and offset |
| 4096 | a GPU-path command kicks its header again on channel 2 once per batch the CPU path would send |
| 8192 | bits 2, 4, 8 and 16 act on type 6's payloads too, not only type 2's |
| 16384 | calls with a z matrix (prm +68) refused |
| 32768 | (without 2048) the model whose (address >> 4) & 0x7fff is b3870dbg >> 16 refused |

The runs, pedestal route:

- b-di-ref: `b3870gpu=1 b3870dbg=512+256+2048`. Its pictures fall within `gpu=0`'s spread: 0 / 12.0-12.5 / 3.5-3.9 /
  5.0-5.5 % against the two `gpu=0` runs.
- b-di-g1 and b-di-g1b: `b3870gpu=1 b3870dbg=256` (+2048).

Results:

- **The calls are the same.** In 893 of 894 pictures (frames 4,149-5,997), the number of calls and the models and
  flags in order (`hm`) are the same in all three runs. The one difference, frame 5,069, is at a line boundary. At
  5,521 / 5,523 every call's model, flags, vertices, commands, types, quads, TEX0, z matrix, colour scale and offset
  are the same.
- **`h` differs, but not because of the path.** The full hash differs in ~680 pictures between any two of the three
  runs, including the two `gpu=1` runs. Some prm words are addresses (packet and scratchpad buffers), and they
  change from run to run. The effects' own state (models, colour scale and fade, matrices' effect on what is drawn)
  matches, so nothing reads the skipped builder output to decide what is drawn.
- **The timing dependence is not `b3870gpu`'s.** It is the b8198 sparkles at the pedestal, with either setting.

### Why: the GPU path's draws are invisible in Vita3K

The payloads' rows were changed for type 6 too (bit 8192) at the same holds:

| run | rows changed | picture against plain `gpu=1` |
| --- | --- | --- |
| b-di-w16 | colour white (scale 2, offset 255) | within the `gpu=1` spread (6.2 / 4.0 / 5.0 %); no white anywhere |
| b-di-w2 | no cull, no guard band or z drop | **byte-identical** to a-di-g1b, all 4 holds |
| b-di-z8 | z forced past the near end | byte-identical to a-di-g1 at 5,520 |
| b-di-z16 | z x 16 | byte-identical to a-di-g1, all 4 holds |
| e-dj-w16 | white, Deep Jungle 3,600 | **byte-identical** to a-dj-g1 |
| e-wf-w16 | white, `di3scene` 3,480 (the waterfall) | **byte-identical** to a-wf-g1 |
| d-di-all | white, no cull, no guard band, z forced near (8192 + 2 + 8 + 16) | **byte-identical** to a-di-g1, all 4 holds |
| c-di-m2 | calls with a z matrix refused (16384: back on the CPU path) | the orb's flare back at 5,520; against `gpu=0`: 0 / 12.2 / 12.2 / 4.6 % |

Payloads in view, drawn white, with every drop off, change no pixel. #270 and #272 got the same result for type 2,
and #272's counters show the draws do reach vitaGL:

- each type-2 / type-6 command's natvb draw is in vitagl.c;
- the vertices and indices hash the same at the draw as when built;
- the CPU emulation of the shader's tests on those vertices draws most of them on screen.

So **in Vita3K the `KH1_VERT_PPP` draws output no pixels.** Every `b3870gpu=1` "loss" seen in Vita3K so far is this:

- #269's type 2 (orb, ribbons, glow);
- #272's type 6 (flare, pillars);
- the Deep Jungle glows;
- the dimmer waterfall.

**It is Vita3K-only, as far as the evidence goes.** On the Vita (0.0.178-0.0.181, above):

- the GPU path drew the waterfall;
- it drew the save point dark (fixed by the barrier);
- with the wrong depth, it drew effects over nearer scenery, and `b3870gpuz=2` made the effects vanish.

None of that can happen if the draws output nothing. Whether the console draws the pedestal and the Deep Jungle
glows the same as `b3870gpu=0` has not been checked: no console picture of these places exists with `b3870gpu=1`.

Why Vita3K drops them is not found. The PPP vertex shader is the only one that:

- has four float3 corner inputs (POSITION, TEXCOORD4-6) at a 64-byte stride;
- picks its corner from a one-byte U8N input (`cn`);
- writes TEXCOORD0 as a float4 (S, T, 1, w), where the textured fragment shaders read a float3;
- moves a dropped vertex to (4, 4, 4, 1).

#270's bit 64 already showed that Vita3K is strict about varyings between this vertex shader and the fragment shaders
(it aborts). A Vita3K-side look (its shader log or a RenderDoc-style capture of one PPP draw) would say which.

### Next

- **The console check (the owner):** the `di` route with `frames=6000 hold=5400,5520,5640,5760 b3870tri=0`, three
  runs: `b3870gpu=0`, `b3870gpu=1`, and `b3870gpu=1 b3870dbg=8464` (bits 8192 + 16 + 256: type 6 white). The same for
  `dj` (`goto=5,2,6`, the batch route's settings, `hold=3480,3600,3720,3840`). If `gpu=1` matches `gpu=0`, the
  default stands and only Vita3K is affected. If it loses the glows, the white run shows whether they are drawn
  (white quads) or not drawn.
- **For Vita3K testing:** `b3870gpu=0` is the reference for any picture check that has b3870 effects in view. Pictures
  with `b3870gpu=1` lack every GPU-path effect there.
- **Vita3K's side:** find which part of the PPP vertex shader or its vertex format Vita3K mishandles (above). A fix
  there is in shadergen.c / vertex.c, not in b3870mesh.c.

`b3870gpu` keeps its default (on on the Vita); the owner decides after the console check.

## Why Vita3K draws no `KH1_VERT_PPP` draw: three shader suspects ruled out (#286, 2026-11-23; not solved)

The console check on 0.8.268 (`runtime/hw-0.8.268-b3870/RESULTS.md`) settled the first question: on the Vita the
GPU path's effects are drawn (the Deep Jungle orbs, slash arcs, flare and sphere with `b3870gpu=1` and with
`b3870tri=1`, and white quads with `b3870dbg=8464` where `b3870gpu=0` draws them). Vita3K is the only one that loses
them. #286 looked for the cause on the shader's side. **Not found.** Three shader changes, each a full build, left
Vita3K's picture as it was. shadergen.c is back to its #284 form: no change of ours made the draws show, so none
is kept.

Runs: `runtime/autopilot/runs/auto-286-1/` (`stage1.sh`, `stage2.sh`, `stage3.sh`, `stage4.sh`; VPKs in `vpk/`).
`holds2.py` takes the **last** four holds of a run. On a loaded Mac, `holds.py` also counts pauses before the holds.
The comparisons are `shots_cmp.py --tol 8 --edge 4`, `di` route, holds 5,400 / 5,520 / 5,640 / 5,760, `b3870tri=0`.

### What Vita3K's dumps show

Vita3K writes each GXP shader and its disassembly to `~/Library/Application Support/Vita3K/Vita3K/shaderlog/
KHDC00001/eboot.bin/` (`.gxp`, `.dsm`). The PPP vertex shader is the one whose `.gxp` names `q0` .. `q3` and `cn`.
In its dump (`vk15-e4f0daf6....dsm`, 264 instructions):

- **Predicates.** It is the only game shader with predicated writes. Its `?:` tests and `||` chains become
  `VDP.gtzero` / `VADD.ltzero` / `CMP` tests, then a `SOP2M`, `!p0 OR`, `CMP.ne.u8` idiom that turns a predicate
  into a byte and back. That idiom appears in one other shader only, vitaGL's own. The quad's drop ends in
  `p0 VMOV o0.xy` / `p0 VMOV o2.xy`, the only predicated write to a position output in the game's shaders. Every
  other shader selects with `VMOVC`, which 438 of the dumps use.
- **TEXCOORD0's z.** The literal 1.0 in `otc` is written as `VMUL o6.x 0 sa42.x`, with an immediate vector source.
  Other shaders use the same form (for example `VMUL o2.xy 0 c1.yy` for a position's z and w), so it is probably
  read correctly.

Vita3K's own log has nothing about these draws, even at log level 3 (warn) with its shader cache off
(`s3-di-g1-l3/vita3k.txt`): no translator warning and no pipeline error. Its 14-18 MoltenVK "primitive restart"
warnings appear with `b3870gpu=0` too.

### The three builds

| build (VPK) | change in the PPP vertex shader | dump | `gpu=1` against `gpu=0` (a-di-g0) | against #284's `gpu=1` |
| --- | --- | --- | --- | --- |
| s1 (0.0.68) | the tests as `1 - step()` (the same edges), no boolean `?:` or `\|\|` | the tests become `VMOVC`; one predicate left (the final drop select) | 0 / 15.5 / 32.0 / 8.3 % (s1-di-g1b) | 0 / 6.2 / 4.0 / 5.0 % |
| s2 (0.0.69) | the original tests; `otc.z` = e0 + e1 + e2 + e3 (exactly 1, not a literal) | `o6.x` from an add | 0 / 15.1 / 31.9 / 8.1 % (s2-di-g1) | **byte-identical** (4 of 4) |
| s4 (0.0.70) | s1, and the drop as `opos x (1 - drop) + (4, 4, 4, 1) x drop` | **no predicate, no SOP2M** | 0 / 16.1 / 31.9 / 8.4 % (s4-di-g1) | 0 / 6.3 / 3.9 / 4.4 % |

`b3870gpu=0` on this build against #284's: 0 / 11.6 / 4.0 / 4.7 % (s1-di-g0), within its spread (0 / 12.5 / 3.6 /
5.4 %). Every `gpu=1` build stays at #284's `gpu=1` picture: the orb's flare and the pillars are missing. With s4
the dump has no predicate at all and Vita3K still draws nothing. So the shader's tests, its selects and TEXCOORD0's
z are **ruled out**.

### What is left

The draw's other unique parts are on the vertex-input side, and the draw's state:

- four float3 corner inputs (POSITION, TEXCOORD4-6) at a 64-byte stride;
- a one-byte U8N `cn`, the corner;
- the draw's GXM state from vitagl.c: stream, index format, primitive.

`b3870dbg` 2 / 8 / 16 already showed that no test, z or colour change makes a pixel show. So either every vertex
reaches the rasteriser at one point, or the draw never reaches Vita3K's renderer.

### Next

- **A shader that ignores its inputs.** A diagnostic PPP variant could put each corner (from `cn` only, or from the
  vertex index) at a fixed large screen quad in a flat colour. If that shows, the corner inputs are what Vita3K
  fetches wrongly. If it does not, the draw itself is dropped (vitagl.c / GXM state). Choosing that variant at start
  needs a config bit read where the shader is compiled (vitagl.c `kh1_vita_gxm_ppp_ok`) or in shadergen.c from
  `kh1_b3870_dbg`. Either way it needs a config parse in host/vita/main.c, outside #286's files.
- **A frame capture.** A RenderDoc / Xcode Metal capture of Vita3K at the pedestal would show the PPP draw's vertex
  outputs directly.
- `b3870gpu` keeps its default. The console draws the effects (0.8.268), so Vita3K pictures still cannot judge
  them: use `b3870gpu=0` as the reference there. `b3870tri` became the Vita's default in #292 (below).

## Why Vita3K draws no `KH1_VERT_PPP` draw: found (#294, 2026-12-12)

**Vita3K's fault, not the port's.** The PPP vertex shader's four w tests, `g = P.w > 0.0 ? 1.0 : 0.0`, compile to
`VDP.gtzero` instructions. Each one computes a corner's `P.w` (row 3 . (q, 1)) and writes the test's predicate. The
shader's divide `P.xy / (P.w + 1 - g)` then reads the dot product from that same instruction's destination register.
In Vita3K the predicate is right (w > 0 passes), but the divide gets a non-finite or huge `s.xy` at every corner. It
behaves as if the destination register were never written: `P.w` read as 0 gives a divisor of `0 + 1 - 1 = 0`. The
guard-band tests then drop every quad. Written without a comparison, the same shader draws in Vita3K: the pedestal's
light pillars, orb flare and sword glow come back, and the pictures are close to `b3870gpu=0`'s run-to-run spread.
The console has always drawn these effects (0.8.268), so the port's real shader is not changed. The likely fault is
how Vita3K translates a USSE test instruction that also has a destination. Vita3K's source was not checked; the
evidence is below.

### The diagnostic: `b3870dbg` bits 2^22 to 2^30 (Vita, read once at start, 0 the default)

host/port/shadergen.c `kh1_shader_vert_ppp_dbg` makes the variant, and host/vita/vitagl.c `kh1_vita_gxm_init`
compiles it in place of the PPP vertex shader. A variant that does not compile leaves the real shader. The log line
is `kh1-vgl: b3870dbg: the PPP vertex shader is the diagnostic quad, ...`. These bits overlap the W / model field
that 2048 and 32768 read from `b3870dbg >> 16`, so do not combine them with those two. Add 32 to any of them for the
per-window PPP draw counts. The key is still parsed by `keys_debug.c` (`atoi`), so no key changed.

| bit (value) | the PPP vertex shader |
| --- | --- |
| 2^30 (1073741824) | a fixed square over the screen's middle (clip x, y -0.5 .. 0.5, z 0.99, w 1), the corner from `cn`; flat white, ST 0 .. 1 over the texture |
| 2^29 (536870912) | the same, the corner from the vertex index (`INDEX` semantic, mod 4; not run) |
| 2^28 (268435456) | the `cn` square coloured by the corner's tests: r its position input in range, g its P.w > 0, b the real drop is 0 |
| 2^27 (134217728) | the `cn` square coloured by uniform tests: r rows 0-3 sum of \|.\| in 1e-6 .. 1e7, g row 13.x in range, b row 9.w > 0 |
| 2^26 (67108864) | the real shader with clip z 0.99 and w 1 |
| 2^25 (33554432) | the `cn` square coloured by the drop's terms: r cull, g inner guard band (a28), b outer guard band (a29) |
| 2^24 (16777216) | the `cn` square: r the z band (a27), g any corner's s.z not finite (at least 1e30), b the same for s.x, s.y |
| 2^23 (8388608) | the `cn` square: r P.xy finite, g the w select exactly 1, b P.xy / P.w divided directly finite (**crashes Vita3K**, below) |
| 2^22 (4194304) | the real shader with `g0` .. `g3` as `saturate(P.w x 1e30)`: no comparison (only 0 < w <= 1e-30 differs) |

Every square variant still reads every input and the uniforms (a test no real value passes changes the alpha or the
green), so the vertex layout, the stream and the uniform rows stay the real shader's.

### What the runs showed

Vita3K, the `di` route with `frames=6000 hold=5400,5520,5640,5760 b3870tri=0 b3870gpu=1` plus the bit (+ 32). The
run's own Vita3K window was grabbed once a second. Runs are in `runtime/autopilot/runs/issue-294-1/`: `run.sh`, one
folder a run, grabs in `<run>/g/<s>-f<frame>.png`. `q1.vpk` is this branch's `make vpk`; `q2.vpk` to `q5.vpk` are
the later commits relinked against it.

| run | bits | what the square / picture showed | so |
| --- | --- | --- | --- |
| qcn | 2^30 | **the square shows** at every hold, textured; 122 PPP draws a window reach vitagl.c, all natvb | the draw reaches Vita3K's renderer; the vertex stream and `cn` are fetched right |
| qin | 2^28 | yellow: r 1, g 1, **b 0** | the corners' inputs are sane and w > 0, but the real shader **drops every quad** |
| qum | 2^27 | cyan: r 0, g 1, b 1 | row 13 and row 9.w are right; r 0 is the test's bound (rows 0-3 sum above 1e7), not a fault |
| qzw | 2^26 | no effect drawn | z and w are not the cause: the drop is |
| qd1 | 2^25 | mixed; the outer guard band (b) fires almost everywhere, the other two in parts | the guard-band terms fire |
| qd2 | 2^24 | blue: r 0, g 0, **b 1** at every corner | **s.xy is not finite**; s.z is, and the z band passes |
| qd3 | 2^23 | Vita3K aborts at the first PPP draw: MoltenVK `Shader library compile failed`, a cast from a bool4 to float | a second Vita3K translator fault (in its MSL), on this test shader only |
| qg9 | 2^22 | **the effects are drawn** | the w select's comparison is what Vita3K gets wrong |

`shots_cmp.py --tol 8 --edge 4` on the holds' middle grabs (`h/<run>/h1..h4`), g0 and g1 being plain `b3870gpu=0`
and `=1` on `q5.vpk`:

| pair | 5,400 | 5,520 | 5,640 | 5,760 |
| --- | --- | --- | --- | --- |
| g0 against g1 | 0 | 17.0 % | 31.9 % | 8.3 % |
| g0 against qg9 (`gpu=1`, bit 2^22) | 0 | 12.0 % | 5.0 % | 5.5 % |
| g1 against qg9 | 0 | 15.2 % | 31.8 % | 8.4 % |

g0 against g1 repeats #284's numbers (15-16 / 31.9 / 8.1-8.5 %). g0 against qg9 is close to `gpu=0`'s own spread
(0 / 12.5 / 3.6 / 5.4 %, #284). At 5,640 the pillars are in qg9 and missing in g1.

**Vita3K's dumps** (`shaderlog/KHDC00001/eboot.bin/`). The real shader's dump (`vk15-e4f0daf6...`, 264
instructions) has four `VDP.gtzero.f32 p0 sa18.x ...` (row 3, `sa0 + 48`). Each is followed by
`VADD i1.x <reg>.x sa16.y`, `VMAD i1.x i0.1 -g i1.x` and `VRCP`: the divisor `P.w + 1 - g`, read from a register
(`pa22`, `o0`, `pa2`, `pa8`) that only the test instruction writes. Every variant run here that computes the real
drop has the four `VDP.gtzero` (qin 275 instructions, qzw 259, qd1 200, qd2 199, qd3 166). Bit 2^22's dump
(`vk15-e406fde4...`, 243 instructions) has none, and it draws. #286's s4 build took the predicates out of the drop
but not out of the w tests, so the dot-with-test stayed. That is why it changed nothing.

### Left as it is, and next

- The real shader is unchanged and every new bit is opt-in, because the console draws these effects today.
  `b3870gpu=0` stays the Vita3K reference for pictures.
- To let Vita3K pictures judge `b3870gpu=1`, bit 2^22's `saturate` w select could become the PPP shader's own form.
  That needs a console pair first: bit 2^22 against plain `b3870gpu=1` at the pedestal and at the Deep Jungle
  fight. Then it needs a switch of its own, with an off value.
- Vita3K's two translator faults are worth a Vita3K issue with these shaders' `.gxp` files: a test instruction's
  destination dropped, and the bool4-to-float cast that crashes MoltenVK on bit 2^23's shader.
- The Xcode Metal capture the issue offered was not taken: it needs an interactive Xcode session.

## The default: `b3870tri=1` on the Vita (#292, 2026-11-24)

### Default

`b3870tri=1` is the Vita's default again: host/vita/main.c sets `kh1_b3870_tri = 1` before config.txt is read, as
it does for `b3870gpu`. `b3870tri=0` turns it off and refuses type 2 as before (the CPU path). The host is unchanged:
off unless `KH1_HOST_B3870TRI=1`. #269 turned the setting off because Vita3K lost the Dive's pedestal effects with it
on. #284 and #286 found that Vita3K draws none of the GPU path's `KH1_VERT_PPP` draws, type 6's included, so that
loss was never type 2's.

**The console check (0.8.268, 2026-11-23,** `runtime/hw-0.8.268-b3870/RESULTS.md`, grids `grid-dj-3600.png` and
`grid-dj-3840.png`): at the Deep Jungle fight's holds the console draws the orbs, slash arcs, flare and purple sphere
with `b3870gpu=1` and with `b3870gpu=1 b3870tri=1`. Whole-run counters and speed (frames 4,000-4,500):

| run | GPU-path calls | CPU b3870 triangles | game thread ms |
| --- | --- | --- | --- |
| dj, `b3870gpu=1` | 7,411 | 20,506 | 1,115 |
| dj, `b3870gpu=1 b3870tri=1` | 8,831 | 17,886 | 936 |
| di3scene, `b3870gpu=1` | 8,176 | 214,808 | 1,650 |
| di3scene, `b3870gpu=1 b3870tri=1` | 12,882 | 1,658 | 1,610 |

di3scene's game thread is 4-5 % under `b3870gpu=0` with `b3870tri=1` (0.8.261 showed -5 %). The dj times are within
the noise of a few windows.

### Vita3K's batch routes with the new default

Runs: `runtime/autopilot/runs/auto-292-1/`. The base VPK (`autopilot-295bc9de.vpk`, the same file as batch 67's) ran
every batch route with `b3870tri=1` added (`base-tri1/`), compared with batch 67's runs (`b3870tri=0`). All 10
routes exit 0. The built VPK (0.0.68, this change) gives the same di3scene window as the base with `b3870tri=1`
(`new-default/`: draws 73.454 against 73.461 a frame, b3870's totals within the run's timing). With `b3870tri=0`
(`new-tri0/`), it matches batch 67 exactly (draws 68.406, verts 34,763.911 a frame). b3870's whole-run totals from
the vu0r line:

| route | type-2 calls | CPU b3870 triangles (`=0` -> `=1`) | GPU-path calls (`=0` -> `=1`) |
| --- | --- | --- | --- |
| di | 442 | 55,442 -> 1,108 | 17,652 -> 17,757 |
| dj | 261 | 42,916 -> 23,624 | 9,763 -> 10,041 |
| di3skip | 3,705 | 215,253 -> 4,944 | 7,662 -> 11,322 |
| gummi | 4,028 | 118,454 -> 20,584 | 13,151 -> 17,165 |
| di3scene | 11,385 | 214,238 -> 4,049 | 20,698 -> 32,073 |
| tt, tt2, dc2skip, po7, dcscene | 0 | unchanged | unchanged (tt2 and dcscene move by a few calls with the run's timing) |

The renderer counters (`perf_report.py`, noise 0.02) move only where type-2 calls are:

| window (gate benchmark) | change with `b3870tri=1` |
| --- | --- |
| di3-day-end-cutscene (di3scene 3,300-7,200) | draws +7.4 %, verts +20.8 %, uniform uploads +6.3 %, attribute sets +3.2 %, pipeline sets +3.5 %, program binds +2.5 % (worse); vertex KiB within noise |
| gummi-warp-hole-flight (gummi 7,200-8,100) | draws +2.0 % (worse), vertex KiB -25.4 % (better) |
| dj-bamboo-thicket-fight (dj 3,300-3,900) | vertex KiB -7.8 % (better) |
| the other six | no change |

Whole runs: di3skip draws +4.5 %, verts +14.1 %, vertex KiB -19.8 %; di vertex KiB -3.5 %, with texture KiB
+15.3 % (0.25 KiB a frame; type 2 in di is effects, and the run's timing moves them).

**Why.** Each type-2 call the GPU path takes becomes a natobj draw of its own, and its triangles are sent as quads
(the fourth corner repeating the third), 4 vertices for 3. So draws, vertices, uniform uploads and state changes
rise. The CPU path built those triangles into the GS stream instead, and that stream's vertex KiB falls. These are
batch 47's numbers for the same change (di3scene draws +7.3 %, verts +20.7 %; gummi draws +2.5 %), before #269
turned it off. The gate's di3scene and gummi windows fail against batch 67 on these counters, so the baseline has to
be reset with this change. Vita3K pictures with b3870 effects in view lose type 2's effects too, since Vita3K draws no
GPU-path draw. That is not a defect on the console. Use `b3870gpu=0` as the picture reference in Vita3K.

### Next

- **The batch baseline:** reset it on the first batch with this default; the di3scene and gummi counter rises above
  are the expected trade, not a regression.
- **A console speed check (the owner):** the speed above comes from 0.8.268's short windows. A longer di3scene and
  gummi run with `b3870tri=0` against the default would size the gain.
- **Vita3K's side** (#294): until Vita3K draws `KH1_VERT_PPP` draws, its pictures cannot judge either b3870 setting.

## b3870gpu's meshes each in a room of their own (#344, 2026-11-25)

#312 made natobj's reserve an allocator (`natobjevict=1`), but kept b3870gpu's meshes as one set. b3870mesh.c makes
a mesh again whenever its key's hash moves and never said which room a draw used, so the set was retired as a whole
once it held a quarter of the reserve (every b3870 mesh still drawn then made again), and the retired rooms stayed
in the reserve, dead, until an eviction search wanted the room. In tt the reserve went from 1,544 to 5,572 KiB in
one window with no natobj build.

### The change: `b3870room=1` (the new default)

- **A room a mesh.** With `natobjevict=1` and `b3870room=1`, `gpu_begin` asks natobj.c for a room of its own
  (`kh1_natobj_fx_alloc`) and keeps the room's id in its cache slot (`KH1B3870GpuMesh.room`). The id is the room's
  index in natobj's `no_fr` table and that entry's generation, so a room natobj has given back reads as stale
  (`kh1_natobj_fx_live` 0) and b3870 makes the mesh again. The cache's other key fields are unchanged.
- **Each draw is noted.** `kh1_b3870_gpu_cmd` calls `kh1_natobj_fx_drawn` after the payload's hand-over: the room's
  `seq` (kept until the GPU is past it) and its turn (least recent draw first), as natobj's meshes are.
- **The replaced mesh gives its room back.** When a slot gets another key, or its hash moves, the old room is marked
  dead with its last draw's seq (`kh1_natobj_fx_free`) and listed. At b3870's next room the list is swept and each
  dead room the GPU has passed is given back (`no_fr_sweep`: the pages' epochs moved and `kh1_natvb_mirror_ready`,
  as an eviction does). A mesh whose build fails after its room was taken gives it back the same way.
- **Eviction.** When no gap fits, a live b3870 room is a candidate like any natobj mesh, by its last draw. It is
  given back only once the GPU is past that draw, and its id goes stale. Nothing is retired as a set; "b3870gpu sets
  retired" in the `[O4] natobjevict` line stays 0.
- **The watchdog line** (keys_natobj.c, every window while the reserve exists with `natobjevict=1`):
  `[O4] b3870room=N: reserve peak P KiB (now U of S); b3870gpu rooms made, replaced, given back, evicted in use,
  refused`. The peak is the most bytes the rooms held in the window, dead rooms included (`kh1_natobj_res_peak`),
  and is printed with either setting, so `b3870room=0` gives the comparison.
- **Switches:** `b3870room=0` (config.txt) is #312's set. `natobjevict=0` is the old stack whichever `b3870room` is.
  The host never takes the GPU path (no PPP shader), so host digests do not move.

### Checks (host)

The run folder `runtime/autopilot/runs/issue-344-1/` holds a harness (`harness.c`, a copy of #312's around
`natobj_test`, never committed). Its mode 2 keeps b3870's cache as `gpu_begin` does: 64 effects of 4-124 KiB in a
128-slot table, 8-23 in view a pass, each one's hash moving one pass in six, beside a natobj working set over
Destiny Islands' and Traverse Town's models that moves every 50 passes. The GPU is one pass behind. After each pass
it checks that the rooms are sorted and inside the reserve, that every live b3870 mesh's bytes are as written, and
that every room drawn in the pass is unchanged until the GPU passes it. 600 passes, 8 MiB reserve, same random
sequence for both settings:

| natobj parts | `b3870room=0`: peak KiB, b3870 builds | `b3870room=1`: peak KiB, b3870 builds | natobj builds (0 / 1) |
| --- | --- | --- | --- |
| 30 | 8,169, 7,388 | **4,966**, 1,548 | 30 / 30 |
| 60 | 8,162, 7,388 | **5,858**, 1,548 | 60 / 60 |
| 100 | 8,172, 7,388 | **6,310**, 1,548 | 67 / 67 |
| 222 (all) | 8,190, 7,388 | 8,183, 1,795 | 626 / 859 |

0 bad in every run. With the set, the reserve always reaches full: the retired sets' rooms are dead but stay until a
search wants the room. With a room a mesh, the replaced meshes' rooms are given back as soon as the GPU is past them
(1,484 of 1,548 rooms), and b3870 makes 79 % fewer meshes, since nothing is retired that is still drawn. When
natobj's own working set is larger than the reserve (222 parts), both fill it. b3870's live rooms then compete with
natobj's meshes by last draw instead of going first as a set, so natobj builds more (626 to 859) while b3870 builds
far less (7,388 to 1,795). With a 4 MiB reserve and all parts, `b3870room=1` evicts 6,282 live b3870 rooms and
refuses 21 (the set: 283 refused). #312's mode 1 stress (1 MiB, b3870 rooms through the set's call) passes as before,
0 bad.

### Vita3K: the tt route

This branch relinked against batch 77's build (`relink.py`, 16 files compiled again), then batch 77's tt route
(`goto=3,0,0`, `tt_vita.txt`, 7,000 frames) with `hold=1500,3000,4500,6000` and a window grab at each hold, once
with `b3870room=0` and twice with the default. Runs: `runtime/autopilot/runs/issue-344-1/v3k-room{0,1,1b}/`. All exit
0 (the stop line).

| | `b3870room=0` | `b3870room=1` | `b3870room=1` (again) |
| --- | --- | --- | --- |
| reserve peak, most of any window | **8,191 KiB** | **5,425 KiB** | **5,434 KiB** |
| window that first passes 8 MiB / its peak | the 5th (8,188 KiB) | never; 2,315 KiB at the 5th | never; 2,315 KiB |
| b3870gpu calls on the GPU / meshes made | 9,679 / 2,234 | 9,679 / 2,188 | 9,679 / 2,188 |
| b3870gpu sets retired / dead rooms given back by a search | 11 / 2,056 | 0 / 0 | 0 / 0 |
| b3870 rooms made / replaced / given back by the sweep / evicted in use / refused | - | 2,188 / 2,169 / 2,165 / 0 / 0 | 2,188 / 2,169 / 2,168 / 0 / 0 |
| natobj parts drawn natively / meshes built / reserve full | 90,245 / 154 / 0 | 91,063 / 154 / 0 | 90,568 / 154 / 0 |

With the set the reserve is full from the fifth window to the end; with a room a mesh it grows with the district's
natobj meshes and the effects in view, and holds about 2.7 MiB less at its most. b3870 makes 46 fewer meshes (the
set's retirements). Nothing natobj draws changes: the same 154 meshes, none evicted, no refusals.

**Pictures** (`shots_cmp.py --tol 8 --edge 4`): the four holds are byte-identical between `b3870room=0` and each
default run, and between the two default runs. Vita3K draws no `KH1_VERT_PPP` draw (#286, #294), so this shows that
no room given back early overwrote a mesh still drawn; it cannot show a b3870 effect. The console pair (`b3870room=1`
against `0`, the kb trap: a GPU path for a CPU model builder can drop effects while counters look like a trade) is
the owner's.

### Expected on the console

The same as Vita3K's counters: tt's `[O4] b3870room` line with a peak below `b3870room=0`'s, "replaced" about equal
to "given back", and the `natobjevict` line's "b3870gpu sets retired" 0. The pictures at fixed frames against
`b3870room=0` are the check that no b3870 effect is lost.

## The GPU path's time, split, and a cheaper key (#440, 2026-12-17)

#436 (docs/destiny-islands-profile.md, room 5) found the storm-night event's PPP draw at 316-900 ms a window on the
console, ~64 % of it b3870's GPU-path calls, but could not say which part of a call costs what. This section adds the
split, then makes the key cheaper.

### The split (`b3870why=1`, opt-in)

With `b3870why=1` the b3870why line now ends with the GPU path's parts on the game thread, timed by the process clock:

- **key**: `gm_walk` (the form and limit checks over the command headers) and the key itself, refused calls too;
- **made**: a mesh built (`kh1_b3870_mesh`, `kh1_b3870_gpu_verts`, its room in natobj's reserve);
- **rows**: the payload's shader rows (`gm_rows`);
- **barrier+sync**: `kh1_ppp_barrier()` (PPP's batch so far handed over) and `kh1_walk_sync()`;
- **hand-over**: `kh1_vu1_draw` and the reserve's marks.

The time not in those parts is the builder's own: the call's header (its GS state on channel 2, captured into PPP's
batch), the command walk and the why bookkeeping. Two counts are always on the line, whatever `b3870why` says: the
meshes made by why (`made N: empty slot, another model, new words, room gone`: the slot was empty, held another model,
held this model with other words, or its room was gone or the reserve laid out again) and the key's work (below).

**Room 5's storm event on Vita3K** (the #436 route: `tests/host/pads/di3_scene_vita.txt`'s card, `awake=1
goto=1,5,14`, the steered pad `runs/issue-436-1/di5_storm_hop_vita.txt`, `skipscenes=1 cdasync=0 snd=0 scenelog=1
b3870why=1 frames=10500`; the heavy stretch, frames 9,234-10,500, 10-12 windows). Vita3K's times are not the
console's; the shares and counts are what carry over. Runs `runtime/autopilot/runs/issue-440-1/f0`, `f3`, `f1`
(one VPK, one session):

| part (share of the timed b3870 calls) | `b3870key=0` (the serial hash, as before) | `b3870key=3` (the sample) | `b3870key=1` (fast, the default) |
| --- | --- | --- | --- |
| key | **17.5 %** (7.8 us a call) | 11.5 % (5.9 us) | **7.6 %** (3.5 us) |
| made (meshes built) | 43.8 % | 45.9 % | 41.5 % |
| rows | 3.5 % | 4.7 % | 3.8 % |
| barrier+sync | 10.3 % | 9.2 % | 14.2 % |
| hand-over | 5.5 % | 7.0 % | 8.1 % |
| the builder's own (the rest) | 19.4 % | 21.7 % | 24.8 % |
| calls / meshes made | 47,602 / 10,658 | 45,494 / 10,046 | 46,924 / 10,451 |

An earlier pair from the first build of this branch (`s0`, `s1`, another Vita3K session) gave the same order: key
15.6 % against 9.6 % with the sample, made 42-43 %.

What the split says:

1. **Making meshes is the largest part, ~42-46 %**, not the key. 22 % of the calls make a mesh, and they split
   about evenly: "another model" 5,133-5,318 (two live effects sharing one of `gm_tab`'s 128 direct-mapped slots and
   evicting each other) and "new words" 5,217-5,315 (the same model at the same address with other vertex or command
   words: the effect's geometry animated in place). The first half is #436's fix issue B (a set-associative cache);
   the second is real work the cache cannot save.
2. **The key was ~16-18 %**, and the default now takes ~8 %.
3. **The barrier and sync are ~10-14 %**, the hand-over ~6-8 %: together about as much as the key was. That is #436's
   fix issue C (the payload inside PPP's batch, no barrier a command).
4. The builder's own work outside the path is ~20-25 %.

### The cheap key (`b3870key=`, 1 the default)

The full hash (`gm_full`) reads every vertex halfword and every command-list word through guest memory, one serial
FNV-1a step each: ~890 reads and multiplies a call for room 5's ~90-vertex, ~62-quad models, every picture.

- **`b3870key=1` (the default): `gm_fast`.** The same bytes (the vertex list's 6 a vertex, the command list from its
  start to its end) read as 32-bit words through one host pointer each, in four FNV-1a lanes (word i into lane
  i % 4), folded at the end. Each lane's xor-then-multiply by an odd number is one-to-one in each word, so a change
  of any single word always changes the key, as `gm_full`'s does; the four chains overlap instead of waiting on
  each other's multiply. No sample and no trust rules: nothing is taken on faith.
- **`b3870key=3` (opt-in): a sample**, as `ldtrust` / `imgtrust` do for uploads. A slot that holds this model (same
  model and vertex-list addresses, same command list extent, quads and commands) takes the call as unchanged when a
  sample matches: the command headers, every 7th vertex halfword and command-list word, and the last of each. The
  whole hash runs on the slot's frame of `b3870keyn=` (16, staggered by slot), within 60 frames of a room change or
  disc read, and always for a slot whose whole hash once changed while its sample did not.
- **`b3870key=2`: check mode.** `gm_full` decides (as 0). `gm_fast` and the sample are judged against it: a call
  whose fast key, or sample, matched the slot's while `gm_full` did not is a miss. The line counts them (`fast
  misses`, the sample's `misses` and `blind`), and the first 16 are logged as `b3870keymiss: frame, model, verts,
  nv, nq, nc: the sample / the fast key, the vertices / command list changed`.
- **`b3870key=0`**: `gm_full` every call, as before.

The line's part: `b3870key=K/N: keyed, fast, whole; sample: taken (2: would be) (turns), misses, never trusted, not
quiet, words, blind; fast misses`. The host reads `KH1_HOST_B3870KEY` / `KH1_HOST_B3870KEYN` (its stand-in
`KH1_HOST_B3870GPU=1` shares the cache and key code).

**Why the sample is not the default.** The first build made the sample the default. Its check mode counted 0 misses
over room 5 (55,516 calls it would have taken), di3scene (29,992) and tt (5,641), but **1 in Deep Jungle**: the `dj`
route's frame 3,828, a 51-vertex, 32-quad model whose vertices changed in words the sample does not read
(`b3870keymiss: ... the sample, the vertices changed`, reproduced on the second build). A missed change draws a stale
mesh for up to 16 pictures. `gm_fast` sees every word, was cheaper than the sample on the same route (3.5 against
5.9 us a call on Vita3K), and is the default instead.

### Checks

- **Check mode (`b3870key=2`) on Vita3K**, the routes with their autopilot configs (`autopilot/config.json`) plus
  `b3870key=2` (runs `k5`, `kd3`, `ktt`, `kdj` on the final code; every run exit 0, the stop line):

  | route | calls keyed | fast key's misses | calls the sample would take | the sample's misses |
  | --- | --- | --- | --- | --- |
  | room 5 (the #436 route above, frames=10500) | 70,379 | **0** | 55,516 | 0 |
  | di3scene | 31,295 | **0** | 28,819 | 0 |
  | tt | 9,621 | **0** | 5,641 | 0 |
  | dj | 9,784 | **0** | 7,287 | **1** (frame 3,828, the vertices) |

  (The first build's check mode, `c5`, `cd3`, `ctt`, `cdj`, gave the same sample counts and the same dj miss.)
- **Pictures** (`CAPTURE=1`, `hold=9301,9601,9901,10201 frames=10300` on the room-5 route, with `b3870dbg=4194304`:
  #294's bit 2^22, the PPP vertex shader with its w selects as `saturate`, so that Vita3K draws the b3870 effects at
  all): eight runs, `b3870key=1` (q1, q1b; the first build's sample default p1, p1b), `b3870key=0` (q0; p0, p0b)
  and `b3870key=2` (p2). The grabs at **9,301, 9,601 and 9,901 are byte-identical in all eight runs** (the storm's
  darkness tendrils, b3870's effect, are in view). 10,201 differs from run to run whatever the key: two
  `b3870key=0` runs differ from each other (0.2 %), and so do two `b3870key=1` runs (17 %); seven different grabs in
  eight runs. That frame is Vita3K's spread (the hold falls in a cut whose timing moves), not the key.
- **Host:** `make test` (macOS) PASS; the builder test `vu0r_native_test` (gcc -m32, 4,000 cases, links
  b3870mesh.c) PASS in the kh1fast container. A scratch harness (`runs/issue-440-1/h/keytest.c`, not committed)
  drives `kh1_b3870_host_begin` over 200 frames of a synthetic model with words changed: `b3870key=1` remakes the mesh
  on each change; `b3870key=3` misses an unsampled change until the slot's turn (then never trusts the slot again);
  check mode counts and logs that miss and none for the fast key.

### Expected on the console, and what it needs

On Vita3K the key fell from 17.5 % to 7.6 % of the b3870 calls' time (7.8 to 3.5 us a call). If the console's shares
are like Vita3K's, that is ~10 % of b3870's ~64 % of the PPP draw: roughly 20-60 ms of the event's 316-900 ms slow
windows. Vita3K's timing is not the console's. The bigger parts are the meshes made (#436's B) and the barrier (C). A console pair (`b3870key=0`
against the default, the room-5 route, `b3870why=1`) would confirm the split's shares and the key's drop; fixed-frame
console pictures in the event, `b3870key=1` against `0`, are the check that no effect is lost (kb
`gpu-path-can-drop-effects-while-counters-trade`).

## The mesh cache, set-associative (#441, 2026-12-23)

#440 counted why b3870gpu makes a mesh: in room 5's storm event about half were "another model", two live effects
sharing one of the cache's 128 direct-mapped entries.

### The change: `b3870tab=1` (the new default)

- **128 sets of 4 ways** (512 entries). The key is the model's and its vertex list's address, as before. A model is
  looked for in its set. When it is not there, its mesh goes into an empty way, else over the least recently used one.
- **The lookup's cost.** A set's four keys are one 32-byte cache line, apart from the meshes (316 bytes each), so a
  lookup compares at most 4 keys in one line whichever way it hits. The set's turns and frames are the line after it.
- **`b3870tabage=120`: old meshes dropped.** With more entries, a mesh no longer drawn would keep its room in natobj's
  reserve until its way was wanted. So a mesh no call asked for in 120 frames is dropped: 16 entries are looked at a
  picture with b3870 calls, a round in 32. `b3870tabage=0` never drops one.
- **`b3870tab=0`**: the 128 direct-mapped entries before this, with the old index and no age.
- The host's stand-in (`KH1_HOST_B3870GPU=1`) uses the same table: `KH1_HOST_B3870TAB`, `KH1_HOST_B3870TABAGE`.
- The b3870why line's part, always on: `b3870tab=T/AGE: lookups, ways a lookup, meshes held (KiB), dropped by age`.

### Why a dropped mesh is not freed too early

The table never frees bytes. A replaced mesh and one dropped by age both go through `kh1_natobj_fx_free`, as with
`b3870room=1` before. That marks the room dead with the sequence number of its last draw (`kh1_natobj_fx_drawn`, after
each hand-over). `no_fr_sweep` gives the bytes back only once `kh1_natvb_done` has reached that number, which is
published when the GPU has read the last record naming it. A draw still in a recording has not been read, so its number
is not reached and its room stays. The mesh `gpu_begin` returns is used only by that call's commands, before the next
lookup, so no lookup can replace it while it is in use. With `b3870room=0` the meshes are natobj's set, retired as a
whole as before, and the table frees nothing.

### Room 5's storm event on Vita3K

#440's route and frames (9,234-10,500, 10 windows), one VPK, one session; runs `runtime/autopilot/runs/issue-441-1/n0`,
`n1`, `na`. Vita3K's times are not the console's.

| | `b3870tab=0` | `b3870tab=1` (default) | `b3870tab=1 b3870tabage=0` |
| --- | --- | --- | --- |
| calls | 45,753 | 46,658 | 46,434 |
| meshes made | **10,118** (22.1 %) | **7,032** (15.1 %) | 6,993 (15.1 %) |
| - another model | **4,842** | **1** | 7 |
| - new words | 5,226 | 6,849 | 6,848 |
| - empty entry | 50 | 182 | 138 |
| ways compared a lookup | 1 | 1.29 | 1.79 |
| meshes held, most at a window's end | 98 (2,230 KiB) | 75 (1,760 KiB) | 193 (4,235 KiB) |
| reserve peak, the whole run | 6,388 KiB | **5,416 KiB** | 8,063 KiB |
| key and lookup, a call | 2.6 us | 2.8 us | 2.6 us |
| making meshes, a call | 12.8 us | 10.7 us | 11.2 us |

- The slot fights are gone, but the meshes made fall by 3,086, not by all 4,841. The rest moved to "new words" (+1,623)
  and "empty entry" (+132): models whose words had also changed by the time they came back, so they needed a new mesh
  whichever table held them.
- Without the age, the larger table takes the reserve to 8,063 of its 8,192 KiB. With it the peak is below the old
  table's.

**Traverse Town** (`t0`, `t1`: `tt_vita.txt`, `goto=3,0,0`, 7,000 frames): "another model" 240 to 0, meshes made 2,004
to 1,786 of ~9,600 keyed calls, 1.01 ways a lookup, reserve peak 5,393 to 5,239 KiB.

**Pictures**, `b3870tab=1` against `0`, with `b3870dbg=4194304` (#294: Vita3K draws the effects): room 5's holds 9301,
9601 and 9901, two runs a setting, and Traverse Town's 1500, 3000, 4500 and 6000, one run a setting, are byte-identical.

**The table alone**: `tests/host/vu0r_native_test.c` checks it against a plain model (a held key is found where it is, a
full set gives up its least recently used, only old keys are dropped by age); with the least-recently-used choice
taken out, the test fails.

### Owed on the console

Room 5's storm event, `b3870why=1`, `b3870tab=0` against the default: the "made" and "key" parts of the b3870why line,
the `[O4] b3870room` line's peak, and the game thread's time a window.

## Only the positions change (#476, 2026-12-23)

After #441 about 97 % of the meshes made in room 5's storm event are "new words": the same model with changed data.

### What changes between two builds (counted first)

A counting build (commit 0309006a, `b3870why=2`; the counter is not kept) logged, for each mesh made, which parts differ
from the build the same entry held before. Vita3K, room 5 (#440's route, frames 9,234-10,500) and Traverse Town
(`tt_vita.txt`, `goto=3,0,0`, 7,000 frames); runs `runtime/autopilot/runs/issue-476-1/c5`, `ct`, summed by `diffs.py`:

| "new words" builds by what differs | room 5: builds | models | share of all build time | tt: builds | models | share |
| --- | --- | --- | --- | --- | --- | --- |
| the vertex list only | **6,509 of 6,616 (98.4 %)** | 96 | 97.2 % | **1,644 of 1,730 (95.0 %)** | 5 | 81.8 % |
| vertex list and command headers | 59 | 49 | 0.8 % | 38 | 4 | 1.6 % |
| command headers only (TEX0) | 48 | 30 | 0.3 % | 42 | 10 | 1.0 % |
| vertex list, alpha and ST | 0 | 0 | 0 | 6 | 1 | 1.3 % |

- Indices, RGB and the numbers of vertices, quads and commands never changed; no mesh was moved by one vector.
- In room 5 94.9 % of the compared quads had a corner moved (tt: 60.7 %), so a patch of single quads saves little.
- The time of a build in room 5: 15 % the model read (`kh1_b3870_mesh`), 13 % its room, 72 % its vertices and indices
  written.

### What "only the changed part" can save

A vertex (`KH1GpuVertPpp`, 64 bytes) holds its quad's four corners: 48 of its bytes are positions. The new mesh needs
a new room, because the GPU may still read the old one, so all 64 bytes are written whatever changed. What can be left
out is the model's copy into `kh1_b3870_mesh`'s arrays, the index list's making and the commands' copy. The other 16
bytes (ST, colour, corner) can come from three places:

- the old room: the CPU reads that memory uncached, so not done;
- a cached copy a mesh, 64 bytes a quad: more memory, and no faster in a native arm64 bench (0.43 s against 0.37 s for the
  next form, medians of 5, within the noise of a busy machine);
- the command list's records, which the key has just read: **taken**. That bench had it at 0.44 s against 3.12 s for the
  whole build, also on a busy machine. It is not a console speed.

### The change: `b3870pos=1` (the new default)

- `gm_fast2` hashes the vertex list and the command list apart and joins them to the key. When an entry's model is the
  same and its command list's hash and vertex count are too, `pos_make` writes the vertices into the new room in one
  pass (NEON): the positions from the vertex list, the rest from the records. The index list is the same for every
  mesh and is copied from one cached list; the entry's commands stay.
- Every other build (another model, a changed command word, an empty entry) is made whole, as before.
- The old room is given back and the new one taken in the same order and size as before.
- **`b3870pos=0`**: every mesh whole, with the old key. **`b3870pos=2`**: check mode, each such mesh is built whole too and
  its vertices, indices and commands compared; the b3870why line's part `b3870pos=P: made by the positions, checked, differ`
  counts them and the first 16 differing are logged. Only with `b3870key=1`. The host: `KH1_HOST_B3870POS`.

### Checks

- **Check mode, Vita3K**: room 5's whole run 7,141 meshes made by the positions, 7,141 checked, **0 differ**; Traverse Town
  1,644, 1,644, **0** (runs `k5`, `kt`).
- **Pictures**, `b3870pos=1` against `0`, `b3870dbg=4194304`: room 5's 9301, 9601 and 9901 and Traverse Town's 1500,
  3000, 4500 and 6000 are byte-identical, one run a setting (`p1`, `p0`, `t1`, `t0`).
- **`tests/host/vu0r_native_test.c`** changes one kind of word at a time: only a changed vertex list takes the new path, and
  check mode finds 0 differences (-m32, and the NEON form under qemu-arm). Two mutants are caught by check mode: a corner's z
  from another corner, and a changed command list ignored.

### Measured on Vita3K (not the console's times)

Room 5, frames 9,234-10,500, two pairs of one VPK. The machine was busy in the first pair (every part 2-4 times slower).

| | `b3870pos=0` | `b3870pos=1` |
| --- | --- | --- |
| pair 2: making a mesh | 57.2 us | **21.2 us** |
| pair 2: share of the timed calls | 44.3 % | 22.8 % |
| pair 1 (busy): making a mesh | 172 us | 79 us |
| pair 2: reserve peak, the whole run | 5,415 KiB | 5,415 KiB |
| pair 1 (busy): reserve peak | 6,120 KiB | 6,201 KiB |

The reserve's peak follows how far the GPU is behind, not the switch: over all the room-5 runs it is 5,415, 6,120 and
6,323 KiB with 0 and 5,415, 5,416 and 6,201 with 1 (6,624 in check mode). In Traverse Town it is 5,240 KiB with both, and
making a mesh 21.6 against 17.2 us (one pair).

### Owed on the console

Room 5's storm event, `b3870why=1`, `b3870pos=0` against the default: the "made" part of the b3870why line, the
`[O4] b3870room` peak and the game thread's time a window. The console's uncached stores may limit the gain, since the
bytes written are the same.
