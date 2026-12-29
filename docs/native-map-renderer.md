# Native map renderer (`natmap`): design

Date: 2026-11-13. Branch `feat-vitaGL`. Design document; no code yet.
Evidence: [live views 0.0.107–0.0.118](destiny-islands-live-views-0.0.107.md),
[30 FPS roadmap](destiny-islands-30fps-hardware-roadmap.md) P2, the earlier
"A. The map as a native renderer: cells, not batches" in
[native-plan.md](native-plan.md), and [P2a](destiny-islands-p2-map-plans-0.0.106.md).

## Why

Heavy horizon, 0.0.118, per picture (`skipmap=1` against the baseline): the
map costs **~15 ms on the graphics thread, ~11 on the game thread and ~7 on the
GS worker**. The graphics thread is the binding one (66 ms a picture, budget
33). The existing caches (`natgrid` replay, `natgridpin`, `natgridsort`,
`natjc`, `natgridplan`, `natvb3`) already avoid VU1 and VIF parsing, but every
frame still walks the grid chains, checks and hands off every visible cell,
emits per-batch GS operations and records and joins per-batch draws. The map
is static between room loads; that per-frame work rebuilds the same result.

## What the map files hold (all 180 on the user's disc)

`tools/vu/amesh_survey.py` over every `<ww>00_<nn>.bin` (names found by the
disc index's hash; extracted read-only, outside Git): **0 decode errors**,
file versions 4, 5, 7, 9, 10, one structure.

| Part | All maps | Shape |
| --- | --- | --- |
| Grid | up to 896 cells a map; 103,700 mesh A and 35,196 mesh B cell refs | cell boxes (8 corners, per-cell values in the w words), per cell a mesh A REF and/or a mesh B REF |
| Mesh A (opaque, P0) | 279,709 batches, 6.05 M vertices (~34 K a map) | one unpack layout (STCYCL 3,1; V4-32 position + strip flag, V4-8 colour, V2-16 ST); TRISTRIP with TME (some AA1, 15 K untextured); per batch group a DIRECT with TEX0_2 + CLAMP_2 (CLD 1: the CLUT loaded from CBP 0x3E00–0x3F00) |
| Mesh B (translucent, P2/P3) | 48,645 batches, 796 K vertices | one unpack layout (V4-16 ST with the UV-scroll index 0–14 in w); TRISTRIP with ABE |
| Far meshes (P4) | 2 sections in every map | own inline texture IMAGE uploads; fans |
| Animated cells | 29 of 180 maps (cell 0 w6 = frames + 20) | |
| Textures | PSMT4 / PSMT8 / PSMT8H / PSMCT32 atlases 512×256 or 256×256 | REGION_CLAMP windows (179 K writes), REGION_REPEAT tiles (38 K) |

One loader therefore covers every room. Special cases stay on the existing
path until handled: animated cells, the 0x11 sphere-map flag (one room), far
meshes, and any cell whose content does not match its learned form.

## Architecture

```
game builds the frame's grid chains (its own visibility, its own order)
   │
kh1_dma_walk ── grid_of(tadr) ≥ 0 and natmap on ──► natmap_chain()            (game thread)
   │                                                   │ REF list → cell ids (learned once)
   │                                                   │ capture dynamic state (VU regs, GS ctx)
   │                                                   ▼
   │                                            one MAP op on the GS queue      (GS worker: bulk texture/CLUT lookups)
   │                                                   ▼
   │                                            recorder: per material, index lists of the visible cells
   │                                                   ▼
   └─ otherwise: today's path                   backend: static VBO/IBO in VRAM, map shader variants,
                                                one draw per material (opaque), game order runs (translucent)
```

### 1. Cells learned once (per room)

- Key: the REF's address and qwc (as `natgrid`), plus a content hash checked
  in full on first build. Cleared with `kh1_natgrid_reset` (room change).
- Build on first sight, lazily: emulate the cell's VIF stream (the fixed
  layouts above), turn each batch's strip (ADC flags) into triangle indices,
  append vertices to the room's static vertex buffer in the existing map
  vertex form (`KH1_VERT_MAP`: position, ST, colour, scroll index; F computed
  in the shader from w as `natvb3` does), and record per cell a list of
  `(material, first index, count)`.
- Material = (TEX0_2, CLAMP_2, PRIM's TME/AA1/ABE, mesh kind). A room has a few
  hundred at most (TEX0_2 2,035 distinct values over all 180 maps).

### 2. Per frame, per grid chain (game thread)

- Read the chain's REF list: the visible cells in the game's order. No walk.
- Capture what the batches would read: the clip matrix vf13–16, the screen
  matrix vf1–4 (folded as `nd0_mat` does), fog A/B (vf12/vf30.w, vf31.w), the
  P3 UV-scroll table (VU qw 16–31), the GS context registers the chain's
  draws use (TEST, ALPHA, ZBUF, FRAME, FOGCOL, TEX1, SCISSOR, XYOFFSET).
- Near plane and behind-eye: per cell, the box test against the program's z
  planes (as `nd3_box_in`). A cell wholly inside draws natively; a cell across
  the near plane goes through today's path (which clips it, `natp23eye`); a
  cell wholly behind is dropped as the program draws nothing of it.
- Emit one MAP op: chain kind, visible cell ids, state snapshot. Cells sent
  through today's path keep their place in the order (the op is split there).

### 3. GS worker

- Texture and CLUT lookups once per material per frame (not per batch).
- The GS model's draw marks for the frame/Z pages in bulk if a later reader
  needs them (Z stores, `zstorefast`'s check), else none.

### 4. Recorder and backend

- Mesh A (opaque, reorderable as `natgridsort` already does): concatenate the
  visible cells' index ranges per material into the frame's index ring; one
  draw per material, 32-bit indices into the static VBO.
- Mesh B (translucent): the game's cell order; consecutive cells with the same
  material joined; per-draw scroll/fog uniforms as `natvb3`.
- Static VBO/IBO allocated in CDRAM at room load (≈ 34 K vertices × the map
  vertex stride, well under 2 MiB a room), freed on reset after the GPU fence.
- Uses the existing map vertex shaders, `regtile`, `texswz`, `fasthalf`.

### 5. Switch and fallbacks

`natmap=1` (Vita default once validated), `natmap=0` = today's path. Fallback
per chain or per cell for: unknown VIF codes or layouts, animated cells, the
0x11 flag, far meshes, a content mismatch, a full table. Counters: chains
native / fallback, cells native / near-plane / dropped / fallback, materials,
draws, indices, build time.

## Milestones

| # | Deliverable | Validation |
| --- | --- | --- |
| M1 | C cell loader (`host/port/natmap.c`): VIF emulation for the two layouts, batches → triangles, materials | host test: counts equal to `amesh_survey.py` on all 180 maps; triangles equal to `nd_0` / `nd_23` payloads for sampled cells |
| M2 | Room build: static vertex/index arrays + per-cell ranges + material table | host test on every map: every triangle of every cell present once, in order per cell |
| M3 | Frame path: chain intercept → MAP op → recorder draws (opaque A only first) | host `kh1-gxmcheck`: image hashes `natmap=0` vs `1` on the beach and Dive routes |
| M4 | Mesh B (translucent order, scroll, fog) and near-plane per-cell routing | same image checks; Vita visual check at the waterfall and horizon |
| M5 | Vita measurement | horizon budget: target the map's cost close to `skipmap=1` plus the draws' own cost |

Expected: most of the map's ~15 / 11 / 7 ms a picture (graphics / game / GS).
Alone it does not reach 30 FPS at the horizon (renderer B ~20 ms and the
frame's fixed ~13 ms on the graphics thread remain); it is the first of the
three pieces measured in 0.0.118.

## M1 done: the cell reader (2026-11-13)

- `host/include/platform/natmap.h`, `host/port/natmap.c`:
  `kh1_natmap_cell(data, qwc, mesh_b, out)` reads one cell REF's VIF1 stream
  (STCYCL, the two UNPACK layouts, DIRECT A+D for TEX0_2/CLAMP_2, MSCNT) into
  batches: raw vertices (position bits and strip flag, colour bytes with the
  UNPACK's USN, ST in 1/4096, mesh B's scroll index), the batch's material
  (last TEX0_2/CLAMP_2, the GIF tag's PRIM) and its triangles by
  `kh1_nat_tris0`'s rule (culled list with the positive-flag swap, then
  double-sided). Anything else returns a reason (code, layout, shape, room,
  end, GIF) for the fallback. No allocation; caller's arrays.
- `tests/host/natmap_test.c` (in `port_selftest.sh`): a made-up stream
  (vertices, colours, ST, material order across DIRECTs, the five triangle
  cases, unknown code and V4-5 refusals): 36 checks PASS. With the user's 180
  extracted maps as arguments (kept in ignored `build/natmap-maps/`):
  **every total equals `amesh_survey.py`** — mesh A 103,700 refs, 279,709
  batches, 6,054,792 vertices, 2,756,191 culled + 313,301 double-sided
  triangles, 217,532 TEX0; mesh B 35,196 refs, 48,645 batches, 796,033
  vertices, 227,701 + 81,258 triangles, 43,219 TEX0; 0 cells refused.
  `-Wall -Wextra` clean; compiles for the Vita.
- Moved to M2: comparing converted vertices (colour scale, ST, F) with
  `nd_0`/`nd_23`'s payloads, since that conversion is M2's vertex building;
  the triangles already follow the same flags and rule.

## M2 done: the room's static geometry (2026-11-13)

- `natmap.h` / `natmap.c`: `KH1NatMapRoom` (caller's arrays: map-form
  `KH1GpuVert` vertices, 32-bit indices, material keys, runs) and
  `kh1_natmap_room_cell`, which appends a read cell: vertices converted by
  `kh1_natmap_vert` (position bits; ST as ITOF12; q 1; colour as `nd0_vert_c`
  scales it, P0 by vf31, P2/P3 by vf27; F 0, left to the map shader's
  A + B/w, P0's constant F being A = the I register with B = 0; matrix 0 with
  the lin bit; the scroll index), and one run per batch and triangle list in
  the cell's order (material number, absolute index range). A full table leaves
  the whole cell out. The colour scale is a build input: the room is rebuilt if
  a frame's scale differs (as `natvb` keys its entries by it).
- The reader now counts per cell the mesh B batches with the 0x11 sphere-map
  index (`sphere`): such cells stay on today's path.
- `tests/host/natmap_room_test.c` (in `port_selftest.sh`, run empty there;
  with the user's maps as arguments): every batch of every cell put in VU
  memory as VIF leaves it, run through the real `nd_0_build` / `nd_23_build`,
  converted by the real `put0` / `put3` and listed by `kh1_nat_tris0`, then
  compared with the room through its runs. All 180 maps × 2 colour scales:
  **656,570 batches, 13.7 M vertices, 6.75 M triangles, 15.67 M checks, 0
  differences** (F apart, by design). The builders gave back 138 batches, all
  the 0x11 sphere map, equal to the reader's count. Compiles for the Vita.

## M3a: the shadow mode (0.0.119, `natmap=1`, off by default)

M3 is split: M3a intercepts and prepares without drawing; M3b draws.

- The grid chain is three set-up tags (the VIF words that load the template
  and registers) followed by one REF per visible cell, in the game's order
  (`dmawalk.c`, the loop where `natgrid` replays cells from tag 3 on).
- `kh1_natmap_shadow(kind, tags, ntags, natgrid_gen)` is called with that tag
  list just before the walk: each REF is looked up by (data, qwc, kind) in an
  8,192-entry table; a first sighting is read (`kh1_natmap_cell`) and built
  into the room (`kh1_natmap_room_cell`, colour scale 1 in shadow mode); a
  refused cell, a sphere-map cell or a full room is remembered as such. The
  cell's runs are then gathered as the native draw would: one draw per
  material touched (P0 / P2 chains), consecutive same-material runs joined
  (P3 chain), a non-native cell breaking a translucent run. The room starts
  again when `kh1_natgrid_gen` moves (room change). Nothing is drawn from it;
  the chain is walked as before. Arrays: 131,072 vertices, 786,432 indices,
  4,096 materials, 65,536 runs (malloc at first use; ~8 MiB in RAM).
- Watchdog: `natmap=1 (shadow): chains P0 a P2 b P3 c; cells n (found, built,
  refused, sphere map, room full); native draws d, indices i; ms (ms
  building); room cells, vertices, indices, materials, resets`.
- Host check (`natmap_test` with map files): a made-up chain of the beach's
  260 mesh A cells: frame 1 builds all, frame 2 finds all, the same draws and
  indices each frame, every room index gathered once, a generation change
  rebuilds. **All 260 cells visible = 54 native draws** (materials), against
  1,547 batches today. Every selftest linking `dmawalk.c` now links
  `natmap.c` (dmawalk, ppp_render, gsregs, gsmem, gsimage, flare, storeread:
  PASS). Compiles for the Vita.

On the Vita, read: whether chains are intercepted at all (chain counts), the
found/built ratio after the first seconds (cells should be found, not
rebuilt), refused/sphere/full counts, native draws per window against today's
3D draws, and the shadow's own ms (its overhead now, the per-frame cost of the
native path later).

### M3a on hardware (0.0.119, heavy horizon, per 2 s window, ~30–31 pictures)

| What | Value |
| --- | --- |
| Chains intercepted | P0 30–31, P2 0, P3 30–31 (one each a picture) |
| Room after load | 786 cells, 58,932 vertices, 90,852 indices, **67 materials**; 1 reset (the load) |
| Cells visible | ~14,100–14,600 a window (~470 a picture): **all found**, 0 rebuilt, 0 refused, 0 sphere map, 0 room full |
| Native draws | ~5,040–5,210 a window (**~168 a picture**), ~2.5 M indices (~84 K a picture) |
| Shadow mode's own cost | **16–22 ms a window (~0.6 ms a picture)**, 0 ms building after load |
| Pictures | 30–31 (unchanged: the shadow adds its work to today's path) |

Reading: interception and cell learning work on the device; the room is
small and stable. The native draw count (~168 a picture) is close to what the
map already submits today (16,140 − 10,700 ≈ 5,440 3D draws a window with
`skipmap=1`, ~175 a picture): today's joins (`natjc`, `natgridsort`) already
merge the map's draws well. The gain M3b can bring is therefore the CPU work
before the draws — the walk, `natgrid`'s per-cell checks and hand-offs, the
per-batch GS ops and recording — which the 0.0.118 budget put at ~15 / 11 / 7 ms
a picture (graphics / game / GS), against ~0.6 ms for the native preparation
plus the draws' own submit cost (~168 draws at the measured ~20–24 µs each,
~4 ms a picture).

## M3b: drawing mesh A through natmap — design bound to the code

The native draw does not need a new GPU path: it produces the same kind of
operation the map already ends in, with far less work before it.

**What the downstream already accepts.** A P0 payload (`natdraw.h`: qword 0
`KH1_NAT_MAGIC | 0`, record count, 1 matrix; qword 1 word 0 the F, P0's I
register) whose records are all `KH1_NAT_VB` stubs is drawn by
`pipes.c r_native_op_in`: culled lists then double-sided ones, each stub
`q[4]` a `KH1GpuVert *` and `q[5]` a `u16 *` relative to it, `q[6]` the culled
/ double-sided index counts (`KH1_NAT_VB0_NC/ND`, 12 bits each), `q[7]` a
sequence number; consecutive stubs join into one draw whose 32-bit indices
count from `kh1_natvb_mem`'s base (`kh1_cmd_native_vbs`), and `natjc` keeps the
joined lists across frames keyed by the records' words. DIRECT packets reach
the GS worker by reference (`dmawalk.c ng_direct`: `w_qwords_ref`, with
`kh1_natgrid_gen` for safety) and PATH1 kicks by count (`w_path1n`).

**Steps.**

1. *Room in GPU memory.* Reserve the top of `kh1_natvb_mem` for natmap
   (`natdraw.c` sets `vr_gpu.size` to the arena minus the reserve, so natvb's
   FIFO never reaches it), mirrored in `kh1_natvb_ixm` (the CPU copy the
   recorder reads indices from). The room's map-form vertices and, per batch,
   its culled-then-double-sided `u16` indices relative to the cell's first
   vertex go there; each batch's stub (qwords 0–1) is precomputed. Colour
   scale and F become per-room inputs (rebuild on change).
2. *Per frame, P0 chain (`natmap=2`).* The three set-up tags are walked as
   today (they load the template and the VU registers). Then, per material
   among the visible cells: the material's DIRECT (a 3-qword GIF packet with
   TEX0_2 and CLAMP_2 kept for the room's lifetime) by reference, and **one P0
   op** carrying that material's stubs for every visible batch, the folded
   matrix (`nd0_mat` from the registers the set-up tags left) and F, with its
   PATH1 count. Cells refused, sphere-map, or across the near plane (box test
   against vf13–16, as `nd3_box_in`) are walked through today's path after
   the native groups (mesh A is opaque and reorderable, as `natgridsort`
   already reorders it).
3. *Validation.* Host `kh1-gxmcheck` image hashes `natmap=2` vs `natmap=0` on
   the beach and Dive routes (`KH1_HOST_GXM_HASH=1`); then the Vita budget at
   the horizon against `skipmap=1`.
4. *M4:* the P3 chain (translucent, the game's order, scroll/fog rows in the
   map op's matrices as `KH1_NAT_MAP_PROG` does).

### Step 1 done: the room in GPU memory (2026-11-13)

- `natdraw.c kh1_natvb_reset`: natvb's GPU ring stops `kh1_natmap_reserve()`
  bytes before the arena's top (`#pragma weak`: tests without `natmap.c`
  reserve nothing). The reserve is `kh1_natmap_reserve_mb` (4 MiB) when
  `natmap >= 2` and the arena is more than twice that.
- `natmap.c gpu_cell`: at a mesh A cell's first sighting (natmap 2), each
  batch becomes a block at the reserve's next 32-byte offset, exactly as
  `kh1_natvb0_learn` lays an entry: its vertices in `put0`'s form (written in
  one pass), then its culled-then-double-sided `u16` indices relative to them,
  also copied into `kh1_natvb_ixm` at the same offset; and its stub
  `{tag0, tag1, nv, KH1_NAT_VB}, {vertices, indices, nc | nd << 12, seq}`.
  `kh1_natmap_cell_stubs()` returns a cell's stubs. A room reset lays the
  reserve out again and moves its pages' `natjc` epochs. F is 0 and the colour
  scale 1 until step 2 captures them.
- Watchdog (natmap 2): `natmap=2 gpu room: K KiB of the reserve, N batch stubs,
  M cells that did not fit`.
- Checks: `natmap_test` with a made-up 16 MiB arena: every stub's fields,
  32-byte block offsets, vertices equal to `kh1_natmap_vert`, indices equal to
  the reader's lists, the mirror equal, every block inside the reserve; the
  beach: 260 cells, 1,547 stubs, 1,816 KiB. **All 180 maps pass; the largest
  room (`tz00_08`) takes 3,009 KiB of the 4 MiB.** Tests that include
  `natdraw.c` (vu1p23vb, vu1p13vb, vu1rest, vu1p12vb, vu1p14, vu1owe, vu1p13w)
  pass unchanged; `natmap_room_test` passes. Compiles for the Vita.
- Still to do in step 2: capture F (the I register) and the colour scale
  (vf31) per chain and rebuild on change; wait for the GPU (`kh1_natvb_done`)
  before a reset rewrites the reserve once natmap draws from it.

### Step 2: P0's chain drawn from the room (0.0.120, `natmap=2`)

- `vu1.c`: `kh1_vu1_map_ready` (grid_ready for P0: the folded matrix, F, the
  near plane's clip matrix; plus vf31), `kh1_vu1_map_box_side` (natp0near's
  box test; 1 when off), `kh1_vu1_map_draw` (n stubs handed over as
  `kh1_vu1_grid_draw_run` hands n entries: n MSCNTs' TOPS swaps, one P0
  payload — header, F, the stubs each with a new sequence number, the matrix —
  qw48.y the last tw, P0's idle PC; returns the last sequence number),
  `kh1_vu1_map_set_tw`, `kh1_vu1_map_max`.
- `natmap.c kh1_natmap_draw`: the room's key (vf31, F) taken at the first
  drawn chain; a change rebuilds the room once the GPU passed the room's last
  sequence number (`kh1_natvb_done`), else the chain is walked; a natgrid
  generation change likewise. Cells are found or built (vertices with the key,
  their bounds, every batch's DIRECT interned by content in a 4,096-entry
  room table, 64 K qwords, kept for the room's lifetime). A cell is drawn here
  when every batch has a stub and its box is wholly in front of P0's near
  plane; the batches are grouped by DIRECT (stable, the chain's last REF's
  group last) and each group handed over as natgrid's sorted flush does:
  DIRECT by reference, PATH1 count, `kh1_vu1_map_draw` (chunks of
  `kh1_vu1_map_max`). `*tail` tells the walk what the last cell left.
- `dmawalk.c`: with natmap 2, P0's chain without TTE and with a clean VIF
  stream calls it at tag 3 (after `kh1_natgrid_flush`); handled REFs are not
  walked; other cells go through today's path (natgrid replay or walk). At the
  chain's end, if its last REF was drawn natively: its DIRECT again when cells
  were walked since, qw48.y, STCYCL. The shadow mode is not run for P0 with
  natmap 2 (P2/P3 still counted).
- Watchdog (natmap 2): `natmap=2 draw: P0 chains drawn; cells native, walked;
  DIRECT groups, payloads; chains walked whole: VU not ready, room key
  changed, waiting for the GPU`, after the `gpu room` line.
- Host checks: `natmap_test`'s draw path on made-up VU hooks — beach: 260
  cells drawn, 1,547 stubs in **45 payloads / 45 DIRECT groups** (one per
  state, against 1,547 batches), PATH1 = stubs, every stub a `KH1_NAT_VB`
  record, the tail's DIRECT the last one emitted, tw and STCYCL right; all 180
  maps pass (20 rooms have a single DIRECT state). `vu1rest`, `vu1p23vb`,
  `vu1p13vb`, `vu1owe`, `vu1chain`, `vu1one`, `dmawalk_test`,
  `natmap_room_test` pass; `vu1_none.c` gained the stubs natmap needs.
  Everything compiles for the Vita.
- **Not done:** a host image comparison (`kh1-gxmcheck`, natmap 2 vs 0) — it
  needs the full host build and a route with the user's save. The first image
  check is the Vita's, with `natmap=1` (shadow) or `0` as the fallback.

Expected per frame at the horizon: game thread loses the walk of ~470 cells,
`natgrid`'s checks and ~1,300 `nd_0` hits; the GS worker gets ~70 ops instead
of one per batch group; the recorder sees the same stubs but in stable,
material-sorted ops that `natjc` keeps.

### Step 2 on hardware (0.0.120, heavy horizon, per 2 s window, ~30 game frames / 15 pictures)

`kh1-120-horiz.log` (`natmap=1`, shadow) against `kh1-120-natmap2-horiz.log`
(`natmap=2`), both in `build/hw/live-2026-11-12/`:

| | natmap=1 | natmap=2 | skipmap=1 (0.0.118) |
| --- | --- | --- | --- |
| P0 chains drawn natively | – | 31 of 31, **0 cells walked**, 0 fallbacks | – |
| P0 cells / payloads | 5,430 cells, 40,680 batches | 5,456 cells, **1,364 payloads** (44 a chain) | 0 |
| grid chains P0 | 116 ms | **55 ms** | 0 |
| game thread | 1,784 ms | **1,642 ms** (−4.7 ms a game frame) | – |
| GS worker busy | 1,968 ms | 1,958 ms | 1,320 ms |
| gpu thread | 1,993 ms | 1,994 ms | – |
| GPU draws (gpu ops) | 19,143 | 20,377 | 12,370 |
| pictures shown | 15/s | 15/s | 18.5/s |

The GPU room: 1,812 KiB of the 4 MiB reserve, 1,535 stubs, nothing refused.

Reading: the game-thread side works as designed (no walk, no `nd_0`, 44
groups a chain), but the picture rate is set by the GS worker (~98 % busy)
and the graphics thread (100 %), and neither moved. The stubs still reach
them one per batch: the worker's per-record work and the recorder's draws
(`gpu ops draw` ~680 a picture) are the same as before. The map's gain at
`skipmap` (worker −640 ms, draws −6,800 per window) is only reached once the
batches stop being records: **step 3** = section 4 of the architecture, a MAP
op carrying the group's room runs, the worker doing texture/CLUT once per
group, the recorder issuing one indexed draw per material from the room's
static index buffer.

### Before step 3: where the picture's time goes (0.0.120 logs, ops resolved on its ELF)

Per 2 s window (30 pictures at 15 FPS; the game runs 2 logical frames a picture):

- **GS worker:** its ~1,960 ms busy includes `w_gpu_frame` (main.c: hands
  the frame to the GPU thread and waits for the last one) at **927 ms** (71 ms
  at `skipmap`). So the worker spends half of its time waiting for the
  graphics thread; it is not the limit.
- **Graphics thread (the limit, 100 %, ~66 ms a picture; ~54 at `skipmap`):**
  `r_frame` (the vitaGL calls: draw 307 ms for 20,377 draws ≈ 15 µs a draw,
  target uploads 159, scene begin/end 141 for ~22 scenes a picture, palette
  readbacks 79) plus the recording (`r_nat_dir` 221 ms for 5,603 DIRECTs,
  `r_nat_chain` 201, `nt_mark` 152, `r_strip` 111).
- **P0 on the graphics thread:** 1,920 native ops in shadow mode against 1,804
  with `natmap=2`, 120–147 ms. `natgrid`'s sorted flush already grouped P0 by
  DIRECT as step 2 does, and `natjc` already draws them from kept joined lists,
  so step 2 changed only the game thread. Step 3 as planned (one draw per
  material for P0) is worth at most those ~5 ms a picture.
- **The map in all (P0 + P3)** is ~12 ms of the graphics thread's 66 ms a
  picture and ~10,000 of its ~20,000 draws a window. Even at `skipmap` the
  thread is at 54 ms a picture (18.5 FPS). 30 FPS needs ~33 ms, so the
  thread's fixed costs per draw and per scene matter as much as the map.

## Open points to settle in M1–M3

- Whether every state a batch reads is in VU registers / GS context at the
  chain's send (the P0/P3 programs read only their header, the vertices and
  those registers: to confirm from `vu1_draw.h nd_0` / `nd_23`).
- Palette identity per frame (CLD 1 reloads the CLUT from CBP for each TEX0):
  reuse `palcache`/`clutsrc` keys; animated palettes must be picked up.
- Which GS-model readers need the map's draw marks.
- Ordering of the MAP op against the other GS operations of the frame (it
  replaces the chain at the same position in the queue).

## M4: mesh B (P2 / P3) from the room — design bound to the code (2026-11-13, after main's merge)

Order agreed with main's sessions: the native map from the map files is this
branch's; main stays out of natgrid. Re-measure first on the merged build
(0.0.127: `natmap=2`, `natobj=0`), then M4.

**What the P2 / P3 chains cost today.** natgrid replays their cells from natvb3
entries (`kh1_natgrid_replay` → `vu1.c grid_draw_run23`): per cell a lookup or
pinned entry, its DIRECT (texture) handed on, PATH1, and map-form payloads
(`KH1_NAT_MAP_PROG`, `KH1_NAT_MAP_MATS` = 6: u_m[0..3] the chain's matrix,
u_m[4] the fog row (A, B), u_m[5..] P3's scroll rows from VU memory) of
natvbmap-form stubs. At the horizon: ~8,900 P3 cells / 11,700 batches a
window, `grid chains P3` 127–244 ms on the game thread, ~3,250 runs after
natgridpld's merge on the worker and the graphics thread.

**M4.**
1. **GPU room for mesh B** (as step 1's for mesh A): per built mesh B batch a
   block in the natmap reserve: its vertices in the map form natvb3 draws
   (`natdraw.c put3`: F from the shader's fog row, the scroll index in
   pad[1]; M2's `kh1_natmap_vert` is checked equal to it on all 180 maps),
   then its two triangle lists as u16 (culled, then double-sided), the
   indices mirrored, a natvbmap-form stub. Sphere-map batches (scroll 0x11)
   leave their cell to natgrid (M1's `sphere` flag).
2. **The draw** (`kh1_natmap_draw` for kinds 1 / 2): the chain's REFs in
   **the game's order** (translucent: no regrouping); a cell drawn here when
   every batch has a stub and its box is wholly inside P2 / P3's z planes (a
   `kh1_vu1_map23_box_ok`, natvb3's box test); runs of consecutive batches
   with the same DIRECT content handed on as natgrid's merged runs: the
   DIRECT (by reference) when it changes, the PATH1 count, one map-form
   payload (`kh1_vu1_map23_draw`: `grid_draw_run23`'s hand-over — TOPS swaps,
   stubs numbered, the chain's matrix and rows, P2's qw48.y, the idle PC 0x51
   / 0x83). Cells across a plane, refused or not laid out go through natgrid
   as today, in their place in the order.
3. **The tail** as P0's: the last DIRECT again when cells were walked after
   it, STCYCL.
4. **Counters** (`natmap=2 draw` line, by kind): chains, cells native /
   walked, runs, payloads; fallbacks by reason.

**Host check:** natmap_test's synthetic P3 chain and the 180 maps' mesh B
cells: the payloads' stubs, matrices and rows as natgrid's replay would hand
them for the same chain (its DIRECTs in the same order, the same triangles).

### M4 against the code: what it can save (2026-11-13, before writing it)

natgrid already replays the P3 cells **in the game's order**, one REF at a
time inside the walk (`dmawalk.c` → `kh1_natgrid_replay`): each cell's batches
from pinned natvb3 entries (no lookup), its hash sampled, consecutive cells
with the same DIRECT merged into one run (`natgridpld` / `natgridmerge`). M4
fits there: for a cell the room knows, its stubs from the natmap GPU room
instead of natvb3's entries, the same held-run machinery keeping the order.
What that removes: the pinned entries' checks and stub copies (`checks ~70 ms`
of the replay's ~140 ms a window at 0.0.122), not the walk of the chain's tags
nor the runs: **the graphics thread gets the same ops and draws**. At the
horizon (graphics thread 100 %) M4 is worth ~0 pictures; it relieves the game
thread (≤ ~5 ms a picture), which matters in a scene where the game thread is
the limit.

The map's graphics-thread share (0.0.127, per 2 s window): P0 ops 118 ms
(1,792 ops), P2 / P3 ops ~121 ms (~4,800), the map's ~4,650 draws ~80 ms:
~11 ms a picture. Of that, M3b step 3 (P0 drawn per material from one room
index list: ~1,800 ops → one per material per chain) can take ~4–5 ms a
picture; P3's ops are bound by its order (texture changes in the game's
order), M4 does not reduce them.

### M3b step 3 against the code: already done by natjc (2026-11-13)

0.0.127's log: natmap=2 hands P0 on as **1,320 payloads a window, one per
DIRECT (texture) state** (44 a chain), and natjc draws **5,904 of 6,194 map
ops from kept joined index lists** (jcplan: 1,080 descriptor hits). That is
step 3's "one draw per material from one index list": a texture state is the
unit the GPU must split at anyway, and natjc already keeps each op's joined
list in GPU memory. What is left of P0 on the graphics thread is the generic
per-op cost (~66 µs an op: the payload's intake, the fold, natjc's plan
lookup, the draw's recording): at most ~2–3 ms a picture with a dedicated
op type, not the 4–5 estimated above.

So on the map side neither M4 nor step 3 moves the horizon's picture rate
much: the map is ~11 ms of the graphics thread's ~66 ms a picture and is
already near one op per texture state. The graphics thread's ~66 ms is
recording (~33) + submission (~33) in series; the lever that can halve it is
item B (recording on its own core) once the GS worker's frame copies are
double (0.0.123 with `sndcore=2`: the split worked, the worker then waited
755 ms a window for the copies; `native-plan.md` "Item B again").

### M4 done on the host (0.0.128, `natmap=3`)

- **natmap.c `kh1_natmap23_cell`** (called by `dmawalk.c` for each P2 / P3
  REF, before natgrid's replay, with `natmap>=3`): the cell found or built for
  its kind (the map form `kh1_natmap_vert` lays out, vf27 the key; mesh B for
  P3, mesh A's layout for P2), its GPU stubs in the natmap reserve
  (`gpu_cell(..., p23)`: the map form as natvb3 draws it, the two triangle
  lists, natvbmap-form stubs); drawn here when its box is wholly inside the
  chain's z planes (`kh1_vu1_map23_box_in`, nd_23's box test) and every batch
  has a stub. Its batches join the run held so far while their DIRECT is the
  same; a new DIRECT ends the run (`kh1_natmap23_flush`) and is handed on.
  A cell it does not take (sphere map, refused, across a plane, room full)
  goes to natgrid / the walk in its place: the held run first, the GS state
  theirs after (natgrid's own held run and DIRECT flushed before the next
  native cell). natgrid's `kh1_natgrid_flush` hands natmap's run over first.
- **vu1.c** `kh1_vu1_map23_ready` (grid_ready for the kind, vf27),
  `kh1_vu1_map23_box_in`, `kh1_vu1_map23_draw` (`grid_draw_run23`'s hand-over
  with the room's stubs: TOPS swaps, the map payload with the chain's matrix
  and rows, P2's qw48.y, the idle PC), `kh1_vu1_map23_max`.
- **Log:** `natmap=3 M4: P2 cells offered, drawn from the room, left to
  natgrid / the walk; P3 the same; payloads`.
- **Host:** `natmap_test` runs each map file's mesh B cells as one P3 chain
  through `kh1_natmap23_cell` (VU made up: ready, every box inside): on all
  180 maps **35,166 of 35,196 P3 cells drawn from the room** (48,576 stubs,
  handed over **in the chain's order**, a DIRECT at each texture change),
  the 30 left being the sphere-map cells; 0 failures.

So with `natmap=3` the map's three chains (P0, P2, P3) are drawn from the
native room; natgrid and natvb3 only see the cells the room leaves (sphere
map, across a plane).

### M4 on the Vita, first run (0.0.128): 0 cells drawn — fixed in 0.0.129

The walk around the island showed every P3 cell offered and every one left to
natgrid (`natmap=3 M4: P3 5,723, 0, 5,723`); the picture stayed right (natgrid
drew them). Cause: with natmap 3 the shadow mode still ran for P3's chains
and built each cell into the table first (`state` 1, but no GPU part: the
shadow lays none out); M4 then found the cell with no stubs and gave it
back. The host test had no shadow before M4. Fixes: the shadow no longer runs
at natmap 3 (it also cost ~52 ms a window), and a cell the shadow built gets
its GPU part and bounds laid out the first time M4 meets it. `natmap_test`
now runs the shadow first, as on the Vita: still 35,166 of 35,196 P3 cells
drawn on the 180 maps.

### M4 on the Vita (0.0.129, a walk around the island, per 2 s window)

- P3 cells offered 5,300–11,800, **drawn from the room ~2,900–5,800 (about
  half)**, the rest left to natgrid; ~3,000–3,400 payloads.
- `grid chains P3` on the game thread: **118 ms** (248 ms at 0.0.127's
  horizon); natgrid now replays ~1,800 cells a window.
- GPU room: 2,056 KiB of 4,096, 2,176 stubs, nothing refused for room.
- 23.5–27 pictures a second on the walk (not the horizon view).

The half left to natgrid: the cell's bounds are tested whole against the z
planes (natgrid tests each batch, then its vertices), and batches past the
far plane or behind the eye are main's natp23far / natp23eye forms, which the
room's static vertices cannot take. Next small step: per-batch bounds in the
room (a cell drawn here when every batch is inside), then the leftovers are
only the truly clipped ones.

## Toward the map by the call (the game's own map draw)

The grid chains are built by the game in `src/gfx/grideff.c`:
`func_00107548(mtx, src)` runs the map's cells through the camera each frame
(`func_00107ab8`, the eight-corner box test: 0 inside, 1 needs clipping,
else culled) and appends each visible cell's REF words (`tbl[i * 4]`) to two
lists (`w->t0` / `w->t1`, double-buffered by `D_00351BD0`), with depth keys;
`func_001081c8` / `func_001083d8` / `func_00108708` then build the chains'
packets and `func_00107d30` queues them. A native map by the call takes the
visible cells' indices and the camera matrix there, draws them from the room
(no REF lists, no chain, no walk), and leaves the chain unbuilt.

### The map by the call: where the chain leaves the game, and the steps (2026-11-13)

The path, read from the code:
1. `grideff.c func_00107548(mtx, src)`: each frame, each cell through the
   camera (`func_00107ab8`: 0 inside, 1 needs clipping, else culled); a
   visible cell's two REF words (`tbl[i * 4]`, the cell's mesh in the map
   file) appended to `w->t0` (inside) or `w->t1` (clipped), each list closed
   by its end words; depth keys when sorting is on. Double-buffered by
   `D_00351BD0`.
2. `func_00107d30(task, kind)`: a draw task whose payload is the chain's head
   (`D_004761A0` / `D_0047A1E0` for list 0, `D_0046E120` / `D_00472160` for
   list 1, `D_0047E220` / `D_00482260` for kind 3): the three set-up tags
   (the program, the chain's matrix / fog / colour scale into VU memory) then
   the REF list.
3. `dmapool.c func_00106db0`: the task's send — VIF1 TADR = the chain's head,
   CHCR 0x105 (chain mode). The port's walk (`dmawalk.c`) starts here.

What is still PS2-shaped in the map today: the game building the REF lists
(cheap game code), the chain's send, the walk over its tags, and the three
set-up tags run through VIF / VU1 so the native draw can read the matrix, F,
fog and colour scale from the VU's registers (`grid_ready`).

Steps, each small and checked:
- **C1 (diagnostic):** the set-up tags' values traced to the game's own data
  (the camera matrix `mtx` × `D_002BBFE0`, the fog and colour-scale globals):
  a host check that what natmap reads from the VU equals what it would read
  from the game for every chain of a route.
- **C2:** `func_00106db0` for a map chain (its head one of the six above):
  natmap draws the whole chain from the game's data (the REF list read in
  place, the state from C1), the VU / VIF left as the chain would leave them,
  and no send; any chain natmap cannot take is sent as today.
- **C3:** with C2 on, the REF lists are only read by natmap: a native list of
  visible cell indices from `func_00107548` (no REF words) is the last step.

Before C1, a small one: per-batch bounds in the room, so M4 takes a cell when
every batch is inside the z planes (today a cell's whole box: about half the
P3 cells go back to natgrid).

### M4: per-batch bounds (0.0.130)

`gpu_cell` keeps each stub's batch bounds (`sh_sbox`); `kh1_natmap23_cell`
takes a cell whose whole box crosses a z plane when every batch's box is
inside (`bybatch23` counts them), as natgrid tests a batch at a time. Still
left to natgrid: a cell with a batch actually across a plane (its vertices
drawn there with main's near / far / eye clipping), and the sphere-map cells.
Host: `natmap_test` with made-up planes taking only boxes up to 600 wide:
the cells drawn are exactly those whose box, or else every batch's, fits
(the test's own count from the reader's vertices): 24,947 cells, 224 of them
by their batches, on the 180 maps. Log: `natmap=3 M4: ... N cells drawn by
their batches' bounds`.

### M4 on the Vita with per-batch bounds (0.0.130), and the vertex test (0.0.131)

0.0.130's walk: P3 cells drawn from the room ~55–60 % (2,000–3,100 a window),
only **0–23 cells a window by their batches' bounds**; the rest (~1,300–2,450)
left to natgrid, which **replayed** most of them (1,366 of 1,706 in a window):
its test is the batch's bounds *or else its own vertices* (`nd3_verts_in`),
and a batch's corners often leave the planes while its vertices do not.

0.0.131: each stub keeps where its batch's vertices are in the room's CPU copy
(`sh_svert` / `sh_snv`, set as the cell is laid out), and a batch whose box
fails is tested vertex by vertex (`vu1.c kh1_vu1_map23_pts_in`: nd_23's own
arithmetic on the room's positions). A cell is left to natgrid only when a
batch's vertices really cross a plane (natgrid / main's natp23eye / natp23far
clip or move them) or it is a sphere-map cell. Host: `natmap_test` (made-up
planes on the x extent, box and vertices alike) passes on the 180 maps.

**0.0.131 on the Vita (a walk):** P3 cells **drawn from the room ~92–93 %**
(6,400–8,800 of 7,000–9,500 a window), ~1,950–4,300 of them by their
batches' bounds or vertices; the ~430–650 left are **walked**, not replayed
(`natgrid=2: 0 map cells replayed`): they are the cells a plane really cuts
(the walk's nd_23 clips them, main's natp23eye / far). natgrid no longer
replays any P3 cell. 24–30 pictures a second on the walk.

### C1, first part: the set-up tags and the VU state dumped (0.0.132, `natmapc1=N`)

What the native map reads from the VU after a chain's three set-up tags
(`vu1.c grid_ready` / `map_ready` / `map23_ready`): P = vf01–04 and W =
vf13–16 (the chain's matrix: `nd0_mat`, column k of P × W), the I register
(P0's F), vf31 (P0's colour scale) / vf27 (P2 / P3's), the fog's A (vf12.w for
P2, vf30.w for P3) and B (vf31.w), and P3's scroll rows (VU memory from qword
16). The game fills the set-up data in `grideff.c func_00107ec0` (double
buffers `D_0048C308` / `D_0048BFD8` and the others): matrices from its
argument `m`, `D_002BC170`, `D_002BC020`, `D_002BBF60`, `D_002A3F60`, and
vectors from `D_00494BC0` and `D_002A6C10`.

`natmapc1=N` (diagnostic, off by default): at a grid chain's first REF, once
every N chains of its kind, the log gets (`kh1-c1:` lines) each set-up tag's
words, address and data qwords as the game wrote them, then the VU's I,
vi12 / vi13, vf01–31 and VU memory qwords 0–23. Reading those lines ties each
value to a set-up qword (and so to the game's global it was copied from):
C1's map, from which C2 reads the state without running the set-up tags.

### C1, second part: the map, from 0.0.132's log (a walk, `natmapc1=300`)

14 dumps (7 P0, 7 P3; no P2 chain on this walk). Every chain's three set-up
tags are the same in shape:

| tag | VIF | what it does |
| --- | --- | --- |
| 0 (REF, 9 qw) | `STCYCL 1,1; UNPACK V4-32 8 → qw 0` | qw 0–7 from `func_00107ec0`'s first buffer |
| 1 (REF, 42 qw) | `UNPACK V4-32 40 → qw 8`, then `MSCAL 0; BASE 0xA8; OFFSET 0x190` | qw 8–47, then the set-up program |
| 2 (REF, 2 qw) | `UNPACK V4-32 1 +TOPS`, `MSCNT` | the chain's GIF tag, then the program (P0 / P2 / P3) |

Tags 0 and 1 point at the game's set-up buffer: their data is
`func_00107ec0`'s output 8 bytes in (the two VIF words come first, so
`D_0048BFD8` / `D_0048C308` land at qword 0). It alternates between the two
halves with `D_00351BD0`: the dumps show it at two host addresses 0x330 apart,
the distance from `D_0048BFD8` to `D_0048C308`. P0 and P3 chains of the same
frame share it (same addresses, same values); only tag 2 is per chain.

VU memory after the set-up, and where each value is copied from:

| VU memory | `func_00107ec0` copy | game global | what it is (the dumps) |
| --- | --- | --- | --- |
| qw 0–3 | `D_0048BFD8[0]` | its argument `m` = `D_0029B280` (`field.c func_001007e8`) | identity in every dump |
| qw 4–7 | `D_0048BFD8[1]` | `D_002BC170` | qw 4 = (0, 0, 0, **A**), qw 5 = (0, 0, 0, **B**), qw 6 = colour scale (1, 1, 1, 1), qw 7 = 0 |
| qw 8–11 | `D_0048C068[0]` | `D_002BC020` = `D_002BBF20` × `D_002E2700` (`display.c func_00110ba8`) | **W** |
| qw 12–15 | `D_0048C068[1]` | `D_002BBF60` (`display.c func_00110618`: 2048 / 2048 centre, 16,777,000 z range) | **P** |
| qw 16–31 | `D_0048C0E8[0..3]` | `D_002A3F60` (16 entries (u, v, 0, 0)) | P3's **scroll rows** |
| qw 32–35 | `D_0048C1E8` | `D_00494BC0` (`func_00107e10`) | not read by natmap |
| qw 36–39 | `D_0048C228` | `D_002A6C10` (`func_00107e60`'s rotation) | not read by natmap |
| qw 40–47 | (past the buffer) | — | zero |

The registers natmap reads, against that memory (every dump agrees):

| register | P0 | P3 | so, from the game |
| --- | --- | --- | --- |
| vf01–04 | qw 12–15 | qw 12–15 | `D_002BBF60` |
| vf13–16 | qw 8–11 | qw 8–11 | `D_002BC020` |
| I | 255 | 255 | P0's set-up program's `loi 255` (a constant, not in the data) |
| P0 colour scale vf31 | qw 6 | — | `D_002BC170` row 2 |
| P2 / P3 colour scale vf27 | — | qw 6 | `D_002BC170` row 2 |
| fog A: vf30.w (P3), vf12.w (P2, native-plan.md) | — | qw 4.w = −318 | `D_002BC170[0][3]` |
| fog B: vf31.w | — | qw 5.w = 1.146e8 | `D_002BC170[1][3]` |
| scroll rows `grid_rows` (mem 16+) | — | qw 16–31 | `D_002A3F60` |

`D_002BC170`'s fog words come from `display.c func_00110ce0`, each frame
before the matrices: with the camera's fog `n, f, b, t` (`D_002BC0F0.camS`),
A = `((b − t)(n + f) / (n − f) + b + t) / 2` (`[3]`) and
B = `n f (t − b) / (n − f)` (`[7]`). The same function moves the scroll rows:
`D_002A3F60[i].uv += D_002A4060[i].uv × D_002BBDFC`, wrapped past 1. In the
dumps the scroll rows change between frames and the fog, colour scale and `m`
do not.

**What this gives C2:** everything natmap reads after the set-up tags is in
the game's memory before `func_00106db0` sends the chain: P and W from
`D_002BBF60` / `D_002BC020`, A / B / the colour scale from `D_002BC170`, the
scroll rows from `D_002A3F60`. The cleanest reading is `func_00107ec0`'s
buffer itself (the half `D_00351BD0` names), which also holds `m`. The only
constant is P0's F, 255. Still to check: P2's chains (none on this walk;
native-plan.md says its set-up reads A / B from the same qw 4 / 5), and a
room whose `m` is not the identity.

### C2, first step: the chain's state from the game's data (0.0.133, `natmapc2`)

C2 goes in small steps, as M3 / M4 did:

1. **This step:** the state natmap draws a chain with (the folded matrix, the
   z planes' test matrix, P0's F, the colour scale that keys the room, the
   fog's A / B and P3's scroll rows) taken from the game's set-up data (C1's
   map) instead of the VU's registers. The set-up tags are still walked, so
   the two can be compared on every chain.
2. **Next:** a chain whose every cell natmap draws is not walked at all
   (no set-up tags through VIF / VU1, no REF walk); what the walk leaves
   behind (VU qw 0–47, qw48's template, STCYCL) is written directly.
3. **Then C3:** the visible cells' indices in place of the REF words.

What this step adds:
- `natmap.c kh1_natmap_setup`: a grid chain's tags 0 / 1 read in place, only
  in C1's shape (REF 9 qw `STCYCL 1,1; UNPACK V4-32 8 → qw 0`, REF 42 qw
  `STCYCL 1,1; UNPACK V4-32 40 → qw 8`): the 48 qwords the VU would hold.
  Any other shape: the VU's registers as before (counted).
- `vu1.c kh1_vu1_grid_game` / `kh1_vu1_c2` (config `natmapc2`, host
  `KH1_HOST_NATMAPC2`):
  - **1:** `grid_ready` checks each value against the VU (P vf01–04 = qw 12–15,
    W vf13–16 = qw 8–11, P0's I = 255, the colour scale vf31 / vf27 = qw 6,
    A vf30.w / vf12.w = qw 4.w, B vf31.w = qw 5.w, P3's rows VU qw 16–31).
  - **2:** the same check, and `grid_ready`, `map_ready`, `map23_ready` and
    `map23_pts_in` take the state from the game's data (`nd0_mat_of` /
    `nd3_box_mat_of`: the same arithmetic as before, on the given rows).
- **Log:** `natmapc2=N: P0 / P2 / P3 chains checked, differing (what), state
  from the game, no game data, set-up not C1's shape`.
- **Host:** `natmap_test`'s set-up test (C1's shape read past the VIF words;
  another unpack, a CNT set-up tag, a chain without cells refused).

Expected on the Vita with `natmapc2=2`: differing 0 on every kind, and the
same image. The gain comes in the next step, when the set-up and REF walk go.

### C2 step 1 on the Vita (0.0.133, `natmap=3 natmapc2=2`, a walk)

Over the whole log (~4 minutes, merged with main #76–#78):

| | P0 | P2 | P3 |
| --- | --- | --- | --- |
| chains checked | 4,712 | 0 (none on this walk) | 104,685 |
| differing from the VU | **0** | — | **0** |
| state taken from the game's data | 4,712 | — | 104,685 |
| set-up not in C1's shape | 0 | — | 0 |

Every value natmap draws with (P, W, P0's F, the colour scale, the fog's A / B, P3's scroll rows) equals, bit for bit, what the set-up tags leave in the VU, on every chain. Drawn with the game's state the image is the same (the user's walk). M4 as before: P3 cells drawn from the room ~92–95 %. Still open: P2 (no P2 chain on this route) and a room with `m` not the identity.

So the set-up tags are not needed for the native draw. Step 2 can stop sending them through VIF / VU1 for a chain natmap draws whole.

### C2 step 2: the set-up without the walk or the VU program (0.0.134, `natmapc2=3` / `4`, `natsetup`)

**What the set-up program does** (read from the translation of the user's own programs; the same in P0, P2 and P3 but
for the registers they keep): `MSCAL 0` loads W (qw 8–11) into vf25–28, the game's `m` (qw 0–3) into vf17–20 and P
(qw 12–15) into vf01–04, and **folds W × m into vf13–16** with a MUL / MADD chain (the ACC and the last MAC flag left as
it leaves them). Then P0 loads the colour scale (qw 6) into vf31 and I = 255. P2 sets I = 255, A (qw 4) into vf12, B
(qw 5) into vf31 and the colour scale into vf27. P3 does the same but puts A into vf30, and leaves I alone. vi14 = 0x400,
vi01 the subroutine's return, and the PC the chain's tag 2 MSCNT continues from (7 for P0, 8 for P2 / P3: it copies
the GIF tag at TOPS into vf29 and qw 48). 33 / 34 pairs, no stalls.

So C1's "W = qw 8–11" held only because `m` was the identity on every dump: C2's state now folds W with `m` the way the
program does (`vu1.c c2_w`), and its check compares vf13–16 with that.

**This step:**
- `vu1_nat.h nat_map_setup` (`natsetup=1`): P0 / P2 / P3's `MSCAL 0` run as C, the same arithmetic as the translation
  (`vu_opbl` / `vu_opbel`, the scalar form where NEON answers 0); `nat_run` takes P2 and P3 now (their set-up only).
- `vu1.c kh1_vu1_map_setup`: a chain's tags 0 / 1 as VIF1 takes them without the walk's decode: STCYCL 1,1, the 48
  qwords copied into VU memory, then tag 1's six codes (MSCAL 0, BASE, OFFSET, NOPs), read and checked by
  `kh1_natmap_setup` (any code that would take data words: refused).
- `natmapc2=3` (check): on a copy of the VIF1 / VU1 state (`kh1_vif1_keep`), then tags 0 / 1 walked as before with the
  translated set-up, and the two whole states compared before tag 2 (VU memory, VF / VI, ACC, the held unpacks, MAC,
  TPC, TOPS / DBF, STCYCL, BASE / OFFSET...). `natmapc2=4`: tags 0 / 1 not walked; the walk starts at tag 2.
- Log: `natmapc2=N step 2: set-ups taken natively (refused); checked against the walk, differing (first: what);
  natsetup: set-up programs run as C`.

Not part of this step: tag 2 (the GIF tag and the MSCNT) is still walked, as are the REFs natmap does not draw.

**0.0.134 on the Vita (`natmapc2=3 natsetup=1`, a walk):** every grid chain's set-up done natively on a copy and
compared with the walk's (the translated program): P0 44–57 and P3 44–57 chains a window, **differing 0** in every
window (VU memory, registers, ACC, MAC, PC, TOPS, VIF registers). The game-data state, now with W folded with `m`:
differing 0. Image the same.

Found there: program 2's set-up (P2) runs ~150–185 times a window outside the grid chains (other VIF1 chains use the
same program), so `natsetup=1` already runs those as C, where the walk's check does not see them. `natsetup=2` (0.0.135)
compares every map program's set-up with the translation wherever it is sent (`vu1.c start_run`, `nat_check`, the
translation's result kept); the step 2 log line counts them.

### The order after C2 (agreed 2026-11-13)

1. **Finish C2:** 0.0.135 (`natmapc2=4 natsetup=2`): tags 0 / 1 not walked, every map program's set-up compared with
   the translation.
2. **The map's textures natively:** natmap still sends each draw group's DIRECT texture packet through the GS path
   (the GS worker uploads it into its GS memory model, decodes it, and validates it at each lookup). The textures are
   in the same map files the room is built from (about 13 texture pages a map): decode them once when the room is
   built, keep them on the GPU, and draw the room's groups with them. This is the map's part of native-plan.md stage 7's
   open item 1 ("keying textures by their source"). Object textures and renderer B's CLUTs stay with main's sessions.
3. **C3:** the visible cells' indices in place of the REF words.

### C2 step 2 on the Vita (0.0.135, `natmapc2=4 natsetup=2`, a walk)

Every grid chain's tags 0 / 1 taken natively (P0 20–60, P3 20–61 a window; refused 0): the walk starts at tag 2.
Every map program's set-up run as C and compared with the translation from the same state: **differing 0** (P0 and
P3; no P2 set-up on this walk). The game-data state: differing 0. M4 as before (P3 ~96 % of cells from the room).
So a grid chain's set-up no longer goes through VIF1's decode or the VU program. Left of the chain in the emulation:
tag 2 (the GIF tag into TOPS and the MSCNT that copies it to qw 48) and the REFs natmap does not draw.
The config goes back to `natsetup=1` (the compare runs the translation too).

## The map's textures natively (design, 2026-11-13)

**What happens now** (the code and 0.0.135's log):
- A map batch group's texture is only GS state: its DIRECT holds `TEX0_2` + `CLAMP_2` (dh00_03: 45 distinct TEX0_2, CLD 1:
  each write loads the CLUT from CBP 0x3E00–0x3F00). The images themselves reach GS memory elsewhere (the room's upload,
  the far meshes' inline IMAGEs): the atlases are PSMT4 / PSMT8 / PSMT8H / CT32, 512×256 or 256×256.
- natmap hands each group's DIRECT to the walk's `ng_direct`, so per group the GS worker writes the registers, loads the
  CLUT from its GS memory model, and at the draw looks the texture up in the texture cache, which validates it against
  GS memory (stamps, versions, signatures) before the GPU thread binds it.
- 0.0.135, one 2 s window on the island: the worker's texture lookups 2,899 (89 ms) and CLUT loads 3,681 (25 ms); natmap's
  DIRECT groups are ~1,500–2,000 (P0) plus P3's texture changes (~1,500–3,600), so most of those are the map's.

**The steps:**
1. **T1, diagnostic:** on the worker, the lookups and CLUT loads that come from natmap's DIRECTs counted apart (count
   and ms), and for each of the room's texture states: is the texture one texsrc binding (and is its source inside the
   map file's buffer, i.e. the room's upload by reference), and did its pages or its CLUT's change while the room was
   shown (animated textures, palette cycling). That decides T2's source and how often a texture must be taken again.
2. **T2, the room's textures:** each texture state natmap builds (TEX0 / CLAMP / the CLUT) gets an entry made once,
   from the map file's bytes where T1 shows they come from there (else from GS memory once), held on the GPU for the
   room's life and taken again only when its pages change.
3. **T3, drawn with them:** natmap's groups bind their entry directly; their DIRECT is not sent to the worker, and only
   the GS state the walk would leave (the last TEX0_2 / CLAMP_2, the CLUT) is written at the chain's end, as nm_tail
   does for the GIF state now. With a check mode: the entry's texels against the texture cache's for the same state.

### T1: the map's texture traffic on the worker (0.0.136, `natmapt1=1`, diagnostic)

- `dmawalk.c nm_direct_cb`: natmap's DIRECTs (P0's groups, M4's texture changes, the chain's tail state) go through
  the walk's `ng_direct` between two mark ops on the GS queue (`pipes.c kh1_pipes_t1_mark`).
- `pipes.c`: a CLUT load between the marks is the map's (count, repeats left out, time); at the closing mark the
  context 2 TEX0 is the map's, and a texture lookup of that TEX0 is the map's (count, how many decoded, time).
- The room's map textures (one entry a TEX0, reset when natgrid's generation moves): its lookups, how many decoded
  (its pages changed since the cache's entry), and the texsrc binding that is exactly that texture, if any (its source
  address and bytes), against the cells' address range (`natmap.c kh1_natmap_cells_lo / hi`).
- Log: `natmapt1=1: the map's CLUT loads, texture lookups (decoded), ms; the room's map textures N: bound to one
  source B (near the cells I), decoded again while shown E` and the first six textures (TEX0, lookups, decodes, source).
- Host `KH1_HOST_NATMAPT1`.

**T1 on the Vita (0.0.136, `natmapt1=1`, a walk on the island, per 2 s window):**

| | the map's | the worker's, all |
| --- | --- | --- |
| CLUT loads | 3,058–4,478 (29–42 ms) | 10,597–13,273 (110–126 ms) |
| texture lookups | 3,176–4,582 (34–48 ms), **0 decoded** | 9,380–10,360 (146–159 ms) |

- The map is about a third of the worker's texture traffic: ~70–90 ms a window, every one a cache hit (no decode
  while walking), every CLUT load but a few a real load (CLD 1 on each TEX0_2 write).
- **52 map textures** in the room (TEX0 with CBP 0x3E00-0x3F00, CLD 1); their decodes are their first sightings only:
  the pages and palettes do not change while the room is shown.
- **None is one texsrc binding**: the room's images were not uploaded by reference from a game buffer that still holds
  them (or their blocks were stored since), so the texture cache cannot name a source in the map file for them.

So T2 can take each map texture **once, from GS memory, at its first sighting in the room** (it is static there), and
keep it for the room's life; reading it from the map file instead needs the room's upload found first (where in the
file each TBP's image comes from). T3's gain on the worker is ~70–90 ms a window (the map's CLUT loads and lookups),
plus the DIRECTs' register writes.

**T2 against the code (2026-11-14, before writing it).** The texture cache already does what T2 described: a map
texture is decoded once (its first sighting) and after that every lookup is a stamp hit on the hinted slot, which reads
no texel (texcache.c `kh1_texcache_get`'s first branch). T1's "0 decoded" is that. So a second, map-only cache would
save nothing. What the ~70–90 ms a window is made of: per texture change, the A+D writes, the CLUT load (`pipes.c on_clut`:
the palette read out of the GS memory model and converted, `pal_get`, an `r_clut` op), the lookup's stamp and ops, and
`pal_of` reading the CLUT entries again for the draw. Taking those out (T3) means not loading the CLUT into the GS
model's CLUT buffer for map draws; but that buffer is state other draws can read (a later `CLD 0` TEX0 reuses whatever
was loaded last), so the loads it skips must be replayed lazily for whatever reads it next, inside the GS worker's
texture and palette code (main's area).

## C3: the chain's tag 2 natively (0.0.137, `natmapc2=5`)

**C3 as first planned** (a list of visible cell indices from the game's cull in place of the REF words) is put aside:
the indices exist only inside `grideff.c func_00107548` (an override of game code to emit them), and with
`D_002BC0A8.flags_3.b2` the lists are z-sorted (`func_001072c0` / `func_001073f0`), so a REF list is not in index order
anyway; natmap's lookup by the REF's address is a small part of its per-cell time. What still went through the
emulation in a chain natmap draws whole was **tag 2**: `STCYCL 1,1; UNPACK V4-32 1 +TOPS` (the chain's GIF tag) and
`MSCNT`, which runs the program's entry (P0 from 007, P2 / P3 from 008: vi01 = TOP, vf29 = the GIF tag at TOP, qw 48 =
vf29, then the draw entry 00c / 00d; 5 pairs, 8 cycles).

- `vu1_nat.h nat_map_setup` (natsetup=1) runs that entry as C too; `natsetup=2` compares it with the translation as it
  does the set-up.
- `natmap.c kh1_natmap_setup` also reads tag 2's eight words (only that shape; else 0).
- `vu1.c kh1_vu1_map_tag2`: the eight words through the same VIF1 calls the walk makes (the unpack, the natchain
  hold or flush, the MSCNT's start), without the walk's decode. `natmapc2=5`: after tags 0 / 1, tag 2 too; the walk
  starts at the first cell. A chain whose cells natmap all draws then goes through no VIF decode and no translated VU code.
- Log: the step 2 line's `C3: tag 2 taken natively, MSCNT entries run as C`.

### C3 on the Vita (0.0.137, `natmapc2=5 natsetup=2`, a walk)

Every grid chain's tag 2 taken natively (P0 39–60, P3 39–60 a window; set-ups the same, refused 0): a chain natmap
draws whole goes through no VIF decode and no translated VU code. The MSCNT entries run as C (P0 / P3 the map's, P2
69–172 a window from other chains), each compared with the translation: **one difference in ~3,000** (P3 from 008, at
frame ~2,950), and it was the pair count (`nat_check` stops at the first thing that differs, so whether the registers
differed too is not known). The game-data state: differing 0. P3 cells from the room ~95 %.
0.0.138 prints such a difference in full (both pair and cycle counts, TOP, the translation's TPC, `tr_lost`, and
whether the registers and memory differ too), and the log's natsetup differences are per window now (0.0.137 printed
the running total).

### C3 on the Vita again (0.0.138): the one difference explained

The one difference came back once (P3 from 008), now printed in full: `pairs native 4294851976 translation 5, cycles
native 4294847334 translation 8 ... registers / memory the same`. The native side's counts went *down* by ~115,000
during the run: the watchdog's `kh1_vu1_stats` zeroed the VU's counters (`st`) on its own thread while `nat_check`
had them saved, so the native run's delta wrapped. A race of the counters the check compares, not of the run: the
registers and memory were the same, and every other compare in both runs (~5,000) matched. So the set-up and the MSCNT
entry as C are taken as checked, and the config goes back to `natsetup=1` with `natmapc2=5`: a map chain natmap draws
whole is now out of the VIF / VU emulation.

## The cells natmap leaves (2026-11-14)

What 0.0.138's log says about the ~5–8 % of P3 cells natmap does not draw (a batch whose vertices cross a z plane):
they are already drawn by native C, not by the VU program. The walk feeds their batches to `nd_23`, and main's
clipper draws them (`natp23eye=1: P3 992 batches drawn with a vertex behind the eye`, `natvb3=1: ... 601 found but
drawn by the CPU (a vertex outside the z planes)`, **0 handed back**, `natp23diag` 0 given back). What is still the
emulation for them is the way there: the walk's word-by-word decode of each cell's VIF stream (its codes, unpacks and
DIRECTs) into the VIF1 calls that hold the unpacks for `nd_23`.

0.0.139 times them on the game thread (`natmap cells left: replayed by natgrid N (ms), walked N (ms)`), with
`natsetup=1` (no doubled compare), to see whether taking that decode out is worth it: natmap would hand each batch's
unpacks (it read them when it built the room) straight to the same VIF1 calls, as C2 / C3 did for the set-up.

**0.0.139 on the Vita (`natsetup=1`, a walk, per 2 s window):** the cells natmap left were all walked (natgrid replayed
0): **200–500 cells, 27–111 ms** on the game thread, ~0.15–0.25 ms a cell. That is most of what P3's grid chains cost
now (their whole time 19–535 ms a window, swinging with the view). A walked cell is not only its decode: every batch of
it goes through `nd_23` (natvb3's lookup, then the CPU build with main's clipping for the ones a plane cuts), and a cell
is walked whole when *one* of its batches crosses a plane. Threads: game 1.55–1.70 s, gs worker 1.08–1.19 s, **gpu
1.88–1.93 s** (still the limit); ~26–28 pictures a second on this walk.

**Next (C4, design):** per batch instead of per cell. natmap draws a crossing cell's inside batches from the room, and
hands only the batches a plane cuts to `nd_23`, fed straight from the unpacks it read when it built the room (each
batch's `STCYCL`, unpacks and `MSCNT` through the VIF1 calls, as C2 / C3 do for the set-up), in the cell's order (the
room's run flushed before each one, the texture state of the batch's DIRECT kept). The walk then decodes no map cell.

### C4: cut cells drawn batch by batch (0.0.140, `natmapc4=1`)

- `natmap.c kh1_natmap_cell` keeps each batch's own words in its cell's stream (`w0`, from after the previous MSCNT or
  DIRECT, to `w1`, after its MSCNT) and the STCYCL its MSCNT finds (`clwl`); `gpu_cell` keeps them per stub.
- `kh1_natmap23_cell`: a cell whose bounds cross a plane is tested batch by batch as before; with `natmapc4=1`, instead
  of leaving the whole cell to the walk when a batch is cut, it draws the inside batches from the room and, at each cut
  batch (in the cell's order: the room's run handed over first, the group's DIRECT already sent), calls
  `kh1_natmap_walk_words`: `dmawalk.c nm_walk_words` walks that batch's STCYCL and own words alone (unpacks handed on in
  one run, so natchain holds them), and its MSCNT runs `nd_23` with main's clipping as before. Cells are still left
  whole for a sphere-map cell, a cell not laid out, or a cut batch past the first 1,024.
- Log: `natmap cells left: ...; natmapc4=1: cells drawn batch by batch N, cut batches walked in them N`.
- Host: `natmap_test`'s C4 section (planes taking boxes up to 600 wide): every non-sphere cell drawn, each cut batch's
  walked words exactly its own (offset, count, STCYCL, ending on its MSCNT), the stubs before it handed over first.
  al00_01: 222 cells, 221 batches walked, 4 stubs; di00_03: 652 / 603 / 133; dh00_03 (Destiny Islands): 535 / 510 / 124.

**C4 on the Vita (0.0.140, `natmapc4=1`, a walk, per 2 s window):** cells left whole to the walk **0** (0.0.139:
200–500, 27–111 ms); 122–293 cells drawn batch by batch, 177–482 cut batches walked in them (nd_23's clipping). M4's
line: P3 cells drawn from the room **100 %** (e.g. 7,654 of 7,654). P3's grid chains 35–132 ms a window. Threads:
game 1.50–1.57 s (0.0.139: 1.55–1.70), gs worker 1.21–1.28 s, **gpu 1.96–1.99 s: 100 %, the limit**. The map's
cells no longer go through the walk's decode; what the walk still does in a map chain is the cut batches' own words.

**C4 broken on the Vita, then fixed (2026-11-15 / 16):** on the Vita (0.0.148–0.0.151, Destiny Islands)
it breaks the GS memory model: the indexed textures (the sky, Sora, Heartless, the HUD's map) drawn as noise, their GS
pages marked drawn by a target, so read out of GS memory each frame as loose textures (~1.2–1.5 s a 2 s window on the
graphics thread, 7–12 FPS). Bisected by config on the user's runs: natmap=0 right; natmap=3 alone right; with
natmapc2=5 natsetup=1 right; natmapc4=1 broken with C3 on or off (natmapc2=4). The host's natmap_test checks each cut
batch's words are exactly its own, so the cause is in what walking those words alone does to the VIF / VU1 / GS
state. **Found and fixed on main (a6f301c, PR 99's review):** a batch is UNPACK, STCYCL, UNPACKs, DIRECT, MSCNT, and the
words started after the DIRECT, so a cut batch was walked as its MSCNT alone, with none of its vertices; both runs are
walked now and C4 is on by default again.

## Closed (2026-11-15): the native map on by default

C2 (the chain's state from the game's data, the set-up natively), C3 (tag 2 natively) and C4 (cut cells batch by
batch) are validated on the Vita (0.0.133–0.0.140) and on by default in code with M4: `natmap=3 natmapc2=5 natsetup=1
natmapc4=1` (C4 broken on the Vita and fixed on main since: above). The map's textures (T1 measured, T2 found redundant with the texture cache, T3 not done: it needs the GS
model's CLUT buffer replayed for later readers, main's GS worker code) and the original C3 (cell indices from the
game's cull instead of REF words) are not part of it. Open: P2 never met on the routes tested (its set-up as C is
written, not checked on the Vita); sphere-map cells still walked.

### Step 3 checked again on the Vita (0.0.162, `drawstat=1`, Destiny Islands' heavy view, 2026-11-16)

25 windows with 4-5 shadows a picture. In one, 17,244 draws over 40 frames (431 a frame, 16,124 of them native):

- **The map is already at one op per texture state.** `natjc`: 7,303 map ops, all 7,303 from kept lists (48,780 runs
  with no join), 0 no room. `natmap`: 40 P0 chains, 6,560 cells native, 1,720 payloads (one per texture state).
- **Why neighbouring draws stay apart**, the first difference: texture 7,000, matrices 6,402, kind 2,720, pipeline
  380, palette 120, a kept list 82. **Sorting by material between barriers** would give 16,844 draws (421 a frame)
  against 17,244: -2.3%. No draw-count gain left on the map side, and none from reordering.
- **The matrices' 6,402 are the native objects' draws that differ only in their matrices**: `together at most 64 /
  96 / 128 / more: 6,402 / 0 / 0 / 0`. Each such pair would fit in one draw if a native draw read 64 matrices instead
  of 32 (natdraw.h `KH1_NAT_MATS`, u_m's 128 rows). That is the one large draw-count lever left on the graphics
  thread, about a third of the frame's draws. It is renderer B's draws, through cmdbuf.c's joins.

### 64 matrices a native draw (`KH1_NAT_MATS` 32 -> 64, 2026-11-16, VPK 0.0.163)

Built on the result above. A native draw now reads up to 64 matrices: natdraw.h's `KH1_NAT_MATS`, the native vertex
shaders' `u_m[256]` (shadergen.c), the stand-in's uniform buffer. Every other use sizes itself from the constant:
cmdbuf.c's joins, natvb's homes (which wrap at it), vitagl.c's per-program locations and matrix copies, pipes.c's
buffers, drawstat.

- **64 is the ceiling.** A vertex's matrix index is a byte whose bit 7 (z left to the GPU's clip) and bit 6
  (`KH1_NAT_MI_TOP`) are flags, so it can name 0-63. `home + nmat <= KH1_NAT_MATS` already keeps every index there.
- **vitaGL fork: the uniform ring 2 -> 4 MiB** (`UNIFORM_CIRCULAR_POOL_SIZE`, source/utils/gxm_utils.c, now `#ifndef`
  guarded). The ring is not fenced, and every draw that uploads reserves its program's whole default buffer: 4 KiB for
  a native program now, 2.2 KiB before. At the heavy view's ~10,300 uploads a window that is ~1.2 MiB a picture in
  flight before the joins, past 2 MiB with two pictures in flight. 4 MiB keeps it inside. The change is in the
  submodule's working tree, to commit on a fork branch (AGENTS.md); `make deps` rebuilds the library.
- **P12's cached lit runs**: a run of one 256-qword unpack can no longer pass the limit (at most 1 + 2 x 31 matrices),
  so the natvb12 "too big" path is unreachable. All such runs cache now, where ~16% did not fit 32 (0.0.42's log).
- **Tests:** cmdbuf_test's natjoin case and vu1p12vb_test's too-big requirement were written for 32; both now read the
  constant. The whole port selftest passes.
- **The host stand-in's pictures** (Destiny Islands from the title by `di_jump`, PT-BR build, a picture every 100 frames
  from 5,200 to 6,800): the display's, the 3D target's and the slot's 48 hashes are **identical** to the 32-matrix
  build's. The joins change how many draws carry the same triangles, not a pixel.
- **0.0.163 on the Vita (one run, no fight):** clean (no skipped draw, no uniform-ring outage, nothing seen wrong), but
  the joins fell. In the five-shadow stretch, per window against 0.0.162: cached runs joined 8,180 -> 2,135, refused
  for room 380 -> 2,900, draws 15,738 -> 18,784, 19.4 -> 19.3 pictures/s. The room was the recorder's own uniform ring
  (ring.h `KH1_RING_UNIFORM_BYTES`, 512 KiB a frame): a joined draw's matrices, the homes' gaps zero-filled, now take
  up to 4 KiB in it. **0.0.164: 2 MiB a frame** (main memory, three frames; nothing more is copied: a draw copies its
  own rows). ring_test asks for at least the 8,192 slots now; the suite passes. Its Vita run is owed.
- **0.0.164 on the Vita (one run, with a fight):** the joins work again. In the five-shadow stretch (10 windows)
  cached runs joined 15,988 a window against 7,853 at 32 (0.0.162), with 20.7 against 19.4 pictures/s. But the GPU
  thread read the same (1,754 against 1,747 ms) and the draws did not fall (16,226 against 15,738). In the four-shadow
  stretch it read 22.4 against 24.4. The routes differ, so none of it is a measure. ~3,600 joins a window are still
  refused for room, by a check not yet named.
- **The A/B switch** (0.0.165): `natmats=N` (config; host `KH1_HOST_NATMATS`; 4 to `KH1_NAT_MATS`, default 64) bounds
  the matrices a native draw may gather: the joins in cmdbuf.c, natvb's homes' wrap and P12's lit entries in natdraw.c.
  The shaders keep `u_m[256]`. `natmats=32` behaves as the builds before 0.0.163 did. The `natvbjoin` watchdog line
  names the value. The pair `natmats=64` / `natmats=32` on one build and one route is what decides the default.
- **The pair on the Vita (0.0.165, one run each, the same route with a fight; ms of a 2 s window):**

  | shadows | windows (64 / 32) | pictures/s | GPU thread | its recording | draws a window | draw ms | runs joined |
  | --- | --- | --- | --- | --- | --- | --- | --- |
  | 1 | 4 / 3 | 27.4 / 24.9 | 1,104 / 1,408 | 322 / 466 | 5,944 / 8,358 | 127 / 163 | 584 / 435 |
  | 2 | 12 / 8 | 26.5 / 27.9 | 1,354 / 1,220 | 486 / 465 | 10,038 / 10,017 | 210 / 209 | 7,206 / 4,656 |
  | 3 | 9 / 6 | 27.5 / 25.3 | 1,487 / 1,579 | 630 / 690 | 13,178 / 15,231 | 276 / 302 | 4,398 / 11,239 |
  | 4 | 15 / 14 | 23.7 / 24.2 | 1,605 / 1,611 | 711 / 687 | 13,263 / 14,052 | 290 / 292 | 17,029 / 8,153 |
  | 5 | 16 / 14 | 21.3 / 21.2 | 1,661 / 1,700 | 742 / 738 | 13,940 / 15,018 | 303 / 315 | 18,783 / 8,586 |

  - Fewer draws in every busy stretch: -7% with five shadows, -6% with four, -13% with three.
  - The GPU thread is lighter in the heaviest one, by 39 ms a window.
  - Pictures/s within a run's spread in the busy stretches. The one-shadow stretch, with 3-4 windows, is too small to
    read.
  - No uniform-ring outage in either run. Texture skips 16 against 4, the #112 pattern; the routes' load differs.
  - **Decision: `natmats=64` stays the default.** It takes draws and some graphics-thread time off with the same picture;
    it is not a picture-rate gain by itself in this stretch.

## P2 grouped by texture state (`natp2sort=1`, #156, 2026-11-17)

**What 0.0.169 showed.** In the 100 Acre Wood (world 6, room 7, `po00_*`) the GPU thread was busy 1,990–1,997 ms of
every 2 s window, at 13–15 pictures/s. The 3D pass had ~950 draws a picture, almost all the map's P2 (fogged mesh A):
`grid chains: P2 25,152 batches, 20,608 textures` a window, `natvb boundary: CLUT 25,575`, `natjoin=1: 0 joined`.
P2 is the one chain the routes measured before never met (Destiny Islands and Traverse Town send none).

**Why the batches did not join.** M4 (`kh1_natmap23_cell`) hands P2 over as it hands P3: in the game's order, a DIRECT
(TEX0_2 / CLAMP_2, CLD 1, so a CLUT load) at each change and a new run after it. That order is the translucent layer's
rule (P3, PRIM with ABE). In P2's maps the batches of a cell take turns between a few atlases and REGION_CLAMP windows,
so the texture state changes at almost every batch (po00_07: 853 mesh A batches, 683 DIRECTs, 19 distinct contents).
Every batch is then its own DIRECT, CLUT load, texture lookup, map op and draw; the recorder cannot join draws whose
texture or palette differ.

**P2 is opaque.** `amesh_survey.py` on the map files: mesh A's batch PRIM is `TRISTRIP|IIP|TME|FGE|CTXT2` on every
batch (no ABE; the shadow mode already gathered P2 by material for that reason). Its order does not change the picture,
as P0's does not (`kh1_natmap_draw` groups P0 by DIRECT since M3b).

**The change.** With `natp2sort=1` (config, the default; host `KH1_HOST_NATP2SORT`), a P2 cell `kh1_natmap23_cell`
takes is held (its batches' stub numbers, in the game's order; a cut batch, C4, held with its cell's words), and
`kh1_natmap23_flush` (natgrid's flush: the chain's end, or before natgrid or the walk takes anything in it) hands the
held batches over grouped by DIRECT, a stable counting sort: each distinct DIRECT once, its batches as runs of up to
`kh1_vu1_map23_max` stubs, a cut batch walked in its group (the run before it first, nd_23 clips it as before). The
group of the last batch held goes last, so the last DIRECT and the last batch are the ones the walk would leave; STCYCL
is set again as the last cell left it. `natp2sort=0` is the game's order as before. The watchdog's `natmap=3 M4` line
adds `natp2sort=N: P2 flushes, DIRECT groups, batches from the room, cut ones walked in their group`; the `grid chains`
line's P2 textures are the DIRECTs the flushes sent.

**Host (`natmap_test`, the user's maps, never committed).** Each map's mesh A cells as one P2 chain, in a room of its
own: every batch handed over once, each after a DIRECT with its own batch's content, one DIRECT per distinct content,
the chain's last batch and its DIRECT last; with planes taking boxes up to 600 wide, every cut batch walked after its
own group's DIRECT. All checks pass on po00_01–09, dh00_03, di00_03, al00_01, tw00_01. DIRECTs a chain (one chain of
the whole map, no planes):

| map | game's order | grouped | payloads grouped |
| --- | --- | --- | --- |
| po00_07 | 524 | 19 | 23 |
| po00_06 | 1,887 | 23 | 42 |
| po00_02 | 1,118 | 109 | 116 |
| po00_04 | 1,283 | 22 | 32 |
| dh00_03 | 604 | 45 | 52 |

**Found in Vita3K (0.1.1560), fixed in 0.1.1561.** The first Vita3K run crashed in `p2_flush` a few frames after
arriving in room 7: M4's held run (`m23_run` / `m23_tw` and the flush's pointer array) was 256 stubs long, while
`kh1_vu1_map23_max()` is 2,035 on the Vita. In the game's order a texture change ended every P2 run long before 256;
grouped, a run of one texture state passes it and wrote over the statics after the arrays. The arrays are 2,048 now and
the limit is clamped to them (`m23_max`). natmap_test's P2 section now runs with the Vita's limit: on the old code it
fails (po00_06: 440 stubs wrong), on the new one all 13 maps pass.

**Vita3K (0.1.1561, `tt_vita.txt goto=6,7,0 frames=5600 hold=4000,4600,5300 drawstat=1`, Vita3K's card, the jump at
frame 2,867).** Per picture over the windows in room 7 (one P2 chain a picture):

| run | pictures | P2 batches | P2 DIRECTs | 3D draws |
| --- | --- | --- | --- | --- |
| `natp2sort=0` | 1,286 | 720 | 601 | 862 |
| `natp2sort=1` | 1,250 | 733 | 17.2 | 334 |
| `natp2sort=1` again | 1,265 | 728 | 17.1 | 330 |

- Draws a picture **-61%** (862 -> ~332). In the stretches where the view stays put: ~540 -> ~180-190.
- What is left (drawstat in a heavy window, 286 draws a frame): split by texture 17,855 (most are P3, mesh B, translucent
  and kept in the game's order: 14,579 texture changes a window, ~240 a picture) and by matrices 9,295 (renderer B's
  objects). P2 is no longer among them.
- Window captures at the holds (`pngcmp.py`, title bar and FPS counter masked): frames 4,600 and 5,300 **identical**
  between `natp2sort=1` and `0`; at 4,000 only a ~140 x 220 box differs (Tigger moving), and the two `natp2sort=1` runs
  differ there as much as on / off do.
- Every run reached `5600 frames: stop`; no guest memory fault in Vita3K's output.
- Vita3K's timing is not the console's: the GPU thread's slack is for the Vita pair to show.

**Vita (0.1.1561, 2026-11-18, `hw_run.sh 2400 frames=7600 renderer=native goto=6,7,0 drawstat=1`, `tt_vita.txt`).**
The pad script reaches room 7 at frame 2,895 and leaves for room 10 at 4,175; it gives the game one frame a picture, so
both runs walk the same route by game frame. Over the 2 s windows from frame 3,165 to 4,100 (the heaviest stretch from
~3,750):

| run | stretch | time | pictures/s | draws a picture | GPU thread, ms of 2,000 | game thread, ms of 2,000 |
| --- | --- | --- | --- | --- | --- | --- |
| `natp2sort=0` | route | 38 s | 13.5 | 952 | 1,950 | 968 |
| `natp2sort=1` | route | 20 s | **23.6** | **401** | 1,728 | 1,466 |
| `natp2sort=0` | heaviest | 22 s | 8.5 | 1,574 | 1,957 | 810 |
| `natp2sort=1` | heaviest | 10 s | **18.5** | **642** | 1,899 | 1,452 |

- The off run's 952 draws a picture is the issue's ~950: the console sees what Vita3K showed.
- The route takes half the time; the picture rate is **+75%** over it and **+118%** in its heaviest stretch.
- P2's DIRECTs: ~23 a picture (40-855 groups a window), from one per batch.
- The GPU thread still fills its windows in the heaviest views (vblank wait 0), so it is still the limit there; the
  game thread now gets nearly twice the time. What is left is P3's texture changes and renderer B's matrices (above).
- No `shot=` pictures: the shot frames (7,401 / 7,441) come after the script leaves room 7. The picture check is
  Vita3K's above.

## The 100 Acre Wood's mini game: joined draws whose base moves back (`natvbreb=1`, #214, 2026-11-20)

**What 0.8.226 showed.** The owner's hand-played run (`runtime/hw-manual-20261119-tt/kh1.log`, world 6 room 7 from
frame 8,336, entrance 9: Pooh's event, then the mini game with the **Hit** command) runs at 25-29 pictures/s with the
GPU thread the limit: in the window at frame 11,541 it is busy 1,993 ms of 2,004, 992 ms recording and 1,014 ms
submitting 53 pictures. The submit is the draws: `gpu ops` has 24,182 draws in 419 ms and 572 scene begins in 183 ms,
~456 draws a picture. The recording's largest part is the native draws (`r_nat_dir`, 671 ms: joins 232, batcher and
new commands 208, the matrices' fold 94).

**Why the draws stay apart.** The same window's `natvbjoin` line: 9,081 cached runs joined into the draw before, and
not joined 11,287 after another command (the CLUT boundary: `natvb CLUT boundary` 11,176 with another palette slot and
none otherwise state-compatible, so another texture state), 244 another state, 281 a home before the draw's matrices'
end and **8,270 "no room", all of them "an entry before the draw's or too far after it"**. Those are runs with the same
state and matrices that fit (Vita3K's `drawstat=1` counts them under "matrices: overlap identical"), refused only
because of where natvb put their entries: since 0.0.36 (`natvbrel=1`) a joined draw's indices count from its first
run's entry, so a run whose entry is before it, or more than 64,512 vertices after it, starts a draw of its own. In
this room natvb's ring is full (10,238 of its 10,240 KiB in use, 932 entries made and 413 dropped a window), so a
model's parts are made again at the ring's head as they are dropped, and the order of its entries in memory no longer
follows its draw order.

**The change.** With `natvbreb=1` (config, the Vita's default; `natvbreb=0` turns it off; host `KH1_HOST_NATVBREB=1`,
off by default there so the host tests keep their expectations) `vb_join` (`host/port/cmdbuf.c`) joins a run whose
entry is before the draw's first one when the whole draw still fits below index 65,536: the draw's base (`xv`) moves
back to the run's entry, and the indices it has so far are raised by the distance (a NEON add four at a time; when the draw
is still its first run alone, the raise is folded into the widening of its 16-bit indices, so it costs nothing). Each
draw keeps an upper bound of its indices (`xspan`: each run's entry start plus 4,096, the most vertices any natvb entry
holds), and the join is refused as before when the distance plus that bound passes 65,536, so every index of a joined
draw stays below 65,536 as `natvbrel=1` promised (its stream still starts at an entry, never at the arena's start: the
Vita3K wreck that `natvbrel` fixed does not come back). Every entry's vertices start at a multiple of their size in
natvb's memory, so the distance is whole vertices.

- **A natjc map op's list** (natjc's kept index lists, which natjcext copies into the ring when a run joins after
  one): on the host route below nearly every refusal (52,493 of 52,495 once the plain draws moved back) was a run
  whose entry is before such a draw's. With `natvbreb=1` natjcext copies the list for a run before it too, takes its
  bound from the copy (its largest index, a NEON max: the ring is CPU memory), and the run joins when the list raised
  by the distance stays below 65,536. If it does not, the copy is drawn as it is and the run on its own (counted "too
  far"). natjcext's lists are short (the owner's window: 155 lists, 35 KiB, ~58 indices a list).
- **Not moved back:** a draw from natjcb's or natbjk's kept lists (indices in GPU memory, counted from their first
  entry), and a natbjoin part's draw from the ring (its bound is not kept; none was refused for it on the route). A
  draw that moved back is followed by natjcb no further (its list would count from the first run's entry), so it is
  not kept for the next frame. natbjoin's own grouping of a chain (`host/null/pipes.c`) has the same "entry before"
  split; moving a part's base back there found no packet on this route (0 in 47,205 chains), so it was left out.

The watchdog adds a line:

```
kh1-vita: natvbreb=1: N cached runs joined with the draw's base moved back to their entry (I indices raised); far
refusals: B an entry before the draw's (off O, a kept list's draw K, bound not known U, too far F), A too far after it
```

(the host prints the same at its end, `kh1-host: natvbreb=...`, when `KH1_HOST_NATVBREB` is set).

**The route (`po7`, `autopilot/config.json`).** `tests/host/pads/po7_vita.txt`: the card's newest save loaded as
`tt_vita.txt` does, then `goto=6,7,9` asks for the room at the owner's entrance once the player has stood in the field;
no input after that. On `mc-autopilot` in Vita3K (VPK `autopilot-55ac2d9b`, `$RUNS/auto-214-1/po7a`): the jump at frame
2,836, Pooh's event 2,860-3,788 (`xa_po_1000`-`1050`), then the mini game (`xl_limit.dat`, as in the owner's run;
window captures at 5,400 and 6,600 show Sora with **Hit** and Tigger bouncing), which waits for input and draws the
same view to the route's end at 7,000. The benchmark scene `po7-hundred-acre-mini-game` is frames 4,200-6,900 (nine
perfcount windows, every one within 1.5 % of the others).

**Checked and counted on the host** (ARM Linux build of this branch with the GXM stand-in, `kh1-arm-gxm` under
qemu-arm in kh1-armx; the route's pad, a copy of `mc-autopilot`, `KH1_HOST_GOTO=6,7,9 KH1_HOST_SKIPSCENES=1
KH1_HOST_VITALIKE=1` and the recorder on: `KH1_HOST_TRACE=2 KH1_HOST_QUIET=1 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=250
KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_CLOCK=1`).
The host plays the route at Vita3K's frames (the jump at 2,836, the event 2,860-3,788). `KH1_HOST_NATVBREB=0` against
`=1`:

| | `natvbreb=0` | `natvbreb=1` |
| --- | ---: | ---: |
| GPU draws to frame 4,200 (title, load, the island, the room, Pooh's event) | 348,642 | **302,573 (-13.2 %)** |
| GPU draws in the benchmark scene, frames 4,200-6,900 (runs to 4,200 and to 6,900, subtracted) | 683,664 (253.2 a frame) | **667,464 (247.2 a frame, -2.4 %)** |
| GPU draws to frame 5,200 | 601,855 | **549,786 (-8.7 %)** |
| runs joined with the base moved back, to 6,900 | 0 | 62,269 (33.6 M indices raised, 911 K of them in the scene) |
| refused as far, to 6,900: before / after | 63,974 / 3,193 | 1,705 (all "too far") / 3,193 |
| picture hashes (`KH1_HOST_GXM=300 KH1_HOST_GXM_START=4501 KH1_HOST_GXM_HASH=1`: display, 3D and slot targets at 4,799 and 5,099) | | **6 of 6 identical** |
| GS digests every 250 frames to 5,200 | | **20 of 20 identical** |
| `KH1_HOST_NATVBCHECK=1` (every joined index against the matrices its draw sets) | 10.8 M indices, 0 outside | 12.9 M indices, 0 outside |
| natbjoin's check mode (`KH1_HOST_NATBJOIN=2`, with `natvbreb=1`) | | 47,205 chains compared, 0 differed |

Program sets, texture sets, scenes and region sets are the same counts: only draws that already shared every state
are joined. The qemu-arm recording and submit times moved -2.1 % and -2.4 % over the whole run (three runs sharing a
loaded VM: not the Vita's milliseconds). The scene's gain is small on the host because its natvb arena keeps a model's
entries mostly in order there (6.5 far refusals a frame against Vita3K's 25: `drawstat=1` on `autopilot-55ac2d9b`,
"overlap identical 2,350" in 94 frames); the owner's window had 8,270 (~156 a picture), which `natvbreb=1` would join
at most. The draws and GPU-thread milliseconds on the Vita are **not measured**: the next batch VPK's `po7` run gives
Vita3K's draws (perfcount `draws`), and the owner's hardware run the rate.

**Tests.** `make test` (the cmdbuf tests keep `natvbreb` at its host default 0, so `natvbfar`'s "an entry before the
draw's is a draw of its own" stands). A scratch copy of `tests/host/cmdbuf_test.c` with a `natvbreb` case (not
committed: `tests/host/` is outside #214's files) passed in kh1-host-test: a run 1,000 vertices before the draw joins
and its indices count from it (1,000-1,003 then 0-2), a run after it joins from the new base, a second move back
raises every index so far, a run 64,000 vertices before is a draw of its own, and `natvbreb=0` keeps the old split.

## P3 joined where the screen allows it (`natp3sort=1`), and natvbreb's cost (#233, 2026-11-20)

**What was left.** After #214 the owner's mini-game window (world 6 room 7, frame 11,541) still had 11,176 cached runs a
window split by a CLUT command that changed the palette slot (`natvb CLUT boundary`), and `grid chains` showed P3 at
13,659 batches and 9,073 texture states a window (~175 a picture). M4 hands P3 (mesh B) over in the game's order with a
DIRECT at every change, and P3's batches take turns between a few atlases and REGION_CLAMP windows, as P2's did before
`natp2sort`. Unlike P2, P3 is translucent (`TRISTRIP|IIP|TME|FGE|ABE|CTXT2` on every mesh B batch of `po00_07`,
`amesh_survey.py`), so P2's grouping by DIRECT would change the picture wherever two batches cover the same pixels.

**The change.** Two translucent draws whose pixels do not meet give the same picture in either order: blending, the
depth test and the depth write are all per pixel. With `natp3sort=1` (config, the default; `natp3sort=0` the game's
order; `natp3sort=2` the same as 1 and every pair handed over out of order checked; host `KH1_HOST_NATP3SORT`) a P3 cell
`kh1_natmap23_cell` takes is held as a P2 cell is (`host/port/natmap.c`, the same hold and flush), and the flush hands
the batches over as runs: each batch, in the game's order, joins the latest run of its DIRECT when its screen rectangle
overlaps no batch of the runs after that one; otherwise it starts a run at the end. The rectangle is the batch's bounds
(`sh_sbox`, M4's per-batch box) under the chain's matrix (`grid_m`, P x W, the one `kh1_vu1_map23_draw` hands the GPU:
`kh1_vu1_map23_rect` in `host/port/vu1.c`), its eight corners' x / w and y / w, widened by 2 pixels. With every
corner's w > 0 every point of the batch projects inside it (a projective map keeps convex sets convex where w > 0); a
batch with a corner at w <= 0, or a cut batch walked by its words (C4), has no bound: it passes nothing and nothing
passes it. A batch looks back over at most 64 runs. The GS state left is the walk's: when the last batch's run is not
the last one, its DIRECT is sent again after the runs. Every run is still one DIRECT and one map op, so a moved batch
costs nothing more than the batch did.

The watchdog adds a line (the host prints the same at its end, `kh1-host: natp3sort=...`):

```
kh1-vita: natp3sort=1: F P3 flushes, B batches in R runs (the game's order: D DIRECTs), M moved to an earlier run,
N with no bound, T last DIRECTs sent again; check: P pairs, O overlapping
```

**natvbreb's cost.** #214's move-back raises every index a draw has so far each time its base moves back, so a draw
that moves back again and again costs more each time. The raises are now counted by size (up to 256, 1,024, 4,096,
16,384 indices, more) with the largest of each window, and `natvbrebmax=N` (config; host `KH1_HOST_NATVBREBMAX`; 0 no
cap) refuses a move-back that would raise more than N indices (the run is a draw of its own, counted "too far"). The
default is 16,384: a raise of that many 32-bit indices in the ring's cached memory (a NEON add four at a time) costs
about as much as the draw it saves on the GPU thread (~17 us a draw in the owner's window). The watchdog's new line:

```
kh1-vita: natvbrebmax=16384: raises by indices <=256 A, <=1024 B, <=4096 C, <=16384 D, more E; the largest L; K
move-backs refused for the cap
```

**Host, the `po7` route** (kh1-arm-gxm under qemu-arm in kh1-armx, #214's route and environment, `KH1_HOST_NATVBREB=1`;
`KH1_HOST_NATP3SORT=0` against `=1`):

| | `natp3sort=0` | `natp3sort=1` |
| --- | ---: | ---: |
| GPU draws to frame 4,200 (title, load, the island, the room, Pooh's event) | 302,515 | **256,462 (-15.2 %)** |
| GPU draws in the benchmark scene, frames 4,200-6,900 (runs to 4,200 and to 6,900, subtracted) | 667,522 (247.2 a frame) | **525,714 (194.7 a frame, -21.2 %)** |
| GPU draws to frame 6,900 | 970,037 | **782,176 (-19.4 %)** |
| P3 DIRECTs (the game's order) / runs handed over, in the scene | 314,550 | **171,450 (-45 %)** |
| texture sets / program sets to 6,900 | 842,620 / 521,758 | 652,796 / 356,614 |
| natvb CLUT boundaries to 6,900 | 603,796 | 414,036 |
| picture hashes (`KH1_HOST_GXM=300 KH1_HOST_GXM_START=4501 KH1_HOST_GXM_HASH=1`: display, 3D and slot targets at 4,799 and 5,099) | | **6 of 6 identical** (and identical to #214's run) |
| GS digests every 250 frames to 5,200: memory, registers | | **20 of 20 identical** |
| `natp3sort=2` (every pair handed over out of the game's order) | | 869,273 pairs, **0 overlapping** |
| `KH1_HOST_NATVBCHECK=1` | | 11.0 M indices, 0 outside |

The digests' `state` field differs from frame 2,750 on: it also hashes gsmem's counts (uploads, CLUT loads), and the
held P3 sends fewer DIRECTs, so fewer CLUT loads; GS memory and the register file are the same at every digest. Of the
scene's P3 batches 1.6 % had no bound (12,350 of 624,773 over the run). natbjoin, natjcb and the scenes are unchanged.

natvbreb on the same runs: 59,208 move-backs to 6,900 (33.6 M indices raised, as #214 measured), every one of them at
most 3,201 indices (<=256: 26,559, <=1,024: 22,587, <=4,096: 10,037, none above): the cost grows with the draw, not
faster, and the cap never triggers on this route. In the benchmark scene the move-backs raise ~330 indices a frame (13,500 raises, 0.88 M indices).

**Vita3K, natvbreb's cost** (batch 26's VPK `batch-26-6c30690e`, which has #214 but not this change; the `po7` route,
`natvbreb=1` against `=0`, `$RUNS/auto-233-1/po7-b26-reb1` / `-reb0`; the perfcount windows inside frames 4,200-6,900):

| | `natvbreb=0` | `natvbreb=1` |
| --- | ---: | ---: |
| windows / pictures | 24 / 1,353 | 22 / 1,322 |
| GPU draws a picture | 441.9 | **392.2 (-11.2 %)** |
| move-backs / indices raised a window | 0 | 3,005 / 686 K (228 indices a move-back, ~11.4 K a picture) |

Vita3K's arena keeps a model's entries far less in order than the host's (the host raised ~330 indices a frame in the
scene, Vita3K ~11,400 a picture), but the raises stay short: ~228 indices each. 686 K 32-bit adds a 2 s window, four at
a time in cached memory, is of the order of a millisecond of the GPU thread's 2,000, against ~50 draws a picture saved
(~17 us each on the console). So the cost is small and the cap stays a guard (16,384, never reached on the host route;
batch 26 has no size counters, the next batch's watchdog line gives Vita3K's largest). The recording's join time is
the same within the noise (61-66 ms a window either way).

**Not measured yet:** `natp3sort` in Vita3K and on the console. The workers do not build VPKs; the next batch VPK's `po7`
run gives Vita3K's draws a picture (the host scene's -21 % is the expectation) and the owner's hardware run the rate.

**Tests.** `tests/host/cmdbuf_test.c` now has #214's `natvbreb` case (146 checks in `make test`). natmap_test and the
other tests that link `natmap.c` without `vu1.c` have no `kh1_vu1_map23_rect` (a weak symbol): P3 keeps the game's order
there.

## P3 in layers (`rap3layer=1`, #548, 2026-12-29)

**What was left.** `natp3sort`'s order is greedy: a batch joins the latest run of its DIRECT it can reach, and a run that
has started is never moved. Where a few DIRECTs take turns all over the screen the runs stay short. At the entrance of
Atlantica's 9:3 (light, plants, water; console log of 0.8.324) one flush has 529 batches of 7 DIRECTs, 452 changes of
DIRECT in the game's order and still 299-302 runs after the sort. Each run is a map op, a run id and at least one GPU
draw, and the GPU thread is the full one there (#414).

**The order.** Each held batch has a layer: the highest, over the earlier batches its screen rectangle overlaps, of their
layer (the same DIRECT) or their layer + 1 (another DIRECT); 0 when it overlaps none. The batches are handed over by
layer, inside a layer by DIRECT, and otherwise in the game's order. Two batches that overlap never change places: the
later one's layer is no lower, and it is higher when the DIRECTs differ. So the rule is `natp3sort=1`'s own (the same
rectangles with the same 2 pixels), and the picture too. A batch with no bound (a corner at w <= 0, a cut batch)
overlaps everything: it comes after all batches before it and before all batches after it.

No state is lost by a free order inside a layer: a mesh B DIRECT sets `TEX0_2` and `CLAMP_2` and nothing else, with CLD 1,
so whatever ran before, a batch is drawn with its own DIRECT's texture, palette and clamp. All 1,253 DIRECTs of the disc's
130 room maps are of that shape, and no batch stands before its map's first one. The code tells DIRECTs apart by their
bytes and does not check the shape.

Inside a layer the DIRECT the layer before ended on goes first, so the two are one run, and a DIRECT the next layer has too
goes last (of several, one that the layer after the next has not: that one is then free for the next layer's end). The
last layer's "next" is the last batch's DIRECT, which the flush must end on, so it is less often sent again.

The flush still makes `natp3sort`'s order first and hands over the one with fewer runs; a tie keeps `natp3sort`'s.

| Vita config | Host environment | Behavior |
| --- | --- | --- |
| `rap3layer=1` | `KH1_HOST_RAP3LAYER=1` | Default. The order in layers when it has fewer runs. |
| `rap3layer=0` | `KH1_HOST_RAP3LAYER=0` | `natp3sort`'s order alone, as before. |

`natp3sort=2` checks every pair of both orders that changed places. `rap3fast=2` compares the two sorters of
`natp3sort`'s order, as before, and the layers are then made from the float one's rectangles. `rap3memo` keeps the
finished order, whichever it was, so a still camera pays for neither.

**Finding the layers.** Asked plainly, a batch looks at every batch before it until no earlier layer can give a higher
one. `p3_layers` (`host/port/natmap.c`) gives the same layers for less: it keeps, a layer, one record a DIRECT with the
tiles its batches touch (8 x 8 tiles of 64 pixels around the screen's middle, the outer ones open), and for each tile the
highest layer in it. A batch starts at the highest layer of its own tiles and goes down; the first batch that overlaps it
decides (in one layer, those of another DIRECT are asked first). A wrong tile can only cost time: tiles never say that two
rectangles overlap, only that they cannot. The pass needs no memory of its own (it uses the arrays the first order is done
with), and it stops early when it can no longer have fewer runs. Two limits send `natp3sort`'s order instead and are counted
in the log: more than 32 DIRECTs in a flush, and more than 65,536 steps (a record or a rectangle looked at).

**Offline, eight views of Atlantica** (the cells of the user's map files under the camera of a console log's frame,
through the same C code; the frame is the log's):

| View | Batches | DIRECTs | Runs before | Runs in layers | Layers | Steps a batch | Steps of the plain pass |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 9:3, f3553 | 531 | 7 | 304 | **148** | 83 | 14.9 | 100 |
| 9:3, f4202 | 459 | 7 | 256 | **150** | 93 | 15.0 | 60 |
| 9:3, f4489 | 403 | 7 | 229 | **134** | 86 | 11.8 | 58 |
| 9:0, f6684 | 1,103 | 13 | 564 | **312** | 170 | 18.7 | 114 |
| 9:0, f8750 | 958 | 13 | 408 | **279** | 144 | 14.2 | 172 |
| 9:0, f8511 | 847 | 13 | 372 | **318** | 219 | 17.1 | 40 |
| 9:1, f7715 | 721 | 8 | 526 | **349** | 197 | 14.3 | 127 |
| 9:14 | 536 | 17 | 242 | **199** | 96 | 8.3 | 42 |

No order that keeps the rule has fewer runs than there are layers: the top layer ends a chain of batches, each over the one
before it, that changes DIRECT once a layer. So that column is the floor for any later work. Moving batches up into free
layers gave 118, 126, 114, 282, 267, 301, 337 and 185 runs for the eight views offline; it is not done, and worth it only if
the console shows a gain from this order.

The review ran the same code on all 130 maps from 8,018 random cameras: 5,630,293 pairs that changed places, 0 overlapping
by a check of its own, and never more runs. **The gain is Atlantica's.** Its runs fall by 23 % over those views, the other
worlds' by 1-16 %, and 59-93 % of their flushes keep `natp3sort`'s order after paying for the search.

**In Vita3K** (one VPK, `skipscenes=1 rap3prof=1`, Atlantica with `saveslot=5 wide=1`; `rap3layer` 0 and then 1; work
counts, no speed; `runtime/autopilot/runs/issue-548-1/`; the runs are the same flushes without and with the layers, from the
log line below, the draws are the two runs of the game):

| Room (`goto=`), frames | Batches a flush | Runs a flush | Recorded draws a picture | GPU draws a game frame |
| --- | ---: | ---: | ---: | ---: |
| 9:3 (`9,3,22`), the entrance and its fight, 3,301-4,500 | 519-522 | 300 -> **149** | 498 -> **351** | 253 -> **178** |
| 9:13 (`9,13,46`), standing | 256 | 208 -> **107** | 355 -> **254** | 178 -> **129** |
| 9:14 (`9,14,47`), standing | 535 | 248 -> **212** | 444 -> **408** | 224 -> **205** |
| 9:0 (`9,0,2`), standing | 131 | 84 -> **62** | 193 -> **171** | 98 -> **87** |
| 3:0 (`3,0,0`), the event, 3,601-5,700 | 94-96 | 17.0 -> **14.8** | | |
| 3:0, walking, 6,001-6,600 | 85-86 | 18.6 -> **17.7** | | |
| 3:1 (`3,1,8`), standing | 81 | 25 -> **15** | | |

- At 9:3's entrance, standing, 302 runs a flush are 149, and a picture's recorded draws 452-481 are 299-331. Vertices,
  textures, GS blocks and VU1 runs are the same in both.
- `natp3sort=2` compared 25,509,714 pairs that changed places (9:3, 9:14, 3:0, 3:1): **0 overlapping**.
- Pictures with the switch at 0 and at 1: the same in 9:3 (three frames, in the fight), 9:13 (three), 9:14 (seven), 9:0
  (three), 3:0 (seven) and 3:1 (one). Only the Mac's window frame differs in some: the row under the title bar by 1 level
  (2 in 9:13), and in Atlantica the window's two round lower corners (29-54 pixels).
- **9:3's pictures need `natvbjoin=0` in Vita3K.** With the joins on it draws that room wrong, with `rap3layer=0` and in
  #546's build without this change too: stretched walls and trails of the HUD. That is the vertex ring of
  [dma-vif-native.md](dma-vif-native.md) ("di3scene 3600 / 5000", #453), which this many joined map draws overflow; which
  of them are hit depends on their order, so 0 and 1 look different there. The console has no such ring and draws 9:3
  right (0.8.324's shots). 9:3, two of 9:14's pictures, 3:0 and 3:1 were compared with `natvbjoin=0`, the rest with the
  defaults.
- A moving camera makes new runs with either order: 2,358 new run ids without the layers in 9:3's frames above, 2,606 with
  them; 8,910 and 8,904 in the whole Traverse Town runs. Joined lists made in 9:3's frames: 4,650 and 4,274. A swimming
  camera makes more of them with the layers (next paragraph).

**A swim through 9:0** (the review's pair: `goto=9,0,2`, `natvbjoin=0`, 32 points of a real swim one after the other,
`rap3layer` 0 and then 1; up to 507 batches a flush; `runtime/autopilot/runs/issue-548-review/`):

| Frames | Runs a picture | New run ids a picture | P3 flushes a picture |
| --- | ---: | ---: | ---: |
| 3,480-4,300 | 191 -> **143** | 4.5 -> 7.0 | 1.0 |
| 4,301-4,900 | 141 -> **90** | 2.6 -> 5.5 | 1.0 |
| 4,901-6,400 | 83 -> 80 | 5.5 -> 5.8 | 12 |

- 4,105,448 pairs changed places, 0 overlapping; eight pictures the same in every pixel.
- **In 9:0 the gain ends when the map's vertex reserve is full**, here from frame ~4,400 (`cells that did not fit`): the
  cells drawn the slow way cut the list into some 12 flushes a picture, and there is little left to sort. That is #549's
  fault, not the order's; until it is fixed, expect no lasting gain in 9:0.
- Each new run id is a joined list to make on the GPU thread. Offline, along a player's camera path, the layers make 3 to 5
  times as many of P3's as the old order: 3.0 -> 10.0 and 4.2 -> 15.5 a picture in 9:0, 1.9 -> 10.2 in 9:3, against 43-67
  runs saved.
- **The ids run out.** The table holds 16,384 ids and 262,144 batch numbers a room. Here the batch numbers go first: in 3:0
  after ~6,700 ids (frame ~5,800, with either order), on the console in 9:3 after ~3,300, half a minute into the room
  (0.8.324, the old order). From then on a new run has no id until the room is left: its payload carries its records and
  the GPU thread reads them. The layers get there sooner: in this swim from frame 5,584, without them not at all
  (#574).

**The cost.** The flush's order takes longer on the game thread when the camera moves. **Not measured on the console.** On a
Mac the layers take 435-594 instructions a batch in the views above (all of the order before them ~600, there with a
short stand-in for the projection). At 1.5-2 cycles an instruction and 444 MHz that is 1.5-2.7 us a batch on the console, an
estimate: about 1 ms a flush in 9:3 and 1.7-3 ms in 9:0's views of ~1,100 batches, beside the ~3.1 us a batch the order
takes today ([native-renderer-a.md](native-renderer-a.md), `rap3fast`). `rap3prof=1` measures it. The other worlds pay it for
little: in the Traverse Town runs the recorded draws fall by 0.5 %.

The watchdog adds a line (the host prints the same at its end):

```
kh1-vita: rap3layer=1: F P3 flushes, W runs without it, R handed over; sorted in layers S (L layers, at most M), as few
runs without K, a run a DIRECT already A, over a limit O; B batches looked at, T steps, U us
```

`W` and `R` count every flush, a kept order (`rap3memo`) too. `S`, `K`, `A` and `O` are the flushes whose order was made:
the layers sent, thrown away for no gain, not tried, given up. `U` needs `rap3prof=1`.

**Tests.** `natmap_room_test layers` (`tests/host/natmap_room_test.c`) makes 1,500 random lists and compares the order with the
rule above written out plainly: a permutation, no overlapping pair swapped, a batch with no bound at its own place, the
same runs as the plain pass, never more than `natp3sort`'s, and the search's steps bounded. Among its mutants: the + 1 for
another DIRECT dropped, a no-bound batch no barrier any more, and tiles that are only slow.

**Owed: the console.** Atlantica 9:3 (`saveslot=5 skipscenes=1 wide=1 goto=9,3,22`, the pad `rooms_shots.txt`), `rap3layer=1`
against `0`: pictures a second and the GPU thread's time a picture, and one run with `rap3prof=1` for `U`. On 0.8.324 a
picture there with ~224 runs came 24.4 times a second and one with ~300 runs 18.4-22.4 times, so some 150 draws fewer
should show. The view moves there by itself, so `rap3memo` does not hide the cost; the pad's own camera turns do nothing
(they use the right stick, which a pad script does not pass to the camera; `goto X Z R` lines do steer Sora). And three
things nobody has seen yet:

- 9:3's picture itself with the layers and the default joins, which Vita3K draws wrong with either order (a shot, looked at).
- The swim through 9:0 (`goto=9,0,2`, the pad `padswim.txt` of the review's folder), 1 against 0: does the gain stand
  against the new lists, before and after the reserve is full.
- One Traverse Town run with `rap3prof=1`: what the search costs where it gains nothing.

## The room key in Second District fights (#153, `natmapsc=1`, VPK 0.1.532)

**What happened.** The owner's 0.0.169 run showed natmap giving up on its room in the Second District (world 3, room
1) and room 24: about 900 chains a window walked whole as "room key changed", grid P0's walk at 268 ms a window
against 164 in the First District, and the P0 program on VU1 for 136-320 ms a window. The room's key was the chain's
colour scale (P0's vf31, P2 / P3's vf27) and P0's F, because `kh1_natmap_vert` multiplied every vertex colour by the
scale when the cell was built. A new key reset the room, or, while the GPU still read the last room's draws (nearly
always), the whole chain was walked (`keymiss`). That run's windows show it: five resets but hundreds of walked chains
a window.

**Why the key moves.** P0's colour scale is the game's `D_002BC190`. `light.c func_00122ab0` builds it each frame as
the product of the colours of the active colour-light entities (kind 1 in the pool at `D_002C5C80`). Then
`display.c func_00110e68` multiplies each lane by `D_002BCB40[i] + (1 - D_002BCB40[i]) cos(phase_i)`, a pulse that
`roomload.c` turns on only for rooms flagged `D_002BC734`. A fight's effects that add or fade coloured lights move
the scale every frame while they last, so the key ramps instead of switching between a few values. Holding several
rooms would not help. The scripted fight of `tt2_vita.txt`, which only attacks, never moved it: 86 windows of
0.1.531 on the Vita with `natmapkey=1`, 0 chains with a key that was not the room's.

**The diagnostic (`natmapkey=1`, off by default; host `KH1_HOST_NATMAPKEY`).** Each window, for P0 / P2 / P3: chains
whose key was read; of those, the chains whose key was not the room's, the chains whose key was not the last chain's,
and the chains that flipped back to the room's key; the chains that differed by lane (scale x, y, z, w, and F); and up
to six samples (the room's key and the chain's, as bits).

**The fix (`natmapsc=1`, on by default; `natmapsc=0` as before; host `KH1_HOST_NATMAPSC`).** The room keeps every
vertex colour with scale 1, which is the colour byte as the cell holds it. Each draw hands over the chain's scale, and
the map shader applies it:

- P0's chains are drawn as the map program (`KH1_NAT_MAP_PROG`), like P2 / P3's. Their vertices are in the map form
  (no F in the vertex). `u_m[4]` is (F, 0, 0, 0), so the shader's A + B / w is P0's constant F. P0 cells that reach
  the near plane are already left to the walk (`map_box_side`), so w > 0 on every vertex drawn here.
- `u_m[22]` holds the colour scale and `u_m[23].x` is 1 when the scale is applied (natdraw.h `KH1_NAT_MAP_SC`). The
  shader computes the low byte of floor(byte x scale), which is `nd0_vert_c`'s FTOI0 of an unsigned colour. When
  `u_m[23].x` is 0, the shader passes the input colour through unchanged (a lerp by 0), so a chain whose scale is
  (1, 1, 1, 1) draws the same bits as before on any GPU. natvb3's entries leave both rows at 0, so they are unchanged.
- The shader matches the CPU only for an unsigned byte, a non-negative scale, and a product within 2^24. A cell with
  a signed colour byte of 0x80 or more is walked by itself when the scale is not 1 (`scsign`). A chain whose scale
  has a negative, non-finite or too-large lane is walked whole (`scbad`). Traverse Town's Second District map
  (tw00_01) has no such cells.
- With no key to compare, the key check (and its reset or walk) is gone in this mode. The `natmapsc=` watchdog line
  counts chains drawn with a scale, cells walked for a signed colour, and chains walked for a scale the shader cannot
  apply.

**A test knob (`natmapsctest`, off by default; host `KH1_HOST_NATMAPSCTEST`).** 1 multiplies the scale natmap reads
by (0.75, 0.875, 1.25, 1), a constant tint. With `natmapsc=1` the shader applies it; with 0 it is built into the
room, so the two pictures should match. 2 ramps the RGB lanes over 64 frames, which reproduces the moving key on any
route.

**Checks.** `natmap_test` with tw00_01: a new scale while the GPU is behind keeps the room (no reset, nothing walked
whole), hands the scale over and draws all 861 cells. A negative lane walks the chain. `natmapsc=0` walks the chain
as before. `shadergen_test` `mapsc`: 2,400 cases of the map variants against `nd0_vert_c`'s arithmetic (wrapping
products included), and with `u_m[23].x` 0 the colour is exact whatever `u_m[22]` holds.

**Vita3K (VPK 0.1.533, `tt2_vita.txt`, 2026-11-17).** `goto=3,1,0` puts the party outside the Second District's map,
falling with no map drawn, on any build: that route's pictures cannot test the map. The picture checks use
`goto=3,0,0` (First District) with `hold=` window pictures before the pad starts moving.

| run (First District) | "room key changed" | grid P0 walk ms a window | VU1 ms in it |
| --- | --- | --- | --- |
| `natmapsc=0` | 0 | 8.3 | 0.2 |
| `natmapsc=1` | 0 | 11.4 | 0.2 |
| `natmapsc=0 natmapsctest=2` (pulsed) | 27,504 | 177.5 | 3.5 |
| `natmapsc=1 natmapsctest=2` (pulsed) | 0 | 11.4 | 0.1 |

In the Second District with the pulse: off, 66,723 key changes and 738 ms a window of grid P0 walk; on, 0 and 32 ms.

- Pictures: the on/off pairs differ within Vita3K's run-to-run noise. Two `natmapsc=0` runs differ in 1.24 M pixels of
  the 1920 x 1144 window at frame 3,300; two `natmapsc=1` runs in 55 K; one on/off pair in 23 K (3,300) and 1.1 K
  (3,700). Nearly all differences are 1-3 levels.
- Tinted (`natmapsctest=1`): on and off give the same mean colour (41.5, 34.6, 39.5) against (51.0, 37.8, 34.4)
  untinted. The shader's scale gives what the room's baked scale gave.
- Owed: the Vita on/off pair (Second District with `natmapsctest=2`, and a real fight with magic) and a look at the
  First District's picture on the console.

**Vita (VPK 0.1.533, `tt2_vita.txt`, `natmapkey=1`, 10,000 frames each, 2026-11-18).** Averages over the windows in
which natmap drew P0. "natmap ms" is the shadow line's time, nearly all of it spent building cells. On the Vita the
cost of a moving key is the room rebuilt (resets, cells built), not VU1: the old room's walk takes few VU1 ms here.

| run | "room key changed" | resets | cells built | natmap ms | grid P0 walk ms (VU1) | game thread ms |
| --- | --- | --- | --- | --- | --- | --- |
| First District, `natmapsc=0` | 0 | 1.9 | 18 | 118 | 86 (2.7) | 1,617 |
| First District, `natmapsc=1` | 0 | 1.9 | 18 | 117 | 78 (3.2) | 1,603 |
| First District pulsed, `natmapsc=0` | 2,242 | 551 | 3,615 | 674 | 661 (4.0) | 1,815 |
| First District pulsed, `natmapsc=1` | 0 | 1.9 | 18 | 117 | 80 (3.2) | 1,593 |
| Second District pulsed, `natmapsc=0` | 2,671 | 504 | 3,668 | 1,060 | 1,023 (6.5) | 1,669 |
| Second District pulsed, `natmapsc=1` | 0 | 1.9 | 15 | 138 | 107 (3.4) | 929 |

(The Second District runs use `goto=3,1,0`, outside the map; the map still draws there.) With the fix and a pulsed
scale the windows look like the unpulsed ones: about 3,900 chains a window drawn with a scale, none walked for a
signed colour. Without a pulse, on and off are the same.

- The scripted fight still never moves the key on its own (0 changes on both 0.1.531 and 0.1.533), so the pulse knob
  stands in for the coloured lights. A real Second District fight with magic, played by hand with `natmapkey=1`, is
  still owed.
- No pictures were taken on the console (`shot=` stalls about 5 s each); a look at the First District's picture with
  `natmapsc=1` is still owed.

## The new area's collapse (`texoom=1`, 2026-11-20)

**What the Vita showed (0.0.198, a walk into a new area of Destiny Islands, windows 219-242, ~48 s):** 5-7 pictures a
second while the DMA walk stayed low; the GS worker's map-page lookups ~650 ms a window (~160 us each, ~9 us on the
island before), the cache's decode path ~600 ms, ~35 loose textures (~17 MB) converted by the GPU thread a window
(`gpu ops: texture` ~1.1 s), the game ~1.1 s waiting for the GS worker. It ended on its own at window 243.

**Not a texture stream.** The question T1 left (does the area re-upload its pages as the camera moves?) is answered by
the log's own counters, no new diagnostic needed:
- `gs worker's texture work by GS address: map pages ... 0 uploads` in every slow window. The area's map pages were
  uploaded once (60 uploads at window 218, the room's load) and never again while walking.
- From window 218 to 219 newlib's heap went from 139 to 155 MB in use (of a 163 MB arena) and the cache's texels from
  9.2 M to 11.1 M (each entry holds its texels at 4 bytes and its pages' raw words). From then on
  `texrefuse=1: ~33 lookups refused ... 33 no memory for the texels` a window: `texcache.c take`'s `malloc` failed,
  while the cache was under its own budget (`texcachemb=48`: 11.5 of 12.3 M texels, `0 entries dropped for the
  budget`).
- A refused texture is read, decoded and hashed for nothing (~18 ms each: the `get by path ... decodes` figure is
  ms), and the GPU thread converts it as a loose texture on use: that is the GPU thread's ~1.1 s.
- `33 a layout held with other bytes (changed)` a window: the cache still held the previous area's textures at the
  same TEX0s, never drawn again and never dropped, since the cache drops entries only for its budget or a slot.
- At window 243 something else freed ~6 MB of heap; the allocations succeeded again, refusals went to 0 and the
  pictures back to 30 a second.

So the map's textures natively (T2 / T3) would not have helped: the cost was the cache's memory, not its lookups.

**The fix, `texoom=` (config; host `KH1_HOST_TEXOOM`):** in `texcache.c take`, when an entry's texels cannot be
allocated, the least recently drawn entry that no draw of this frame reads (the same rule as the budget's evictions)
is dropped and the allocation tried again, until it succeeds or no such entry is left. A texture is refused for memory
only when every entry is drawn this frame. The previous area's entries are what goes first. Counted as
`evict_mem` / `alloc_fails`; the Vita's line `texoom=N: N entries dropped because an allocation failed, N allocations
failed; the entries hold N KiB`. `KH1_HOST_TEXCAPKB=N` fails the cache's own allocations past N KiB held, the host's
stand-in for the Vita's full heap. `tests/host/texcache_test.c` case (6): at a 40 KiB cap, texoom=0 refuses the third
texture; texoom=1 drops the oldest and keeps it with the read's texels; entries drawn this frame are never dropped.

**Host check (2026-11-20, the PT-BR gxmcheck stand-in, `di_route` to frame 6,800, `KH1_HOST_TRACE=5 VITALIKE=1
GSQ=1 GSQ_CHECK=50 GXM=100 GXM_START=5200 GXM_HASH=1`), three runs:**

| run | cache's allocations failed | dropped for memory | refused for memory (kept) | decodes |
| --- | --- | --- | --- | --- |
| texoom=0, no cap | 0 | 0 | 0 | 775 |
| texoom=1, `TEXCAPKB=8192` | 31 | 15 | 16 | 778 |
| texoom=0, `TEXCAPKB=8192` | 4,094 | 0 | 4,094 | 103 |

The 48 GPU target hashes (display, 3D and slot targets at 16 frames) are identical in the three runs: the picture
does not depend on whether a texture comes from the cache, a re-decode or a loose conversion; what changes is the
cost. The GS digests do not involve the cache (it lies on the GPU side of the GS model). With the cap, texoom=1 keeps
the cache working (decodes as without a cap, 15 old entries dropped); texoom=0 refuses nearly every new texture, the
Vita's 0.0.198 stretch. **`texoom=1` is the default** (0.0.199); `texoom=0` gives the old behaviour for an A/B.

Owed: the Vita run of the same walk (0.0.199): the stretch at or near 30 pictures a second, `texrefuse`'s "no memory"
near 0, `loose textures` near 0, the `texoom` line's drops counted when the area changes.

## Host runs and the GPU's progress (`KH1_HOST_NATSYNC`, #238, 2026-11-20)

When the room's key or generation changes, `natmap.c` rebuilds the room only once the GPU has read the old room's
draws: `kh1_natvb_done` (the last natvb sequence number the GPU has finished with) must have reached the room's last
one (`sh_last_seq`). Until then the chain or cell is walked (`pending`, `keymiss`, natfar's `stale`). Both paths draw
the same pixels (step 2). On the Vita that test follows the GPU's real progress, and that is intended.

On the host with the frame's GPU work on its own thread (`KH1_HOST_GPUQ=1`), the number is published by that thread
(`pipes.c w_submit`), so the test became a race between the game thread and the GPU frame's thread. #235 found that
the `di3scene` route's submission hash and the GS digests' `state` part (it includes gsmem's upload and CLUT-load
counters) followed natmap's `pending` count one to one (`pending` 0 / 1 / 4 / 9 / 12 / 101, six hashes over 24
runs), while every run's GS memory, registers, room and event frames and motion traces were the same.
`KH1_HOST_GPUQ=2` (no thread) gave one hash. This is the likely cause of #231's "hash unreliable under load".

**The change (host only).** The six tests go through one helper, `nm_behind`. When the number is behind and the host
has set `kh1_natmap_gpu_sync`, natmap calls it and tests again. `host/null/main.c` sets it to `host_natsync`:
`kh1_gsq_sync()` (the GS worker's ops), then `kh1_recq_drain()` (the recording, and every frame submit posted).
These are the waits the run's end makes. Every frame ended so far has then published its number, as in a run with no
threads, so the answer depends only on the game's own order. The hook is set from the game thread and does nothing
when called from another thread. It is **on by default**. `KH1_HOST_NATSYNC=0` gives the race as before. The run's
end prints `kh1-host: natsync=1: N waits for the GPU frame's thread at natmap's tests, M of them still behind after`;
M counts tests where the room's last draws are in the frame not yet ended, which still take the walk.

**Since #493** `state` no longer holds gsmem's counters: they are the digest line's last field, `work`. So `all` in the
tables below, which follows `pending`, is that of older builds; from #493 on it is `work` that moves with `pending`, and
`hashsum.sh` does not read it.

**The Vita is unchanged:** `host/vita` never sets the hook, so `nm_behind` is the old test, and no other code changed.

**Comparing runs:** `tools/host/hashsum.sh REF.log LOG...` prints one line per run: the hash, a digest of all GS
digest lines (`all`), one of their memory and register parts only (`memreg`), the count, `pending`, the natsync
waits, and the first digest frame that differs from REF. Runs of one binary and flags should agree in every column.

**Host check (this branch, ARM Linux build under qemu-arm-static in kh1-armx; the `di3scene` route to frame 7,500
with #235's flags: `KH1_HOST_VITALIKE=1 TRACE=2 GSQ=1 GSQ_CHECK=250 GPUQ=1 RECQ=1 VU1=1 VU1TR=1 NATIVE=1 WIDE=1
CLOCK=1 SUBHASH=1`), six threaded runs, two at a time:**

| run | natsync | hash | GS digests (all 30) | memory + registers | `pending` | waits (still behind) |
| --- | --- | --- | --- | --- | --- | --- |
| on1, on2 (side by side) | 1 | `cef85d30` | `0b02bacb` | `ced922fa` | 0 | 1 (0) |
| on3 (beside off1) | 1 | `cef85d30` | `0b02bacb` | `ced922fa` | 0 | 1 (0) |
| on4 (beside off2) | 1 | `cef85d30` | `0b02bacb` | `ced922fa` | 0 | 1 (0) |
| off1 | 0 | `cef85d30` | `0b02bacb` | `ced922fa` | 0 | – |
| off2 | 0 | `5a1ba829` | `61827a83` (from frame 3,000) | `ced922fa` | 1 | – |

With natsync on, all four runs give one hash and the same 30 GS digests. One wait happens in the whole route, at the
cutscene's room reset; after it the GPU has caught up, and the room is rebuilt there. The run without the wait that
lost the race (off2) walked that chain (`pending 1`), and so had another hash and `state` digests, with the same GS
memory and registers. The hashes differ from #235's because the branch's code has changed since then. The single
wait costs nothing measurable (the runs took 184-289 s, set by the VM's load).

### natvb's allocator and natobj's reserve reset (#247, 2026-11-20)

Two other places test `kh1_natvb_done` on the game thread and had the same race in threaded host runs:
`natobj.c`'s reserve reset (`no_res_reset`: a full reserve is laid out again only once the GPU is past every stub drawn
from it) and natvb's allocator in `natdraw.c` (`vb_free_oldest`, `vb_head_done`: the ring's oldest entry is freed only
once the GPU has read the last record that names it, else it leaves the lookup and the allocation fails).

**The change (host only).** `natdraw.c` gets `kh1_natvb_done_for(seq)`: the done count, and when `seq` is not yet done
and the host has set `kh1_natvb_gpu_sync`, the hook is called and the count read again. `vb_free_oldest`,
`vb_head_done` and `no_res_reset` read the count through it. natvbahead's guard (`vb_ahead`) is only reached with the
head in flight, right after `vb_head_done`'s sync, so its plain read sees the same number. The hook is natdraw's own
pointer, not natmap's, because natdraw.c's unit tests link without natmap.c. `host/null/main.c` sets both hooks to
`host_natsync` under the same switch (`KH1_HOST_NATSYNC`, on by default; `0` turns both off). The Vita sets neither,
so its tests are unchanged. The run's end prints a second natsync line, `... waits for the GPU frame's thread at
natvb's and natobj's tests, M of them still behind after`. M counts tests whose entry was drawn in the frame not yet
ended; that answer does not depend on timing either. `tools/host/hashsum.sh`'s natsync column takes the last natsync
line, which is now this one; read natmap's count in the log.

**Host check** (ARM Linux build, qemu-arm-static in kh1-armx, #238's flags, two runs at a time):

| runs | route, flags | hash | GS digests (all / memory + registers) | natvb waits |
| --- | --- | --- | --- | --- |
| di3-on1..5 | `di3scene` | `cef85d30` (5 of 5) | `0b02bacb` / `ced922fa` (30) | 0 |
| di3-off1, off2 | `di3scene`, `NATSYNC=0` | `5a1ba829` (both) | `61827a83` from frame 3,000 / `ced922fa` | – |
| v13z-1, 2 | `di3scene`, `NATVB13=0` (#231) | `cef85d30` | `0b02bacb` / `ced922fa` | 0 |
| v13t-1, 2 | `di3scene`, `NATVB13=2` (#231) | `c6fa5b51` | `0b02bacb` / `ced922fa` | 0 |
| tt-on1..4 | `tt` (`goto=3,0,0`, 7,000 frames) | `9034b0ba` (4 of 4) | `4907998d` / `30d9e18b` (28) | 0 |
| tt-off1 | `tt`, `NATSYNC=0` | `9034b0ba` | same | – |
| mb2-on1..4 | `tt`, `NATVBMB=2` | four hashes | `f588ce27` / `0e49c678` (all six runs) | ~30,530 (30,401 still behind) |
| mb2-off1, 2 | `tt`, `NATVBMB=2`, `NATSYNC=0` | two more hashes | same | – |

With the default 24 MiB ring, neither route reaches the allocator's in-flight path or natobj's reset (0 waits), so
their hashes were already fixed by #238. Both routes give one hash and the same GS digests in every run with natsync
on. The two off runs on `di3scene` lose #238's race, as before.

The 2 MiB ring (`KH1_HOST_NATVBMB=2`) forces the allocator into the in-flight path about 30,500 times. With natsync on,
natvb's counters are now the same in all four runs (6,814 entries made, 26,393 dropped for room, 13,173 found no
room). The off runs vary (5,969 and 6,097 made, 34,068 and 25,773 no room). The submission hash still varies with
natsync on, through natjc's counters (`lists made`, `dropped (an entry they name freed)`, `no room`). natjc runs on
the recording thread and reads `kh1_natvb_page_epoch`, which the game thread bumps when natvb frees memory
(`vb_pages_freed`). When a recording sees a bump depends on how far that thread lags, so this is a second
cross-thread race, not a test of the GPU's progress. #250 fixes it (below). The GS digests stay the same in all six runs.

### natjc's page counts handed over in the game's order (#250, 2026-11-21)

natjc (`cmdbuf.c`) keeps joined index lists across frames. A kept list is valid while the counts in
`kh1_natvb_page_epoch` for the pages its records point into have not changed (`jc_psum`). The game thread bumps those
counts when memory is freed: natvb's `vb_pages_freed` and `kh1_natvb_reset`, natmap's `gpu_reset`, and natobj's
`no_res_reset`. The recording thread read them live, so how many bumps a recording saw depended on how far behind
the game that thread was.

**The change (host only).** When the host's sync hook is set (`kh1_natvb_gpu_sync`: `KH1_HOST_NATSYNC`, on by
default), `natdraw.c` hands every change of the counts to the recording thread in the GS queue's order.
`kh1_natvb_epoch_hand` compares the counts with the last copy it sent. If any count changed, it puts a copy of all 64
on the GS queue (`kh1_gsq_put_bytes`, never joined with another op). The queue's consumer passes the copy on to the
recording queue (`kh1_recq_put`), the same way pipes.c passes on its own ops. On the recording thread the copy goes
into `kh1_natvb_page_epoch_rec`, and `jc_psum` reads that copy instead of the live counts. A recording therefore sees
the counts as they stood when the game put the records it is now recording, whatever the threads' timing. The
hand-over runs:

- right after natvb's own bumps;
- at the start of `kh1_natvb_mirror_ready`, which natmap and natobj call before they write into the arena.

So the counts for freed and rewritten memory always reach the recording before any record that can point at that
memory. The handover happens at each change, not once a frame: with a per-frame copy, a free and reuse in the middle
of a frame would only be seen at the next frame. `KH1_HOST_NATEPOCH=0` brings back the live read, to compare against.
The Vita never sets the hook, so `jc_psum` reads the live counts there and nothing is handed over. Cost on the Vita:
one pointer test in `kh1_natvb_mirror_ready` and in `jc_psum`.

`tools/host/hashsum.sh` now prints both natsync lines (`natsync=1 natmap W(B) natvb W(B)`: waits, and in brackets
the waits still behind after).

**Host check** (ARM Linux build, qemu-arm-static in kh1-armx, #238's flags, two runs at a time):

| runs | route, flags | hash | GS digests (all / memory + registers) | natvb waits (still behind) |
| --- | --- | --- | --- | --- |
| mb2-on1..4 | `tt`, `NATVBMB=2` | `033a49de` (4 of 4) | `c890796a` / `0e49c678` (28) | 30,401 (30,401) |
| mb2-ep0-1, 2 | `tt`, `NATVBMB=2`, `NATEPOCH=0` | `b2449655`, `bd7adde4` | same | same |
| tt-on1, 2 | `tt` (24 MiB ring) | `ab9f488b` (both) | `8cbe025c` / `30d9e18b` (28) | 0 |
| di3-on1, 2 | `di3scene` | `db99ba18` (both) | `d88e6590` / `ced922fa` (30) | 0 |
| tt-ep0, di3-ep0 | `tt`, `di3scene`, `NATEPOCH=0` | `ab9f488b`, `db99ba18` | same as the on runs | 0 |

With the 2 MiB ring, all four runs now give one hash, and natjc's counters match in every run (28,093 lists made,
2,704 dropped, 6,240 no room). With the hand-over off (`NATEPOCH=0`), the race comes back: two runs give two more
hashes, and natjc's counters vary (28,421 / 28,491 made, 4,760 / 5,171 no room). The GS digests are identical in all
six runs, including the `state` part, so the extra queue op does not change the GS side. With the default ring, both
routes give one hash each and no waits. The default ring's memory and register digests match #247's. With the default ring the hand-over does
not change the hash: the `NATEPOCH=0` runs give the same hash and digests. The hashes and `state` digests differ from
#247's tables, so other code merged since #247 changed them. The runs took
1,000 to 1,200 s, two at a time under qemu. The logs are in the worktree's `build/r250/` and are not kept in Git.

### C2 at the call: the chains taken at grideff.c's draw (`natmapcall=3`, #318, 2026-12-01)

Until #318 the map's six grid chains were drawn by natmap at their send (`natmapcall=2`, `host/null/dmawalk.c`
`nmc_send`): field.c `func_00100988` queued each list's draw task through grideff.c `func_00107d30`, the task's
callback (dmapool.c `func_00106db0`) wrote VIF1's TADR and CHCR 0x105, and the port's send started `kh1_dma_walk`,
which classified the chain (`grid_of`), timed it in the walk's grid rows and handed it to `nmc_send`.

`natmapcall=3` (the default) takes the chain one step earlier, at the game's draw task:

- `host/ovr/grideff.c` overrides `func_00107d30` (`host/ovr/overrides.tsv`, no mask bit). With `natmapcall` 3 it
  queues the same task with its own callback, `grid_task`, and the same payload (the chain's head for this frame's
  buffer). Below 3 it runs the game's C (`kh1c_func_00107d30`) as before.
- `grid_task` does `func_00106db0`'s register writes (QWC, TADR, STAT 2, the cache flush) and then calls
  `dmawalk.c kh1_dma_nmc_call` instead of the CHCR write.
- `kh1_dma_nmc_call` does what the send did around the walk, in the same order: the pending GS state flushed
  (`kh1_dma_send_skipped` phase 0), ppp's barrier, renderer B's owed header or program paid (`bo_other`, the same
  code the walk runs), then `nmc_send`, unchanged. `nmc_send` puts the set-up's two PATH1 marks at the chain's start
  and draws the cells from the room. Then the channel's status and handlers (`kh1_dma_send_skipped` phase 1), so the
  draw list moves to its next task exactly as before. A chain `nmc_send` refuses is walked there with
  `kh1_dma_walk`, as the send would have done.
- Not taken (the chain is sent as before, so `natmapcall=2` behaviour): a trace or switch that `nmc_send`'s gate
  refuses (`nmc_gate`, shared with the walk), `trace` other than 2, the walker thread on (`dmaasync`), `skipmap`,
  no send walked yet, or a head that is not one of the six grid chains.

What is left out: `kh1_dma_walk`'s classification and clocks. So the walk's `grid P0` / `grid P2` / `grid P3` rows
stay at 0 sends. natmap's time goes into `kh1_grid_us` (the watchdog's grid line) instead. The REF lists are still
built by `func_00107548` (cheap game code) and read in place by natmap. A native list of visible cells (the original
C3) is still not done.

Counters: `kh1_dma_nmc_cn[0]` counts chains taken at the call, `[1]` those `nmc_send` refused (walked).
`kh1_grideff_task_n[0]` counts tasks queued with `grid_task`, `[1]` those sent. The `natmapcall=` line prints them after
its counts from `nmc_send` (#371; on the Vita in a window where one of them moved): `at the draw task (those taken are
counted above): N grid tasks queued, N chains taken, N of them refused and walked, N tasks sent instead`. Off switch:
`natmapcall=2` (host `KH1_HOST_NATMAPCALL=2`), one config line.

**Host check** (ARM Linux `kh1-arm-gxm` under qemu-arm, #317's flags: `KH1_HOST_VITALIKE=1 TRACE=2 GSQ=1 GPUQ=1
RECQ=1 VU1=1 VU1TR=1 NATIVE=1 WIDE=1 CLOCK=1 GSQ_CHECK=50`), `natmapcall=3` against `KH1_HOST_NATMAPCALL=2`:

| route | pictures (stand-in's display target) | GS digests | walk rows, `natmapcall=2` | walk rows, `natmapcall=3` | `natmapcall=` line (both) |
| --- | --- | --- | --- | --- | --- |
| `tt` (Traverse Town, 7,000 frames) | 16 at frames 3,249-6,999 every 250, and 4 at 3,995-6,992 every 999: all identical | 140 of 140 identical | grid P0 2,157 sends, grid P3 2,157 | no grid rows | 4,314 chains taken, 0 not taken |
| `di` (Destiny Islands, 6,000 frames) | 11 at frames 4,499-5,999 every 150: all identical | 120 of 120 identical | grid P0 1,515, grid P3 1,515 | no grid rows | 3,030 chains taken, 0 not taken |

Two more runs with `KH1_HOST_SUBHASH=1` (a hash of every GPU submission, every frame) gave the same hash both ways:
`044c8a46` on `tt` and `8b645a88` on `di` (`tools/host/hashsum.sh`: `first-diff: none`). The PATH1 marks' order
is unchanged, because the digests (the GS worker's state, memory and registers every 50 frames) are identical. Not
yet checked: the Vita (a console pair, `natmapcall=3` against `natmapcall=2`, at the island's heavy view and in Traverse
Town). The time natmap now spends outside the walk is in the grid line's ms.
