# DMA + VIF1 natively: the senders, what is left, the order (plan, 2026-11-18)

The first component of [emulation-map.md](emulation-map.md) to take out. A plan only: nothing here is built. The
costs are copied from the docs named in each row, from builds before `natobj=2` became the Vita's default
(2026-11-17), so **no figure here is for today's defaults** (step 0).

**Sender names before #472 (2026-12-23).** The walk's census kept the last `PlatDmaSend` caller's name for a chain
started by a CHCR write. On channel 1, `func_00106b98`, `func_001274c8`, `func_00106e18`, `func_0015f388` and the HUD
below are such stale names (the first three and the HUD send on channel 2 only). The real senders are mdlpkt.c
`func_00108d90` (renderer A, the shadows' set-ups) and wm.x `func_00f67170` (the Gummi chains, with
`func_00f671d8` and gb.x's copies); `func_00127500` (the shadows' END blocks) is right. The tables of the #320
section are corrected; the older text is as written.

## What "native" means for this component

The walk (`host/null/dmawalk.c`, `kh1_dma_walk`, called from `host/null/plat_null.c`'s DMA sends) exists because the
game's draw code still builds PS2 DMA chains and VIF1 packets and sends them. Every native path so far (natcall,
natone, natbsend, natgrid, natmap, natobj) recognises a chain **after** the game built and sent it, and still keeps
VIF1's and VU1's state (STCYCL, TOPS / double buffer, the VF slots, VI registers, the program counter) as the PS2
would leave it, because other chains are still walked and read that state. `vu1.c kh1_vu1_obj_draw` is the clearest
case: natobj draws a part from its GPU mesh, then replays natone's per-packet TOPS swaps and slot loads by hand.
(Since #314, `natobjvs=1`, that state is written once per part or pay, not packet by packet: "Step 2: the VU state
written once" below.)

So the component is native when, for each sender:

1. the game's draw call produces the draw without building or sending the packet (the sender taken **at the call**,
   not at the walk);
2. nothing walked later reads the VIF1 / VU1 state that sender would have left.

When every VIF1 sender meets both, the VIF1 reader, the VU1 memory and register model and the walk's channel-1 path go.
The GIF channel (channel 2: 2D, HUD, text, PPP, texture uploads) is the GS component's, the next track.

## The senders on VIF1 (channel 1)

`dmawalk.h KH1_WK_*` sorts the walk's time by kind; the `walk senders` line splits "other VIF1" by the code that sent
it. Costs are ms of a 2 s window on the Vita (the island busier view / Traverse Town's First District unless said).

| sender (game code) | what it sends | native today | what the walk still does | last cost |
| --- | --- | --- | --- | --- |
| renderer B header `func_0015f798`, program `func_0015fc00` (mdlgs) | the colour / light / fog block; the program's MPGs and MSCAL | `natbsend=1`: handed to VIF1 / VU1 directly, no tag reader (native-plan.md "natbsend") | the send's op, VU state, the MSCAL's set-up run | 41-73 (game-thread-tables.md) |
| renderer B mesh (mdlgs `func_0015fd20` builds the records, the part is sent) | a part's packets: records, bone matrices, MSCNT | natcall / natone hand the chain over as one op; **`natobj=2`** (Vita default since 0.0.167) draws the part from its GPU mesh: 87-88 % of parts in a Second District fight, 40-51 % on the beach | the game still builds the packets; the send reaches `kh1_dma_walk`, `b_kind`, natone's gate, and the VU state is replayed per packet | 129-389 with `natobj=0` (70-80 % of it the VU1 programs' native forms in the hand-over); **with `natobj=2`: not measured** |
| map grid, six chains (grideff.c: P0 x2, P2 x2, P3 x2) | per visible cell a REF to its mesh batches and texture DIRECTs | `natmap=3` with C2 / C3 / C4: cells drawn from the room built at load (native-map-renderer.md "Closed") | reads the chain's tags; P3's cut batches walked word by word into `nd_23`'s clipper; sphere-map cells walked whole | P0 26-86, P3 42-174 of which "VU1" 5-104 (game-thread-tables.md, 0.8.170) |
| renderer A objects: the draw list's node send `func_00106b98` (dmapool.c) | per object: program REF, matrix, projection, the model file's block with inline textures | `p2ref` passes the textures by reference | the whole chain | 20-50, 13-27 outside VU1; judged "not worth a native path" (native-plan.md "Renderer A's object chains") |
| shadows `func_00127500`, `func_001274c8` (shadow.c) | P1 receivers, P5 silhouettes, P10 | native draws (`nd_*`) | the whole chain | 17-29 (Traverse Town), ~11 (Dive) |
| HUD VIF1 sends (gauge.c, dmgnum.c) | small | - | the whole chain | a few ms |
| Gummi C0 / C1 / C3 (wm.x / gb.x) | batch chains with masked unpacks | `natgummi`, `natgummi3`: native draws | every unpack; the parse lights each normal on the CPU | ~600 in the flight on 0.0.49; not measured since |
| event effects P6 / P7 / P8 (VM-driven) | rare | native draws | the whole chain | rare |
| VIF0: P21 at boot | VU0 micro upload | P21 is C (`PlatVu0RotRows`) | the send | ~0 |

What the table says:

- **Renderer B and the map are nearly all of it.** The rest (renderer A objects, shadows, HUD, Gummi outside the
  flight, effects) is ~40-110 ms a window together.
- **Most of "VU1 in it" is not microcode**: it is the native forms building payloads from VU memory inside the walk.
  Taking a sender at the call removes both the walk and that parse only if the draw comes from data kept on the GPU
  (natobj's meshes, natmap's room), not from a payload rebuilt per frame.

## The order

Each step lands behind a switch with today's path as the fallback, checked by host picture hashes and a Vita pair,
as every stage before.

| # | step | why this order | done when |
| --- | --- | --- | --- |
| 0 | **Measure today's defaults.** Vita runs with `natobj=2 natmap=3` (the defaults) on the island (`tt_vita.txt`: the walk 4,450-5,700, the busier view 6,560-7,000; two runs) and in a fight (`tt2_vita.txt goto=3,1,0`, 4,000-8,000), all with `vu0rtime=1`: `tools/vita/dma0_batch.sh` on VPK 0.0.184, read with `tools/vita/walkkind.py`. Existing log lines; no code. (The First District is left out for now: the island and the fight first, at the owner's choice.) | every figure above predates `natobj=2`; the order of steps 1 and 2 depends on what is left of B's mesh | the table above has a row for today's build |
| 1 | **The map at the call** (design below): the six grid chains drawn by natmap at the game's send, from the room and the game's own cell lists, with no walk; the cut P2 / P3 batches drawn whole by the GPU | the largest sender after natobj (P0 + P3 ~295 of the island's 616 ms); the map is ours, and natmap already holds every cell on the GPU | the grid rows of `walk by kind` at ~0 (the map's draw time moves to a `natmap call` line); host hashes identical but for the near slice (1c); Vita pair |
| 2 | **Renderer B at the call.** For a part natobj draws, the game's part send is not built or sent: the draw is handed to natobj from mdlgs, with the VU state a later walked chain reads written once (what `kh1_vu1_obj_draw` replays per packet now). A part natobj refuses keeps its chain | B's mesh is 64-124 on the island since natobj; the fight's figure decides how much is left | B mesh's walk row falls by the native parts' share; host hashes identical; Vita pair |
| 3 | **Renderer B's header and program** skipped when every part of the model went native: natobj reads the colour, F and flags from the game's data instead of the VU registers | 76 on the island, 2,034 sends a window for 317 mesh sends; depends on 2 | B header / program rows ~0 where natobj covers the model |
| 4 | **The rest of VIF1**: renderer A objects (77 on the island), shadows, HUD, Gummi, effects, each as a native draw at its sender or kept on a small VIF1 reader | small senders; worth it only as the last step before 5 | `walk by kind`'s "other VIF1" near 0 on the measured routes |
| 5 | **Retire the VIF1 / VU1 state model**: a counter of channel-1 sends still walked a window; where it is 0 the state bookkeeping is dropped, and the model stays only for what still sends | the end of this component | the walk's channel-1 path off on the measured routes with identical hashes |

## Step 0's results

**Island, run 1** (2026-11-18, VPK 0.0.184, defaults with `vu0rtime=1`; `tt_vita.txt` with an UP to the card's slot 1,
whose save is the Seaside Shack; the island from frame 5,532, not ~4,284 as in the older runs, so the stretch read is
5,600-7,000; 12 windows, **30.0 pictures/s, at the cap**: this route's island view is not the 18-21 pictures/s busier
view of game-thread-tables.md). Senders named with `addr2line` at the log's code base 0x8105e000.

| row (ms a window) | today | game-thread-tables.md, island, `natobj=0` (0.8.170) |
| --- | --- | --- |
| DMA walks, all | 616 | 524-680 |
| B header + program | 24 + 52 (2,034 sends each) | 41-60 |
| B mesh (VU1 in it) | **64 (60), 317 sends** | 133-204 |
| grid P0 | 92 | 72-86 |
| grid P3 (VU1 in it) | **203 (116)** | 149-174 |
| other VIF1 | 93: `func_00106b98` (dmapool, renderer A's objects) 77, `func_001274c8` (shadow.c) 11 | 76-88 |
| GIF | 90: `func_0015ff78` (mdlgs' texture uploads) 39, `func_00237018` 23 | 50-66 |
| game thread / GS worker / GPU thread | 1,415 / 783 / 1,133 | |

natobj in the run: 1,684 parts native (8,857 packets not sent), 480 sent for "over 31 bones". natmap: 4,140 cells
native, 0 walked, 0 chains walked whole.

What it says so far:
- **`natobj=2` took most of B's mesh out of the walk** (64 against 133-204). B's mesh is no longer the first row.
- **The map's translucent chain (grid P3) is now the largest sender**: 203 ms, 116 of it the clipper's work in
  `nd_23` for the cut batches. The map (P0 + P3) is half of the walks.
- **B's header and program are sent 2,034 times a window for 317 mesh sends**: for the parts natobj draws the mesh is
  not sent, but the header and program still are (76 ms). That is step 3's cut (renumbered 2026-11-18). It touches renderer B all the same:
  natobj reads the colour, F and flags the header leaves in the VU registers (`kh1_vu1_obj_key`) and checks the program
  is at its entry (`bd_prog`), so skipping them means natobj reading those from the game's data.
- Renderer A's objects (`func_00106b98`) are 77, more than the 13-27 outside VU1 that native-plan.md judged not worth it.

Island run 2 and the fight: owed (the owner runs them).

## Step 1: the map at the call (design, 2026-11-18)

**Where the map leaves the game** (decomp, src/gfx/grideff.c, grideff.nostrict.c, dmapool.c):
- `func_00107548(mtx, src)`, each frame: every cell of the grid through the camera (`func_00107ab8`: 0 inside, 1 needs
  clipping, else culled; the cell's state in `D_00494BA8[i]`). An inside cell's mesh A REF (`tbl[i * 4]`, the cell's
  batches in the map file) goes to list 0, which is P0's chain; a clipped cell's to list 1, P2's chain. Each list is
  the chain's own REF tags, right after its three set-up tags (`D_004761D0` = `D_004761A0` + 3 tags), double-buffered
  by `D_00351BD0`.
- `func_00107c48`: every visible cell's mesh B REF to P3's list (`D_0047E250` / `D_00482290`).
- `func_00107d30(task, kind)`: a draw task whose payload is the chain's head; `func_00106db0` sends it (VIF1 TADR the
  head, CHCR 0x105). The port's `PlatDmaPutVif1Chcr` -> `kh1_dma_walk` starts there.

**What the walk still does for a map chain today** (dmawalk.c's grid path, natmap.c): it gathers every tag of the
chain, runs the three set-up tags through VIF1 / VU1 (or C2 / C3's copies of them), finds each cell in natmap's table
by hashing its REF's words, tests it against the planes, hands each run to the native draw through the VU's state
(`kh1_vu1_map_draw` / `_map23_draw`: TOPS swaps, the payload, `tpc`), walks the cut batches' words (C4), and leaves the
VIF1, VU and GS state as walking the chain would (`nm_tail`).

**The change, in three parts, each behind its switch (`natmapcall=`):**

- **1a, the chain taken at the send.** In the port's VIF1 send, a TADR that is one of the six grid heads goes to
  natmap (`kh1_natmap_chain(kind, head)`), not to the walk. natmap reads the set-up from the chain's data as C2 does,
  reads the REF list in place (16 bytes a cell, no tag gathering), and draws every cell from the room, in the list's
  order, texture state by texture state as today. The cells' lookup is by the REF's address in a table natmap fills
  when it builds the room (no hash of the cell's words; natmap's `natgridhash`-style sampled check keeps a changed
  file honest). A chain with a cell natmap does not hold, a room not ready, or a sphere-map cell goes to the walk
  whole, as today (counted).
- **1b, the state left behind.** Every later VIF1 sender starts with its own set-up (renderer B's program send has
  BASE / OFFSET; renderer A's and the shadows' chains REF their program; the next map chain has its own set-up tags),
  so the VU state a map chain leaves should be read by no one. A check mode (`natmapcall=2`) runs the chain both ways
  and compares the VU / VIF1 state and the GS digests at the next send; where nothing differs, 1a stops writing the
  VU state (TOPS swaps, `tpc`, the set-up's run) and leaves only the GS state the chain's last DIRECT sets (`nm_tail`).
- **1c, the cut batches on the GPU** (below): what keeps P3 in the walk today.

**Finding before coding 1a (island run 1, windows 5,600-7,000, means of 12).** The walk's own phases for the map are
almost nothing: the tag gathering is 0.5 ms a window for P0's chains and 2.0 for P3's (`walk phases by kind`, `g0` /
`g3` tags). The rest of the grid rows is "data", and natmap's own timer over the same windows (the `natmap=3
(shadow)` line's ms) is **253 ms of the ~290**. So the map's "walk" rows are mostly natmap's native work booked under
the walk: its per-cell lookups, plane tests and runs' hand-off (~140, arith.), and the cut batches it walks again
through VIF1 into `nd_23` (the ~110 of "VU1"). The DMA / VIF1 emulation left in the map is those cut batches and the
VU state natmap still writes (1b).

Consequence for the order inside step 1: **1c first** (it is the VIF1 work the map still does, and the larger cut);
**1a and 1b after it, as structure, not speed**: they move the map out of dmawalk.c so step 5 can retire the walk, for a
gain of a few ms a window. natmap's own ~140 is native code; cutting it (a cell list kept from the frame before, as
`natgridmemo` did for natgrid) is a speed item for later, not part of this component.

**1a / 1b built (2026-11-18, uncommitted).** dmawalk.c `nmc_send`, called at the top of `dma_walk` for a VIF1 send at
one of the six grid heads (quiet walk, trace < 3, natmap 3, C2 / C3 on): the chain read in place (three set-up REFs, a
REF a cell, the END), the cells handed to natmap (P0 `kh1_natmap_draw`, P2 / P3 `kh1_natmap23_cell`), a cell natmap
leaves and C4's batches walked through the send's own VIF stream, natgrid's flush, natmap's tail, VIF1's end, the PATH2
stream published. Any other shape returns to the walk with nothing done. Config `natmapcall=` (host
`KH1_HOST_NATMAPCALL`); the Vita's log line `natmapcall=N: map chains taken at their send ...`.

Host A/B (the PT-BR host, `KH1_HOST_QUIET=1 VITALIKE=1 NATIVE=1 VU1=1 VU1TR=1 NATP0NEAR=0`, di_jump to the Destiny
Islands room with the stick turning the camera to frame 7,000, `GSQ_CHECK=50`):
- **1a (`natmapcall=1`, the default):** 2,921 map chains taken at their send, 0 refused; GS digests 140 of 140 identical
  to `natmapcall=0`.
- **1b (`natmapcall=2`, the set-up left out while nothing is walked):** 2,921 taken, every one without its set-up, and
  **78 of 140 digests differ** from frame 3,150 on: the frame's commands' state (GS memory, command counts and
  registers the same). So a VIF1 sender after the map chain reads what the map's set-up leaves in the VU, against this
  plan's premise. 1b stays off.
- **`natmapcall=3`** (VU qw 0-47 written, no set-up run, no BASE / OFFSET, no tag 2): the same 78 of 140 differ.
- **The hunt (2026-11-18, the set-up's pieces one at a time, the same A/B):** only the two PATH1 marks the set-up's
  MSCAL and tag 2's MSCNT put on the GS worker, with no VU work at all: **0 of 140 differ**; all the VU work without the
  marks: 78 differ. So no later sender reads the VU state a map chain's set-up leaves: only the marks' place in the GS
  worker's order mattered. **1b fixed**: the marks put at the chain's start, the set-up left out; `natmapcall=2` is the
  default (1 is 1a alone). Host A/B: 2,921 chains, all with the set-up left out, 0 of 140 differ. This also removes
  step 5's obstacle for the map: its VU state is read by nobody.
- Rebuilt host, same route, `natmapcall=1` again: 0 of 140 differ (2,921 taken, 0 refused). **1a done on the host.**

**The Vita, 0.0.187** (2026-11-18, the owner's config and play on the island, frames 3,931-17,094, 111 windows, 27.4
pictures/s; the same config and kind of play as 0.0.185's run): `natmapcall=1` takes **every** map chain at its send
(102-121 a window), 0 not taken, 0 cells walked, 0 set-ups late; 0 bad DMA sends, no error line. The rows against
0.0.185: grid P0 69 (70), grid P3 106 (105), walks 557 (581): 1a moves the map out of the walk's code, not its time, as
measured before coding it. With 1c and 1a the map's chains no longer go through the DMA walk or the VIF1 reader at
all; what is left of them is natmap's own native work and the set-up still run through VU1 (1b, off).

Not in this step: replacing the REF lists by cell indices (overriding `func_00107548` / `func_00107c48`, the game's
code); with 1a the lists are only read by natmap, and building them is cheap game code.

**What it removes**, island run 1: the grid rows (P0 92, P3 203). Part of it stays as natmap's own draw time (the runs'
payloads and stubs), so a `natmap call` line times it apart; that remainder is the ceiling's discount, not measured yet.

### 1c: the cut P2 / P3 batches drawn whole by the GPU

Grid P3 is the largest walk row on the island (203 ms a window, 116 of it "VU1"). That "VU1" is not microcode: it is
the batches a plane cuts, which natmap cannot draw from the room.

**What happens to a cut batch today** (natmap.c `kh1_natmap23_cell`, vu1.c `kh1_vu1_map23_box_in` / `_pts_in`):
- per cell, its box against the planes; for a cell that crosses, each batch's box, then each batch's vertices (the
  room's CPU copy) through the clip matrix: out when `cw <= 0`, `cz > cw`, `cz < -cw` or the screen w `<= 0`;
- a batch that fails (C4, `natmapc4=1`): the room's run flushed, the batch's own VIF words walked again
  (`kh1_natmap_walk_words` -> `dmawalk.c nm_walk_words`: STCYCL, UNPACKs into VU memory, MSCNT), and its MSCNT runs
  `nd_23`: natvb3's lookup, the strip built on the CPU, its triangles clipped;
- on the Vita the clip is `natp23eye=0`'s (the log's `natp23eye=0` line): Sutherland-Hodgman in plain float, not the
  program's rounding; a batch with a vertex behind the eye goes back to the VU program and the GS path (0 in island
  run 1).

Island run 1: 9,000 P3 cells offered a window, all drawn from the room, 360 of them batch by batch, **1,020 cut
batches walked** (~0.11 ms each, arith. from the 116 ms).

**What the GPU already does for the ground.** P0 on the Vita is drawn whole: `natp0near=0` (vu1_draw.h
`kh1_vu1_nd0_near`), and the GPU's own clip takes its triangles at the near plane. The decal bug of di-decal-lift.md
came from the mismatch: a P3 decal clipped on the CPU into fans is a different triangle from the P0 ground under it,
and on the Vita's float depth their depths do not tie (`natp23lift` lifts the fans' depth to hide it).

**The change: `natmapc5=1`.** A P3 (and P2) batch that crosses a plane is drawn from the room like every other batch:
whole, in the cell's run, the GPU clipping it as it clips P0. No per-batch plane test, no walk of its words, no
`nd_23`, no CPU clip.
- **Same rule as the ground**: a decal batch and the ground under it are both whole triangles through the GPU's clip,
  so their depths come from the same triangles, which is what a decal needs. `natp23lift` is not needed for them.
- **What differs from the PS2**: the program's -z pass cuts at w = 1 (the game's clip matrix has z = w - 2,
  native-plan.md "P2 / P3 behind the eye"); the GPU cuts at its own near plane. The slice between the eye and w = 1,
  one unit in front of the camera, may then show a layer the PS2 cut. P0 already draws that slice on the Vita and no
  report has come from it. The x / y passes are the GPU's already.
- **The far side**: the program has no +z pass, so a triangle past the far plane is drawn by the PS2 with its z
  clamped (renderer-spec; native-plan.md "P2 / P3 past the far plane drawn natively", `natp23far`'s 0x100 flag). A
  batch whose box crosses the far plane keeps that: the room's draw for it carries the far flag (depth clamped in the
  shader, as natp23far's fans), or, if a draw cannot carry it per batch, such batches stay on C4 (counted).
- **If the near slice matters** (a layer seen where the PS2 shows none): the fallback is a user clip plane at the
  program's own plane, `out float oclip : CLP0` = cz + cw in the native map shader. The Vita's shader compiler takes
  it (vitaGL's own fixed-function shader uses `CLP0` for `glClipPlane`, third_party/vitaGL/source/shaders/ffp_v.h).
  P0 would get the same plane, so ground and decal stay one rule. Not the first choice: it costs a varying on every
  map vertex and must be checked on the hardware for whether the cut is geometric or per pixel.

**What it removes**, island run 1: the 1,020 cut batches' walk and `nd_23` (the ~116 ms "VU1" of grid P3), and the
per-batch box and vertex tests on the 360 cells that cross (inside the other ~87 ms; not split by the log). A ceiling,
not a forecast: ~2 ms a picture at this run's 30 pictures/s; the heavy view had P3 at 4.0-4.7 ms a picture.

**Code** (all ours: natmap and the map's native draw):
- natmap.c `kh1_natmap23_cell`: with `natmapc5=1`, the cell's box test only decides whether any batch is past the
  far plane; no `m23_cut`, no `kh1_natmap_walk_words`; the far-flagged batches as above.
- the room's draw for P2 / P3 (`kh1_vu1_map23_draw`, natdraw.c's map form): the far flag per draw if needed.
- config `natmapc5=` (Vita and host `KH1_HOST_NATMAPC5`); `0` keeps C4; the log's C4 line gains the batches drawn
  whole across a plane.

**Built (2026-11-18, uncommitted; on by default, `natmapc5=0` off):**
- vu1.c `kh1_vu1_map23_far_ok`: the box's corners, then the batch's own vertices, against the far plane only (cw > 0,
  cz > cw less `map23_box_in`'s cw / 4096 margin), with the matrix `map23_box_in` / `map23_pts_in` use (grid_cm, C2's
  or the VU's).
- natmap.c `kh1_natmap23_cell`: a cell across a plane whose box is free of the far plane is drawn whole without a
  per-batch test (`kh1_natmap_c5_cells`); in a cell that does reach it, each cut batch free of it is drawn whole
  (`kh1_natmap_c5_batches`) and only the others go to C4.
- shadergen.c, the map variant's fog: `1 / clamp(w, 2^-20, 1e30)` instead of `1 / w`, so a vertex behind the eye takes
  the near side's F (unchanged to the bit for every vertex drawn before, all with w > 2^-20). The shader's source
  changes, so the Vita compiles it once more into its cache.
- Logs: the Vita's `natmap cells left` line ends with `natmapc5=N: cells across a plane drawn whole, batches across the
  near plane drawn whole`; the host's summary has a `natmapc4= ... natmapc5=` line. Config `natmapc5=`, host
  `KH1_HOST_NATMAPC5`.
- `natmap_test`: a stub `kh1_vu1_map23_far_ok` (0 by default, so the C4 sections stay as they were) and a C5 section:
  with the island's map (dh00_03) every one of the 535 cells is drawn, all 634 stubs from the room, 0 walked (C4: 510
  batches walked); 488 cells whole by their box. 345 checks, 0 failed (dh00_03, al00_01, di00_03).

**First Vita run (0.0.185, 2026-11-18, the owner's own config and play on the island, frames 2,254-14,452, 103
windows, 27.3 pictures/s; `natmapc4=0` in that config, `fps=0`).** Not a pair with island run 1 (another route, another
config, uncapped), so read the rows, not the rate:

| row (ms a window) | island run 1 (0.0.184, C4) | 0.0.185 (C5) |
| --- | --- | --- |
| grid P3 (VU1 in it) | 203 (116) | **105 (4)** |
| grid P0 | 92 | 70 |
| natmap's own timer | 253 | 89-105 |
| walks, all | 616 | 581 |

C5's line: 352-453 cells across a plane drawn whole a window, every one by its box alone (0 batches needed their own
test, 0 left to C4); `natmap cells left` 0 walked; 0 bad DMA sends; no error line. The cut batches' VIF1 walk and
`nd_23` are gone from the map. The B mesh row (124) and other VIF1 (117) are higher than run 1's because this play
had more characters on screen; they are not C5's. The owner looked at the island on 0.0.185: the decals and the near
slice are right. **1c done; `natmapc5=1` stays the default.**

**Checks**:
- host `natmap_test`: every cut batch drawn from the room, none walked (done, above); host GS digests unchanged outside the map;
- host stand-in pictures (`kh1-gxmcheck`, `KH1_HOST_GXM_DF32=1`, the Vita's P0 rule): on against off at the ledge by
  the shack's door (`di_decal_vita.txt`) and the beach. They will differ by design: the diff must lie only in the
  slice in front of the camera, and the decals must be whole;
- Vita: island run with `natmapc5=1` against `0` (two a side), the walk's grid P3 row and the C4 line; and the
  ledge view by eye for the decals.

## Step 4, first: what "renderer A's objects" are on the island (2026-11-18)

The walk's "other VIF1" row is led by the sender `func_00106b98` (dmapool.c, the draw list's node send): 40-83 ms a
window on 0.0.187, 9-22 of it "VU1", 220-300 sends, 5-8 MB a window of which 4-6 MB DIRECT (the walk senders line).
The chains it sent at the island (host, `KH1_HOST_CHAINLOG=6000:6001`, frame 6,001), named by their programs' sizes
(an MPG of n instructions is a REF of n / 2 + 1 qwords; renderer-spec 2.1's table):

| chain | tags | program | what it is |
| --- | --- | --- | --- |
| 2 a frame | REF 188 qw (the program), REF 9 (the matrix), REF 42 (projection, MSCAL), REF 2 (header), **REF 2,231-2,502 qw into the map file**, END | P4 (373) | **the map's two far meshes** (renderer-spec: "the two map meshes of the `.bin`", natmap's survey: "far meshes (P4): 2 sections in every map, own inline texture IMAGE uploads; fans"), which natmap left on the walk |
| 2 a frame | REF 201 / 235 qw, END | P0 (400) / P3 (468) | the grid programs' uploads before the map chains |
| `func_001274c8` + `func_00127500` | set-up REFs (program 185 qw), then an END block of 36-120 qw | P1 (368) | the projected shadows' receivers |

So on the island the row is not props: it is the far meshes, and most of their bytes are their textures, uploaded
inline every frame (DIRECT TRXPOS / TRXREG / TRXDIR, an IMAGE of 1-4 K qw, a CLUT), then their batches.

**The design (4a, `natfar=`): the far meshes at their send, as natmap does for the grid.**
- At the send (the same hook as `nmc_send`), a chain of that shape: tags 0-3 (program, matrix, projection, header:
  ~240 qw) run through VIF1 / VU1 as today, since 1b showed later senders read the VU state a set-up leaves.
- Tag 4, the far mesh's block in the map file: read **once** when first seen (keyed by its address and length, with
  natmap's sampled hash and the room's generation) into a plan, in the block's order: each texture upload as the GS
  worker ops p2ref makes (GIF tags copied, pixel runs by reference, so texsrc binds them to their source as now), each
  GS state DIRECT as its words, each batch as a natvb entry (P4's form, natvb0's cache: its vertices kept on the GPU).
- Each frame after: the plan handed on in order, the batches drawn with the matrix the set-up just left (nd_0's P4
  payload, as `kh1_vu1_grid_draw_run` hands natgrid's), with no VIF code reader, no unpack, no skim of the texture data.
  natvb's own checks decide whether an entry still holds; a changed block (a room load) builds the plan again.
- Fallbacks: another shape, a batch natvb refuses, a texture packet that does not parse: the chain walked as today.
- The P0 / P3 program uploads (~200 qw each, no data) and the shadows (P1) stay on the walk for now: small.

**What it removes**: the walk of the far meshes' blocks (most of `func_00106b98`'s 40-83 ms a window on the island; the
split between the far meshes and the program uploads is the first thing the build's log line gives). The GS worker's
side of the textures is unchanged (stage 7's). Coordination: none (map data, natmap's area).

**First piece built (2026-11-18): the split.** The P4 batches are already natvbmap hits found by their unpacks'
addresses (nd_0's P4 form) and the pixels go by reference, so how much of `func_00106b98`'s row is the far meshes is
not known; 1a's lesson was to measure before building. dmawalk.c `ov_shape` sorts each "other VIF1" send by its chain's
first tags (far mesh: five REFs, one of 512 qw or more, then END; a program alone: one REF then END; a set-up with no
model; an END block with data; other), and the Vita's watchdog prints `other VIF1 by shape (ms, VU1 ms, sends, KiB)`.
The plan below is built only if the far meshes hold most of the row.

**The split on the Vita (0.0.188, 2026-11-18, the island, 112 windows; ms a window):** far mesh 79.8 (VU1 43.0, 278
sends, 10.5 MB), the shadows' set-up 24.5 (7.7) and END blocks 12.3 (6.9), the program uploads 8.6, other 0. The far
meshes are ~64 % of the row, so the plan was built.

**natfar built (2026-11-18, uncommitted; on by default, `natfar=0` off):**
- natmap.c: `kh1_natmap_cell` in far mode (`nm_far`): IMAGE packets accepted in a DIRECT (skipped, handed on with
  it), every triangle double-sided (P4: nd_0_build clears the 0x20 flag), the DIRECTs and batches recorded in order;
  `nf_gpu` lays the batches out in natmap's reserve as gpu_cell does (put0's form, F and vf31's scale baked in); 8 plans
  a room, reset with the room; `kh1_natfar_block` hands a plan on: each DIRECT through `direct`, the batches between
  them as one payload (PATH1 marks first), the block's STCYCL returned. A changed key (F, the scale) or a changed
  block (sampled hash) goes to the walk.
- vu1.c `kh1_vu1_far_ready` (nd_0's P4 gate: P4 at its entry or idle, nothing held; vf31, I, nd0_mat) and
  `kh1_vu1_far_draw` (P0's payload form with P4's idle PC, qw48 left as it is).
- dmawalk.c: at tag 4 of a far mesh chain (five REFs and END, the block 512 qw or more; the chain is sent with TTE, so
  the tag's upper words must be NOPs), the block from the plan; `nf_direct_cb` hands a DIRECT on as vif_block does (p2ref
  pixels by reference).
- Logs: Vita `natfar=N: far mesh blocks drawn from the room ...`; host summary `natfar=`; config `natfar=`, host
  `KH1_HOST_NATFAR`.

Checks done:
- `natmap_test` on the 180 map files: **all 360 far meshes** (sections 2 and 3's +0x90 REF) planned and drawn twice from
  their plans, 2,776 batches in 898 payloads, 4,490 DIRECTs; 346 checks, 0 failed.
- Host A/B (the island route as 1a's): **0 of 140 GS digests differ** with `natfar=1` against `0`; 3,800 far mesh
  sends drawn from the room (19,453 batches in 4,679 payloads, 23,395 DIRECTs), 6 plans, 934 sends walked with P4 not
  ready.
- The same route, 1b fixed (`natmapcall=2`, the set-up left out, its PATH1 marks put): 2,921 chains, all with the set-up
  left out, 0 of 140 differ; together with natfar, 0 of 140.

**The Vita, 0.0.189** (2026-11-18, the owner's config and play on the island, 81 windows, 28.3 pictures/s; ms a
window against 0.0.188's run of the same kind):

| | 0.0.188 | 0.0.189 |
| --- | --- | --- |
| far mesh shape (VU1) | 79.8 (43.0), 278 sends | **65.0 (29.9)**, 262 sends |
| natfar: drawn from the room / walked "not ready" | - | **112 / 151** a window |
| natmapcall: chains taken / set-up left out | - | 112 / 112, 0 walked |
| shadows' set-up + END blocks | 24.5 + 12.3 | 23.1 + 9.5 |

0 bad DMA sends, no error line. natfar draws the map's two far meshes every frame (112 a window, ~2 a picture); the
"not ready" ones are more chains of the same shape (five REFs and END with a block of 512 qw or more) whose program is
not P4: renderer A objects of another program, still walked.

**The "not ready" ones are P2 objects (2026-11-18).** Host, the reasons counted: all 932 refused at the VU's PC 0x00d,
P2's entry (P0 0x0c, P4 0x0c / 0x45), none for the program in micro memory, the switches or held unpacks. So they are
renderer A's fogged objects (P2, "P0 + per-vertex fog": the area props `func_001148c8` loads) in the same chain shape.

**natfar=2 (the default; 1 P4 alone):** when the VU is at P2 (`kh1_vu1_map23_ready(1, ...)` from the object's own
set-up, the grid's cached state dropped before and after: `kh1_vu1_grid_unready`), the block is planned in far mode
with P0's cull rule (not P4's double-sided one) in the map form (F from w in the shader, the colour scale baked in,
each batch's bounds kept), and drawn with `kh1_vu1_map23_draw` (P2's qw48 template set, its idle PC) only when every
batch is inside the planes this frame (`map23_box_in`, nd_23's no-clip case); a batch across one sends the block to the
walk (nd_23's clipper), counted. Host A/B on the island route: **0 of 140 digests differ**; 4,734 renderer A blocks
drawn from the room (934 of them P2 objects), 23,193 batches in 5,613 payloads, 28,065 DIRECTs, 11 plans; 0 not
ready, 0 refused, 0 across a plane. `natmap_test` and `dmawalk_test` pass.

**The Vita, 0.0.190** (2026-11-18, the owner's config and play on the island, 86 windows, 27.6 pictures/s; ms a window):

| | 0.0.188 | 0.0.189 (P4) | 0.0.190 (P4 + P2) |
| --- | --- | --- | --- |
| far-mesh-shaped chains (VU1 in it) | 79.8 (43.0) | 65.0 (29.9) | **43.8 (9.3)** |
| natfar: blocks drawn from the room / walked | - | 112 / 151 | **~258 / 0** (~148 of them P2 objects) |
| other VIF1, all | 107-117 | 108 | **86** |

0 bad DMA sends, no error line, the picture right by the owner's eye (0.0.189's horizon checked; 0.0.190 played). Every
renderer A chain of that shape now comes from the room: 0 not ready, 0 refused, 0 across a plane. What is left in the
row (~44 ms) is those chains' set-up tags (the program's MPG of ~188-201 qw, the matrix, the projection and its MSCAL:
the 9 ms of VU1 left) and the DIRECTs' hand-on (~1,290 a window, the pixels by reference): taking the set-up from the
game's data, as C2 did for the grid, is what would cut it further.

**Checks (the plan's)**: a `natfar_test` on the user's extracted map files (every far mesh's block planned, the plan's ops equal to
what the walk hands on); host GS digests identical `natfar=1` against `0` on the island route (the same A/B as 1a);
the Vita's `walk senders` row for `func_00106b98` and a look at the horizon.

## Step 4, second: the shadows, and renderer A's set-ups (design, 2026-11-18)

**What the shadows are** (decomp src/gfx/shadow.c, shadow.nostrict.c; renderer-spec 3.4). The projected shadows'
receivers: `func_00127568` builds, every frame, the triangles of the collision geometry under each shadow
(`func_00114f50`, mapcoll) with their projected texture coordinates, as P1 batches (the tag, then a position, a float
colour and a float STQ a vertex). Each receiver is two VIF1 sends from the draw list: `func_001274c8` the set-up chain
(REF P1's MPG 185 qw, REF 9, REF 42 with MSCAL 0, REF header 2 qw, END) and `func_00127500` the END block with the
batch's words. P1's runs are already native (`nd_1`: P0's payload from VU memory; 204 runs a window on 0.0.190, 0
given back). The data is new every frame, so unlike the map nothing can be kept: native here means not unpacking it
into VU memory and not running the set-up on the VU.

**Where their time goes** (0.0.190, island, ms a window): set-up chains 21.5 (VU1 8.2: the MSCAL 0 set-up run), END
blocks 10.8 (VU1 6.4: nd_1). The `VIF1 feeds by kind` line puts **16 ms of the other VIF1 row in MPG uploads**: every
renderer A chain (far meshes, P2 objects, shadows, the grid programs) sends its program each time, ~190-200 qw.

**The design: renderer A's set-ups owed, not run (`raset=`), then the shadows' END blocks native (`natp1call=`).**
1. **raset.** A renderer A set-up (REF MPG, REF 9 qw, REF 42 qw with MSCAL 0, BASE / OFFSET: the grid's C2 shape after
   the MPG) is read from the game's data as C2 reads the grid's: the matrix (P x W folded), I, the colour scale and the
   fog's A / B, P1 / P2 / P4 alike (the same MSCAL 0 set-up as P0's, vu1_nat.h nat_map_setup). The MPG, the unpacks
   and the set-up run are owed, not done: the PATH1 mark of the MSCAL is put (1b's lesson), and anything that would
   run a VU program or read VU memory before the next set-up (a walked batch, a fallback) pays the owed set-up first,
   as nmc_need does for the map. natfar (P4, P2) draws from the owed state instead of the VU's.
2. **natp1call.** At the END block's send, its words (STCYCL, UNPACK of the tag and 3 qw a vertex, MSCNT) read in
   place and P1's payload built from them as nd_1_build builds it from VU memory, with raset's matrix: no unpack, no VU
   run. Any other shape, or a vertex nd_1 would give back, pays the owed set-up and walks.
- **What it removes, ceiling:** the MPG uploads (16), the set-up runs and the unpacks of every renderer A chain
  (part of far / P2's 44 and the shadows' 32): roughly 40-55 ms a window on the island; not measured until built.
- **Checks:** host GS digests on the island route (as natfar's), each switch alone and together; the shadows under
  Sora by eye on the Vita.

## Hard parts

- **Shared VU state.** As long as one VIF1 sender is walked, every native sender before it in the frame must leave
  VIF1 / VU1 as the PS2 would (natobj does it by hand now). Steps 1-3 move that write ahead of the walk; only step 5
  removes it.
- **Draw order.** A draw taken at the call must be recorded where the chain would have been in the frame's order (the
  draw list's key order is the painter's order, renderer-spec 4.2).
- **Coverage.** natobj's fallbacks ("not a P18 / P11 / P15 part", "over 31 bones") and natmap's sphere-map cells keep
  their chains. The VIF1 path can only go when they have native forms too.
- **Ownership (2026-11-18).** The whole DMA + VIF1 track is the owner's, renderer B (natobj.c, the hook, natbjoin)
  included: the collaborator knows. Steps 2 and 3 need no coordination.

### raset / natp1call: built, off by default (2026-11-18, uncommitted)

Built as designed above (dmawalk.c `ra_*`, `p1_send`; vu1.c `kh1_vu1_ra_*`, `kh1_vu1_p1_block`; config `raset=` /
`natp1call=`, host `KH1_HOST_RASET` / `KH1_HOST_NATP1CALL`). Host A/B on the island route: with `raset=1` (and with
natp1call too) **78 of 140 digests differ** from frame 3,150 (9,348 set-ups owed, 4,283 dropped, 5,065 paid; 4,732
blocks by natfar, 4,616 shadow END blocks native, 0 refused). Located:
- `raset=2` (each owed set-up run on the VU and compared): the matrix equals the VU's in all 9,348 (P1, P2, P4); P4
  equal in every field. The "differ" bits are fields those draws do not read (P1's colour scale and I; P2's vf31,
  whose colour scale is vf27 = qw6, which C2's slot takes). Digests identical.
- `raset=1 natfar=0` (owed, never dropped on that route, all paid, blocks walked): digests identical.
- So the state is right; **the drop rule is what diverges**: a send that starts with its own MPG does not overwrite
  everything the owed set-up would have left. Next: pay instead of drop (keeps the MPG / set-up savings only where no
  VU run follows), or find what the dropped set-up leaves that a later send reads.
Off by default until the A/B is 0 of 140.

## Step 2: renderer B, first pieces (2026-11-19)

**What is left of B's mesh in the walk** (0.0.191, island, a window): natobj draws 85 % of the drawn parts (952 of
1,120); natone hands over the other **280 chains** (112 P10 shadow casters, 168 P18 parts), every one refused by
natobj for the same reason, `over 31 bones`. B's rows: mesh 137 ms (VU1 107), program 48, header 35.

**natobjpack (built, on by default, `natobjpack=0` off; host `KH1_HOST_NATOBJPACK`).** natobj's lit form took two
matrices a bone in u_m (the matrix and its light rows, all 0), so 31 bones at most in u_m's 64. Every natobj vertex has
a zero normal, so the light rows are multiplied by 0 whatever they hold: the bones now go one matrix each, back to
back (the vertex index 1 + i, not 1 + 2 i), with a zero matrix after the last, up to **62 bones** a part.
`natobj_test` updated (the payload's layout, the lit form's index, the bone mask 63): 6,758 checks, 0 failed.

**What the models say** (`natobj_test` on the 11 extracted Destiny Islands models): 18 parts over 32 bones, **11 of
them over 62** (up to 111). So packing covers 7 of the 18; the large parts (the characters' bodies, likely the ones
the Vita's 280 chains are) need **a part split into bone groups**: its records sorted into sub-meshes of at most 62
bones each, a draw each, from one VU state replay. That is the next piece.

**Bone groups (built 2026-11-19, with natobjpack).** `kh1_natobj_mesh` places a part's records in order into up to 4
groups of at most `kh1_nat_mats - 2` bones each (a record that would not fit starts the next group); each group's
indices are contiguous, its vertices index its own bones (1 + the place in the group). `no_draw_groups` hands the part
over a group at a time: the first through `kh1_vu1_obj_draw` (the chain's VU state as natone leaves it), the others
through `kh1_vu1_obj_more` (their payload only). The `[O4]` line gains `natobjpack=N: K more draws for parts in bone
groups`. `natobj_test` on the 11 models: **all 68 P18 parts built** (58 before, 10 refused for their bones), all 14 P10
meshes equal to their packets (5 before), 6,827 checks, 0 failed; one part refused for the 2 MiB reserve.

What the host cannot check here: the GS digests change by design (the payloads' matrices are laid out another way), so
the picture is the check: the natobj_test equalities above (every triangle, vertex and payload matrix) and the Vita by
eye (the characters, their shadows).

**raset with the pay rule (2026-11-19): still 78 of 140.** Pay instead of drop (`raset=1` now pays an owed set-up
before any other send; 3 is the old drop rule): 9,348 owed, 0 dropped, all paid, and the same 78 digests differ, with
natp1call or without. With natfar off (blocks walked after paying) it was 0 of 140, so what differs is the *order*: a
paid set-up runs later than it came, after the block's native draws, and its header tag's MSCNT (the program's entry
run, which can kick to the GS) then writes after those draws. Keeping that order means running the set-up where it
comes, which leaves nothing to owe. **raset and natp1call stay off**; the shadows stay on nd_1's path (drawn natively,
the right picture on 0.0.191). What would still pay here is not owing the set-up but skipping an MPG already resident.

**The shadows' END blocks natively, without raset (2026-11-19; `natp1call=1`, the default now; raset stays 0).** The
set-up runs where it comes, so the order is the PS2's; at the END block's send (`p1_send`), when the VU is at P1 as nd_1
takes a run (`kh1_vu1_p1_ready`: P1 in micro memory at 009 / 03b / 0f0, nothing held), its words are read in place and
each batch drawn as nd_1 draws it with the VU's matrix (`kh1_vu1_p1_block`): no unpack into VU memory, no VIF code
reader. Host A/B on the island route: **0 of 140 digests differ**; 4,617 END blocks drawn from their words, 0 refused.

**The MPG uploads.** The skip of a program already resident (vu1.c `mpg_same` / `mpg_keep`) already applies to every
VIF1 sender (it is gated on natone, on by default). What is left is the common case, programs alternating at the same
micro memory address (P0, P3, P4, P2, P1, renderer B's): a changed program is now written in one copy with micro_gen
moved once (it is only compared with tr_find's generation), not word by word. Same micro memory, same lookups.

**0.0.193 on the Vita: renderer B broken, cause found (2026-11-19).** The owner's screenshots show the characters'
triangles stretched across the screen. The log: natobj drew **1,850 parts a window natively** (952 on 0.0.191), `over
31 bones` 0 (~280 before), 82 more draws for the bone groups, the reserve 1,322 of 2,048 KiB; the shadows' END blocks 41
a window native, 0 refused; no error line. The cause: the packed payload went to the GPU thread as `KH1_NAT_LIT_PROG`,
whose fold (`kh1_nat_fold_lit`) folds only the odd matrices (the even ones being the light rows in the old layout), so
half the bones reached the shader unfolded. Fixed: the packed layout is its own program number `KH1_NAT_LITP_PROG`
(102), folded by `kh1_nat_fold_litp` (the colour block as it is, every matrix after it folded); pipes.c treats it as the
lit form otherwise. The host never takes natobj's native path (0 parts), so the Vita is the check.

**0.0.194: the picture right, the horizon slower (15 against 22 pictures/s), cause found (2026-11-19).** At the
island's horizon the game thread is full (~1,830 ms a window at ~29 pictures) and its "rest" rose. natobj's `[O4]`
there, a window: **reserve full ~2,100, ~10 resets, ~700 meshes rebuilt costing ~500 ms**. With every part native (the
bone groups) the 2 MiB mesh reserve no longer holds the view's parts, so it is emptied and every mesh built again, over
and over. The walk itself fell (551 -> 438 ms a window; B mesh 137 -> 65). Fix: the reserve 5 MiB (`natobjmb`, was 2)
in a 24 MiB arena (`natvbmb`, was 16: the reserve may be at most a quarter of it). Tried first on 0.0.194 through
config.txt, then the defaults.

**Renderer B on the host (2026-11-19).** The host never took natobj's native path: its build (`census.py`) did not link
host/ovr nor weaken the override table's game functions, so the model draw's hook that fills natobj's part table never
ran. `census.py --ovr` now does what tools/vita/build.py does (each overrides.tsv function weakened with objcopy, a
kh1c_ alias, host/ovr linked); the default host build is unchanged. The host's natvb arena default is 24 MiB, as the
Vita's, so natobj's 5 MiB reserve fits. Island route, `KH1_HOST_NATOBJ=2`: **43,446 parts drawn natively** (447,893
packets not sent), 60 meshes built, 0 reserve full; 7,687 not a part (natone's chains with no part there), 44 VU not at
the entry. So renderer B's later steps (its header and program) can have the GS-digest A/B with natobj=2 on both
sides. (natobjpack itself changes the payloads' layout, so its own check stays the picture: the Vita, or the GXM
stand-in's hashes.)

## Step 3: renderer B's header and program (done 2026-11-19: bowe=1)

Where it stands on 0.0.194's horizon (ms a window): B header 44 (3,531 sends), B program 50 (3,531 sends, 24 VU1); B
mesh 7 (closed: natobj draws every part). What is known:
- **The header** (`mdlgs.nostrict.c func_0015f798`) is one static chain, `D_00272CF0` (END, 18 qw: FLUSHA, NOPs,
  FLUSHA, STCYCL 4,4, UNPACK V4-32 9 -> VU qw 0). The game writes into the chain's own data first: either the part's
  16-word light block at `D_00272DA4` (when the entry's x48 bit 0 is set) or its colour x20..x2C at `D_00272D94`, and
  the fog word x3C at `D_00272DE4`[3]. It runs nothing on the VU; natbsend already copies it in without the walk, so
  its ~12 us a send is the send's own path (PlatDmaSend, kh1_dma_walk's classification and clocks, hud_send).
- **The program** (`func_0015fc00`: 1-3 MPGs, MSCAL 0, BASE, OFFSET) runs the part's set-up on the VU, which reads the
  header's 9 qw; natobj then reads its result: `vu1.c bd_key` takes the colour from vf01's low bytes, F from vi12 >> 4,
  the flags from vi12 bit 15 and vi13 bit 15 (P15: 0x8000), and `bd_prog` the program at its entry.
- So the two leave together: for a part natobj draws, the colour / F / flags taken from the header's data (the
  mapping header word -> vf01 / vi12 / vi13 still to be read, from the program's MSCAL 0 set-up or empirically), the
  program from the chain's address (`b_prog[]` -> its number), and the header and program sends not run on the VU.
- raset's lesson applies: a set-up run later than it came can move what it kicks to the GS. First count whether a B
  program's MSCAL 0 run kicks at all (if not, only its PATH1 mark's place matters, as with 1b).

Next, in order: (1) the kick count of B's MSCAL 0 runs; (2) a check mode in natobj comparing the key from the header's
data with bd_key's from the VU, over the island route on the host (`census.py --ovr`, `KH1_HOST_NATOBJ=2`); (3) the
header / program owed for natobj's parts, paid before a mesh chain that is walked, the MSCAL's mark at its place;
host GS digests natobj=2 against natobj=2 with the change, 0 of 140 to keep.

**Step 3, task 1 done (2026-11-19): renderer B's MSCAL 0 runs do kick.** Host (`census.py --ovr`, `KH1_HOST_NATOBJ=2`,
the island route, 7,000 frames; dmawalk.c counts kicks made while bs_run's MSCAL runs): **51,177 program sends' MSCAL
runs, 5,539 kicks to the GS (11,078 qwords: 2 qwords each)**, ~11 % of the runs. So B's set-up is not only VU state: on
some programs or parts it sends a 2-qword GIF packet, and owing the set-up would move those kicks after the part's
native draw (raset's failure). Next: which programs / parts kick and what the 2 qwords are (a GIF tag and one A+D
write, likely; from VU memory the header or the MPG filled). If they come from the header's data, natobj can put the
same packet at the program send's place (the PATH1 mark's), owing only the VU work; else the program send keeps its
run and only the header's VU copy can go.

**Step 3, task 1 continued: which kick, and what (2026-11-19).** All 5,539 kicks come from **P10** (the shadow
casters' program) and are one 2-qword packet: GIF tag `00008001 10000000 00000001 00000000` (NLOOP 1, EOP, one PACKED
register, register 1 = RGBAQ) and the RGBAQ `(0, 0, 0, A)`, A seen as 0x40 or 0x3F: the shadow's colour that nd_10_setup
reads back (`nd10_rgba`, natobj's P10 key). P18 / P11 / P15 / P13's set-ups kick nothing. So:
- for every program but P10, the header and program sends leave only VU state (and the MSCAL's PATH1 mark): they can
  be owed for natobj's parts as 1b owed the map's set-up;
- for P10, the same, plus this one packet put at the program send's place: A must be read from where the set-up reads
  it (the header's data or the MPG's) — the next thing to find, by dumping A against the header's words.

**Where P10's A comes from (2026-11-19): the header's colour qword, as it is.** Host dump (each P10 kick against the
header chain's words): the RGBAQ qword the kick sends equals the colour words the game wrote at `D_00272D94`
(x20..x2C), word for word (`00000000 00000000 00000000 00000040` against the packet's `... 00000040`); the fog word
x3C is 0xFF0. So P10's kick is a fixed GIF tag (`00008001 10000000 00000001 00000000`: NLOOP 1, EOP, one PACKED
RGBAQ) followed by the header's colour qword: natobj can put it at the program send's place from the game's data.
Every piece of renderer B's header / program is now known from the game's data (the colour, the fog word, the program
by the chain's address, P10's one packet); what remains is task 2 (natobj's key from the header against bd_key's) and
task 3 (owing the two sends for natobj's parts, the MSCAL's mark and P10's packet put at their place), each A/B'd on
the host with census.py --ovr and KH1_HOST_NATOBJ=2.

**Step 3, task 2 (2026-11-19): natobj's key from the header's data.** Check mode (host `KH1_HOST_NATOBJHDR=1`,
natobj.c `no_hdr_check`), island route, 7,000 frames: 43,490 keys compared with bd_key's from the VU. F (fog word
x3C >> 4 & 0xFF) and flag 0 (x3C bit 15) matched every time; the colour matched 43,446 times. The 44 misses are all
on program chain 1 (`D_00351BE0[1]`: x48 bit 0, the lit form, where the game writes the light block at `D_00272DA4`
instead of the colour), and each equals the light block's first qword. By chain, everything is constant:

| chain (b_prog index) | program | keys | colour from | flag 1 (vi13 bit 15) |
|---|---|---|---|---|
| 0 | P11 | 13,910 | colour x20..x2C | 1 |
| 1 | P11 (lit form) | 44 | light block qword 0 | 1 |
| 4 | P10 | 5,515 | colour | 0 |
| 16 | P18 | 24,021 | colour | 1 |

So the key is: colour from the colour qword, or from the light block's qword 0 on an odd chain (x48 bit 0); F and
flag 0 from the fog word; flag 1 constant by chain (learnt from its first run); P10: the colour, F and flags 0.

**Step 3, task 3 (2026-11-19): the header and program owed, `bowe=1` (config `bowe=`, host `KH1_HOST_BOWE`), the
default.** dmawalk.c `bo_send` / `bo_pay`, vu1.c `kh1_vu1_b_owe` / `kh1_vu1_b_paid`:
- the header's send is only noted (bo_hdr); a program chain's send, once its number is learnt (its first run through
  VIF1 / VU1, `kh1_vu1_obj_prog` after the MSCAL 0, with its flag 1), is not run either. In its place it puts the MSCAL's
  PATH1 mark and, for P10, its one kick (the fixed GIF tag plus the header's colour qword). Then it tells vu1.c the
  program and the key from the header's data, as above;
- while owed, natobj takes the program and key from there (`kh1_vu1_obj_prog` / `obj_key`), and `kh1_vu1_obj_draw`
  hands its payload over (and the per-packet PATH1 marks) at once, keeping what the runs would leave on the VU: the
  double buffer's toggles, the three slot matrices, P15's vi13, the entry pc, the last code;
- any other VIF1 send (a mesh chain natobj did not take, renderer A, the map, ...) pays first: the last header and
  program run through VIF1 / VU1 with their marks left out and their kicks swallowed (both already put), then the
  kept VU effects are put back (`kh1_vu1_b_paid`).

Host A/B (`census.py --ovr`, natobj=2 both sides, island route, `KH1_HOST_GSQ_CHECK=50`): **GS digests 0 of 140 differ
between bowe=1 and bowe=0.** bowe=1 owed all 51,177 headers and 43,598 of 51,177 program sends (5,538 P10 packets put);
14,966 pays, 7,387 of them replaying a program; 7,579 programs run (chains not owable: P13 and others natobj does not
draw), 4 chains learnt (0, 1, 4, 16). The walk's B header went from 218 to 69 ms and B program from 274 to 127 ms (VU1
145 to 25), and "other VIF1" dropped too (230,276 to 226,852 ms), so the pays cost less than they save.

What is left in renderer B's header / program: the sends themselves (PlatDmaSend, the walk's classification, hud_send;
~1.3 us each on the host) and the pays (7,387 program replays, from another VIF1 send that follows an owed part). Next
ideas, not done: pay only before a send that reads the VU state the B set-up leaves (as 1b found for the map), and take
the header / program at the game's call (func_0015f798 / func_0015fc00) instead of at the send.

**Step 3, closing (2026-11-19, after 0.0.195 on the Vita: +1.5 fps on the horizon, B header + program 94 -> 43 ms a
window).** Two more pieces, both on by default, each A/B'd on the host (natobj=2, 0 of 140 against bowe=0):
- **At the call (`bcall=1`, host `KH1_HOST_BCALL`):** `func_0015f798` / `func_0015fc00` call `plat_null.c
  kh1_dma_b_call` instead of PlatDmaSend. It keeps what PlatDmaSend does around the walk (the sender, the GS state
  pending flushed, ppp's barrier, the B chains noted, the channel's handlers) and hands the chain to `dmawalk.c
  kh1_dma_b_take` (bo_send with the walk's gates), never entering kh1_dma_walk (its classification, clocks and hooks).
  All 51,177 headers and 51,177 programs were taken there. Off with the walker thread (walkq) or a trace other than 2.
- **Fewer replays (`bowe=2`):** the pays counted by the send that asked: renderer A's set-ups 4,597, far meshes
  1,621, program uploads 1,016, B mesh chains walked 153, the map 0. With bowe=2 only a B mesh chain that is walked
  (natone) replays the owed header / program; the others only get the parts' kept VU effects back (`kh1_vu1_b_paid`).
  Replays 7,387 -> 153, digests unchanged: no sender but B's own mesh reads the VU state B's set-up leaves (as 1b found
  for the map). bowe=1 keeps the replay on every pay.


**0.0.196 on the Vita (2026-11-19):** another +1.5 fps on the island's horizon, which now reaches 25 fps (22 before
0.0.195). Every renderer B header and program was taken at the call (`bcall=` line), and almost every pay was made
without a replay (`bowe pays by sender`: in a heavy window, 342 without a replay against 0 B mesh replays). No crashes.
Step 3 is closed. Next on the track: renderer A's set-ups (~80 ms a window counting VU1).

## Step 4, third: renderer A's set-ups owed again (2026-11-19, raset=1 the default)

**Measured first (host `KH1_HOST_AKPROBE=1`, dmawalk.c `ak_*`):** a renderer A set-up chain's runs (its MSCAL 0, its
header's MSCNT) put nothing to the GS. Far mesh chains 4,734 runs, set-up only chains 4,617 runs (raset=1: 3,705 /
1,901 program alone / 2,221), all with 0 PATH1 kicks and 0 native payloads, raset off or on. So the old reading above
("the paid set-up's MSCNT writes after the block's draws") was wrong: the late run has no GS output of its own.

**Where it diverged:** with a digest every frame (`KH1_HOST_GSQ_CHECK=1`, 3,160 frames) raset=1 first differs at frame
3136: one draw missing (2 prims, 132 vertices, z test without write, alpha test lt), its uploads still there
(`KH1_HOST_CMDDUMP=3134:3136`). With bowe=0 and bcall=0 it moved to frame 3138, so B's sends were involved: since bowe /
bcall, renderer B's header and program are taken before dma_walk's raset block and never paid the owed A set-up, so it
was replayed after B's program, its MPG landing over B's in micro memory. Putting the draws' VU effects back after the
pay (TOPS swaps, pc, STCYCL; tried as `raput`) changed nothing and was removed.

**The fix:** `bo_send` pays an owed A set-up before taking a B program (the set-up came first, B's MPG after it).
Host A/B (island route, natobj=2, `KH1_HOST_GSQ_CHECK=50`): **raset=1 0 of 140 against raset=0**; 9,348 set-ups owed,
all paid, 4,732 blocks drawn by natfar, 4,617 END blocks native. **raset=1 is the default now** (config `raset=0`
turns it off). Next: the Vita's numbers; then pay less (an owed set-up whose next send does not read what it leaves).

**Every frame (2026-11-20, review of PR #228).** The divergence above showed only with a digest every frame (frame 3136),
while the fix was checked one frame in 50. Re-checked every frame: the ARM host (`tools/vita/build.py --linux-arm`,
kh1-armx under qemu-arm), `di_jump.txt` to frame 7,000 with the EN disc, `KH1_HOST_QUIET=1 VITALIKE=1 NATIVE=1
TRACE=2 VU1=1 VU1TR=1 NATP0NEAR=0 NATOBJ=2 GSQ=1 GSQ_CHECK=1`, every other switch at the branch's defaults (bowe=2,
bcall=1, natobjf=1 with the -4096 mark, texoom=1). **raset=1 against raset=0: 7,000 frames compared, 0 differ.** With
raset=1 (and `KH1_HOST_CLOCK=1` for the counters): 7,661 set-ups owed, 7,661 paid, 0 dropped; 5,894 blocks by natfar;
1,768 END blocks native; natobj 19,669 parts native, 0 reserve full; bcall 28,753 headers and programs at the call.

## Step 4, fourth: natobj's F by draw (2026-11-19, `natobjf=1`)

**Why (0.0.198 on the Vita, a walk into a new area):** after the texture stall, windows still swung between 10 and 30
fps with the DMA walk at 500-1,000 ms, nearly all of it renderer B mesh chains on the VU (P18 up to 512 ms, 12,719 runs
in a window). natobj=2 sent up to 2,282 parts a window back to their chains for `another F / program` (0 on the island),
and bowe replayed the header and program before each (`bowe pays by sender: B mesh` equal to that count). natobj baked
the part's F (the header's fog word, `fog >> 4 & 0xFF`) into every vertex of the mesh it builds once (`kh1_nat_put`), so
a part seen under another F (the fog moving with the camera there) could not use its mesh.

**The change:** the F goes with the draw. natobj.c `no_cb_f` writes it into the payload's colour block, row 3 (which
was (0, 0, 0, ambient A)): x = F / 255, y = -4096 (`KH1_NATOBJ_FMARK`). Row 3's x and y multiply the vertex's lit normal in the lit shader's
alpha, and natobj's vertices have normal 0, so the colour is unchanged; natvb12's own lit entries (natdraw.c) leave y 0.
shadergen.c's lit variant with fog takes row 3's x when its y is the mark, else the vertex's F. natobj then no
longer refuses a part for its F (only for the z rule, `lin`). Config `natobjf=` (default 1), host `KH1_HOST_NATOBJF`.

**Checks:** shadergen_test's lit case runs the generated shader with row 3 set (399 cases): the fog out equals row 3's
x exactly, the colour as before; natobj_test checks row 3 in every payload (x F / 255, y the mark; 0 with natobjf=0).

**The mark, not 1 (2026-11-20, review of PR #228).** The first version weighted the fog by row 3's y (`lerp(fog, x, y)`),
y = 1 for natobj. The Gummi's lit entries (natdraw.c natvbgum, the same lit variant) carry the game's colour block, whose
row 3 x / y are its light colours' alpha: any value a colour takes, so a fogged Gummi draw would have had its F bent.
y is now a mark no colour holds (-4096, exact in half precision too) and the shader selects by `step(y, mark) *
step(mark, y)`. shadergen_test adds Gummi-like cases (row 3 x / y colour values, 1.0 among them, with lit normals): the
vertex's F kept, the alpha with row 3's terms (natdraw.c gum_rgba's arithmetic).

## Step 4, fifth: P13's skinned parts native (2026-11-20, `natobj13=1`)

**Why (0.0.199 on the Vita):** in Traverse Town's third room (world 1, room 3) the game ran at ~10-15 fps for ~70
windows. A typical window: game code ~1,300-1,500 ms of the 2,000, DMA walks ~620, of which renderer B's mesh ~440 and
P13 on the VU ~240 ms (24,729 runs, ~10 us each: natvb13's hit path, run by run). natobj drew only rigid parts (P18,
P11, P15, P10): 1,834 parts a window there went back to their chains as `not a P18 / P11 / P15 part`, all P13's
(skinned: up to 5 bones a vertex). Over the whole log natobj drew 87,445 parts and sent 91,825 back.

**The change.** natobj now draws a skinned part (layout `g & 1`, program 13) the way it draws a rigid one: one mesh of
the whole part, built once in its reserve, drawn with the bones' matrices taken from the game's bone buffer.
- `natobj.c kh1_natobj_skmesh` reads the part's records as P13 does (`vu1_draw.h nd13_core`). Each vertex's bones come
  from the op 2 index stream: 0-2 name the slot's last op 0 (w 0) bone; 0x100 + n names the op 0 record n qwords after
  the packet's palette base (w 1), and also loads slot 2. Each bone's pre-weighted position is kept as it is, and a lone
  bone of weight w != 1 is divided by w (nd13_core's all-bones form). The vertices go in natvb13's GPU-skinned forms
  (1: at most 2 bones; 2: 4; KH1_NAT_SK5: 5). Their matrix indices are 1 + the bone's place in its group (natobjpack's
  groups, at most kh1_nat_mats - 2 bones each). Every triangle of each strip is drawn (P13 has no ADC), with natvb13's
  winding.
- **Colour and F by draw.** The first matrix index carries KH1_NAT_MI_BYDRAW (0x40). shadergen.c's skinned variants then
  take the colour from the colour block (u_m[0 .. 3], row k's w; the lit form's block) and F from row 3's x. Without
  the bit they take the vertex's values, so natvb13's entries are unchanged. One mesh serves any colour and F.
- **The payload** is natobjpack's: KH1_NAT_LITP_PROG (the colour block copied, every bone folded) and one stub per
  group, whose form is the part's (`KH1_NAT_VB_SKW`).
- **The VU state left:** kh1_vu1_obj_draw takes P13 and swaps TOPS once per packet, recording each packet's top. It
  loads the slots from the bones the part leaves in them. Then kh1_vu1_obj_x13 sets vi06 (the last palette base: its
  packet's top + qword), vi08 and vi09 (the index stream's position and lane), as nd13_hit does. It leaves i_reg
  alone (2026-11-24). nd13_hit's 0x44ffc000, set after the native parts of the 2nd District's scenes, took Sora's lower
  legs away for the whole Guard Armor fight on the Vita, though the host's island route showed no difference. The
  split on the Vita: natobj13=5 (meshes built, parts on their chains) and 6 (no registers set) fixed it, and so did 7
  (vi06 / vi08 / vi09 set, the I register not). Those modes are now 15, 16 and 17 (12-18: #311 made 2 the default),
  and natobj13=18 sets i_reg as before.
- **Refused** (the part keeps its chain, counted in the `[O4] natobj13` line): a vertex of more than 5 bones; a slot
  used before the part loads it; an index stream or palette base from an earlier packet; a lone weight not above 0.

Config `natobj13=` (default 2 since #311, docs/native-objects-renderer.md; 0 sends these parts back to natvb13's runs,
as before; 12 to 18 are diagnostics, listed in host/vita/keys/keys_natobj.c); host `KH1_HOST_NATOBJ13`.
`natobjprog`'s default gains bit 13 (0x4ac00).

**Checks:**
- **natobj_test**, on the 11 extracted models. All 45 skinned parts are accepted. Each one is run through P13's own parse
  (nd13_core, all-bones form) packet by packet, in VU memory at alternating tops, with the registers carried between
  packets. Every vertex's ST / Q, every bone's position and matrix (36,164) and every triangle index (15,343 triangles)
  are equal to natobj's mesh, as are the slots, vi06, vi08 and vi09 that the last run leaves. Forms 1 / 2 / 5: 32 / 10 / 3.
  The test's arena is now 24 MiB, as the Vita's, so its draw section builds the reserve: 113 payloads checked, 45 of
  them skinned (stub form, bones, F row).
- **shadergen_test**, `skinbd`: 3,600 cases over every skinned variant with colour. With mi's bit 6, the colour and F are
  the block's; without it, the vertex's; the position is unchanged.
- **Host, island route** (`--ovr`, natobj=2, `KH1_HOST_GSQ_CHECK=50`). With natvb13 off (the host's default) natobj13 0
  and 1 give 0 of 140 differing digests, and natobj13=0 equals the build before this change. With natvb13=2 (the
  Vita's), natobj13=1 drew 7,470 skinned parts natively with 0 refused, and P13's cached runs fell from 100,571 to 456.
  77 of 140 digests differ by design: the payloads' layout and draws are different.
- **The GXM stand-in** (frames 3,200-3,420) is not a reference for these parts. Its pictures leave different
  parts of Sora black in each of three runs: the CPU-summed path (natvb13=0), natvb13=2, and natobj13=1. The first two
  both draw correctly on the Vita. natobj13=1 shows the most complete model. The Vita is the check.

## Step 4, sixth: the map's chains measured, P0's frame memo (2026-11-20, `natmapmemo=1`)

**The map's cost on the Vita (VPK 0.0.201; `natmap phases` line, ms a 2 s window, the horizon = world 1 room 0, 228
windows).** P0: walk 57 = lookups and tests 26 + grouping 3 + hand-over 24. P2 / P3: walk 89 = state and key 13 +
lookup and check 14 + bounds 29 + hand-over 34. The P2 / P3 numbers are sampled (1 cell in 4). On the host the hand-over
dominates (P0 ~89 %), but most of it is the GS queue put waiting for the worker (`natmap payloads' parts`: handed over
~1,140 ms of ~1,380 on the island route). On the Vita that wait is 0, so the host's shares do not carry over.

**Built (all on by default; the host's GS digests 0 of 140 against the build before):**
- **`natmapmemo=1`** (host `KH1_HOST_NATMAPMEMO`). P0's chain takes the frame before's order straight to the hand-over
  when four things hold. (1) Its REF list is the frame before's: each tag's id, word 0 and address. (2) The room is
  unchanged: `nm_epoch`, which moves on a room reset or when a cell leaves the native path, and the cells laid out.
  (3) The colour scale's sign rule is unchanged. (4) natp0near is off (the Vita's default), so no cell's fate depends
  on the camera. A hit skips the lookups, the tests and the grouping. Each drawn cell's words are still checked, as
  nm_cell_same checks them. Two memos are kept, one for each of the game's two list buffers. Host: 1,811 of 1,900
  chains came from a memo.
- **The quiet test** (the frame, and whether a room change or a disc read was recent) is taken once per chain
  (`nm_quiet_take`), not once per cell. The log counts the checks and how many were hashed.
- **A map payload's pool room** is sized to the payload (`vu1_draw.h nd_out_n`; ~30 qwords), not ND_QW (64 KiB). The
  same goes for natgrid's P2 / P3 runs.

**Diagnostics:** the `natmap phases` line, plus `natmap payloads' parts` (PATH1 marks, pool room, written, handed over,
P0's `map_ready`) and the `natmapmemo` counts. The timers are sampled (1 in 4 or 8 calls).

**Next:** the Vita's numbers from these lines. If the hand-over's put is the cost there too, a chain's groups go to the
GS worker as one op (DIRECT, PATH1 and payload per group, as w_bdraw does for renderer B's chains). If the bounds are,
P3's per-batch tests come next.

## Step 4, seventh: a map chain's hand-over as one op, its rows once (2026-11-22, `natmapop=1`)

**Why (Vita, VPK 0.0.202, Destiny Islands horizon).** P0's walk was ~65 ms a 2 s window, 36 of it the hand-over; P3's
~101 ms, 45 of it the hand-over. The sampled payload parts: PATH1 marks 15, pool room 18, written 56, handed over 33.
That is ~4,400 map payloads a window, and per DIRECT group three kinds of GS queue op (`w_qwords_ref`, `w_path1` /
`w_path1n`, `w_native_dir`). Each payload also repeated the chain's matrix and rows: 24 of its ~30 qwords
(`KH1_NAT_MAP_MATS` = 6 matrices).

**Built (`natmapop=1`, the default; host `KH1_HOST_NATMAPOP`; 0 is the old ops):**
- **One op for the chain** (`host/null/dmawalk.c` `nmo_*`, `w_nmap`). While a grid chain is walked (`grid_kind >= 0`),
  the map's DIRECT by reference (`ng_direct`), its PATH1 marks (`ng_path1`) and its pooled payloads (`nat_put`) are
  not put on the GS queue. They become records in a buffer on the producer's side (1,024 qwords), which goes onto the
  queue as one `w_nmap` op. That happens when the chain ends, when the buffer is full, or when anything else is about
  to touch the queue. The last case uses a new hook: `gsqueue.h` `kh1_gsq_pend`, called first by every put, flush,
  sync, wait, position and passed call (the pool's wait flushes too). So every op keeps its place, and the worker
  replays the records in order with the same calls as the old ops: the DIRECT's stream as `w_qwords_ref` ran it,
  `kh1_gs_path1` / `kh1_gs_path1_n`, then `nat_one` with `nat_sum`'s summary. Records are qwords: `{1, q, n, gen}` a
  DIRECT, `{2, n}` PATH1 marks, `{3 | rowsref << 8, p, nqw, end}` plus the summary for a payload, `{4, nq}` plus nq
  qwords for the rows. Consecutive `w_nmap` puts also join in the ring. The objtex guard lets a `w_nmap` op with no
  DIRECT record through, as it does `w_path1` and `w_native_dir`.
- **The rows once** (`host/port/vu1.c` `kh1_vu1_map_draw` / `kh1_vu1_map23_draw`, `vu1.h` `kh1_vu1_map_rowsref`). A
  pooled map payload builds its rows (the matrix, F or `grid_rows`, the colour scale's rows) in a static block and
  offers them to dmawalk. When they equal the last rows put, nothing is written. When they differ, they become one
  `{4}` record. Either way the payload keeps its room for them (the same `nqw`, so `nat_sum` and the GPU thread's sizes
  are unchanged) but leaves it unwritten. On the worker, the first payload after new rows hands them to the recorder
  once (`gsregs.h` `kh1_gs_nat_rows` -> `pipes.c` `r_map_rows`, a recording op), and the payload's reference goes on
  with word 3 = 1 (`kh1_gs_nat_rowsref`). The GPU thread's `r_nat_dir` then reads the matrices from `gm_rows`. A join
  whose open op was opened from the same rows generation (`cms_gen`) skips the 384-byte compare. A payload the worker
  must read record by record (no single PRIM, `nat_sum` 0) gets the rows copied into its room first, so that path sees
  what it saw before.
- **Counts:** a `natmapop=` line next to `natmap phases` (Vita and host): ops put, records, rows put, payloads with the
  chain's rows, rows copied by the worker. The `natmap phases` and payload-parts timers are unchanged; "handed over"
  now times the record append and `nat_sum`.

**Checks:**
- **Host, island route, the template command** (`KH1_HOST_NATVB13=2 ... KH1_HOST_NATOBJ=2`): natmapop=1 against 0,
  **0 of 140 digests differ**. That command runs without `KH1_HOST_GSQ`, so there is no queue and no pool, and
  natmapop never engages (its line reads 0 ops). That only shows the switch changes nothing off its path.
- **The same route with the Vita's threads** (template plus `KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1`): natmapop=1
  against 0, **0 of 140 digests differ**. natmapop=1 put 2,921 `w_nmap` ops (one per map chain) holding 153,621 records.
  50,286 payloads took the chain's rows by reference, and only 2,763 rows blocks were put. 0 payloads needed the
  worker's copy.
- **The submitted frames** (`KH1_HOST_SUBHASH=1` added: every pass, command, vertex and uniform byte handed to the GPU,
  so the matrices `r_nat_dir` read from `gm_rows` too): the same hash `fe38837e` for both (5,013 frames drawn, 798,984
  commands).
- On the host the map's hand-over times barely move (P0 hand-over 118 -> 110 ms, payload parts handed over 96 -> 77,
  PATH1 marks 61 -> 47), because the host's cost there is mostly waiting on the worker. The Vita is the measure.
- `tests/port_selftest.sh` in Docker: PASS.
- The changed files compile with the Vita's flags (`arm-vita-eabi-gcc ... -c`).

**Caveat:** the host's `handdig` (`vu_dig` in `nd_give`) reads a payload whole, so it sees unwritten rows in map
payloads with `natmapop=1`. Use `natmapop=0` with it.

**Next:** the Vita's `natmap phases` and payload-parts lines with 0.0.204, against 0.0.202's.

## The game's own code, by room (2026-11-22, a profiling build)

**Why:** after renderer B, P13 and the map moved out of the walks, the game thread's "the rest" is the largest row by
far (0.0.202: ~1,000-1,500 ms a 2 s window at the island's horizon and in world 1 room 3, against ~150-300 ms of DMA
walks). The last ranking of it (game-thread-tables.md, 0.8.171) predates natobj=2, natobj13 and the native map, and
natobj's per-part work now runs from the game's draw call (`host/ovr`), inside that row.

**The build:** `KH1_FNPROF=1 make vpk` (`-finstrument-functions` on the game's files, `host/ovr` and a few port files)
with `fnprof=1` in config.txt. `host/vita/fnprof.c` now writes **a section per room**. At each room change the game
thread writes the counts so far as `kh1-fnprof: section world W room R frames A-B` followed by its `s` lines, and starts
again; the sampler holds off while it writes (`kh1_fnprof_frame`, called each frame from `host/vita/main.c`). A
hand-played run therefore needs no fixed `frames=`: each room ends its own section, and the last room's is written only
if the run stops through `frames=`. `tools/vita/fnprof.py LOG --elf ELF --sections` ranks each section, then the whole
run. The instrumented build runs slower (two hooks a call): read the order and the shares, not the fps.

**0.0.203 on the Vita (2026-11-22, the owner's run: Destiny Islands up to the Darkside fight, then Traverse Town).**
Shares of the game thread's running samples by subject. The instrumented build weighs calls, so read the order.

| subject | world 1 room 5 (181k samples) | world 1 room 8 (122k) | world 3 room 0, First District (133k) |
| --- | --- | --- | --- |
| skeleton / motion (`func_001636d0`, `00164768`, `00162cd0`, `00162c5c`, ...) | 22.1 % | 10.7 % | 16.3 % |
| DMA / VIF walk (dma_walk, vif_*, nd_*, hud_send, bo_*) | 9.2 % | 15.0 % | 11.4 % |
| **`func_0015fd20`, bone matrices into renderer B's packets** | **5.8 %** | **7.2 %** | **8.8 %** |
| the game's grid culling (`clip8` from `func_00107ab8`) | 5.5 % | 3.5 % | 7.5 % |
| the native map (natmap / nmc) | 6.3 % | 3.9 % | 3.9 % |
| VU0 builders (`b3870`, `b8198`) | 5.4 % | 8.0 % | 4.3 % |
| the game's renderer B calls (`0015ff78`, mdldraw, ...) | 3.0 % | 5.9 % | 4.3 % |
| collision (`aabb`, `00115940`, ...) | 3.9 % | 1.5 % | 2.4 % |

`func_0015fd20` is the first row with a cut that belongs to this track. It copies each part's bone matrices into its
mesh chain's op 0 records every frame. natobj=2 draws a native part from its GPU mesh, with the matrices read straight
from the bone buffer, so for a part drawn natively that copy is never read. The cut is renderer B at the call (step 2):
try natobj first, and run `func_0015fd20` only for a part that falls back to its chain. natobj's own work (counted under
`func_0015ff78`, 1-3 %) is small.

## Step 4, eighth: the bone matrices' copy only for a chain (2026-11-22, `natobjfd=1`)

`func_0015ff78` (mdlgs.nostrict.c) copies a part's bone matrices into its mesh chain's op 0 records (`func_0015fd20`)
in state 1 or 2, then decides in state 4 whether natobj draws the part or the chain is sent. A part natobj draws reads
its matrices from the bone buffer, so its copy was never read: 6-9 % of the game thread in 0.0.203's profile.

With `natobjfd=1` (default; config `natobjfd=`, host `KH1_HOST_NATOBJFD`), the copy is put off to state 4 and made only
when natobj does not take the part, right before the chain is sent. This applies only where nothing runs between the
two states: case 1 has no callback, and case 2 only when it has no `x40` callback (state 3). Everything natobj reads to
decide and draw (the chain's tags, UNPACK words, records' shapes, op 0 bone numbers, the VU's program) is unchanged by
the copy. natvb's hash skips the matrix bodies for the chain path.

Host A/B (island route, natvb13=2, natobj=2): **0 of 140 digests differ**; 50,916 copies left out, 261 made late (the
parts that went on their chains). Log line: `[O4] natobjfd`.

Vita, 0.0.205 (normal build, ~10 min: Destiny Islands, the Darkside fight, Traverse Town), against 0.0.203 (the
profiling build, same route), per 2 s window:

| room | fps 203 → 205 | game code ms | game waiting for the GS worker ms | GS worker busy ms |
|------|---------------|--------------|------------------------------------|-------------------|
| w1r5 (island) | 29.6 → 28.9 | 1213 → 874 | 10 → 121 | 967 → 858 |
| w1r7 | 24.6 → 24.8 | 639 → 503 | 383 → 424 | 582 → 548 |
| w1r8 (Darkside) | 16.7 → 17.6 | 881 → 672 | 903 → 1132 | 1956 → 1959 |
| w3r0 (Traverse Town) | 27.6 → 28.8 | 1388 → 1070 | 84 → 123 | 1004 → 1007 |

891,848 copies were left out and 25,618 made late (2.8 %). There were no frozen windows, no stalled lines and 0 failed
creations. Some of the drop in game code is the 0.0.203 sampler's own cost. The game thread is no longer what limits
these rooms. w1r5 and w3r0 now spend most of their spare time in the vblank wait, close to the 30 fps cap.

w1r8 is limited by the GS worker, which is busy for the whole window. `w_native_dir` alone takes ~1,350 ms
(~6,000 ops, ~220 µs each) there, against ~37 µs an op in Traverse Town. 0.0.203 shows the same, so this is not new.
The cause inside `nat_direct` (`prim_state`, objtex's `kh1_gsmem_ot_sync`, `nat_flush`, `kh1_recq_put`) has not been
measured.

## w_native_dir's parts, measured (2026-11-22, `ndtime=1`, a measuring build for the Darkside room)

In 0.0.205's w1r8, `w_native_dir` costs ~220 µs an op on the GS worker. A natdirect payload's way through the worker:

- **`nat_one`** (dmawalk.c) calls `kh1_gs_native_sum`:
  - the PRE's PRIM write;
  - `gs_native_n`, which runs `gs_find` (the draw's key) and then `kh1_gsmem_draw_n` (GS memory's targets: `draw_into` when the registers changed since the last draw).
- **`nat_direct`** (pipes.c) then does:
  - `nat_flush` of an open op;
  - `prim_state`, which does objtex's waiting uploads (`kh1_gsmem_ot_sync`), a new state op when the registers moved, and the texture lookup;
  - `kh1_recq_put` of `r_nat_dir`.

`ndtime=1` (opt-in, off by default since 2026-11-24; config `ndtime=`, which also times the `otsmp=` line's bind parts) times 1 payload in 4 through these parts (gsregs.h `kh1_ndt`,
`KH1_NDT_*`). The Vita's `ndtime=1:` line prints ms ×4 a window:
- every part's time;
- how often GS memory's targets were found again;
- the open ops ended;
- objtex waits done;
- new state ops;
- texture lookups.

The host prints a `kh1-host: ndtime:` total. The timing changes no output.

**0.0.206 on the Vita (2026-11-23, the Darkside fight).** In w1r8 (130 windows, 17.0 fps), `w_native_dir`'s timed
payloads come to ~1,470 ms a window, and 1,380 of it is `prim_state`. None of that is a state op (30), a texture lookup
(33) or objtex's waiting uploads (0). It is objtex's bind of a texture from the model's file (`ot_bind`, the early
return before the lookup's timer). The `objtex=1` line puts the binds at 4,688 a window and 1,296 ms, **276 µs a
bind**, against 17-33 µs in the other rooms. Only 58 textures were built in the whole fight, so the cost is not the
decode. It is the key (`ot_key`: the picture's sample and each patch's whole-bytes hash) or the lookup or the palette's
hash. The other parts are small: GS memory's targets 8, `gs_find` 25, the op put 13.

The working guess is that the frame's sample memo (`ot_smp`, 64 slots) is too small for this fight's textures and
patches, so they are hashed again within a frame. `otsmp=1` (0.0.207's default; config `otsmp=`, host
`KH1_HOST_OTSMP`) gives it 1024 slots with the same rule (per pointer, size and frame). The `otsmp=` line splits the
binds' time:
- the key;
- the cache's lookup;
- the palette;
- the ops put;
- the samples asked and hashed, and the KiB hashed whole;
- the patches keyed.

**0.0.207 (2026-11-23, the Darkside fight again).** `otsmp=1` did not help: w1r8 is still at 17.0 fps and 270 µs a
bind. The split shows why. The key costs 21 ms a window and the palette 36, but the texture cache's
`kh1_texcache_get_key` costs **1,203 ms**, ~254 µs a bind. Only 58 textures are built in the whole fight, so most of
those binds miss their key and then find an entry by its bytes. That path fills the whole texture from the file,
hashes it and compares it with the entry. An entry holds one source key (`skey`). Two sources with the same texels
take the entry in turn, so each bind of the other source pays that full path again.

`otalias=1` (0.0.208's default; config `otalias=`, host `KH1_HOST_OTALIAS`) keeps the key an entry gives up as an
alias. The table is `kalias`, direct-mapped by `sidx_of`. Each alias holds the slot and the slot's generation then
(`sgen`, one more at each drop). It is checked before the slot scan, so a source seen once is found again without the
fill. An alias is as trusted as the entry's own key: the same key, and a slot not dropped since. The `otsmp=` line now
counts the lookups by path:
- the key's index;
- an alias;
- the slot scan;
- an entry's bytes, split by how its key differed (the address only, the sample only, or more);
- a decode.

If the binds that fall to the bytes path differ in their sample, two sources are not the cause. The fight's
textures are then rewritten by the game, and the alias will not help.

**0.0.208 (2026-11-23): fixed.** w1r8 now runs at 28.0 fps averaged over 75 windows, transitions included, against
17.0. A bind costs 16 µs, not 270, and the binds' time fell from 1,296 to 123 ms a window, at 7,721 binds against
4,728. The GS worker is busy 1,388 ms a window, not 1,988, and the game waits for it 195 ms, not 1,157. Lookups in
w1r8, per window:
- 7,102 by the key's index;
- 517 by an alias;
- 100 by the slot scan;
- 1 by an entry's bytes;
- 1 by a decode.

Aliases also answer in other rooms (w1r5 151, w1r7 191, w3r0 66 a window): any scene where two of renderer B's
sources hold the same texels.

## Step 2, the rest (2026-11-23, `natobjvu=1`)

Step 2 is mostly in place already. `func_0015ff78`'s state 4 calls natobj at the game's call, and a part natobj draws
never has its chain sent. Since `natobjfd`, its bone matrices are not copied either, and the header and the program are
step 3's. In 0.0.208's log, renderer B's VIF1 sends per window are header 0, program 0 and mesh 0-120 (12-30 ms). That
mesh remainder is the `[O4]` line's "not a P18 / P11 / P15 part".

A new `[O4] not a native part` line splits that count by reason. On the host's island route, all 217 are parts whose
program is not noted (`e->prog` 0). natobj learns a part's program only from a walked chain that matches it
(`kh1_natobj_chain`). Until then the part goes on its chain. The Vita's `[O3] chains` line shows ~120 chains a window
"no part at that address", parts whose chain never matches, so they stay on the walk.

With `natobjvu=1` (default; config `natobjvu=`, host `KH1_HOST_NATOBJVU`), such a part takes the program the VU is at
when it is drawn, the one the model's program step (state 1) set up for its chain. The program must suit the part's
kind: 13 for a skinned part, 10 for a shadow, 18 / 11 / 15 otherwise.

Host results:
- The refusals go from 217 to 0, and 57 parts take the VU's program.
- The check (`natobjvu=0`): a refused part's VU program equalled the program its chain noted later in **52 of 52**.
- The digests differ from frame 3,150 (78 of 140), where those parts first draw natively instead of walked: by design,
  as every natobj part's payload differs from its chain's.
- Selftest PASS.

The Vita is the check: the picture by eye, the `[O4]` lines, and renderer B's mesh sends at ~0.

**0.0.209 on the Vita (2026-11-23, Traverse Town).** The build was fine: Traverse Town ran at 28-29 fps in w3r0 / w3r1
and 24.9 in w3r2's active windows, with no error line. A ~6 min stretch with no pictures was the owner's pause.
`natobjvu` barely acted there (<1 part a window). The ~100 refused parts a window are another case, "no table entry":
parts the model hook (host/ovr/mdl.c `func_001606d0`, `kh1_natobj_model`) never listed. The `[O3] chains` line shows
~118 a window "no part at that address".

So `natobjvu=1` now also reads such a part at the draw. Table registration is factored into `no_add`, shared with the
model hook. The part's flags come from the call (bit 1, P10's layout) and from the VU's program (13: skinned), and the
program must suit them. The part reader decides as for any listed part: one it refuses stays on its chain as "plan not
ok". The `[O4] not a native part` line counts the parts read at the draw.

The host's route has no such part (0 read), so its digests are those of the build before: 0 of 140 differ. Selftest
PASS. VPK 0.0.210 is the check.

**0.0.210 on the Vita (2026-11-23, Traverse Town).** Refusals for no program or no table entry are 0 in every room, and
so are the `[O3]` chains with "no part at that address". The parts read at the draw are few: they are read once, then
found. Renderer B's mesh sends are now 4-8 a window in w3r0 / w3r1 / w3r10. In the Second District (w3r2) they average
91 a window (24 ms), and they come from one cause: **the mesh reserve full**. In those windows 300-530 parts went on
their chains as "reserve full", with ~100 meshes rebuilt (40-60 ms) and 10-25 resets. In the same windows natvb used only
6-8 MiB of its 24 MiB arena.

Fix: `natobjmb` defaults to **8** (was 5), and the rule allows at most a third of the arena (was a quarter). This is
the same 24 MiB arena with no new memory. natmap keeps 4 MiB and natvb's ring 12 MiB.

**0.0.211 (2026-11-23): the new default never took.** The Vita's config.txt still held `natobjmb=5`, left from the
0.0.194 trial, so the log shows the reserve at 5120 KiB. The figures match 0.0.210: in the Second District the reserve
fills about every 3-4 windows. Each fill sends 300-450 parts on their chains until the GPU is past the reserve's stubs,
and the meshes are then built again. The line was removed from the config (backup `config.txt.bak-natobjmb`). The same
0.0.211 build is the test, with no rebuild needed.

**0.0.211 again, with the 8 MiB reserve (2026-11-23).** Second District (w3r2), against 0.0.210, per window:

| | 0.0.210 | 0.0.211 |
|---|---|---|
| fps | 23.8 | 25.3 |
| parts sent for "reserve full" | 90 | 37 |
| meshes built | 28 (13 ms) | 16 (7 ms) |
| renderer B's mesh sends | 91 (24 ms) | 38 (7 ms) |

The reserve still fills now and then. Its use averages ~5 MiB of 8, and the parts are many: ~3,600 drawn natively a
window. There were no failed creations, and CDRAM's lowest free point was ~1.5 MiB. The room's next limit is the GS
worker: the game waits ~625 ms a window for it.

## What is left of channel 1 (2026-11-23, 0.0.208 / 0.0.211 logs)

Per 2 s window. Senders were named with `addr2line` at 0.0.211's offset of 0x70000. 0.0.205's was 0x7b000, so the
offset changes per build.

| sender | what it sends | how it goes today | cost |
| --- | --- | --- | --- |
| map grid chains P0 / P3 | cells | natmap at the chain's send (`natmapcall=2`, `natmapop`), none walked | P0 34-111 ms, P3 4-76 ms: natmap's own work (lookups, hand-over), not a walk |
| renderer B mesh | parts | natobj at the call; what is left is the reserve's refills | 1-25 ms, 9-159 sends |
| `func_00106b98` (renderer A's draw-list node) | far mesh blocks and lone programs | taken at the send since 2026-11-19 (`raset=1`): the set-up owed with its state from the game's data, the block drawn by natfar | 20-37 ms, 150-307 sends: raset's parse, natfar's checks and hand-over |
| `func_00127500` / `func_001274c8` (shadows) | set-ups, END blocks | taken at the send: raset's set-up, END blocks drawn from their words (`natp1call`) | 3-23 ms, 100-500 sends |
| `func_00106e18` | small | walked | ~2 ms, ~48 sends |

The game thread's cost still walked on channel 1 is ~25-50 ms a window, against a 2,000 ms window. Its share is ~1-2.5 %
of the game thread.

**Correction, the same day.** Renderer A and the shadows are not walked: since `raset=1` / `natp1call=1` (2026-11-19)
both are taken at their send (dmawalk.c `ra_send`, `p1_send`). The rows above are their native work. What still runs
on the VU model is small. Every owed set-up is still paid (`raset=1`: owed = paid in every room), so the set-up program
runs on the VU before the next send that reads its state. A few runs come from refusals.

VU programs in all, per window: 10-15 ms in Traverse Town (0.0.211) and 9-28 ms on the island (0.0.208):
- P4 / P1 / P2 set-ups: ~4-9 ms;
- P18 / P13 / P11 runs of refused parts: up to ~20 ms.

Step 5 would drop that and the model with it. It would need every pay skipped (the drop rule, which diverged in 78 of
140 host digests on 2026-11-19) and a native form for every rare sender (effects P6-P8, Gummi, HUD), with no fallback
left. That is ~1 % of the game thread, against the risk of losing the safety net. Steps 1-4 are done: every sender with
a measured cost is taken at its send.

**Decision (2026-11-23, the owner).** The walk and the VIF1 / VU1 model are not retired. Every native path stays on by
default. The walk stays as the fallback, used only for the exceptions: refused parts, rare senders, and the owed
set-ups' pays. Step 5 is not planned.

**Note (2026-11-24, the owner): superseded.** The decision above no longer stands. Phase 7 replaces every PS2 model except
the IOP sound driver and the SPU2 (the DMA/VIF1 walk, the VU1 state model, the GS register/memory model and its worker)
with native calls, one switch at a time. The old path stays behind its switch until a console pair has run the new one, so
the walk remains the fallback for now, but it is no longer meant to stay. Step 5 is back in scope as phase 7 work. The
inventory and costs are in [docs/emulation-map.md](emulation-map.md) section 3 ("Phase 7 inventory"); the work is tracked
in #313, #316 and #323.

## Step 3, P13: the skinned parts' program owed too (#313, 2026-11-24, `bowe=3`)

**Why.** bowe=2 learnt a program chain only when its first run left the VU at P18, P11, P15 or P10. Since natobj13
(2026-11-20) natobj draws P13's skinned parts too, but their program chains were never owed: each send ran its MPGs
and MSCAL 0 on the VU model, the `bowe=` line's "programs run". The 0.8.282 console's di3 run paid 1,910 of them a
window, as many as the `[O4] natobj13` line's skinned parts.

**The key from the header holds for P13.** The check mode (host `KH1_HOST_NATOBJHDR=1`, bowe=2, di3scene to 7,500)
compared every native part's key from the VU with the one read from the header's data: **109,493 keys, 0 differ**. P13's
parts come from program chain 2 (76,267 keys): colour from the colour qword x20..x2C, F and flag 0 from the fog word,
flag 1 set, as chains 0 / 8 / 16 (P11 / P15 / P18). So P13 takes the same rule (`dmawalk.c kh1_dma_bo_key`, now one
function for every program).

**The change (`bowe=3`, the default; config `bowe=`, host `KH1_HOST_BOWE`).**
- `dmawalk.c kh1_dma_bo_learns`: a chain whose first run leaves the VU at P13 is learnt and owed from then on, when
  natobj draws P13's parts (`natobj.c kh1_natobj_takes`: natobj=2, natobj13 on, natobjprog bit 13). Otherwise the
  chain is marked "never" as before, so a P13 part that goes on its chain is not paid with a replay every time.
- `vu1.c`: `ob_num_ok(13)` with bd_prog's P13 gate (natp13, natvb13). While owed, `kh1_vu1_obj_x13` keeps the last
  part's vi06 / vi08 / vi09 (and i_reg) instead of setting them. `kh1_vu1_b_paid` records the packets' tops as it puts
  the TOPS swaps back, then sets those registers as `kh1_vu1_obj_x13` would, and sets P13's entry pc (6).
- P13's set-up kicks nothing (step 3, task 1), so nothing is put at the program send's place but its PATH1 mark.
  P10's one RGBAQ packet is unchanged.
- `bowe=2` (and 1, 0) is the old path: P13's programs run at their send. The Vita's config reader takes `bowe=3`
  only with the patch to `host/vita/main.c` (below); without it `bowe=3` in config.txt reads as 1, and the default
  (no line) is 3.

**Host checks (ARM host under qemu-arm, `KH1_HOST_VITALIKE=1 TRACE=2 QUIET=1 GSQ=1 GSQ_CHECK=1 VU1=1 VU1TR=1 NATIVE=1
NATP0NEAR=0 NATOBJ=2 NATVB13=2 CLOCK=1`, a GS digest every frame).**

| route | bowe=2 | bowe=3 | digests |
|---|---|---|---|
| di3scene (`di3_scene_vita.txt`, goto 1,3,10, 7,500 frames) | 109,488 program sends: 33,222 owed, 76,271 run; B program MSCAL runs 78,968 | 109,488 owed, **5 run** (the learning runs), 5 pays; MSCAL runs 8 | **7,500 frames, 0 differ** |
| island (`di_jump.txt`, 7,000 frames) | 28,753 program sends: 19,866 owed, 8,887 run; MSCAL runs 8,888 | 27,396 owed, **1,357 run**; MSCAL runs 1,358 | **7,000 frames, 0 differ** |

On the island 1,357 runs are left: chains not owed (not learnt, or marked "never"). Which program they leave the VU at
is not measured yet; the same run sends 1,353 parts back for "VU not at P18's entry", close to that count, on both
sides. di3scene has none.

On both sides natobj drew the same parts (109,493, 76,267 of them skinned, 0 refused), and P10's packet was put 1,827
times (one P10 kick in the MSCAL count, its learning run). The pays by sender rose (far mesh 848 -> 3,075, program
alone 640 -> 1,163): more sends find something owed, and all are light pays (no replay; B mesh pays 0).

Not run: the GXM stand-in's pictures (hours under qemu). The digests (the GS model's state, memory and registers every
frame) are the picture check here; natobj's payloads are the same parts with the same keys on both sides. The console pair (di3 / tt, bowe=3 against bowe=2) is the check of the speed: the `bowe=`
line's "programs run" should read ~0 a window where 0.8.282 read 1,910.

**The island's 1,357 programs run, measured (#343, 2026-12-14): P12, the lit program; they stay.** The same ARM host
route as above (`di_jump.txt`, 7,000 frames, bowe=3), with a temporary count at bo_send's not-learnt path of the chain's
b_prog index, the program micro memory holds (tr_find's number) and the VU's pc after the run, and the same at natobj's
`VU not at P18's entry` refusals:

| program chain (b_prog index) | runs | the VU after the run | learnt |
|---|---|---|---|
| 0 | 1 | P11, pc 7 (its entry) | yes, owed from then on |
| 2 | 1 | P13, pc 6 | yes |
| 4 | 1 | P10, pc 6 | yes |
| 16 | 1 | P18, pc 7 | yes |
| 1 (x48 bit 0, the lit form) | **1,353** | **P12, pc 7 (P12's entry)** | no: bd_prog accepts only 18 / 11 / 15 / 10 / 13, so `kh1_vu1_obj_prog` is -1 and the chain is tried again at every send |

natobj's 1,353 refusals are the same parts: each was noted as a P11 part (`e->prog` 11), and at its draw the VU is at
P12, so `no_draw` takes `num = -11` and refuses it (`VU not at P18's entry`), and its mesh chain is walked (natone's
`sent per packet: 1353`). One program run per refused part, so the count matches the 1,353 sends back exactly; the other
4 runs are the four chains' learning runs.

**Why they stay.** P12 is renderer B's *lit* rigid program (docs/native-plan-stages-0-5.md stage 2: P18 plus three
parallel lights over the vertices' normals), chosen when the game writes the part's light block (`D_00272DA4`) instead of
its colour. natobj cannot take these parts by any switch inside this issue's reach:
- **The entry check** cannot let P12 in: natobj's mesh carries no normals (every natobj vertex has a zero normal, which is
  what natobjpack relies on) and its payload's light rows are zero, so a P12 part drawn by natobj would lose its lighting.
  Drawing it as P11 (the noted program) would do the same.
- **Owing chain 1** would save nothing: its parts' mesh chains are walked, and bowe=2 / 3 replays an owed header and
  program before any walked renderer B mesh chain (that chain's VU run reads the state the set-up leaves). The run would
  move from the program's send to the pay, and the GS order would be the replay's.

So the 1,357 stay until natobj draws P12's parts itself: its mesh with the vertices' normals and the light block's
lights / colours in the payload (natvb12's lit form already lights them in the shader, KH1GpuVertLit), then bowe learns
chain 1 as P12 like the others. That is new work (natobj12), not a switch. Its size on the console: the route draws 27,400
natobj parts and 1,353 P12 parts in 7,000 frames (~5 %); di3scene has none. The P12 parts are already drawn natively per
packet by natvb12; what they cost is the walk of their mesh chain and the program's VU run.

This run's counts equal #313's bowe=3 run (27,400 parts drawn natively, 1,353 refused, 1,357 programs run, 4 chains
learnt), so the route is unaffected by #403 (run with the default `KH1_HOST_TRICTX`; `di_jump.txt` passes no save
point: it starts with New Game and host/null/room.c puts its save image back at the Dive's door).

## Step 4, ninth: renderer A's set-ups written, never paid (#316, 2026-11-24, `raset=4`)

**Why.** Since `raset=1` (step 4, third) every owed renderer A set-up was paid: before the next send that reads the VU,
its four tags went through the walk (the MPG, the two unpacks, MSCAL 0, the header's MSCNT) and the set-up programs ran
on the VU model. The 0.8.282 console runs paid 34-634 a window (owed = paid in every room). The 2026-11-19 drop rule
(skip the pay when the next send uploads its own MPG) diverged in 78 of 140 host digests, so the state has to be
written, not dropped.

**The change (`raset=4`, the default; config `raset=`, host `KH1_HOST_RASET`).** At the set-up's send, `dmawalk.c
ra_send` writes the state the walk would have left, in the set-up's own place in the frame:
- tag 0 (the program): when its words are only NOPs, FLUSHes and whole MPGs (`kh1_dma_ra_tag0_ok`), each code and each
  MPG's words go to VIF1 in one call, as the walk hands them (the same program again is only compared);
- tags 1-2: as the map's C2 takes them (`kh1_vu1_map_setup`: STCYCL 1,1, the 48 qwords copied into VU memory, then the
  six codes: MSCAL 0, BASE, OFFSET, NOPs); tag 3 as C3 (`kh1_vu1_map_tag2`: the GIF tag at TOPS, the MSCNT);
- the two runs as C, not the translation (`vu1_nat.h nat_setup_c`): P2's was already C (natsetup); P4's MSCAL 0 and
  header MSCNT are P0's word for word; P1's is P0's fold without I and the colour scale (vi01 = 2, PC 4), and its
  MSCNT loads the GIF tag into vf30 and qw 48 and multiplies vf31 by vf00.x (PC 9). The P1 / P4 forms run only while
  `ra_write` sets `kh1_vu1_ra_nat`; every other run of P1 / P4 is the translation as before.

Nothing is owed, so nothing is paid. The PATH1 marks are put where they were. `kh1_vu1_ra_on` (natfar's and natp1call's
state from the game's data) stays on until the send that would have paid, as with raset=1, so natfar and natp1call take
the same paths. A tag 0 of another shape is owed and paid as raset=1 does, and an STMOD left set walks tags 1-3. Neither
happened on the routes.

`raset=5` is the check mode. Each set-up is written, the VIF1 / VU1 state is kept, the state from before is put back and
the set-up is walked as a pay walks it. The two states are then compared with `vu1.c kh1_vif1_differs` (VU memory, VF /
VI registers, ACC, ROW / COL, the held unpacks, micro memory and the VIF1 / VU1 registers: TOPS, BASE, OFFSET, DBF, TPC,
I, the MAC flags and the others), and the walk's state is kept. At exit it prints `raset=5: N set-ups written and
compared with the walk, M differ`. `raset=1` is the old path (owed, then paid); 0, 2 and 3 are unchanged.

**Host checks (ARM host under qemu-arm, `KH1_HOST_VITALIKE=1 TRACE=2 QUIET=1 GSQ=1 GSQ_CHECK=1 VU1=1 VU1TR=1 NATIVE=1
NATP0NEAR=0 NATOBJ=2 NATVB13=2 CLOCK=1`, a GS digest every frame, one binary, `KH1_HOST_RASET` set per run).**

| route | raset=1 | raset=4 | raset=5 (check) | digests vs raset=1 |
|---|---|---|---|---|
| island (`di_jump.txt`, 7,000 frames) | 7,661 owed, 7,661 paid | 7,661 written, **0 paid** | 7,661 compared, **0 differ** | raset=4 and raset=5: **7,000 frames, 0 differ** |
| di3scene (`di3_scene_vita.txt`, goto 1,3,10, card mc-autopilot, 7,500 frames) | 6,377 owed, 6,377 paid | 6,377 written, **0 paid** | 6,377 compared, **0 differ** | raset=4 and raset=5: **7,500 frames, 0 differ** |

On every side: 0 dropped, the same blocks drawn by natfar (5,894 / 4,094), the same shadow END blocks drawn natively
(1,768 / 2,284), and the same VU1 run counts by program (the set-ups' runs are counted, now as C runs).

**Mutant: not proven yet (proven since, #346 below).** One mutant was run: P1's native set-up left vi01 = 7 instead of 2. raset=5 then compared 696
set-ups (island, 3,500 frames) and reported 0 differences. That mutant cannot be seen, though: the header's MSCNT, written
right after, sets vi01 = TOP again, so it shows nothing. A second mutant (vi13 + 1 after each P1 / P4 run as C, which
would last) was not built. Two ARM rebuilds ran out of their 5,000 s on the shared build VM, which another project's
build was loading. So the run does not yet prove that the P1 / P4 forms are the ones running (as opposed to the
translation inside the same VIF1 calls). raset=5's exit line now also prints `run as C: P1 set-ups N, entries N; P4 set-ups
N, entries N` (vu1_nat.h `kh1_vu1_ra_nat_n`). That line, and the vi13 mutant, are the next host run's checks.

**On the Vita.** The config reader takes `raset=` with `atoi`, so `raset=4` / `5` / `1` need no change to
`host/vita/main.c`. Its `raset=` watchdog line shows `paid` (expected 0 a window) and `owed` (now the set-ups written).
The console pair (raset=4 against raset=1, di3 / tt) checks the speed: the walk's set-up time and the `vu1:` P1 / P4
set-up runs on the translation should be gone.

**The check proven (#346, 2026-11-27).** The vi13 mutant was built: `vu1_nat.h nat_ra_setup` added 1 to vi13 after
each P1 / P4 set-up or header entry it ran as C (a value nothing after it in the set-up writes again). It was a
temporary build, reverted and never committed. Same host runs as above (ARM host under qemu-arm, the same environment,
`KH1_HOST_RASET=5`), one unmutated binary and one mutant binary built from this branch:

| route | unmutated: compared, differ | unmutated: run as C | mutant: compared, differ |
|---|---|---|---|
| island (`di_jump.txt`, 7,000 frames) | 7,661, **0** | P1 1,767 set-ups / 1,767 entries; P4 3,865 / 3,865 | 7,661, **5,632** (VI registers; first at frame 3,133) |
| di3scene (`di3_scene_vita.txt`, goto 1,3,10, card mc-autopilot, 7,500 frames) | 6,377, **0** | P1 2,283 / 2,283; P4 2,536 / 2,536 | 6,377, **4,819** (VI registers; first at frame 2,598) |

The mutant's differences are exactly the P1 + P4 set-ups run as C (1,767 + 3,865 = 5,632; 2,283 + 2,536 = 4,819).
The set-ups left over (2,029 and 1,558) are the other program's, P2's (natfar drew 2,030 P2 blocks on the island),
whose set-up runs as C through natsetup's `nat_map_setup`, outside the mutant; they still compare equal. So raset=5 sees a change in the C forms, and every P1 / P4 set-up that raset=4
writes runs as C, not as the translation inside the same VIF1 calls. The unmutated runs keep the old answers: 0
dropped, 0 paid, the same natfar blocks (5,894 / 4,094) and native END blocks (1,768 / 2,284). Logs:
`runtime/autopilot/runs/issue-346-1/run-{di,d3}-{r5,mut13}.log`.

## Step 2: the VU state written once (#314, 2026-11-26, `natobjvs=1`)

**Why.** For each part natobj draws, `vu1.c kh1_vu1_obj_draw` left the VU as natone's runs of the part's packets would,
by looping over the packets: each packet's PATH1 mark, then TOP = TOPS, ITOP = ITOPS and the double buffer's swap (dbf
toggled, TOPS at BASE or BASE + OFFSET). With the program owed (`bowe=3`), `kh1_vu1_b_paid` ran the same loop over every
owed packet at the pay. P13's parts also recorded each packet's top there for vi06 / vi08.

**The change (`natobjvs=1`, the default; config `natobjvs=` with the keys patch below, host `KH1_HOST_NATOBJVS`).**
The loop's result is written once (`vu1.c ob_swaps`): n packets leave dbf toggled n & 1 times, TOPS at the buffer that
dbf names, TOP at the last packet's top (TOPS on entry when n is 1, else the buffer named by dbf toggled n - 1 times) and
ITOP at ITOPS. A P13 packet's top is computed from the first packet's TOPS and dbf (`ob_top`), not recorded. The n
PATH1 marks go in one put (`dmawalk.c bd_markn`, `path1_put(n)`, which `gsregs.c kh1_gs_path1_n` turns into the same GS
model state as n single marks). The slot loads were already written once (the last bone in each slot).

`natobjvs=0` is the old path: the per-packet loops. Each part or pay that goes through them is counted in
`kh1_vu1_ob_rep` and in `kh1_dma_bo_n[4]`, which perfcount reads as `vu1.replayed`. The host prints `natobjvs=N: K
parts' / pays' VU state written once, R replayed packet by packet` at exit.

**Checks.**
- The loop against `ob_swaps` / `ob_top` (a throwaway unit test, not committed: 200,000 random BASE / OFFSET / TOPS /
  dbf / ITOPS, 1-300 packets, any first kept top): 0 differ. Two mutants (TOP's parity flipped, `ob_top`'s parity
  flipped) each give ~199,000 differences.
- Host (ARM host under qemu-arm, one binary, `KH1_HOST_VITALIKE=1 TRACE=2 QUIET=1 GSQ=1 GSQ_CHECK=1 VU1=1 VU1TR=1
  NATIVE=1 NATP0NEAR=0 NATOBJ=2 NATVB13=2 CLOCK=1`, a GS digest every frame, `KH1_HOST_NATOBJVS` set per run):

| route | natobjvs=0 | natobjvs=1 | digests |
|---|---|---|---|
| island (`di_jump.txt`, 7,000 frames) | 4,819 parts / pays replayed per packet; bowe's "programs replayed" 4,820 | 4,819 written once, **0 replayed**; bowe's "programs replayed" 1 | **7,000 frames, 0 differ** |
| di3scene (`di3_scene_vita.txt`, goto 1,3,10, 7,500 frames) | 6,529 replayed; "programs replayed" 6,532 | 6,529 written once, **0 replayed**; "programs replayed" 3 | **7,500 frames, 0 differ** |

On both sides natobj drew the same parts (27,400 / 109,493) and bowe owed the same sends. The 1 / 3 `vu1.replayed`
left with `natobjvs=1` are not per-packet replays: they are bowe's program replays when a new program chain is learnt
(`bo_send` pays the owed program before running the unlearnt chain once), one per chain over the whole route.

**On the Vita.** The key is read in `host/vita/keys/keys_natobj.c`, outside this change's files: the patch
`runtime/autopilot/runs/issue-314-1/keys-natobjvs.patch` adds `natobjvs=` there. Without it the Vita runs with the
default (1) and has no off switch. The console pair (natobjvs=1 against 0, di3 / tt) checks that `vu1.replayed` reads
~0 a window with the new path; the time saved is inside natobj's own ms and is small.


## Step 4, tenth: natfar's key-changed blocks planned again at the call (#317, 2026-11-27, `natfarkey=1`)

**Why.** natfar bakes a block's key into its stubs when it plans the block: the F and colour scale (P4: I and vf31, or
raset's owed state; P2: vf27 or C2's scale). When a later send came with another key, the block was walked: "key" in
natfar's host line, counted in perfcount's `natfar.walked`. On the host's Traverse Town route (`tt_vita.txt`, goto
3,0,0, 7,000 frames) this happened 2,329 times, all of them P2 blocks. The scale moved between 1 and 0.546875 and in
steps of 1/32 (a fade). The first change came at frame 3,544.

**The change (`natfarkey=1`, the default; config `natfarkey=` with the keys patch below, host `KH1_HOST_NATFARKEY`).**
`natmap.c kh1_natfar_block` no longer walks such a block:
- **P2:** the block is planned with colour scale 1. The chain's scale goes to the map shader with each draw
  (`kh1_vu1_map_sc(sc, k, 1)`), as natmapsc (#153) does for the map's own P2 cells. A new scale is just another draw
  from the same plan. A block with a negative signed colour byte (`nm_sgn`) under a scale that is not 1 is excepted, and
  so is a scale the shader would not turn into nd0_vert_c's bytes (`nm_sc_k` < 0). Those blocks keep the scale baked in
  and are planned again, as below.
- **Any other block** (P4, and the P2 exceptions): its words are read again at the call (`nf_replan`). They must hash
  the same (`nm_hash`, the whole block) and give the same DIRECTs and batches in the same order. The batches are then
  laid out again in natmap's reserve with the new key baked in. A block keeps up to four such sets (`NF_VARS`), and a
  key it has seen before is drawn from its set. When all four are used, the oldest set is replaced. Its stubs stay in
  the reserve until the room's reset, because a draw may still read them.
- A block whose words changed becomes the walk's from then on (refused, `r_changed`). A reserve too full for a new set
  walks that call only (refused, `r_gpu`). Neither is counted as "key".

`natfarkey=0` is the old path: a key change is walked. `natfarkey=2` keeps the re-plan but bakes P2's scale in, as with 0,
for comparison. The host prints `natfarkey=N: blocks planned again for a new key ..., drawn from a key's plan kept ...;
P2 draws scaled by the shader ..., baked for a signed colour ...; re-plans refused: words changed ..., reserve full ...;
key changed walked ...` at exit.

**Checks.**
- natmap_test (`far_key_test`, a made-up block of one DIRECT and one 8-vertex batch) covers these cases:
  - P4 with a new scale is planned again and drawn, and so is P4 with a new F. Back at the first key, the block is drawn
    from its kept set.
  - With natfarkey=0, a new key is walked and counted as "key".
  - P2 hands its scale to the shader, and a new scale is drawn from the same plan.
  - A P2 block with signed colours is planned again with the scale baked in. natfarkey=2 does the same for any P2 block.
  - A block whose words changed is refused.
- Host (ARM host under qemu-arm, one binary, `KH1_HOST_VITALIKE=1 TRACE=2 QUIET=1 GSQ=1 GPUQ=1 RECQ=1 VU1=1 VU1TR=1
  NATIVE=1 WIDE=1 CLOCK=1 GSQ_CHECK=1`, a GS digest every frame), Traverse Town (`tt_vita.txt`, 7,000 frames):

| | natfarkey=0 | natfarkey=1 |
|---|---|---|
| natfar drawn (P2) | 4,499 (4,499) | **6,828** (6,828) |
| walked: key | 2,329 | **0** |
| walked: not ready / refused | 4,314 / 0 | 4,314 / 0 |
| P2 draws with the scale in the shader | - | 6,828 |
| sets built again / drawn from a kept set | - | 0 / 0 |

Each side's run repeated gives the same digests on all 7,000 frames, so the runs are deterministic.

**Digests: 6,492 of 7,000 frames identical; on frames 6,493-7,000 one register differs.** Over the last 508 frames the
`state` and `registers` hashes differ, but the memory hash and the command counts are the same. A dump of the GS
register file (`KH1GsState`) at frames 6,493 and 6,600 shows exactly one difference: `st`, the last ST written to the
vertex being built. A walked P2 batch leaves its last vertex's ST in the GS model. Natfar's native draw leaves the ST
of the GS model's last walked vertex before it. After frame 6,493 nothing written through the GS model sets ST again,
so the leftover value stays. No primitive reads it: every textured vertex writes its own ST before its kick.

This is not new with natfarkey. natfar=2 against natfar=1 (P2 blocks walked), both with natfarkey=0, also differs from
frame 6,479 to the end: 522 frames, the memory hash equal, the register not dumped. Any P2 block that natfar draws
instead of the walk can change the leftover ST.

**On the Vita.** The key is read in `host/vita/keys/keys_natmap.c`, outside this change's files. The patch
`runtime/autopilot/runs/issue-317-1/keys_natmap-natfarkey.patch` adds `natfarkey=` there; keydump shows one new key,
`natfarkey`, with default 1. Without the patch the Vita runs with the default (1) and has no off switch. The Vita's
natfar log line still prints `key` (it should read 0). A console pair (natfarkey=1 against 0, Traverse Town) checks that
`natfar.walked` falls by the key-changed blocks: 98 a window in tt walk (docs/emulation-map.md row 2b).

## Step 4, eleventh: natfar's cut P2 blocks drawn whole (#290, 2026-11-23; #298, 2026-12-23, `natfarclip=1`)

**What and why.** natfar=2 also draws renderer A's fogged objects (P2 blocks) from the room, but it walked a whole block
as soon as one of its batches crossed a z plane. In the final boss's arena that was 122-170 blocks a 2 s window, about
1.2-1.3 s of P2 VU1 on the game thread. With `natfarclip=1` (the default) such a batch is drawn whole from the room and
the GPU clips it at the near plane, as natmapc5 does for the map (1c above). `kh1_natfar_block` still walks the block
when one of its cut batches:
- has a vertex past the far plane, where the program clamps Z. The test is the batch's box, then its own vertices
  (`nf_far_free`, on a CPU copy of the positions: 32,768 vertices a room; a batch that no longer fits is judged by its box
  alone, "batches without a copy");
- would go to the VU program, with a vertex behind the eye (`natfarback`, #362).

**The plan table.** It holds 16 blocks (8 before #290). When it is full, a new block takes the place of the plan idle
longest, if that one was not sent for more than 512 natfar calls; otherwise the new block is walked ("table full"). A
replaced plan's stubs, vertices and position copies are **not** given back: a draw may still read them, so they stay in
natmap's reserve until the room is laid out again. A room that keeps replacing plans therefore fills the reserve; the
sign is "since the room's reset: plans replaced" rising with the reserve, then "reserve full" refusals.

**Switches.** Config `natfarclip=` (#298), host `KH1_HOST_NATFARCLIP`:

| | meaning |
|---|---|
| 0 | a P2 block with a cut batch is walked, as before #290 |
| 1 | the default: drawn whole |
| 2 | check mode: as 1, and each such block is read again from its words and compared with its plan (DIRECTs, batches, positions, bounds, the far plane); a differing block is the walk's from then on |

`natfar=3` and `natfar=4` keep their meaning, natfar=2 with natfarclip 0 and 2. They **win over `natfarclip=`**, whatever
the order of the lines in config.txt. With `natfar=0` or `1` no P2 block is natfar's, so the key does nothing.

**The Vita's log.** `natfarclip=N:` every 2 s, N being the mode in force. The numbers are the window's own: cut blocks and
batches drawn, blocks walked for the far plane or for the program, the check mode's results, natfar's refusals by reason
and the plans replaced. Only the end of the line is not: "since the room's reset" counts the replaced plans whose stubs
are still in the reserve (at most that many when the reset fell inside the window), and "reserve" is its use now. The
game thread writes the counters and the watchdog reads them without a lock, so a block being sent at that moment can be
split between two windows. The `natfar refused by reason:` line, printed only in a window with refusals, has the same reasons.

**Digests.** The host's GS `state` digest differs between natfarclip 0 and 1, as it does with natmapc5, because it also
covers the GS model's work counts, and a batch the GPU clips never reaches that model. The memory and registers digests do
not change (#290: Traverse Town, 7,000 frames, 11 of 140 digests differ, in `state` only). So compare memory and registers
when natfarclip is one of the differences. With `natfarback=0` or `natfar=5` the registers digest can differ too: the
leftover ST described in the section above.

**Checks.** natmap_test's `far_clip_test` (made-up blocks of one whole and one cut batch) checks:
- what is handed over: both batches in order, the room's vertices and the positions the far test gets;
- the far verdict by the box, by the vertices, and with only the last vertex past the plane;
- each mode through `natfar=` and `natfarclip=`, and the check mode finding a word the sampled hash does not read;
- the table: 512 idle calls keep a plan and 513 replace it, the right plan goes, its stubs stay in the reserve, and the next room
  gives the reserve back.

Not covered: the real plane tests (vu1.c's are made up there) and a full position pool.

## Channel 2: the one-END sends before the walk (#321, 2026-12-08, `gspktrec=1`)

The GS packet builder (gfx/gspkt `func_00237018`: the HUD, the damage numbers, the markers, prim.c, drawlist.c, and
timload's texture flush through it) closes a GIF packet in place and sends it on channel 2 as one END tag with its
data. Renderer B's texture chain is already taken at the game's call (`rbtex`, docs/native-rb.md), so this was the
GIF channel's largest sender still going through `kh1_dma_walk`.

`host/null/dmawalk.c` `gpk_take`, called first in `kh1_dma_walk` for channel 2, takes a send whose first tag is an
END tag with data (any sender, not only gspkt's: the walk does the same for every send of that shape). It runs the
walk's steps for that shape, in the walk's order:
`hud_send` (the wide view's shift / stretch), the send's `w_send` op, `gs_block` on the data (a `w_grec` op under
gifrec, a `w_block` when the data carries IMAGE pixels: the walk's `gs_block_ref` of an END tag's data is `gs_block`),
natmapop's held ops, `gs_send_done`, `kh1_dma_after_send`. It skips the tag reader, the 4,096-tag list, the walk's
phases, clocks and per-sender books. Taken sends are not counted in `kh1_dma_ch_sends[2]` (perfcount's
`dma.gif.sends`, the walk split's GIF sends). It is only taken with the quiet walk at trace 2, with no texture dump
and no after-send hook that reads the model. A tag or data outside the image, any other shape, or the switch off:
walked as before. A send that ends inside a GIF packet is counted as a bad send, as the walk counts it.

Switch: `gspktrec=` (`host/vita/keys/keys_dma.c`; host `KH1_HOST_GSPKTREC`): 1 the default, 0 the walk as before.
Counters: the Vita watchdog line `gspktrec=%d: N one-END GIF sends taken before the walk (ms; the GS packet
builder's, ending inside a packet, K qwords)`; on the host, the exit line `gspktrec=` with the GIF sends still
counted.

Host A/B (ARM host build under qemu-arm, `--gxm`, one binary, `KH1_HOST_VITALIKE=1 TRACE=2 QUIET=1 GSQ=1 GPUQ=1 RECQ=1
VU1=1 VU1TR=1 NATIVE=1 WIDE=1 CLOCK=1 GSQ_CHECK=50 SUBHASH=1`, `KH1_HOST_GSPKTREC=0` against the default; scripts and
logs in `runtime/autopilot/runs/issue-321-2/`):

| route | | gspktrec=0 | gspktrec=1 |
|---|---|---|---|
| tt (`tt_vita.txt`, `goto=3,0,0`, 7,000 frames) | GIF sends counted (`dma.gif.sends`) | 305,332 | **132,955** |
| | one-END sends taken (of them gspkt's) | 0 | 172,377 (19,601) |
| | GS digests / pictures (every 250 from 3,249) / subhash | 140 / 48 / 37c50cc1 | identical |
| di (`tt_vita.txt`, 6,000 frames) | GIF sends counted | 283,783 | **68,201** |
| | one-END sends taken (of them gspkt's) | 0 | 215,582 (20,211) |
| | GS digests / pictures (every 150 from 4,499) / subhash | 120 / 33 / 52ffcc41 | identical |

No send taken ended inside a GIF packet. Most sends taken are not gspkt's; the exit line does not split the others by
sender. The GS worker gets the same ops either way, so the change saves only the walk's own cost on the game thread
(the taken sends' time is 513 ms on tt and 604 ms on di under qemu, from the 1-in-8 sampled clock). That is not a
measured gain. A console pair (`gspktrec=1` against 0, Traverse Town) is still needed: `dma.gif.sends` should fall
and the walk split's GIF time should fall with it.

## The rest of channel 1 by sender (#320, 2026-12-15, `rablk=1`)

**Measured first.** Batch 96's gate runs (Vita3K, develop d8e3478e's defaults) gave `dma.v1.walked` (perfcount, the
whole route) of 4,318 (tt), 2,121 (dj), 7,135 (di3scene), 12,629 (dcscene), 2,967 (di3skip) and 181,912 (gummi). The
counter is `kh1_dma_ch_sends[1]` less the sends taken at their send, and its list of taken sends left out rasmall's
programs alone (`kh1_dma_rs_n[0]`, natra-small), which are taken without the walk: on tt, tt2, dj and po7 those were
all but 6-123 of the count (tt 4,312 of 4,318).

A measuring build (develop + a temporary per-sender count at the point where `dma_walk` starts the tag loop, i.e.
after every native path refused the send; senders named with addr2line on the build's own ELF, Vita3K's load offset
0) gave the VIF1 sends that really walk, for the whole route:

| route | sender | shape (first tags) | walked |
| --- | --- | --- | --- |
| tt, dj | `func_0015f018` | one END block (boot) | 1 |
| tt, dj | `func_00108d90` | far mesh / shadow set-up, the first of each (raset learns the program from it) | 1-3 |
| di3scene | `func_00108d90` (mdlpkt.c, renderer A's node) | REF P4 (188 qw), REF 9, REF 42, REF header 2, **REF block 346 qw**, END | **2,251** |
| di3skip | the same | the same (block 346 qw) | 892 |
| dcscene | the same | the same (block 367 qw) | 1,951 |
| gummi | wm.x `func_00f67170` (the Gummi chains; logged as `func_0015f388`) | REF, REF, END (96,078); REF, REF, CALL, RET, REFE (50,217) | **146,295** |
| gummi | the same (logged as `func_00106b98`) | REF, REF, CALL, RET, REFE (the same Gummi shape) | 4,457 |

The senders the issue named were not walked on these routes: the HUD (gauge.c `func_00242c08`, dmgnum.c), the effects
P6-P8, `func_00106e18` (grideff.c) and the shadows (`func_00127500` / `func_001274c8`, taken by raset / natp1call /
rasmall since #316 and natra-small; one learning walk a route). Outside Gummi the only sender left is renderer A's
far-mesh chain with a block under 512 qw: `ra_shape` took only blocks of 512 qw or more, so these were walked tag by
tag with their P4 set-up run on the VU model.

**What changed.** `host/null/dmawalk.c` `ra_shape` accepts the far-mesh chain's block at any size with `rablk=1` (the
default); the chain then goes through `ra_send` as the larger blocks do: the set-up's state from the game's data
(raset=4, rafar), the block drawn by natfar from its plan, a block natfar refuses written and walked inside `ra_send`.
`rablk=0` keeps the 512-qw floor (walked as before). Counter: `kh1_dma_rablk_n`, chains taken whose block is under 512
qw (host exit line `rablk=`; the Vita line `kh1-vita: rablk=%d: renderer A chains taken with a block under 512 qw N`
comes with the key).

Switch: `rablk=` (config, `host/vita/keys/keys_dma.c`, outside #320's files: a checked patch in the run folder,
`keys_dma-rablk.patch`, until it is committed; host `KH1_HOST_RABLK`): 1 the default, 0 the old path.

**Vita3K, the same routes with rablk=1 / rablk=0** (relinked build, the counting diagnostic still in):

| route | rablk=0: walked (small P4 blocks) | rablk=1: walked | chains taken with a small block |
| --- | --- | --- | --- |
| di3scene (to frame 7,200) | 2,101 | 0 | 2,133 |
| dcscene (to frame 7,500) | 1,951 | 0 | 2,032 |

With rablk=1 natfar draws the small blocks as it draws the large ones (Vita3K: blocks by natfar 3,946 -> 6,163 on
di3scene, 2,564 -> 4,632 on dcscene; "key changed walked" 0 in both).

**Host check** (ARM host build under qemu-arm, `--gxm`, one binary, `KH1_HOST_VITALIKE=1 TRACE=2 QUIET=1 GSQ=1 GPUQ=1
RECQ=1 VU1=1 VU1TR=1 NATIVE=1 WIDE=1 CLOCK=1 GSQ_CHECK=50 NATP0NEAR=0`, `KH1_HOST_RABLK=0` against the default, 4,400
frames, a picture every 301 frames; scripts and logs in `runtime/autopilot/runs/issue-320-1/`). `NATP0NEAR=0` is the
Vita's default; the host's own default (7) keeps natfar's P4 not ready, so without it every far block, small or large,
is walked inside `ra_send` (that pair, `run-di3-*` / `run-dc-*`, was also identical, 88 / 88 digests):

| route | | rablk=0 | rablk=1 |
| --- | --- | --- | --- |
| di3scene (`di3_scene_vita.txt`, `goto=1,3,10`) | chains with a small block taken | 0 | 747 |
| | blocks by natfar (raset line) / walked | 1,868 / 2 | 2,615 / 2 |
| | GS digests / pictures (5, from 3,009) | 88 / 15 target hashes | identical |
| dcscene (`dc_scene_en.txt`, `goto=2,0,2`) | chains with a small block taken | 0 | 483 |
| | blocks by natfar / walked | 1,051 / 5 | 1,534 / 5 |
| | GS digests / pictures (3, from 3,611) | 88 / 9 target hashes | identical |

**Fixed-frame console pictures are still owed.** The Vita3K capture pair (`CAPTURE=1`, `hold=` at 3,601-7,101 on
di3scene and 3,701-7,401 on dcscene, rablk=1 against 0: `p-*` in the run folder) ran to the end with every hold
answered, but each window grab was transparent: the Mac's screen was locked during the runs. Vita3K may not draw every
GPU path anyway (emulation-map.md section 3), so the console pair (`rablk=1` against `rablk=0`, the day-end cutscene's
sky / sea) is what judges the draw (kb `gpu-path-can-drop-effects-while-counters-trade`).

**The counter.** perfcount's `dma.v1.walked` still counts rasmall's programs alone until `host/vita/perfcount.c` adds
`kh1_dma_rs_n[0]` to its taken sends (a patch outside #320's files); with it tt / dj fall from ~1 a frame to ~0.

What is still walked on channel 1 after this: the Gummi chains (wm.x `func_00f67170`, gumcall's territory, ~150,000 sends a
flight route; their own row in emulation-map.md 3b) and the few first sends a program is learned from.

## #323, first step: the last walked channel-1 sends (2026-12-15)

**What was still walked.** A host count of the sends actually walked tag by tag (`KH1_HOST_WALKSND=1`, per sender;
`walk_real` in dmawalk.c is set once the tag reader starts, so sends taken at their send no longer look walked) on the
three routes (beach 4,410 frames, Agrabah 8:19 3,700, Traverse Town 3,400; `KH1_HOST_NATP0NEAR=0`, needed for natfar
as on the Vita) found, besides ~4 one-off sends at start-up (mdlgs `func_0015f018` once, the dmapool `func_00106b98`
program sends twice, the shadow set-up `func_001274c8` once):

- Agrabah only: **486 shadow END blocks** of `func_00127500` (P1 on the VU model, ~80 ms of VU1 on the route). natp1call
  refused them because their batches did not fit its 1,024-qword buffer (blocks of up to 1,392 qwords).

The dmapool sends (`func_00106b98`, renderer A's far meshes, P4) and the shadow set-ups are taken at their send
(rafar / raset=4); the `walk senders` line counts them because its accounting runs after dma_walk returns.

**Change.** `P1_IMG` 1,024 -> 4,096 qwords. Agrabah: END blocks native 802 -> 1,288, 0 walked; GS digests (state,
memory, registers) identical on all three routes (the beach's recorder command count differs in 32 frames, timing).

**Why `vifmodel=0` cannot be the next step yet.** With nothing walked, the model still runs: in Agrabah 162,545
translated VU1 program runs per 300 frames (P0 for the map cells, P18 / P10 / P13 for renderer B), 61,350 unpacks and
2,700 program loads. The native paths keep their state in the model (MSCAL finds the program by micro memory, natmap
reads VU memory, bowe's pays put registers back). Retiring it needs those paths to hold their own state first (#323's
"waits for a3, a4, b1-b5").

### 0.4.22 on the console (2026-12-16, Agrabah 8:7, 8:2, 8:0, 8:1; 8:19 not visited)

- No crash. Shadow END blocks native per window in 8:2: 236 (0.4.21) -> 298.
- `dma.v1.walked` (~250-290 a 300-frame window) was almost all rasmall's **programs alone**, taken at their send but
  left out of perfcount.c's `v1_native` (8:1: 19,361 "walked" against 19,379 programs alone). Fixed: `kh1_dma_rs_n[0]`
  added to the sum.
- What is really walked on the console: natfar's **refused** far-mesh blocks (rafar's "written for a refused block"):
  8:2 2,647 in 39 windows, 8:6 2,752 in 51, 8:19 7,336 in 125 (0.4.21). The host routes refuse none, so the reason is
  not known yet; the next step is to split natfar's refusals by reason on the console.
- 0.4.23 (for the console): the Vita log prints `natfar refused by reason:` (plan table full, block unreadable, natmap
  reserve full, words changed, and the new `r_marked`: blocks refused only because an earlier call marked them the
  walk's after their words changed once; natmap.c, `KH1NatFarStats.r_marked`).

### 0.4.23 on the console (2026-12-16, Agrabah 8:18, 8:5, 8:19)

- No crash. `dma.v1.walked` after the counting fix: 8:18 1 a 300-frame window, 8:5 0, 8:19 ~55.
- natfar's refusals by reason: **all "natmap reserve full"** (8:5 3,477, 8:19 5,157; plan table, unreadable, words
  changed and marked-earlier all 0). natmap's `gpu room` line: the 4,096 KiB reserve reached 4,095 KiB in 8:19, and
  3,555 cells did not fit by the end of the run.
- Shadow END blocks native in 8:19: 80,566 over 161 windows (~500 a window), 0 refused.
- The ring beside it never held an allocation (`natvbhot`: 0 held, ring 12,288 KiB).

**Change (0.4.24): `natmapmb=6`** (natmap.c `kh1_natmap_reserve_mb`, was 4; config `natmapmb=`, host
`KH1_HOST_NATMAPMB`). The ring becomes 10 MiB. The host routes never fill the reserve, so their digests do not move.
The console check: `natfar refused by reason` 0 in 8:19 and `gpu room` below 6,144 KiB, `dma.v1.walked` ~0.

### 0.4.24 on the console (2026-12-16, Agrabah 8:18, 8:5, 8:19, 8:6)

- No crash. natfar refused **0** in every room (0.4.23: 3,477 in 8:5, 5,157 in 8:19); natmap's reserve peaked at 4,590
  of 6,144 KiB, 0 cells that did not fit. Shadow END blocks all native. 8:5 30.5 fps (p95 41.7 ms) against 28.6.
- `dma.v1.walked`: 8:18 / 8:5 / 8:6 ~0; 8:19 still ~77 a 300-frame window. They are renderer B's mesh chains
  (`walk by kind`: B mesh ~52 a 2 s window, 86 ms of VU1 in them): natobj sends ~50-60 parts a window back with
  "VU not at the program's entry" (the `[O4]` line), bowe pays the owed program (53 paid, 53 replayed), and the
  chain runs P13 on the VU model. That is the next step for #323.

### #323: renderer B's parts of more than 64 packets (2026-12-16, VPK 0.4.25)

- 0.4.24's last walks in 8:19 were renderer B mesh chains (~52 a 2 s window, P13 run on the VU model), sent back by
  natobj as "VU not at the program's entry". The split (`natobj VU-entry refusals` / `natobj gate refusals`, Vita log
  and host exit) showed on the host's Agrabah route (`KH1_HOST_NATOBJ=2 NATVB13=2`): all 92 were `bd_gate`'s packet
  limit, parts of up to 81 packets against BD_MAX's 64.
- Change: `kh1_vu1_obj_draw` takes natobj's parts up to `OB_MAX` 128 packets (vu1.c; `ob_tops` sized by it); the
  other chains keep BD_MAX. Switch `obmax=1` (default), `obmax=0` as before; host `KH1_HOST_OBMAX`.
- Host, Agrabah route 3,700 frames, obmax 0 vs 1: B mesh walked 92 -> 0, P13 runs on the model 7,569 -> 25. GS
  registers and the 4 MiB of GS memory identical in every frame; the `state` digest differs from frame 3517 on, only
  by gsmem's counters (the parts no longer pass the GS model's primitive count, as every native part already does).
  The image itself is only checked on the console.
- Console, 0.4.25 (Agrabah 8:18, 8:5, 8:19; no crash): `dma.v1.walked` 0 in 8:5 and 8:19 (0.4.24: ~77 a window in
  8:19), B mesh walked 0, the VU-entry and gate refusals 0. 8:19's frame rate at the same scene counts was 1-3 fps
  under 0.4.24's (another camera and shadows on screen); the game thread ~1,200 ms a window (0.4.24 ~1,360) and the
  GS worker ~700-900 ms (~1,040) went down, so the change cost no CPU; the GPU time was not measured.
  With nothing walked on the routes played, what #323 has left is the `vifmodel` switch itself.
- The VU1 model's program runs on the console (`vu1 programs:` line): 0.4.25 ran none in 153 of 156 windows; the
  other 3 ran P2 (3-4 K runs) around a room load. 0.4.24 still ran P13 in 8:19 (the parts above). The host's
  translated runs (162 K per 300 frames on Agrabah) are the host's switches, not the Vita's. So on the Vita the model
  holds state (unpacks into VU memory, the micro memory MSCAL looks programs up in, registers bowe puts back) and
  runs nothing: `vifmodel` is about that state.

### #323: what `vifmodel=0` would still have to replace (2026-12-16, read from 0.4.25 and the code)

- The model's cost on the Vita in 8:19: `vu1: 0 ms in programs`, VIF1 feeds 0 ms, `split:` 38 ms of DMA walks a 2 s
  window (VU1 and recording in them), most of it the GIF senders. `vu1 runs` (~60 K a window) counts native draws as
  runs (`kh1_vu1_obj_draw`'s `st.runs += npk`), not programs executed.
- The model is still read by the native paths: natobj's `bd_prog` (the program found in micro memory by `tr_find`,
  and `tpc` at its entry); natmap's `kh1_vu1_grid_ready` / `map_ready` (`tpc`, `tr_find`, `vf[31]`, `i_reg` when C2
  is not used); and it is written at the send by rasmall (108 programs alone, 170 P1 set-ups a window in 8:19),
  raset=4 and natobj's `ob_swaps`.
- So `vifmodel=0` is not a switch on an idle model: each of those readers needs its own record (the program by the
  sender's address, the set-up's registers from the game's data), and every fallback walk (Gummi, HUD VIF1, effects
  P6-P8, a far block's key change) needs the model's state to be right when it happens. The owner's decision of
  2026-11-23 (no step 5: the walk and the VU model kept as the fallback for exceptions) rests on that.

### #323: the native readers of the VU model, counted (2026-12-16, host, `vifmodel census` line; the Vita prints it too)

Each native reader's answers by source (from the VU model's state / from the game's data or an owed record), whole
routes (`KH1_HOST_VITALIKE NATIVE NATP0NEAR=0 NATOBJ=2 NATVB13=2`):

| route | natobj program | natobj key | natobj draw | grid set-up | P4 far | P1 blocks | prog_num |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Agrabah 8:19 (3,700 f) | 14 / 16,838 | 10 / 16,757 | 5 / 16,757 | 1 / 917 | 2 / 667 | 10 / 5,655 | 4 |
| Traverse Town (3,400 f) | 14 / 13,383 | 10 / 13,334 | 5 / 13,334 | 1 / 724 | 2 / 711 | 1 / 637 | 4 |
| beach (4,410 f) | 11 / 15,365 | 8 / 15,295 | 4 / 15,295 | 1 / 1,890 | 2 / 1,733 | 1 / 1,470 | 4 |

The model's state is read by the native paths only around the start (at most 14 times a route); every later answer
comes from the game's data (raset, C2) or the owed records (bowe). Walked tag by tag: ~5 sends a route, all at the
start. What the model still costs is the takes writing into it as they go (rasmall's programs alone, MPG words compared
by `mpg_same`; the P1 set-ups' 48 qwords and their two set-up runs as C, `vu1_rasmall.h`; natobj's TOPS swaps,
`ob_swaps`), each already a short in-place write.

Replacing those writes with a lazy model is not a switch: the writers share the model's TOPS double buffer, PC and
registers, so a write put off must be replayed in the order all of them made theirs (an ordered log of every take,
with its data copied, paid before any walk, run or model read). That log costs more than the in-place writes it would
put off, which are already memo'd.

### #323: `vifmodel`, the model's writes in an ordered log (2026-12-16, VPK 0.4.26)

- `host/port/vu1.c` (before `kh1_vif1_end`): `kh1_vu1_vifmodel`, the log (`vm_op[2048]`, `vm_ar[65536]` words), `vm_put`,
  `vm_pay`, and `kh1_vu1_vm_code` / `kh1_vu1_vm_data_n` for the senders moved to it. `VM_PAY()` at the top of every
  entry into the model (41: `kh1_vif1_code` / `_data` / `_data_n`, the grid, map, far, P1, B, natobj, Gummi entries,
  keep / back / differs, the builders): anything that looks at or writes the model pays the log first, in order.
- Moved to the log so far: rasmall's programs alone (their NOP / FLUSH / MPG codes, the MPG words copied) and the P1
  set-ups (rs_write's tag-0 MPG, then `kh1_vu1_rs_p1` split into its decision, made at the send from the codes and the
  MPG memo alone, and `rs_p1_apply`, the writes, replayed). A memo miss pays the log and goes on as before. The MPG
  memo (`mpg_s`) is pointed back at the game's words after a replay.
- `vifmodel=1` (as before) the default since the 0.4.28 A/B below; `0` the log, opt-in; `2` the check: written at the send too, and each pay replays the log on the
  state it started from (`kh1_vif1_keep` slot 4) and compares it with the sends' (slot 3).
- Host, three whole routes (`KH1_HOST_VIFMODEL`): GS digests identical 0 vs 1 on every frame (Agrabah 3,700, Traverse
  Town 3,400, beach 4,410). Logged / replayed 18,592 / 11,578 / 24,801 writes in 2,197 / 1,349 / 2,800 pays, the
  longest log 12, never full; `vifmodel=2`: 6,346 pays compared, 0 differ.
- What pays the log today is the next entry into the model, mostly natobj's draws and the map's: the writes wait only
  until then (a log of up to ~12). Moving those senders' own writes into the log is the next step; each moves with
  its decision split from its writes, as rs_p1 was.
- Selftest (2026-12-16, Linux container, run past failures): 61 of 66 steps pass, the VU1 ones that build included.
  Five fail before and after this change: `discload` and `ovlcode` (the container's loader: "unexpected PLT reloc"),
  `vu1chain` and `vu1one` (the fake `tr_progs` in tests/host/vu1chain/vu1_tr.c no longer matches vu1.c's struct), and
  `vu1feed` (it links vu1.c without natvb.c / natdraw.c). Three link failures of the 0.4.x work were fixed on the way:
  perfcount.c's `kh1_dma_rs_n`, gsmem.c's `kh1_gsq_on_worker` and sceneskip.c's `kh1_scene_voice_edge` are weak now.

#### vifmodel step 2 (2026-12-16, VPK 0.4.27): natobj, the shadow blocks, the far draws

- natobj: `kh1_vu1_b_owe` pays nothing (natobj's own state); `obj_prog` / `obj_key` / `obj_x13` / `obj_draw` pay only
  off the owed path (an owed part reads natobj's state and bd_gate's mode and held unpacks, which the log leaves as
  they are: `kh1_vu1_vm_code` takes codes only on a model with no unpack held, no mode, no code part-way);
  `obj_more` pays nothing. `kh1_vu1_b_paid` puts its writes in the log (`VM_OBPAID`, natobj's state copied:
  `ObPaid`), replayed by `ob_paid_apply` with that state put back for it.
- The shadow blocks from the game's data (`kh1_vu1_p1_block`, ra) and the far draws (`kh1_vu1_far_draw`) read no model
  state: their MSCNTs' TOPS swaps, settle and tpc go into the log (`VM_SWAPS`, `vm_swaps` / `vu_swaps`).
  `kh1_vu1_far_ready`'s raset path pays nothing. p1_send's STCYCL goes into the log too (`kh1_vu1_vm_code_w`; STCYCL
  added to the codes the log takes).
- Host, three routes, `vifmodel=0` vs `1`: GS digests identical on every frame; `vifmodel=2`: 2,199 / 1,351 / 2,802
  pays compared, 0 differ. Writes logged 25,534 / 12,852 / 27,337, the longest log 18, never full.
- What pays now (host `vifmodel pays by entry`): the map's set-up checks (`kh1_vu1_map_ready`, `map23_ready`: they read
  micro memory by tr_find and tpc) and the B builders; less than one pay a frame. Those read the model, so the log is
  paid there; the writes before it wait until then.
- 0.4.28: the console log prints which entry paid the log each window (`kh1-vita: vifmodel pays by entry:`; the
  last pay points given their own counters). `kh1_vu1_obj_room` (natobj's output room, no model state) no longer
  pays: host pays 2,199 -> 1,246 (Agrabah), 1,351 -> 1,070 (Traverse Town), 2,802 -> 2,604 (beach), the longest
  log 95; digests identical 0 vs 1, `vifmodel=2` 0 differ. What pays now: the map's set-up checks and the VIF1 codes
  of the sends still walked or written as before.
- The A/B on the console (0.4.28, Agrabah 8:19, by shadow scenes a frame): `vifmodel=1` 26.5 fps at 15-19 and 24.3
  at 20-24, `vifmodel=0` 24.0 and 21.4, the GS worker ~7% busier; `vifmodel=1` is where 0.4.26 (step 1 alone) was.
  0.4.29 bisects it: `vmstep=1` keeps step 2's writers paying as before (with vifmodel=0); the log line
  `vifmodel vmstep=N` gives the time paying the log and the calls from another thread than the first (the host's
  routes: 0).

## P12 lit rigid parts and chain 1 (#404)

`natobj12=1` (default, host `KH1_HOST_NATOBJ12`) draws P12's rigid parts with the existing natvb12 shader. The
mesh caches the original normals and per-strip counts. The draw supplies the header's light colours and ambient,
and the bone buffer's current matrices and light rows. The shader takes fog from the vertices so the colour
uniform's alpha row stays available for P12 lighting. Each strip still contributes its original counts to the GS
model. The recorder can draw a group's contiguous indices together.

With `bowe=3`, renderer B learns chain 1 as P12 once it sees a real setup at PC 7 and the native P12 path is active.
The deferred setup snapshots all 16 lighting words. The hand-over preserves each loaded slot's matrix and light
rows. A declined mesh goes through the existing payment and VIF1 fallback. `natobj12=0` keeps P12's program
executions and mesh sends on the reference path.

**Host A/B.** PT-BR disc, `runtime/di_start.sav`, `tests/host/pads/di_jump.txt`, 7,000 frames, `bowe=3`,
`KH1_HOST_GSQ_CHECK=1`, `NATOBJ=2`, `NATVB13=2`, `VITALIKE=1`, `NATIVE=1`, `VU1=1`, `VU1TR=1`,
`NATP0NEAR=0`, `TRACE=2`, `QUIET=1`, `GSQ=1` and `CLOCK=1` (host keys prefixed with `KH1_HOST_`).
Both modes ran from one x86 executable linked with the #409 baseline objects and the five rebuilt port objects.
The original executable reported 49 program runs and 44 VU-entry refusals on this route.

| Metric | `natobj12=0` | `natobj12=1` |
| --- | ---: | ---: |
| Renderer B program executions | 49 | 6 |
| Learned program chains | 5 | 6 |
| VU-entry refusals | 44 | 0 |
| P12 parts drawn by natobj | 0 | 44 |
| P12 mesh packets bypassed by natobj | 0 | 396 |

All 7,000 frame-indexed GS digests match for state, memory and registers. The recorder command counts differ on
four frames. The first comparison exposed an unrelated object-texture synchronization at a natvb arena epoch:
the reference cache flushed two queued uploads and one CLUT load at frame 4,888. The epoch callback copies recorder
invalidation counters and has no GS memory dependency, so both modes now let pending uploads stay queued across it.
That change reduces the upload counters against the original executable while leaving GS memory and registers equal.

**Vita.** Test build `0.4.32` was packaged and checked for ZIP integrity and disc bytes. Compare the same lit scene
using the same VPK, with `renderer=native`, `bowe=3` and `natobj12=0` or `1`. The watchdog logs native P12 counts
on the `[O4] natobj12=` line and the renderer B setup counts on the `bowe=` line.

**Vita results (0.4.32, `bowe=3`, `natobj12=0` and `1`).** None of the four console runs reaches P12. In every
window, `VU not at the program's entry` is 0 and `never owed` is 0. Renderer B runs at most 2 programs a window, all
of them learning runs. With `natobj12=0`, a chain 1 run at P12 would be marked `never owed` and run every time, so
its absence shows that these scenes have no P12 parts. The `natobj12=` line stays at 0 parts in both modes. The
horizon reference (`natobj12=0`) measured a median of 28.4 fps over 31 windows. That scene says nothing about P12. On
the current host route P12 is also rare: 44 parts in 7,000 frames, against 1,353 in the run #343 cites.

**Where P12 runs on the host route.** `KH1_HOST_P12LOG=1` prints each frame whose native P12 count or renderer B
program runs changed, with the player's position. On `di_jump` all 44 P12 parts fall in frames 4,888, 4,890, 4,892
and 4,894, with 11 parts in each. These are the room change through entrance 7 from the Dive's first room to
Destiny Islands room 5, logged at frames 4,891 and 4,893. With `natobj12=0` the same four frames run the 44
programs, so 44 of the reference's 49 runs fall there. The remaining 5 runs are learning runs at frames 3,134-3,168
and 4,960. No gameplay frame on this route draws P12. Most of the 1,357 runs that #343 cites were removed by later
renderer B work before #404. On the Vita, `distart=1` (with `ux0:data/kh1/di_start.sav`) plays the same route.
Because P12 appears there only for four vblanks of the transition, a screenshot comparison cannot check it by hand.

**Vita `distart=1` run (0.4.32, `natobj12=1`).** The console played the same `di_jump` route. The room change
through entrance 7 was logged at frames 4,932 and 4,934, and the pad script ended at 4,934. The log covers the run up
to frame 16,500 and records no crash. Every window logged `natobj12=1: 0` lit rigid parts, 0 programs run in the
transition's windows, 0 `never owed` chains and 0 VU-entry refusals. On the host, the 44 P12 parts appear on the
frames where `host/null/room.c` restores the door's save image, with the player back at the origin. The Vita's jump
(`host/vita/pad.c`) does not draw those frames. So P12 belongs to the host's warp, not to a scene the console reaches
on this route. A picture comparison on the Vita therefore has nothing to compare there. The issue's picture check
needs a scene, not yet found, that draws P12 during play.

## di3scene 3600 / 5000: Vita3K's vertex ring overflows (#453, 2026-12-22)

The large dark polygons at frames 3600 and 5000 come from Vita3K on macOS, not from the port's vertices or from
clipping. The batches are the map's joined draws (natvbjoin's / natjc's kept lists, vertex kind 41: P0 and P3; this room has no P2
cells). No code was changed. Runs: `runtime/autopilot/runs/issue-453-1/`, develop 32a75871.

**Cause.** A joined draw's indices count from its lowest entry and may reach 64 K vertices of 32 bytes, so it names a
range of up to 2 MiB although it uses little of it. The console's GPU reads only the vertices used. Vita3K on macOS never maps
memory (MoltenVK; its log says `memory mapping method: Disabled`, whatever `memory-mapping:` says) and copies each
draw's range from vertex 0 to its largest index into one 64 MiB ring. When the ring is full it starts again at 0
without waiting for the GPU, so later draws replace vertices of earlier ones. Which draws are hit depends on where the
ring stood, so the picture changes from frame to frame and with timing. Upstream describes and fixes this in
ab107e3a (2026-11-28, "Never overwrite ring buffer data the GPU has not read yet"). The installed Vita3K is from
2026-10-25; the ring's size and wrap were read in upstream's source of that date.

**Evidence.** A temporary log (`diag453.patch` there) printed every cached draw at 3571, 3581 and 5000: its range, w,
and its triangles by how many vertices are behind the near plane.

| Frame 3581, the map's draws (kind 41) | draws | indices | vertex ranges | picture |
| --- | --- | --- | --- | --- |
| default | 118 | 75,888 | 72.0 MB | wrong |
| joins on, span cut from 64,512 to 4,096 vertices | 339 | 75,888 | 9.3 MB | right |
| `natvbjoin=0` | 1,475 | 75,888 | 1.6 MB | right |

- At 5000 the default's ranges are 65.9 MB, against 1.3 MB with `natvbjoin=0`.
- The three runs draw the same triangles: the same indices, and the same counts in front of, across and behind the
  near plane. No position is out of range. So w near 0 or behind the eye is not the cause: those triangles are in the right
  pictures too.
- The last two rows' pictures are byte for byte the same at 3571, 3581, 3600 and 5000 (two runs with the span cut).
- 3571 was right in every run although its ranges are as large as 3581's. That is not explained.
- 0.4.5's renderer A passes did not change the fault: 3600 and 5000 are byte for byte batch 107's.
- `natmapc5=0` and `2` looked right before #452 because they dropped map batches.

**Confirmed on the console, 2027-01-01.** The installed 0.8.328 build with the default joined draws
(`natvbjoin=1`, `natmapc5=1`) showed the full sunset scene at frames 3600 and 5000. The characters, tree,
sky and shoreline are visible without the large dark triangles. This supports the Vita3K-specific explanation above.
The earlier 0.8.305 run reached area 2 and showed a different scene.

To reproduce, use `tests/host/pads/di3_scene_vita.txt` with `mc=ux0:data/kh1/mc-autopilot`, `saveslot=1`,
`goto=1,3,10`, `wide=1`, `skipscenes=1`, `cdasync=0`, `snd=0`, `shot=3600,1400,2` and `frames=5150`.
Check that the save starts in world 1 room 1 entrance 5. Both the console and the archived Vita3K run
(`runtime/autopilot/runs/issue-453-1/r1-join0`) entered world 1 room 3 **area 0** at frame 2836 and
started the event at 2850. The console logs and captures are local in `runtime/hw-20270101/matched/di-1/`.
The filenames ending in `-3.ppm` hold the 678 × 384 main target. Repeating with `natmapc5=2` in
`di-2/` gave byte-identical main and display targets at both frames.

**In Vita3K.** `natvbjoin=0` gives right pictures of this scene; it also changes the draw counters. The console keeps
`natvbjoin=1`. A Vita3K with ab107e3a should need no key (not tried). `natvbreb=0 gumhome=-8`, `natp0near=7`, `natjc=0`,
`atorder=0`, `natjcown=0`, `natbjoin=0`, `atfree=0` and `natfar=0` do not fix it. The Gummi flight's stray triangles
(#293) and `natvbrel=0`'s may have the same cause; neither was run again.

**#425** (this shot drawn differently from run to run) fits the same cause in Vita3K. Its host finding, the near map lost
with `recq=1`, does not: the host has no such ring.
