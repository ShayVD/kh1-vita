# Past 30 fps: emulating less, using the Vita natively (plan, 2026-10-31)

Current follow-up (2026-11-10): [0.0.76](texture-cache-0.0.76.md) adds indexed
texture layouts and 256 slots. Its [hardware log](log-review-0.0.76.md) confirms
retention above the old limit but a sustained approximately 10 FPS workload.
[0.0.77](vu0r-matrix-0.0.77.md) begins native b3870 arithmetic with nine bounded
matrix kernels; the [heavy-view follow-up](destiny-islands-heavy-view-0.0.77.md)
shows 10.087 FPS and zero executions of those sites, so the next step is
coverage of the builder paths actually used in that scene. The historical stage estimates
below are not a promise of current performance.

[0.0.78](b3870-mac-projection-0.0.78.md) adds 28 path counters and four
MAC-producing projection kernels after packed-vertex paths were observed in
the local replay. The [hardware follow-up](destiny-islands-heavy-view-0.0.78.md)
confirms native execution without scalar fallback, with approximately
10.29 FPS remaining. Recording, batching and submission are the next targets.

[0.0.79](primitive-preparation-0.0.79.md) begins that recording work by reusing
primitive-conversion contexts and batch keys within queued operations, with
a direct path for completed point/line/triangle lists. Submission order is
preserved. Its [user-supplied hardware log](destiny-islands-heavy-view-0.0.79.md)
confirms substantial path coverage and lower total recording time in a
separate-session comparison, but no controlled or noticeable FPS gain.
Submission remains approximately 36 ms per picture, so the next graphics focus
is reducing backend draws, pass transitions and target upload/readback work.
The game thread is already close to the graphics thread and becomes the next
limit after that; its DMA-walk and broad remaining-game costs need narrower
attribution before implementation.

The merge with the later mainline work is consolidated in the
[0.0.94 integrated action plan](performance-action-plan-0.0.94.md). That plan
separates route-specific features from the changes expected to execute in the
heavy Destiny Islands view, and requires same-build grouped A/B plus one
resolution diagnostic before choosing the next structural implementation.

A plan only: nothing here is implemented yet. **Work on it starts once the three current steps are merged**
(the 30 fps plan's three: P13 on the GPU, the GS worker's frame op and native parse moved to the GPU thread, and
the GS memory model's upload work cut). Every figure below is an estimate from the Vita logs and host counts
named in each stage, not a measurement, until a Vita log says otherwise.

Port code only, as for the native renderer: kh1.elf and src/ stay byte-identical and matching. Everything here
lives in host/port, host/null and host/vita, behind a config.txt switch with today's path as the fallback, so a
wrong guess costs speed, not a picture.

Read with: native-renderer.md (the native path so far), renderer-spec.md sections 2 (the VU1 programs), 4 (the
per-frame packet flow) and 5 (mapping to a modern API), vita-build.md (the timings), sound-spec.md section 6.

## Where it starts

The 30 fps plan's table (Shay's Vita, `renderer=native`, the floor-fix build, Dive frames 5000-8000, per 2.4 s of
wall time; 30 fps is 72 pictures in that window):

| Thread | Busy now | After the three steps (their estimates) |
|---|---|---|
| GS worker (core 1) | 2,259 ms: the limit | ~1.0-1.3 s |
| Game thread (core 0) | ~1,960 ms + 437 waiting | ~1.4 s |
| GPU thread (core 2) | 792 frame jobs + 726 recording | **~2.0-2.2 s**: it takes the frame op and the native parse (~0.5-0.7 s) |
| Sound | sndprio=-4 since 2026-10-31 | unmeasured cost |

So after the three steps the Dive should sit near 25-30 pictures/s, with **the GPU thread as the likely next
limit** (it gains the worker's frame op and parse while still converting and recording every GS-path vertex) and
no core with real headroom. The plan below is ordered to take work off whichever thread limits next, and to end
with the GS model and worker mostly gone, which is what gives headroom past 30.

What still runs as emulation after the three steps:

- **VU1**: every program but P0, P4, P10, P11, P13 and P18 (native on the GPU) and P12 (hand-written NEON on the
  CPU). Left as translated programs: P1, P2, P3, P5, P6, P7, P8 (renderer A), P12, P14-P17, P19, P20 (renderer B),
  and gb.x / wm.x's five Gummi programs (renderer-spec 2.5).
- **DMA / VIF**: dmawalk.c walks every chain the game sends: tags, VIF codes, UNPACKs into VU memory, DIRECT and
  the GIF path into the GS worker's ring. ~1.3 s of the game thread's 2.4 s before P13 (VU1 714 ms of it, so ~0.6
  s of walk, unpack and ring copies alone).
- **GS**: the register file (gsregs.c), the 4 MB memory model (gsmem.c) with its uploads, CLUT and target
  bookkeeping, the GS-path primitive assembly (pipes.c), batch.c's per-vertex conversion.
- **IOP / SPU2**: the disc's LIBSSL.IRX on a MIPS interpreter (five hot functions already C), the SPU2 mixed in
  C.
- **Game math**: the game's own C as compiled for the A9; libvu0.c's sceVu0 calls in plain C.

## The stages

Each stage is about one thread's worth of work, lands behind its own switch, and is measured the same way at
the end: a Vita log of the Dive (`renderer=native`, dive_en.txt's route, frames 5000-8000) with the per-thread
table above, plus the stage's own host checks. Expected gains are per 2.4 s window.

Stages 0 to 5 (their results, the Vita runs and the host checks) are in
[native-plan-stages-0-5.md](native-plan-stages-0-5.md).

### Stage 6: renderer A's object chains as native calls, and the walk's fast path for the rest

- The same for renderer A: per-object chains start with the program's REF (renderer-spec 2.1) and REF the map's
  batches, which stage 1 already caches by address. The hook passes the batches' addresses and the object's
  matrix block (VU qw 0-39: model, params, viewProj, scroll / light / env).
- What still goes through the walk (2D, HUD, text, full-screen passes, P8, the overlays' own programs) gets a
  fast path: DIRECT / PATH3 GIF data handed to the GS side as a pointer and length, not copied qword by qword into
  the ring.
- **Gain**: game thread −0.3 to −0.5 s (the remaining walk is mostly 2D); GS worker −0.1 s.
- **Tested by**: as stage 5, plus the menus and the title (dktitle.x) run with the hooks on, since their chains
  are the ones that must still fall through.

### Stage 6, first: the map's grid natively (design, 2026-11-07; counters in 0.0.29)

**Why now.** The 0.0.27 / 0.0.28 Vita logs:
- P2 / P3 are native (0.0.27, `natp23`), and P13 is GPU-skinned (0.0.28, `natvb13=2`, the Vita default from 0.0.29).
- Even so, the Dive's last room with the Destiny Islands characters (`xa_di_1030_E` on map `dh00_03`) runs 9-17
  pictures/s with all three threads full: the GPU thread ~2.0 s, the GS worker 1.7-1.95 s, the game thread ~1.7 s a
  2 s window.
- In a 9-picture window, 29.5 K of the 38.5 K native runs are the map's batches (P0 21.4 K, P3 7.4 K, P2 0.8 K).
- Each batch, cached or not, still crosses the whole PS2 path:
  - the VIF decode of its unpacks, the VU dispatch and its parse or cache check: P0 + P2 + P3 ~530 ms of the game
    thread;
  - a payload the GS worker passes on: `w_native_dir` ~350 ms;
  - its assembly and recording on the GPU thread: `r_nat_dir` + `r_nat_dend` ~740 ms;
  - one of ~960 GPU draws a picture, at ~20 us each in vitaGL.

**What a room's grid is**, from `dh00_03.bin` (tools/vu/amesh_survey.py on the user's disc, counts only):

| | mesh A (opaque, P0 / P2) | mesh B (translucent, P3) |
|---|---|---|
| cells | 260 | 535 |
| batches | 1,547 (~6 a cell) | 634 |
| vertices | 52,276 | 6,763 |
| texture packets (DIRECT: TEX0_2 + CLAMP_2) | 740 | 606 |
| distinct TBP0 | 7 | 6 |
| TEX0 otherwise | PSMT4 / PSMT8 / PSMT8H, CBP 0x3E00, CLD 1, MODULATE | the same |

So the whole map is drawn from about 13 texture pages, but a picture switches texture ~1,300 times, since every cell
re-sends its own. The cell data is static (map section 1, relocated at load by `func_00106ed0`). Per frame,
`func_00107548` / `func_00107c48` (grideff.c) only pick the visible cells and copy their REF tags into the six chains
`func_00107d30` queues (renderer-spec 4.14). `func_00106db0` sends each of them on VIF1 with `PlatDmaSend`, so the port
sees exactly those six addresses at `kh1_dma_walk`, without touching src/.

**The design, in phases** (each behind a config switch, the chain walk kept as the fallback and the reference):

1. **Cell entries (game thread).**
   - **Interception:** at a grid chain's send, the three set-up tags go through the VIF as now (VU 0-47, `MSCAL 0`,
     the qw48 template). Each cell REF is then looked up by its address and length instead of being walked.
   - **The entry:** made from the cell's first walk. It holds the cell's batches as natvbmap entries (GPU memory, P0's
     triangle rule) and its texture packets, in order.
   - **Kept in step with the data:** a sampled hash of the cell's words, as natvb's, checked per frame. A changed
     cell, a cell with a vertex outside the VU's z planes (P2 / P3), or a sphere-map batch is walked as now.
   - **Gain:** the VIF decode, the VU dispatch and the per-batch cache checks go: most of the game thread's ~530 ms
     in that room.
2. **One op a cell, and a draw per texture run (GS worker, GPU thread).**
   - **The worker** applies the cell's texture packets to the GS model (texture lookups as now) and hands the GPU
     thread one op for the cell: its stubs grouped by texture run.
   - **The GPU thread** records one draw per run from GPU memory, joined across cells when the state carries on.
   - **Gain:** the per-batch payloads, `w_native_dir` and `r_nat_dir` / `r_nat_dend` go, and draws fall to about one
     per texture run.
3. **Fog and UV scroll in the vertex shader (P2 / P3 cached).**
   - **Fog:** `F = clamp(A + B / w)` from the clip w with A / B as uniforms, so P2 / P3 cells can be cached as P0's
     are.
   - **UV scroll:** the P3 flag rides in a spare vertex byte, and the scroll table (qw16-31) is a uniform.
   - **Near the camera:** cells whose box crosses the near plane keep the CPU path (0.0.27's hand-back rule).
4. **Opaque cells sorted by texture (measured, optional).**
   - Mesh A has no blending (ALPHA_2 0x44 with ABE off) and depth-tests GEQUAL with Z writes, so its order only
     matters for coplanar overlaps.
   - A stable sort by texture state within the P0 / P2 chains would take the map's ~700 opaque draws a picture to a
     few dozen.
   - It is checked against the host's GXM hashes and kept behind its own switch. Mesh B stays in the game's order
     (translucent, no Z writes).

**0.0.29's counters (no behaviour change)** measure what each phase would take over on the Vita:
- **Where:** dmawalk.c `grid_of` knows the six chains by address. `kh1_dma_grid_chain`, set by both mains through
  dmawalk.h `KH1_DMA_GRID_CHAINS()`, leaves the tests' builds untouched.
- **What:** per kind (P0, P2, P3), the sends, the cells (REFs after the three set-up tags), their KiB, the batches
  (MSCNT, the chain's own set-up one included) and texture packets (DIRECT) in them, and the walk's time (VU1
  included: the game thread's).
- **The log line:** `grid chains (native-plan stage 6):` in the Vita's watchdog window.

### Stage 6, phase 1: the map's cells replayed (0.0.30, config.txt `natgrid=1`, host `KH1_HOST_NATGRID`)

**The 0.0.29 counters on the Vita** (the user's run, `grid chains` line, ms a 2 s window of the game thread, VU1
included):

| stretch | P0 cells (unfogged mesh A) | P3 cells (mesh B) |
|---|---|---|
| the Dive's rooms | 135-230 ms, ~1,000 cells, 7-9 K batches, 1.6-2 K texture packets | 0 (no B layer) |
| `dh00_03` at 9 pictures/s (16-17 frames a window) | **499-525 ms**, 2.8-3 K cells, 21-23 K batches, 9.4-10 K texture packets | **~233 ms**, 5.2-5.5 K cells, ~7 K batches |

P2 (fogged mesh A) sent nothing on this route. So the map is ~750 ms of the game thread's ~1,700 there: ~23 us a
batch, every batch a natvbmap hit or a P2 / P3 parse.

**Phase 1 (`host/port/natgrid.c`, include/platform/natgrid.h)** takes the P0 chain's cells:
- **Recording.** dmawalk.c records a cell while it walks it. It keeps every DIRECT's qwords (copied, in order) and,
  for every MSCNT, what nd_0's natvbmap hit read (vu1_draw.h: the four unpacks' words, vertices, formats, the tag's w).
- **Keeping.** A cell is kept when the walk ended between codes and every batch was a hit. Its key is its address and
  length, with a hash of one qword in eight and the last.
- **Replaying.** The next time its REF comes with the same hash, and P0 is the program at its main or idle PC with
  natvbmap and natchain on (vu1.c `kh1_vu1_grid_ready`), every batch's entry is looked up first. The cell is replayed
  whole or walked.
  - **What is handed on:** the same DIRECT qwords (`direct_qwords`, so the PATH2 stream and the GS worker's ops are
    the walk's) and, for each batch, the PATH1 mark and nd_0's hit payload (the entry's stub, the chain's matrix and
    F).
  - **The state left:** start_run's TOPS swap and settle, qw48.y, the idle PC (vu1.c `kh1_vu1_grid_draw`), and the
    STCYCL the cell's words leave (VIF and VU).
  - **What is not read:** the VIF words, the VU's dispatch and the per-batch hash checks.
- **What still walks a cell:**
  - a code a replay does not make (MSCAL, BASE / OFFSET, MPG, STMASK / STROW, masked UNPACK);
  - a batch that was not a hit;
  - changed words;
  - an entry gone from natvbmap;
  - P0 not ready;
  - the full cache (8,192 slots; 32 K items; 16 K DIRECT qwords) resets.
- **The watchdog line:** `natgrid=` counts replayed cells and batches, walked cells, kept / not kept, and why kept
  cells were walked.

**Checked (host, scratch test, never committed: the user's translated P0 and `dh00_03.bin`'s 260 mesh A cells).**
- **The setup:** the cells fed through a copy of dmawalk.c's VIF1 handling (vif_block / vif_word / direct_qwords) with
  natchain 1 and natvbmap on, 30 frames, each frame's chain set-up (VU 0-47, MSCAL 0, BASE 168, OFFSET 400, the
  map's template). In the last frame, each replayable cell is replayed, then the state is put back (VU memory and
  registers, TOPS / DBF / TPC, STCYCL, natvb's sequence) and the same cell is walked.
- **Results:**
  - over 38 cells (all their batches and texture packets), the two streams (DIRECT qwords, PATH1 marks, payloads)
    are byte-identical, and so are the states after;
  - a kept cell whose sampled qword changed was walked.
- **Two notes from the host:**
  - The host's natvbmap learns slowly there: its candidate table (1,024) thrashes on 1,547 batches a frame with the
    host's pointer hashes, so only ~40 cells end with every batch a hit. The Vita's logs show ~96 % of the map's
    batches as hits.
  - vu1p13w_test and the P2 / P3 scratch test are unchanged.

**Expected on the Vita.** The P0 grid's ~23 us a batch falls to the replay's lookup, payload and hand-off (a few us):
`dh00_03`'s 500 ms to perhaps 150-200 ms if most cells are kept (the `natgrid=` line says how many are not, and
why). The GS worker and the GPU thread get the same ops as before (phase 2's work).

### Stage 6: phase 1 on the Vita, natvb's candidates, and phase 2's first part (0.0.31)

**The 0.0.30 Vita log.**
- **No glitches, and no frame-rate change.**
- **Where phase 1 worked:** in the Dive's rooms nearly every P0 cell was replayed. The P0 grid's game-thread time fell
  135-230 -> 13-140 ms a window (tutorial `dh01`: ~95 ms, then 13 ms where 60 cells draw; the Darkside fight 50-90
  ms). But those stretches were already at ~30 pictures/s, or held by the GPU thread.
- **Where it did not:** in `dh00_03` only ~20 % of the batches were replayed (e.g. 5.7 K of 24.8 K). natvbmap missed
  the same ~2.3-2.9 K batches every window, and a cell is kept only when every batch is a hit, so the big cells were
  always walked: the P0 grid stayed at 450-575 ms.
- **Why natvbmap missed:** its second-sighting table had one slot a key (1,024 of them), and two runs whose keys
  share a slot overwrote each other every frame, so neither was ever learned. The scratch test showed the same on the
  host (~345 of dh00_03's 1,547 batches learned in 30 frames).
- **And the threads:** even a free game thread would not have moved those windows, with the GPU thread at ~2.0 s and
  the GS worker at 1.7-1.9 s.

**0.0.31:**
- **natdraw.c's candidates.** The table is now 2,048 sets of 4 ways (`vb_seen`: a match is consumed, a new candidate
  takes a free way, then the ways in turn). It serves natvb (renderer B), the P13 entries and natvbmap. Scratch test
  (dh00_03's 260 cells, 30 frames): 1,532 of the 1,547 batches learned (was ~345), 246-251 cells kept and replayed
  (was ~40).
- **Phase 2's first part, `natgrid=2` (the default; 1 is 0.0.30's).**
  - **One payload a run.** A replayed cell's run of batches between two texture packets is handed on as one P0
    payload: nrec = the run's stubs, each with its own sequence number (`kh1_natvb0_payload` for each), the header and
    F row as one batch's, the chain's matrix once (vu1.c `kh1_vu1_grid_draw_run`).
  - **One PATH1 mark a run,** counting the run: gsregs.c `kh1_gs_path1_n` does what n `kh1_gs_path1` calls do
    (`kh1_gsmem_draw_n`).
  - **What the GS worker's model gets:** the same. `gs_native_n` adds kicks and draws, and the PRIM write repeats
    one value.
  - **What the GPU thread's ops get:** the same. Consecutive P0 payloads with one header and matrix already joined one
    op there (pipes.c r_nat_dir), and one payload of n records is that op.
  - **The cost saved:** with ~1.8 batches a run in dh00_03 (16.2 K payloads for 29.7 K replayed batches in the scratch
    run), the per-payload work goes on ~45 % fewer payloads: the game thread's hand-off, the worker's `nat_one`, the
    GPU thread's payload walk.
- **Checked (scratch test).**
  - **The comparison:** each replayed cell against walking it from the same state, in a canonical form (DIRECT qwords
    as they are; between two of them the PATH1 marks summed and every P0 stub batch, i.e. F row, stub and matrix, one
    by one).
  - **Results:** natgrid 1 and 2 both 0 differences over ~250 cells, the same VU / VIF state after, and a changed
    cell walked.
  - **Other tests:** natdraw_test and vu1p13w_test pass.

**Phase 2's other parts,** next and measured on the Vita first:
- **One worker op a cell.** The cell's DIRECTs and payloads in one queue op, so the GS worker's texture lookups and
  CLUT loads for the cell's TEX0 values can be skipped when they repeat what the cell set last time.
- **Draws per texture run.** Drawn from GPU memory, which is where the GPU thread's ~20 us a draw goes.

### Stage 6, phase 4: the opaque cells grouped by texture state (0.0.44, config.txt `natgridsort=1`, host `KH1_HOST_NATGRIDSORT`)

**Why.** The 0.0.43 Vita log, Destiny Islands (`dh00_03`), a 2 s window at 9.4 pictures/s (19 pictures):
- the GPU thread was busy 1,997 ms (the recording 1,966);
- the GS worker was busy 1,752 ms;
- the game thread was busy 1,654 ms;
- the GPU itself waited 0 ms: the limit is the CPU's recording and submission, not the GPU.

Per picture the map sends ~1,350 opaque batches, ~390 translucent ones and ~950 texture packets, so vitaGL gets ~900
draws a picture at ~21 us of CPU each. No VU1 program is translated there: P0, P1, P2, P3, P4, P10, P11 and P18 are
all native.

`tools/vu/amesh_survey.py --regs` on the user's `dh00_03.bin` (counts only):
- mesh A's 740 texture packets are only `TEX0_2` + `CLAMP_2`: no image, no other register;
- they hold 45 distinct TEX0_2 values (24 CLAMP_2);
- the map's images come from elsewhere (the far meshes' packets and the room's upload).

So the order of the opaque batches decides only which TEX0 / CLAMP each is drawn in, and how many draws that takes.

**What it does** (host/port/natgrid.c `kh1_natgrid_flush`; natgrid.h):
- **Holding.** With natgrid=2 and natgridsort=1, a replayed cell of the opaque chain (P0's) is not handed on but held.
  Each batch is held with the texture packet whose state it is drawn in: the last DIRECT before it, or the chain's
  state before any.
- **When it is handed on.** dmawalk.c calls the flush:
  - at the chain's end;
  - before it walks anything else of the chain: a cell not replayed (before its recording starts, which would take
    the flush's DIRECTs), or a TTE tag's words;
  - also on a cache reset.
- **How it is handed on.** One group per distinct DIRECT (the same words), in the order of each group's first batch,
  with the last batch's group last. For each group:
  - its DIRECT once (none for the state-before group);
  - its batches as one run (`kh1_vu1_grid_draw_run`: one payload, one PATH1 mark), ordered by their natvbmap entries'
    addresses, so the GPU thread's joins (vb_join with natvbrel: no entry before the draw's first) can take them as
    one draw.
- **What the chain leaves is as before:**
  - the last DIRECT is handed on again if the last group's was another, so the GS state is the same;
  - qw48.y is the last batch's tw;
  - the TOPS parity is the same, from the same number of batches.

**Why the picture should not change.** Mesh A is opaque (ALPHA_2 with ABE off), depth-tested GEQUAL with Z writes, and
each batch keeps its own TEX0 / CLAMP. Only two surfaces at the same depth (a decal laid on a floor or wall within the
same opaque layer) can show the new order: GEQUAL lets the later one win a tie. The game itself reorders these cells
front to back when `D_002BC0A8.flags_3.b2` (renderer-spec 4.14), which suggests the maps do not rely on the cells'
order, but the batch order inside a cell can change here too. `natgridsort=0` puts the game's order back.

**Checked** (host): tests/host/natgrid_test.c, 600 random chains (2-39 cells, 1-6 states, cells starting with batches
in the state before them), recorded through natgrid's recording calls and replayed with natgridsort 0 and 1 (also with
a flush half-way):
- every batch is handed on once, in the reference's GS state;
- the state the chain leaves and qw48.y are the reference's;
- PATH1's marks match the runs;
- each group's batches are in address order;
- a state's DIRECT is handed on once a flush: 21,643 of 23,629 DIRECTs left out;
- two deliberate breaks (no final DIRECT; two different DIRECTs grouped) both fail it.

**Not checked:**
- the host's GPU picture hashes on the Dive route (`KH1_HOST_GXM_HASH=1`, natgridsort 0 against 1), which would show a
  coplanar tie: not run (hours on the host);
- the Vita.

**What to look at in the 0.0.44 log.** The `natgridsort=` line: flushes, batches handed on and texture states. In
Destiny Islands expect ~1,350 batches a picture in a few dozen states, against ~950 texture packets before. Then
compare with 0.0.43:
- the `gpu ops: ... draw N ms (M)` count and the 3D pass's draws;
- `recording: N ms on the gpu thread`, its `joins`, `batcher and new commands`;
- the `natvbjoin=` line's joins;
- the pictures a window.

### Stage 6, phase 3: P2 / P3 cached, fog and scroll in the vertex shader (0.0.45, config.txt `natvb3=1`, host `KH1_HOST_NATVB3`)

**The 0.0.44 log** (the user's run, title to the Dive's door and the Destiny Islands room `dh00_03`).
- **Phase 4 worked, with no glitches.** In the Dive's rooms the opaque chain went from 2,400 texture packets a window to
  420 texture states (60 flushes, ~7 states a picture), and those rooms hold 30 pictures/s.
- **Destiny Islands still runs 11-16 pictures/s** (~32 pictures a 2 s window), with all three threads full:

| thread | busy | where |
|---|---|---|
| game (core 0) | ~1.75 s | DMA walks ~1.13 s (renderer B's mesh 310 ms, P3's grid 283 ms of which P3's parse 250, P0's grid 193), the game's code ~0.82 s |
| GS worker (core 1) | ~1.92 s | texture lookups ~0.70 s (the cache's get 671 ms, ~140 us a lookup), `w_block` 582 ms (~2.1 M image qwords, nearly all the same bytes), `w_native_dir` 551 ms (~24 K payloads, ~10 K of them P3's), `w_gpu_frame` 307 ms |
| GPU thread (core 2) | ~1.6 s | `r_frame` 1,120 ms (the submit: draws 238, transfers 366 of which 37 texture uploads 184 ms), `r_nat_dir` 329, `nt_mark` 227 |

- **Thirty pictures a second needs every thread under ~1 s a window:** about 45 % off each. No single change does that.
  This phase takes P3's part of all three; the GS worker's texture lookups and image stream are next.
- **The hitch after the console's sleep** (at the Dive's door) was the log: after the resume each write to ux0: took
  0.13-0.75 s (`log: 3 writes, 406 / 891 / 1,167 / 2,238 ms`), and the game thread's own line every 60 frames waited
  behind the watchdog's on the same file (slowest frames 385-528 ms). 0.0.45 writes the log from a thread of its own
  (host/vita/log_async.c, `logasync=1`).
- natvb's arena was full in that room (8,192 of 8,192 entries, 16.3 of 16 MiB): 0.0.45 allows 12,288 entries
  (`natvbmb=` still sets the GPU memory).

**What 0.0.45 does** (natdraw.h "P2 / P3 entries", vu1_draw.h nd_23, natdraw.c `kh1_natvb3_*`):
- **Why P2 / P3 were parsed every frame.** Their vertices change with the camera: F = A + B / w per vertex (A vf12.w
  for P2, vf30.w for P3; B vf31.w), and P3 adds a row of its scroll table (qw 16-31, the game's per-frame UV offsets)
  to ST by a flag in ST's fourth half-word. natvbmap's P0 entries keep F and ST fixed, so P2 / P3 had none.
- **The map form.** An entry keeps P0's vertex (KH1GpuVert: position, colour scaled by vf27, ST before the scroll, q 1)
  with the scroll index in `pad[1]` and no F, its two triangle lists (P0's rule) and its positions' bounds. A hit's
  payload is program `KH1_NAT_MAP_PROG` (3) with 6 matrices: u_m[0-3] the batch's matrix (P0's), u_m[4] (A, B, 0, 0),
  u_m[5] 0, u_m[5 + k] the scroll table's row k. The map vertex shaders (vertex.h `KH1_VERT_MAP`, 7 variants, compiled
  on their own: natvb3 is off without them) make F = floor(clamp(A + B / w, 0, 255)) from the clip w and add
  u_m[5 + si].xy to ST. The GPU thread folds only the first matrix (`kh1_nat_fold_map`); the stubs go through P0's
  path as cmdbuf.c's vertex kind 4 (skin 4), so an op's batches join one draw a list, and consecutive P2 / P3 payloads
  with the same rows join one op.
- **What still takes the CPU's path:** a batch whose bounds are not wholly inside the program's z planes with w > 0
  this frame (`nd3_box_in`, the corners with a 1 / 4096 margin: nd_23_build's clipper or the program's hand-back then
  does what it did), a batch with a scroll flag past 16 (never kept; 0x11 is the program's own hand-back), and the
  first two sightings.

**Checked (host).**
- `tests/host/vu1p23vb_test.c`: 3,000 random P2 / P3 batches (3-40 vertices, every flag-word kind, V2-16 / V4-16 ST,
  USN or not, scroll flags 0-16 and a few past, positions some of whose batches cross a z plane), the CPU's path
  against natvb3's three passes (the fog and scroll changed before the third). Every batch whose bounds are inside hits
  and every other does not; a hit's triangles, read from the entry with the shader's arithmetic, have the reference's
  positions, colours and ST bit for bit and its F (0 one level off); registers, qw48 and tpc as the reference left
  them; check mode finds nothing, and finds each of 420 flipped entry vertices.
- `shadergen_test`: the map variants run in the interpreter (1,800 cases) give the same F and scrolled ST and read no
  fog input; the generator with the scroll row one off (a planted break) fails it.
- The rest of the suite passes but the five tests that already failed before (vu1feed, gsimage, flare, storeread, pad).

**What to look at in the 0.0.45 log** (Destiny Islands against 0.0.44): the `natvb3=` line (batches from entries,
entries made, batches outside the z planes); `vu1 programs: P3` and `grid chains ... P3` on the game thread;
`w_native_dir` on the GS worker; `r_nat_dir`, `nt_mark` and the 3D pass's draws on the GPU thread; the pictures a
window. If anything on the map's translucent layer (water, foliage, fog) looks wrong, `natvb3=0` puts the CPU's path
back.

### The 0.0.45 log, and 0.0.46: fixes, the Destiny Islands start, the next targets measured

**The 0.0.45 log.**
- **natvb3 works:** in the Dive's rooms and `dh00_03` P2 / P3 batches come from entries (6,222 in a Destiny Islands
  window), P3's game-thread time per batch fell ~25 -> ~18 us, and no glitches were seen.
- **Bug 1, `logasync=1: no writer thread`:** the thread's priority was `0x10000100 + 0xB0`, but that base is the default
  priority (0xA0) and the offset relative, so 0x150 was out of range. The hitch after the console's sleep came back
  (two windows at 4-7 pictures/s, the log 1.2-3.1 s a window). 0.0.46 uses `+ 0x10` (0xB0) and logs a failure's code.
- **Bug 2 (a limit, not wrong output):** 3,301 of ~9,500 found P2 / P3 entries a window were drawn by the CPU because
  their box failed the z planes' test even where no vertex did. 0.0.46 tests the batch's own positions then
  (`nd3_verts_in`, nd_23_build's arithmetic exactly) before giving it back; the `natvb3=` line counts those hits.
- **Destiny Islands still 10-21 pictures/s,** but the windows are not comparable run to run: the user stood elsewhere
  (P0's grid 1,209 batches a picture against 418 in the 0.0.44 run). Hence the start below.
- **The next targets, what the log shows:**
  - GS worker: texture lookups 382 ms a window (the cache's get 344, ~45 us a lookup that misses the hint, against
    ~140 us in 0.0.44); the image stream `w_block` ~570 ms (2.3 M image qwords, nearly all the same bytes:
    "other same bytes" ~20 MB in 249 ms, from kept blocks ~19 MB in 98 ms).
  - GPU thread: ~14,200 draws a window at ~24 us each in vitaGL (`draw 300 ms`, the parts' `draws 337`). ~360 a picture
    are P3's: the layer's texture alternates between cells and it is translucent, so it cannot be grouped as phase 4
    did. vitaGL patches the vertex program and rebuilds the attribute descriptors on every draw (built without
    `HAVE_VERTEX_LAYOUT_CACHE`), copies the whole uniform buffer (u_m[128], ~2 KiB) on each draw with a changed
    uniform (~8,000 a window), and its `glDrawElementsBaseVertex` does not apply the base, so a stream cannot be
    moved without a fork change.

**0.0.46.**
- The two fixes above.
- **The menu's Debug tab, "Destiny Islands: debug choice scenario"** (`distart=1`, from the next boot; the tab's
  Restart game applies it): the boot plays `tests/host/pads/di_start.txt` (embedded as host/vita/di_start.h,
  tools/vita/embed_pad.py; the selftest checks they agree): `dive_en.txt`'s route with waittitle / waitplayer, the
  SHIELD given up instead of the staff (its pedestal at (-500, -300), the staff's mirrored), up to the islanders' room
  (~29,000 frames, real time), then pad.c's new `end` line gives the Vita's controls back. The same route each run, so
  the room's windows compare. Not checked on a disc: the host has no PT-BR build, and the PT-BR disc is the English
  one with its text changed, so the route's places are dive_en.txt's.
- **attrfast=1:** when only a cached draw's vertex offset changes (same variant and buffer), only the attribute
  pointers are set, not the 11 enables / disables (~12,800 sets a window); the `vertex attributes` line counts them.
- **The texture cache's get timed by path** (texcache.c `kh1_texcache_us`): the log's `texture cache's get by path:`
  line says which path (hinted stamp hit, stamp scan, version, signature, raw words, decode) the ~45 us go to.

### 0.0.47: the Destiny Islands start as a jump

**The 0.0.46 run on the Vita** (`distart=1`, the whole route): the log ends at frame 3,603, in the Dive's first room's
intro, for every thread at once (the watchdog's last report at 71 s, frame 3,583; the game thread's `frame 3600` line
after it): a freeze the user could not leave. The log does not say where: a whole-process freeze, or the new log
thread no longer writing. The route itself is right: the host (now built with the PT-BR data, `census.py --exe
--cflags=-DKH1_LANG_PTBR`) plays tests/host/pads/di_start.txt on the user's PT-BR disc through all three stations,
Sora on the shield's pedestal at (-500, -300), the floor breaking at frame 11,291 and the door at 28,121.

**What 0.0.47 does.**
- **The jump** (host/null/room.c, platform/room.h): the port reads roomload.c's world, room and entrance
  (`D_002BC128`, `D_002BC130`, `D_002BCDA8`) once a frame from the pad's read and logs each change (`kh1-host: room
  change K at frame F: world W room R area A entrance E`; src/ is the decomp submodule's, so it is not hooked there).
  The Dive's door into `dh00_03` is `func_00112bb8(7)` in world 0. A host run with `KH1_HOST_SAVEDUMP=runtime/di_start.sav`
  writes the save image `D_003F8380` (0x16c00 bytes: progress, flags, the script's variables, the party; sword kept,
  shield given up) at that change. The Vita's start (`distart=1`) then plays tests/host/pads/di_jump.txt (the title and
  New Game only, ending at frame 3,100) and room.c, once the player has stood 90 frames in world 0, puts the image back
  and calls `func_00112bb8(7)`: the room loads as through the door. On the host (`KH1_HOST_WARP=runtime/di_start.sav`)
  that is frame 3,311, with the three islanders at their places (VM 2 (-1412, -2900), VM 3 (-1489, -2333), VM 4
  (-2080, -2800)) and Sora at (-1700, -2630). The image comes from the user's own disc, so it lives in runtime/ (out of
  git, as the ISO) and tools/vita/build.py packs it as `app0:data/di_start.sav` when present (`ux0:data/kh1/di_start.sav`
  is read too); without it the start plays the whole route as 0.0.46 did.
- **The log thread** at a priority above the sound's on core 3 (`0x10000100 - 8`), and the watchdog writes the queued
  lines itself when the writer made no progress in a window, so a freeze leaves its trace.
- **attrfast off by default** (`attrfast=1` turns it on): the one 0.0.46 change to vitaGL's state not yet run on the
  Vita, until a run without it shows whether the freeze was its.

### 0.0.49 / 0.0.50: the jump once the player walks by the stick; the decodes measured

**The 0.0.47 and 0.0.48 logs.**
- 0.0.47 (played by hand through the door at frame 32,018) had no freeze; Destiny Islands 11-14 pictures/s.
- 0.0.48's jump worked (frame 3,323, `dh00_03` loaded, the islanders in place) but the room kept the event mode: the
  black bars, Sora and the islanders held, no control, though the game ran. The jump came 90 frames after the player
  first appeared, still inside the Dive's opening event, and that event state went into the new room. The host run
  showed it too (a goto after the jump did not move Sora).
- natvb3's vertex test (0.0.46) at work: 2,332 hits a window by the vertices, none of the found entries back on the CPU.
- **The texture lookups' cost is the decodes:** `texture cache's get by path` gave 280 of the cache's 342 ms to 15
  decodes a window (~19 ms each); the stamp, version and signature paths together ~40 ms. The next target.

**0.0.49 / 0.0.50.**
- The jump only once the script has pushed the stick 45 frames in a row and the player has walked 60 units since the
  push began (his control, no event running; 0.0.49 tested his position alone, which the opening event's own moves
  fooled: the host still jumped at frame 3,311). On the host with the PT-BR disc: the jump at frame 4,891 after Sora
  walked from (0, 0, 0) to (0, 0, -670), and after the room's intro (CIRCLEs) a goto moves him toward the islander, which
  0.0.48's did not: tests/host/pads/di_jump.txt plays the opening's CIRCLEs (2,000-4,600) and the stick up from 4,800 as
  the whole route does, and the Vita's script ends at the jump (host/vita/pad.c), the controls the player's.
- `texture cache's get by path` adds the decodes' count and texels, to tell large textures from changing ones.
- Merged origin/main (PR #24, stage 5 per-draw): dmawalk.c's `bc_check_post(tadr, 0/1)`, tests/host/vu1_none.c's
  natgrid stubs with `none()`, tools/vita/build.py's `ovr` directory.

### Destiny Islands at 30: the plan revised (2026-11-08, after 0.0.50 and the merge of stage 5's natone and stage 9)

**Where the room stands.** The Destiny Islands room (`dh00_03`) runs 11-16 pictures/s; 30 needs every thread under
~33 ms a picture. Per picture, from the 0.0.45-0.0.48 windows (the view the 0.0.50 start gives is the heavy one, ~1,380
map batches a picture):

| thread | ms a picture now | where (ms a 2 s window, ~22-32 pictures) |
|---|---|---|
| game | 55-80 | DMA walks 1,130-1,235 (P0 grid 440-476, P3 grid 177-283, renderer B mesh ~250, the rest), the game's code 630-820 |
| GPU | 50-75 | recording 1,500-1,700 (r_nat_dir ~370, r_nat_dend ~250, joins ~270, batcher ~130), the submit ~880 (13,700-14,200 draws at ~24 us in vitaGL, transfers ~260) |
| GS worker | 45-60 | texture lookups ~380 (280 of it 15 decodes), w_block ~570 (2.3 M image qwords, nearly all the same bytes), w_native_dir ~190, w_load ~150 |

So the game and GPU threads need about half off and the worker about a third; no one stage does that. What the
merged stages give: natone (renderer B's mesh chains as one hand-off: -2 to -4 % game thread, -20 % P13 on the Vita)
and stage 9's overrides (-30 ms a window of game code) apply to the room as they are; neither touches its biggest
items, the map and the draws.

**What came from main and is reused.**
- **natone's pattern** (stage 5, vu1.c `kh1_vu1_bdraw`): a whole chain checked once and handed over as one op, with a
  check mode (`natone=2`) that compares it against the per-packet path. The map's cells are the same problem one level
  down: the plan below does to a cell what natone did to a chain, with the same kind of check mode.
- **stage 9's tools**: pcprof (`KH1_HOST_PCPROF`) now runs on the room itself, through the host's Destiny Islands jump
  (`KH1_HOST_WARP=runtime/di_start.sav` with tests/host/pads/di_jump.txt, the PT-BR build `--cflags=-DKH1_LANG_PTBR`),
  and the override table (host/ovr) takes what it finds.
- **The MPG compare skipped** (natone) and natone's counters: already on; the 0.0.50 log shows their share in the room.

**The plan, in order** (each behind a switch with the old path as the reference, each with a host test that compares):

1. **Measure the fixed scenario (0.0.50, the user's run now).** The same start every time: the room's windows after the
   jump are the baseline for every step below. Read: the decodes' count and texels (`texture cache's get by path`),
   natone's chains, the grid lines, the threads.
2. **Game thread, the map's cells as units (stage 6 phase 2b).** A replayed cell still pays, per batch, natvbmap's
   lookup, its sampled hash of four unpacks and a payload of its own: ~15 us x ~1,400 batches a picture. The cell's own
   hash already covers its words, so a kept cell holds its batches' entries directly (pinned with their generation, as
   natone holds a chain's), checks the cell once, and writes one payload a texture run from that list. Expected: the
   P0 grid 440-476 -> ~120-150 ms a window, and fewer payloads for the worker and the GPU thread. Check mode as natone=2.
3. **Game thread, P3's cells replayed too.** natvb3 makes P3's batches entries, so the P3 chain can be replayed as P0's
   is (natgrid kind 2), the near-plane test per cell box first, per batch box second (natvb3's own). Expected: 177-283
   -> ~60 ms.
4. **GPU thread, the native draws straight to GXM (stage 1b, a vitaGL fork branch).** vitaGL spends ~24 us a draw:
   the vertex program patched again, the attribute descriptors rebuilt, the whole u_m[128] copied on every uniform
   change (it is built without `HAVE_VERTEX_LAYOUT_CACHE`, and its `glDrawElementsBaseVertex` does not apply the base).
   A small fork API for the cached draws (a pre-patched vertex program per variant, the stream base per draw, the index
   buffer, a uniform block of the draw's own nmat rows, then sceGxmDraw) inside vitaGL's scene, its state marked dirty
   after. Expected: ~-250 ms a window of submit, and attrfast's question goes away. Tested by the host's GXM hashes and
   natvbcheck.
5. **GS worker, the decodes.** From the 0.0.50 numbers: large textures (decode straight into the slot, no scratch copy
   and second pass) or textures that change (the water's animation: only the changed blocks converted). Expected: most
   of the 280 ms.
6. **GS worker, the image stream (stage 4).** ~2.3 M image qwords a window are the same bytes sent again; textures keyed
   by their source in EE memory stop the compares. Expected: -300 to -400 ms a window.
7. **Game code (stage 9 continued).** pcprof on the room (step 1's host run) ranks the room's own functions (the grid's
   visibility, func_00107548 / func_00107c48; the models' draw lists; the islanders' skeletons) for overrides.
8. **Then stage 7** (the worker retired), once 4-6 leave it little.

**What to expect, plainly.** Steps 2-6 together are estimated at about -0.6 s a window on the game thread, -0.5 s on the
GPU thread and -0.6 s on the worker: the heavy view from ~11-14 to ~20 pictures/s, the room's lighter views near 30. The
heavy view at a steady 30 needs step 7 and stage 7 too. Steps 2 and 4 are the largest and independent (game thread,
GPU thread), so they go first, 5 as soon as the 0.0.50 log gives the decodes' sizes.

### Stage 6, phase 2b: a map cell checked once (0.0.51, config.txt `natgridpin=1`, host `KH1_HOST_NATGRIDPIN`)

**The baseline (the 0.0.50 log, the Destiny Islands start).** The room's first view, Sora standing, holds 24 pictures/s
window after window (48 pictures a 2 s window). The game thread is the limit there: 1,714-1,733 ms busy, no vblank wait
(~36 ms a picture against ~33 for 30); the GPU thread 1,535-1,541 (~32 ms a picture, at the edge); the GS worker ~1,140.
Of the game thread: the walks ~1,124-1,149 ms (P0's grid 335 ms for 13,200 replayed batches and 1,824 cells; P3's grid
149; renderer B's mesh sends 318, natone handing 1,540 of ~1,680 chains over as one), the game's code 851-876. No
decodes in that view. So in this view 30 needs ~10-15 % off the game thread and a little headroom on the GPU thread.

**What a replayed cell still paid.** Per batch: natvbmap's lookup (`kh1_vu1_grid_find`: the key and a bucket walk), a
sampled hash of its four unpacks (`kh1_vu1_grid_same`), and for each batch after a run's first a whole payload written
into a scratch buffer (the matrix copied in) only to copy its stub out. The cell's own hash, of the words those unpacks
are in, had just been checked.

**What 0.0.51 does** (natgrid.c `replay_pinned`, natdraw.c `kh1_natvb0_gen` / `_pinned` / `_stub`, vu1.c `kh1_vu1_grid_key`
/ `_gen` / `_pinned`):
- An entry gets a number when it is allocated (`gen`, never 0). A cell whose batches were all found and checked keeps
  their entries by pointer with their numbers, and the chain's key (vf31 and F, what a lookup is keyed on besides the
  words).
- The next replay, with the cell's hash, its texture packets' words and the key the same, takes each kept entry while it
  is still the findable one with that number (`live`, in the map, the same `gen`): no lookup, no per-batch hash. Anything
  else (an entry dropped or made again, the key changed) falls back to the lookups, which pin the cell again.
- A run's stubs are written straight into the payload (`kh1_natvb0_stub`), not through a scratch payload each.
- `natgridpin=2` (check mode): both paths, the pinned answer counted against the lookups' (`natgridpin=` line,
  "differing in check mode").

**Checked.** tests/host/natgrid_test.c: 600 random chains replayed sorted, sorted with a mid-chain flush, and pinned
(first replay, from the pins, and from the pins after one entry in seven was made again and the key sometimes changed);
a batch's entry there is one of two by its number and the key, and the draw checks it got the current one. Every mode
hands on what the game's order does; 17,055 cells came from the pins with no lookup, 23,491 lookups were made again
after the changes. Two planted breaks (the key not compared; the number not checked) each fail it.
- The host in the room itself (the PT-BR build, the Destiny Islands jump, `KH1_HOST_TRACE=5` with GSQ / GPUQ / RECQ /
  VU1 / NATIVE / WIDE, natvb13=2, frames to 7,500, `KH1_HOST_NATGRIDPIN=2`): 49,998 cells replayed (477,520 batches),
  0 changed, 0 an entry gone, **0 pinned answers differing from the lookups**. (That run's "from their pins" read 0: check
  mode counted only mode 1's hits; fixed after 0.0.51's VPK, which differs from the commit in that count only.)

### Stage 6, step 3: P2 / P3's cells replayed too (0.0.52, config.txt `natgrid3=1`, host `KH1_HOST_NATGRID3`)

**The 0.0.51 logs.** Phase 2b halved P0's grid in the room's first view (335 -> 170 ms a window; every cell from its
pins), but the game thread fell only ~20 ms (1,714-1,733 -> 1,703-1,705) and the view went from 24 to 24-25 pictures/s.
P18's time per run moves 22-37 us between windows doing the same work (the per-program times are sampled: the thread's
total is the measure). The 24 / 25 alternation is the vblank: a frame takes ~34.8 ms, just past 33.3, so frames take two
or three vblanks; ~5 % off the game thread makes that view a steady 30. The heavy views (11-15 pictures/s, walking the
room) are held by the GPU thread (~1,940 ms, ~810 draws a picture) and the GS worker (~1,760: 25 decodes of ~110 K texels,
446 ms; the image stream 402 ms), the game thread waiting 150-340 ms for the worker.

**What 0.0.52 does.** The P2 and P3 grid chains' cells are recorded and replayed as P0's (natgrid.c, dmawalk.c):
- vu1.c `kh1_vu1_grid_kind` (0 P0, 1 P2, 2 P3), set by dmawalk.c for the chain being walked; a cell keeps its kind and
  replays only on its own chain. `kh1_vu1_grid_ready` checks the kind's program at its entry or idle PC (P2 0xd / 0x51,
  P3 0xd / 0x83) and builds the chain's rows once (the fog (A, B), P3's scroll table qw 16-31).
- nd_23's natvb3 hit reports what it read while a cell is recorded, as nd_0's does; a P2 / P3 cell is kept when every
  batch was such a hit. The lookup is natvb3's (vf27's key), the pins as phase 2b's.
- Each replay also checks each batch is drawn this frame as nd_23's hit would draw it (`kh1_vu1_grid_visible`: its box,
  else its positions, inside the z planes); a cell with one that is not is walked (nd_23's clipping or hand-back), its
  pins kept for the next frame.
- No grouping (P3 is translucent, P2 kept as the game orders it): the cell's DIRECTs and runs as they come, each run one
  map-form payload (its stubs, the matrix and the chain's rows once), VU state as nd_23's hits leave it (TOPS swaps, P2's
  qw48.y, the idle PC).

**Checked.** natgrid_test: a third of the 600 chains are P3 chains, handed on exactly in the game's order in every mode;
with one batch in nine hidden their cells are walked (961, counted), and shown again they replay from the pins kept (no
lookups). Breaks planted: the pinned path's visibility test left out, and P3 grouped as P0 is: each fails it.
- The host in the room (PT-BR build, the jump, `KH1_HOST_TRACE=5` with the native renderer, natvb13=2, natgridpin=2, frames
  to 7,000), natgrid3 0 against 1: 42,748 -> 113,748 cells replayed (71,000 of the 79,330 P3 cells; 3,785 walked for a batch
  outside the z planes), 0 pinned answers differing from the lookups, and the same render passes and commands (25,376 /
  1,161,862), the same P3 batches drawn (76,077) and from entries (81,125). The host's P3 time 2,447 -> 1,964 ms with check
  mode's lookups still made.

### Step 5, first: the texture cache's evictions (0.0.53, config.txt `texcachemb=`)

**The 0.0.52 log.** Step 3 worked as built: 4,537 cells from their pins, 0 differing, 361 P3 cells walked for a batch
outside the z planes, no glitch. The landscape view stayed at 12-14 pictures/s because the game thread is not its limit:
its windows (24-29 pictures) have the GPU thread at 1,800-1,950 ms and the GS worker at 1,700-1,800, the game thread at
1,590-1,700 with waits; the lighter views (44-50 pictures, 22-25/s) are the game thread's (~1,720). In the landscape the
worker decodes 22-31 textures a window (2-3.6 M texels, ~100 K each, ~18 ms each) with the view standing still: textures
the cache held should not decode again, so the 4 M-texel budget (16 MiB) is the suspect.

**What 0.0.53 does** (texcache.c, texcache.h):
- Entries dropped are counted by why (`evict_budget`, `evict_slots`) and kept in a history (512: layout and texels'
  hash). A decode is then told apart: the bytes of an entry dropped before (`redecodes`: the cache too small), a layout an
  entry holds with other bytes (`changed`: an animation or a stream), or new.
- The budget is `kh1_texcache_budget` (texels); the Vita sets 24 MiB (6 M texels) by default, `texcachemb=4..96`.
- The log line `texture cache (texcachemb=N)`: texels held of the budget, the drops, the decodes by kind, and newlib's
  heap in use (`mallinfo`) against its arena (the heap is 160 MiB).

**Checked.** texcache_test: a budget of three textures, four kept a frame apart (one dropped for the budget), the dropped
one asked again (a redecode), a held layout with new bytes (a change), a new one (neither).

**What to read in the 0.0.53 log, the landscape**: if most decodes are `decoded again` and the drops are the budget's,
the bigger budget should take them away (and the GPU thread's texture uploads with them); if they are `changed`, the
textures really change (then the fix is converting only what changed, step 5's second part).

### Step 4, first: the joins' indices from a cached copy (0.0.54, config.txt `natvbixm=1`); the texture budget 48 MiB

**The 0.0.53 log.** The landscape gained 1-2 pictures/s. Every decode there was an entry dropped for the budget
(`decoded again`: 3-34 a window, none changed or new), the cache full at 6.0-6.1 of 6.1 M texels, newlib's heap ~80 of its
160 MiB. The landscape's limit is now the GPU thread: 1,860-1,995 ms a window (24-30 pictures), the GS worker
1,600-1,820, the game thread 1,630-1,790 of which 110-370 ms waiting for the worker. Of the GPU thread's ~2,000 ms, ~1,000
are the frame's commands (vitaGL: 18,400 draws, the draw calls alone 364 ms) and ~1,000 the recording, of which **405 ms
the joins**: 43,160 cached runs joined into the draw before, each one's indices read to write the joined draw's 32-bit
ones, from natvb's memory, which the CPU reads uncached (~9 us a join).

**What 0.0.54 does.**
- natdraw.c `vb_mirror`: a copy of the arena's index bytes in cached memory (malloc'd at the arena's size, the same
  offsets), written when an entry is made (its indices read back once: entries are made rarely, joined every frame).
  cmdbuf.c `vb_index32` widens a joined run's indices from that copy (NEON, eight at a time) when it has them.
  `natvbixm=2` (check mode) also reads GPU memory's and counts any difference.
- The texture cache's budget 48 MiB (12 M texels); `texcachemb=` as before.
- Checked on the host in the room (the jump, `KH1_HOST_TRACE=5` with the native renderer, `KH1_HOST_NATVBIXM=2`, to frame
  7,000): 924,305 index lists widened from the copy, 0 differing from GPU memory's; the same render passes and commands
  as before (25,376 / 1,161,862).
- (0.0.40 had tried vitaGL's own layout cache, `HAVE_VERTEX_LAYOUT_CACHE`: the draws got slower, ~29 us against ~20.5,
  with stretched triangles; vitaGL's per-draw cost needs its own path, step 4's next part.)

### The plan redone for the Destiny Islands landscape (2026-11-09, after 0.0.54)

**Where 0.0.54 leaves it.** The landscape view holds 12-14 pictures/s (27 a 2 s window). The texture cache is solved (0
decodes, 8.2 of 12.3 M texels, the heap 107 of 160 MiB); the joins fell 405 -> 315-354 ms. But the three threads are all
about twice what 30 needs, at once:

| thread | ms a window | ms a picture | 30/s needs |
|---|---|---|---|
| GPU | 1,995 (all of it) | 74 | 33 |
| game | 1,811-1,834 (92 %) | 68 | 33 |
| GS worker | 1,534-1,589 | 58 | 33 |

So halving any one thread alone gains ~1 picture/s: the game thread would hold the view at ~15/s.

**Why steps 2-5 could not get there.** Each picture is ~1,750 map batches (P0 ~1,360 from ~180 cells, P3 ~410 from ~310
cells) and ~610 renderer B runs. The map is ~74 % of every per-batch cost and that cost is paid on every thread: the game
thread replays the cell and writes a stub per batch, the GS worker hands each payload on, the GPU thread records each stub
and joins it, and vitaGL draws. Steps 2-5 made each batch cheaper (10-20 % a thread); the count stayed.

**The redone plan, by what each takes off the per-picture work:**

A. **The map as a native renderer: cells, not batches (stage 6 completed).** A room's map is static between loads, and
   phase 2b already pins each cell's entries. A pinned cell also keeps its batches' indices as absolute 32-bit lists in
   the cached index copy (0.0.54's mirror), one per texture state. Each frame the grid chain's REF list says which cells
   are visible; per texture state (P0's ~45, grouped as 0.0.44 does) the visible cells' lists are copied into one index
   buffer and drawn as one op: per cell work instead of per batch on the game thread (no stub per batch), one GS op per
   state (the texture lookup once, the GS model's draw marks in bulk), one GPU draw per state with no joins. P3 keeps the
   game's cell order (translucent), its consecutive same-state runs joined, the near-plane box test per cell first.
   Expected: game thread -300 to -450 ms a window (the grids' ~625 ms), GPU thread recording -400 to -600, worker -150.
B. **The recording on its own core.** The GPU thread does two things in series: recording (~1,000 ms) and vitaGL's
   submit (~980). Recording frame N+1 while frame N is submitted, on core 3 (the sound's ~730 ms there, at a higher
   priority, the log's few), halves that thread's critical path.
C. **The image stream (stage 4).** The worker's `gs blocks` 475 ms (2.85 M image qwords a window, 23 MB of it the same
   bytes compared, 322 ms): textures keyed by their source in EE memory.
D. **vitaGL's per-draw cost (step 4's next part).** ~680 draws a picture at ~1.4 ms per thousand of submit; a fork API
   for the cached draws (a pre-patched vertex program per variant, the stream and index pointers, only the draw's uniform
   rows, sceGxmDraw), as a branch of the fork for a PR.
E. **The game's own code (stage 9 continued)**: ~630 ms a window; pcprof on the room through the host's jump.

**Order and expectation.** A first (it is the one that cuts all three threads), then B (structural, small), then C and D,
E alongside. A + B: the landscape from ~13 to ~20-24 pictures/s; with C and D, 27-30. The lighter views (22-25/s now) reach
30 with A alone.

### The landscape plan against what was merged (2026-11-09, eb6d9be and feat/cutscene-skip)

**eb6d9be (feat/playthrough-trackc into this branch)** adds no renderer or game-thread code: build_vpk.py reads wm.x /
gb.x for the en flow's Gummi programs (the ptbr flow had them already), pad routes for the Vita's card and the
playthrough tables. Nothing in it makes the landscape cheaper, so A-E above stand. What it adds to the plan:

- **Evidence that A is not a Destiny Islands fix only.** The 0.0.41 hardware sweep has Traverse Town's field at 12
  pictures/s with ~1.8 s of each 2 s window in the DMA walks, the same game-thread shape as the landscape (its grids
  and renderer B). A's per-cell draw goes to every room's map; it stays first.
- **A save-loaded measuring route.** tt_vita.txt loads the card's save 01 (Destiny Islands' Seaside Shack) and walks
  with the camera turned: a second Destiny Islands measurement through the game's own load, beside the Dive's room
  through the jump (0.0.41: field 10-19, walking 14).
- **A constraint on B.** The field menu's noise fix it proposes (a GS store from a GPU target flushes the frame's
  recording to the store and reads the target back) needs to drain both of B's stages, recording and submit; B
  keeps a "flush to here" call for it.

**feat/cutscene-skip (4 commits, not merged here yet)**: START in an event sets D_0037A378 bit 0, Final Mix's own skip
run (the script runs to its end at a frame time of 128, its windows, voices and effects left out), and frees the
message windows' bookkeeping (func_001caae0) when the run ends. No speed for the landscape, but:

- **The Destiny Islands start.** The jump (0.0.48-0.0.50) restores a saved image inside the opening event and leaves
  the event mode on (black bars, no control). With the skip run, the debug start can be di_start.txt from New Game
  with the events skipped: the game's own state, the room reached in seconds, no image restore. That replaces the
  jump once merged (the jump's fix is set aside until then).
- **Merge cost.** Both branches touch host/vita/menu.c, pad.c, main.c and host/port/movie.c, and both define
  `kh1_movie_skip` (here an int switch with kh1_movie_skip_now(); there a function ending a script movie): one name
  goes when the two meet. Its "Skip cutscenes" row and this branch's "Skip movies" row become one Debug-tab row.

### Item A, first: the map's joined lists kept (0.0.55)

Item A (the map drawn per cell, not per batch) has three parts, one a thread. This is the GPU thread's.

**What it costs now.** 0.0.54's landscape window: the GPU thread's recording ~1,000 ms of its 2 s (`recording ops:`
r_nat_dir 485 ms, r_nat_dend 246; the native draws' parts: joins 256-271, batcher 117-153, assembly 114-119). Every
frame each map op (P0's per texture state after natgridsort, and the map form's P2 / P3 runs) is ~10-1,000 stubs, and
each stub is a `kh1_cmd_native_vbs` call: the join tests (the batch key compared), its indices widened into the ring.
Twice (the culled list, then the double-sided one). The same stubs, in the same order, frame after frame.

**What 0.0.55 does (cmdbuf.c `kh1_cmd_native_jc`, config `natjc=`, host `KH1_HOST_NATJC`).** An op whose records are
all stubs is looked up by its records' words (each stub's flag word, vertices, indices and counts; not its sequence
number). On a miss the draws the record loop would make are worked out (a run joins the draw before unless its entry
lies before the draw's first or past VB_JOIN_SPAN, as vb_join's natvbrel rule) and their 32-bit index lists written
once into GPU memory of their own (vitagl.c's `join_vbo`, `natjcmb=` MiB, default 4). On a hit each draw is one command:
its first stub's command as before (matrices, state, batch key), then its indices pointed at the kept list
(KH1Cmd.xi32 2, xoff), with no join a run. The sequence numbers are still read from every stub (r->xseq: natvb's
entries in use). A kept list is valid only while none of the natvb memory its stubs name was freed: natdraw.c counts
frees in 64 pages of the arena (`kh1_natvb_page_epoch`) and an entry keeps the sum of its pages' counts. Entries and
lists are rings; the oldest goes once 4 frames have passed since a draw read it. A draw that cannot take the kept list
(the wide view's sampled target copies its vertices) goes on as before. `natjc=2` checks each kept list against the
list the joins write.

**Host (the Destiny Islands jump, 7,000 frames, native renderer).** natjc=0 and natjc=2: the same 1,161,882 commands,
1,069,481 native runs and 28,314,316 triangles. 117,309 map ops, 116,745 from kept lists (514,452 runs drawn with no
join), 564 lists made, 0 dropped, 0 no room, 1,464 KiB in use; check mode 0 differing.

**Expected on the Vita:** most of the joins' ~260 ms and part of the batcher's and assembly's ~250 ms a window, on the
GPU thread. The `natjc=` line in kh1.log's windows gives the hits. Not yet done (item A's other parts): the game
thread's per-batch replay (grids ~426 ms a window) and the GS worker's per-op work.

**Seen in the 0.0.54 log for the next parts.** In windows where the camera moves, natvbmap makes ~1,000 P0 entries a
window and natvb drops ~110 for room (15.9 of 16 MiB): map cells whose entries were dropped are walked and learned
again (680 walked a window, not kept). A bigger arena needs more than `natvbmb=`: 0.0.54's index copy (natvbixm)
mirrors the whole arena in the heap (88 of 96 MiB in use), so it would mirror only the indices first.

### Item B: the recording on its own core (2026-11-09, branch feat-rec-core3, VPK 0.0.56)

**What changed.** Until now the GPU frame's thread (core 2) ran both stages of a frame in series: the recording ops
(gsqueue.c's kh1_recq, put by the GS worker) and, inside the frame op `r_frame`, the hook (vitaGL's submit and the
present). With `recthread=1` (config.txt, the default; host `KH1_HOST_RECTHREAD=1`):

- **The recording queue has a consumer thread of its own** (gsqueue.c `kh1_recq_start_thread`, thread `kh1_rec`, on
  core `reccore=` (3, the fourth core's SCE_KERNEL_CPU_MASK_SYSTEM, the default; any core when it is refused). It runs
  at the GS worker's priority, so the sound threads (core 3, `0x10000100 - 16` / sndprio) and the async log
  (`0x10000100 - 8`) keep theirs and preempt it. The walker (`dmaasync=`, off by default, dmacore 3) logs when it
  shares the core.
- **The frame op posts the submit** (pipes.c `r_frame` / `w_submit`): after the passes it waits for the submit before
  (the job left on the GPU thread), copies what the hook reads of the recorder (`sub`: the commands, passes and
  targets, the two rings' slot descriptors, the frame's natvb number; ~524 bytes a command) and posts the hook to the
  GPU frame's thread with kh1_gpuq_put, then resets the recorder and records the next frame. GL is still called on
  core 2 only. The rings keep their two slots: frame N + 1 writes the slot frame N - 1 was submitted from, which is
  why the op waits for submit N - 1 before it resets (recording N + 1 runs beside submit N).
- **The GS worker's frame copies** (GS memory's snapshot, the decoded texels and palettes the frame names: rq_frame /
  snap_marked) are read by the submit now, so before it changes them the worker waits for the submits of every frame
  op put so far (`sub_done`, counted for each frame op whether its hook ran inline or was posted), not only for the
  ops (`kh1_q_wait_count`). With no GPU renderer fencing natvb (the host), the submit publishes the frame's natvb
  number after its hook, as vb_frame_done did.
- **Flush to here** (gsqueue.h `kh1_recq_drain`): every recording op put so far run and every submit posted so far
  ended, for the GS store from a GPU target (the field menu's background) and the host's end; the menu's pause and
  kh1_vita_quit already sync the recording before they wait for the GPU thread.
- `recthread=0` (or no thread made) is the old path: the hook inline in the frame op on the GPU thread.

**What the log shows.** Startup: `recthread=1: the recording on its own thread (reccore=3), the frame's submit on the
third core`. Each window: `rec/submit (recthread=N): recording R ms on its own thread (C of it copying the frame for
the submit), submit S ms (F frames) on the gpu thread; the recording waited W ms for the submit before, the GS worker
V ms for the submits (its frame copies)`; with recthread=0 R is the GPU thread's recording less the hooks. The
`threads:` line names the new thread `rec`.

**Checked on the host** (PT-BR build, the Destiny Islands jump: `KH1_HOST_WARP=runtime/di_start.sav`, di_jump.txt
without its end plus `5600 -`, 5,800 frames, `KH1_HOST_TRACE=5 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1
KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_NATVB13=2 KH1_HOST_CLOCK=1`). The host
has no frame hook of its own, so `KH1_HOST_SUBHASH=1` adds a stand-in for the submit: every frame as the hook is
handed it counted and hashed (passes, every command's fields, the ring slots' vertex and uniform bytes, the texels
and palettes its uploads read from the frame copy, its natvb number).

| run | commands summary | subhash (frames handed to the hook) |
|---|---|---|
| 0.0.54's binary (no hook) | 16,793 passes, 862,564 commands | - |
| recthread=0, no hook / recthread=1, no hook | the same | - |
| recthread=0 + SUBHASH | the same | 5,800 (4,413 drawn), 340,321 draws, 9.13 M texels, 270 MiB of vertices, `a7a0793c` |
| recthread=1 + SUBHASH, three runs | the same | the same, `a7a0793c` each time |
| recframe=0, recthread 0 and 1 + SUBHASH | the same | the same counts, `304b45d9` both |

(recframe=0's hash differs only because its frame copy, snap_frame, does not carry the natvb number: on the Vita
vitagl.c then never publishes natvb's done from that path; a pre-existing gap of the old path, left as it was.) In
the split runs the recording thread waited 1.5-2.2 s of ~16-20 s for the submit before (the host's stand-in hashes
~270 MiB of ring bytes), copied the frames in 121-164 ms, and the GS worker waited 47-76 ms for the submits before
changing its copies. tests/port_selftest.sh passes, with `gsqueue_test thread` added: the recording queue on its own
thread, its ops waiting for the job before and posting one as the frame op does, and kh1_recq_drain returning only
once every op and job has run. (At 3f0ea30 the suite stops at dmawalk_test's link: tests/host/vu1_none.c lacks
`kh1_vu1_grid_kind`; the run above used a stub for it, outside the commit.)

**What to expect on the Vita.** In the landscape the GPU thread was 100 % busy: ~1,000 ms recording + ~977 ms
submit a 2 s window. Split, the GPU thread keeps the submit (~980 ms) and the recording thread ~1,000 ms plus the
copies, so neither is the limit at 13 pictures/s; the game thread (68 ms a picture) and the GS worker (58) still are,
so item B alone moves the frame rate little (the plan's "halving one thread gains ~1 picture/s"); it makes room for
A. Watch `rec/submit`'s waits: a large "recording waited" means the submit is the limit (item D), a large "GS worker
waited" that the copies' wait should move a frame later (double the copies).

### A and B together (0.0.57)

feat-rec-core3 merged into feat-DI-improvements (3b6ef9b): VPK 0.0.57 has natjc=1 (item A's first part) and
recthread=1 (item B). The two meet in the KH1Cmd copy the frame op hands the submit (B's `sub`, which carries
xi32 / xoff) and in natjc's JC_KEEP of 4 frames: recording N + 1 waits for submit N - 1, which waited for the GPU's
frame N - 3, so a list last read 4 frames ago is no longer read.

**Host (the Destiny Islands jump, 7,000 frames, `KH1_HOST_SUBHASH=1`).** natjc=0 recthread=0, natjc=1 recthread=1 and
natjc=2 recthread=1: the same 25,376 passes, 1,161,882 commands (513,975 draws), 1,069,481 native runs, 28,314,316
triangles and 13,966,787 texels. The submit hash differs with natjc on, as it must: the joined indices are no longer in
the frame's vertex ring (347,074 KiB of ring bytes against 450,325); natjc=1 and natjc=2 hash the same (db1aff19), and
check mode finds 0 lists differing. Recording thread 10.8 s of 7,000 frames (1.3 s of it waiting for the submit before),
the submits 1.8 s.

On the Vita: the `natjc=` and `rec/submit` lines of each window; `natjc=0` / `recthread=0` in config.txt turn either
off.

### A and B on the Vita: A kept, B off by default (0.0.58)

The user's runs of 0.0.55 (A), 0.0.56 (B) and 0.0.57 (A + B), the same Destiny Islands route. By window, from the
watchdog lines (scripts in the session; "heavy" = 280-400 P3 cells a picture, ~170 P0 cells, the landscape walked):

| build | heavy pictures/s | game ms a picture | GS worker | GPU thread | recording thread | joins |
|---|---|---|---|---|---|---|
| 0.0.54 | 13.9 | 65.0 | 55.9 | 71.9 | - | 13.0 |
| 0.0.55 (A) | 15.8 | 57.3 | 49.9 | 61.9 | - | 6.5 |
| 0.0.57 (A + B) | 10.2 | 53.3 | 47.7 | 29.9 | 30.9 | - |

All windows: heavy 14.9 / 15.7 / 9.3 / 10.2 pictures/s (0.0.54 / 55 / 56 / 57), middle 20.8 / 21.1 / 17.2 / 16.3,
light ~30 in each (0.0.56's 28).

**A works.** natjc's hits are every map op in every window (e.g. 14,368 of 14,368), 0 dropped; the GPU thread's joins
halved (the rest are renderer B's P18 / P11 runs), the thread ~10 ms a picture cheaper, +1.9 pictures/s.

**B does not, and it is not a fault in its work.** The CPU time is the same (recording ~31 + submit ~30 ms a picture,
0.0.55's GPU thread ~62), and the frame's commands are the same (host: subhash). The wall time is what grew:

- **Core 3 is shared with the sound.** The recording thread (`rec`, priority 0xA0) runs ~630 ms of CPU a window but
  takes ~1,400 ms; it is preempted ~380 times a window by the sound threads (0x9C / 0x90, ~650-700 ms of core 3).
  The stage timers inside it are wall clock, so they all read higher (joins 14.4 ms a picture there against 6.5).
- **The one-frame overlap is lost.** There are two frame ops a picture (42 submits for 21 pictures). The second one
  reaches r_frame right after the first posted its submit, so it waits for that submit whole: the recording waited
  ~606 ms a window for submits of ~594 ms. With the rings' two slots the recording can only be one frame op ahead.
- **The GS worker waits for the recording.** Its frame copies (GS memory's snapshot, texels, palettes) are single:
  before frame N's copy it waits for frame op N - 1 to be recorded (`gs worker's frame op: ... waiting for the GPU
  thread` ~1,070 ms a window, once a picture), and the game waits for the worker (~810 ms).

So the stages that ran beside each other became a chain, and the landscape fell to ~10 pictures/s. 0.0.58 sets
`recthread=0` by default (0.0.55's path, A kept); `recthread=1` still turns it on.

**What B needs before it is tried again** (and it will be needed: once the game thread and the GS worker are under
~33 ms a picture, the GPU thread's ~62 is the limit): three ring slots (the recording waits for submit N - 2, not
N - 1), the GS worker's frame copies doubled (it waits for frame op N - 2), and the recording on a core whose other
threads leave it most of the time (the sound moved, or the recording above it in priority with the sound's latency
checked). Until the game thread is cut, B's best case is ~+1.7 pictures/s (0.0.55's game thread 57 ms a picture).

### Item B again, step 1: three ring slots and a double submit copy (0.0.123, 2026-11-13)

Why now: at the Destiny Islands horizon (0.0.120–0.0.122, `natmap=2`) the graphics thread is 100 % busy at ~66 ms a
picture, recording ~33 + submission ~33 in series on core 2, and the per-draw cost is only ~11 ms of it
(`destiny-islands-live-views-0.0.107.md`, `drawsplit`). Of the three fixes listed above for B, this step makes the
first and is the one the chain needed most:

- `ring.h`: `KH1_RING_FRAMES` 3 (the vertex and uniform rings, malloc'd by pipes.c: +4.5 MiB).
- `pipes.c` `r_frame` with `recthread=1`: the copy for the submit is double (`sub_buf[i & 1]` for the recording
  side's frame op i, the index passed to `w_submit` in its second argument) and the op waits only for the submits
  up to i - 2 (`sub_done` ≥ i - 1) instead of every submit posted: the recording of frame i + 1 overlaps the submits
  of frames i and i - 1. With `KH1_RING_FRAMES` 2 the old wait is kept.
- `cmdbuf.c`: `JC_KEEP` = `KH1_RING_FRAMES` + 2 (5): natjc's lists stay a frame longer, as the pipeline is one
  frame deeper.

Not in this step: the GS worker's frame copies are still single (it waits for every submit put so far before it
changes them, `rec/submit`'s "the GS worker V ms for the submits"), and the recording thread keeps core 3 at the
GS worker's priority (below the sound). The Vita run decides whether the copies must be doubled next (a large
worker wait) or the core/priority (a recording thread whose wall time is far above its CPU time).

On the Vita: `recthread=1` in config.txt; the `rec/submit` and `threads:` lines, pictures a window.

Host checks: `tests/port_selftest.sh` passes but two tests that assumed two slots and are now sized by
`KH1_RING_FRAMES` (`ring_test`: each further slot in turn, then the first again; `cmdbuf_test`: its rings' arrays,
whose third slot ran past them); then both pass (11 and 120 checks). Two link breaks from the natmap step 2 fixed on
the way: `vu1feed_test` defines `kh1_natvb_seq`, `vu1_none.c`'s natvb stubs are weak (cmdbuf_test also links
natdraw.c). Every changed file compiles for the Vita.

#### Step 1 on the Vita (0.0.123, horizon, `natmap=2 recthread=1`, per 2 s window)

| | 0.0.122 (`recthread=0`) | 0.0.123 (`recthread=1`) |
| --- | --- | --- |
| pictures / game frames a second | 15 / 30 | **12 / 24** |
| graphics thread (core 2) | 1,993 ms | 867 ms (submit only) |
| recording thread (core 3) | – | 813 ms CPU, **1,411 ms wall, ~600 preemptions** |
| game thread | 1,632 ms, 0 vblank wait | 1,270 ms, **656 ms vblank wait** |
| GS worker | 1,179 ms (+ ~930 waiting in `w_gpu_frame`) | 988 ms, 0 waits for the copies |
| recording waited for the submit before | – | 0 ms |

The split itself works: the submit thread is at 43 %, the recording never waits
for the submit, the GS worker never waits for its copies (so doubling them is not
needed now). Two new costs: the recording thread's wall time is ~1.7× its CPU
(the sound on core 3 preempts it), and the game thread now waits ~14 ms a frame
in `kh1_host_vblank`'s `sceDisplayWaitVblankStart`. Next run: `sndcore=2` (the
sound beside the submit thread, which has room now), to see which of the two
sets the rate.

#### Step 1 with `sndcore=2` (0.0.123, same build, the sound on core 2)

14–14.5 pictures a second (28–29 game frames), against 12 with the sound on core 3 and 15 with `recthread=0`. The
vblank wait is gone (0 ms). Per 2 s window: recording thread 1,102 ms CPU / 1,478 wall (still ~850 preemptions on
core 3: the system's threads, the core is SCE_KERNEL_CPU_MASK_SYSTEM), submit thread 1,091 ms CPU / 1,494 wall
(preempted by the sound beside it), the recording never waits for the submit, and **the GS worker waits 755 ms for
the submits before it changes its frame copies** (`gs worker's frame op: ... 755 waiting for the GPU thread`): with
the sound moved, that wait is now the chain, so the copies would have to be doubled (gsmem.c's snapshot, the texel
and palette copies) for the split to pay. The recording also costs more CPU on its own core (~38 ms a picture
against ~33 on core 2). The game thread is ~28 ms a game frame (1,654 ms for ~58 frames): a picture every two
game frames is the game's own pace, so 30 pictures a second at full speed also needs it near 16.7 ms.

Config left at `recthread=0`, `sndcore=3` (0.0.122's, the fastest so far) until the next step is chosen.

### Item A, second: P2 / P3 cells in one run (0.0.59)

**Why.** 0.0.55's landscape window hands on ~10,080 P3 cells (the map's translucent layer), each as its own texture
packet (a DIRECT: the GS worker's register writes, CLUT load and texture lookup) and its own payload (grid_draw_run23:
the matrix and the fog / scroll rows, ~24 qwords, a GS ring op, the GPU thread's r_nat_dir and its map op). The grid
chains cost the game thread ~530 ms a window (P0 ~300, P3 ~230), and the payloads ~380 ms of the worker's (w_bdraw,
w_native_dir). P3 is drawn in the game's order (translucent), so 0.0.44's grouping does not apply; but a cell's
texture packet is very often the one the cell before it ended with.

**What 0.0.59 does (natgrid.c, config `natgridmerge=`, host `KH1_HOST_NATGRIDMERGE`).** A replayed P2 / P3 cell's
batches are held as a run; its DIRECTs are compared with the last one handed on in the chain (the GS state the run is
drawn in): the same words are not handed on again and the batches join the run; other words hand the run on first.
The run also goes at kh1_natgrid_flush, which the walk now calls for every grid chain (before anything it walks, and at
the chain's end), and at 240 batches. The order of the batches and the state each is drawn in are the game's.

**Host (the Destiny Islands jump, 7,000 frames).** natgridmerge=0 / 1: the same 1,069,481 native runs and 28,314,316
triangles; 62,054 of 79,330 P3 cells joined to the run before (62,054 texture packets not handed again), 13,531 runs
where there were ~79,000; commands 1,161,882 -> 1,102,827; the GPU thread's map ops 117,309 -> 55,255.
natgrid_test checks P3 chains against the unmerged reference (the batches in the game's order, each in the
reference's state, the state left the same) and that packets are left out.

**The replay's parts, timed** (the `natgridmerge=` line: checks and hand-offs 1 cell in 4, x4; flushes and runs all).
On the host the checks (find, the cell's hash, ready, the key, the pinned entries, the texture packets' words, P3's
z-plane test) are the largest: ~533 ms against ~112 ms of hand-offs and ~150 ms of flushes and runs for 7,000 frames.
The Vita's numbers decide the next part (the checks once a chain instead of once a cell, where they can be).

### 0.0.59 on the Vita, main merged (0.0.60), the grid's checks prefetched (0.0.61)

**0.0.59 on the Vita** (the user's run, the same route; per picture in the landscape bins, as above):

| build | heavy windows | 280-400 P3 cells a picture | game | GS worker | GPU thread | recording |
|---|---|---|---|---|---|---|
| 0.0.55 | 15.7 pictures/s (27) | 15.8 | 57.3 | 49.9 | 61.9 | 61.4 |
| 0.0.59 | 16.6 pictures/s (35) | 15.4 | 58.8 | 50.6 | 55.4 | 54.0 |

- natgridmerge joins ~6,400-7,000 P3 cells a window to the run before (~3,100-3,400 runs where there were ~10,000):
  the GPU thread fell ~6 ms a picture. The game thread did not: it is the limit now (~59 ms a picture).
- The replay's parts on the Vita, a landscape window: **checks ~311 ms**, hand-offs ~86-89, flushes and runs 122-140;
  the grid chains P0 ~390-420 ms, P3 ~200. The checks are the cells' sampled hash (one qword in 8, 128 bytes apart),
  the texture packets' words and each batch's pinned entry (its number, live / inmap; P3's bounds): cache misses.
- natjc's 4 MiB was full in the larger views (4,087 KiB in use, ~130 ops a window with no room, drawn by the joins).

**What main brought (merged as 0.0.60, 11358c8)** and what it does for this plan:
- **gifref** (default on): GIF image blocks (renderer B's texture uploads, func_0015ff78) handed to the GS worker by
  reference, not copied into its ring. Destiny Islands' GIF walk is ~240 ms a window (2.9 M image qwords from that
  sender), so this is the game thread's share of item C, done. Traverse Town: game thread -55 ms a window, walk -100.
- **natvbpld** (default on): natvb's sampled hash and natone's entries prefetched. Traverse Town: renderer B's mesh
  walk -55 ms a window. Destiny Islands' renderer B mesh walk is ~270-290 ms a window, the same path.
- **Stage 8's sound** (sndneon, translated callbacks): the sound threads' time down by a third, on core 3: what item B's
  recording thread lost there.
- **The walk's counters** (`walk by kind`, `walk senders`, `walk phases`, `native ops on the gpu thread`): the next log
  splits the game thread and the GPU thread by kind without more code.
- The cutscene skip (Debug tab: Skip cutscenes) and the Gummi crash fix. Main's note on Traverse Town names the next
  GPU-thread step for renderer B: a kept chain's indices joined once (natjc's idea for renderer B's ops).
- Conflicts: dmawalk.c (our natgridref ng_direct kept, main's counters kept, the grid's time counted once), the
  movie skips (ours is `kh1_movie_skipall`; main's START skip is `kh1_movie_skip`), the menu (both in the Debug tab),
  the pads. Host: the same triangles; the selftest passes.

**0.0.61: the grid's checks prefetched** (natgrid.c, config `natgridpld=`, host `KH1_HOST_NATGRIDPLD`; default 1). As
natvbpld: the cell's sampled words four samples ahead (the first four at once), and before a pinned cell's checks every
batch entry's checked fields (natdraw.c `kh1_natvb0_prefetch`: live / inmap, the number, P3's bounds) and every texture
packet's words. Hints only: the words read and the answers are the same. natjc's memory is 8 MiB by default
(`natjcmb=`).

**The plan from here** (the three threads at ~51-59 ms a picture, 33 needed):
1. Game thread: the grid's checks (0.0.61), gifref and natvbpld (0.0.60); next, the checks once a chain where the
   chain did not change (a P0 chain is ~170 cells, the same ones while the camera holds), and renderer B's mesh walk.
2. GPU thread: renderer B's ops joined once (natjc for P18 / P11 runs: their matrices are per run, so the kept lists
   need their homes) and vitaGL's per-draw cost (item D).
3. GS worker: the image stream (item C's worker side: `gs blocks` ~480 ms, 3,800 of 3,900 pieces the same bytes).
4. Item B again once the three are near 33 ms, with the fixes listed under "A and B on the Vita".

### Item A, fourth: the cells' hash one frame in eight (0.0.62)

**0.0.60 / 0.0.61 on the Vita** (the user's runs; landscape bin 280-400 P3 cells a picture, ms a picture):

| build | heavy windows | game | GS worker | GPU thread | walks | grid P0 / P3 |
|---|---|---|---|---|---|---|
| 0.0.60 (main merged) | 16.5 pictures/s | 55.0 | 49.0 | 57.3 | 34.6 | 11.8 / 7.2 |
| 0.0.61 (natgridpld) | 17.7 pictures/s | 51.1 | 49.2 | 54.6 | 29.4 | 8.4 / 6.7 |

natgridpld took the grid's P0 ~3.4 ms a picture down; the checks' worst windows ~390 -> ~300 ms. The three threads are
at ~49-55 ms a picture; the GPU thread is the highest again.

**0.0.62 (natgrid.c, config `natgridhash=N`, host `KH1_HOST_NATGRIDHASH`; default 8).** A replayed cell's sampled hash
(the only check of the cell's words: its batches' entries are pinned and not hashed again) is taken one frame in N, the
cells in turn ((frame + the cell's slot) % N). Every frame, as before, for 60 frames after a room change
(host/null/room.c's count) or a disc read (main.c's count), and for a cell not yet found as recorded. The texture
packets' words and the pinned entries are still checked every replay. The risk: map words changed in place while the
game reads nothing and stays in its room would draw as they were for up to N - 1 frames; `natgridhash=1` is the old
rule. The `natgridhash=` line counts the hashes taken and left out.

**Also in 0.0.62:** the Debug tab's "3D internal resolution" (config.txt `rscale=`, from the next boot): Current, SD
448p (the PS2's rows, rscale 1), qHD 544p (the Vita's screen), HD 720p. docs/vita-build.md has the row.

### Item A, fifth: the grid checked once a chain, renderer B's joined draws kept (0.0.63)

**0.0.62 on the Vita.** Heavy windows 18.6 pictures/s (0.0.61: 17.7). The cells' hash left out 88 % of the time (e.g.
14,785 of 16,755 a window), but the grid's checks were still ~236 ms a landscape window, hand-offs ~106, flushes and
runs ~142; per picture the GPU thread ~55 ms, the game thread ~51, the GS worker ~49. The GPU thread's joins ~247 ms a
window, nearly all renderer B's runs now. The internal resolution (the Debug tab) changed nothing: the CPU threads are
the limit, not the GPU.

**Step 1 (natgrid.c, vu1.c; config `natgridchain=`, host `KH1_HOST_NATGRIDCHAIN`; default 1).**
- ready's work out of the VU's state (the matrix fold, F, the fog and scroll rows, and now P3's box-test matrix) once a
  chain: kh1_natgrid_flush, which the walk calls before anything it walks and at each chain's end, calls
  kh1_vu1_grid_unready.
- A pinned cell found whole (every entry live and findable) is trusted while natdraw.c's count of map entries taken out
  of the lookup (`kh1_natvb_map_drops`: vb_unmap of a VB0_PROG entry, every reset) is what it was: no entry check a
  batch. The texture packets' words and P2 / P3's z planes are still checked every replay.

**Step 2 (natgrid.c, same switch).** P0's flush: the DIRECTs' groups found by an open hash table stamped a flush (was a
walk over every DIRECT held, ~500 a landscape flush), and the batches put in their groups by counts in one pass (was a
pass over all of them a group).

**Step 3 (cmdbuf.c; config `natjcb=`, host `KH1_HOST_NATJCB`; default 1, 2 check mode).** A draw that starts with a
cached run looks up a kept list of runs that started with the same run (natjc's memory and rings, entries of kind 1).
While the runs that join it are the list's next ones, vb_join writes no index (the matrices still go into the uniform
ring). When the draw ends (the next command, kh1_cmd_frame): a whole match draws from the list (KH1Cmd.xi32 2, as
natjc's); a divergence or a shorter draw has the runs so far written into the ring as the joins would; a joined draw
not kept is kept. A list in use is not freed (its last frame is set when a draw starts following it).

**Host (the Destiny Islands jump, 7,000 frames, `KH1_HOST_SUBHASH=1`).** natgridchain / natjcb 0 / 0, 1 / 1 and 1 / 2:
the same 25,376 passes, 1,102,805 commands (454,908 draws), 1,069,480 native runs, 28,314,316 triangles and 13,966,787
texels. natgridchain: 113,418 of 113,747 cells replayed with no entry check. natjcb: 125,567 joined draws from kept
lists (497,434 runs with no index written), 323 lists kept, 0 diverged, 1 stopped short, check mode 0 differing; the
frame's vertex-ring bytes 347,074 -> 143,309 KiB (the submit hash differs for that, and is the same for natjcb 1 and 2).

### Step 4: the GS worker's same-bytes checks (0.0.64)

**0.0.63 on the Vita** (landscape bin 280-400 P3 cells a picture, ms a picture; 0.0.62 in brackets): 17.4 pictures/s
(17.2); GPU thread 52.9 (54.6), game 49.5 (51.2), GS worker 49.1 (48.8); walks 26.1 (30.4); grid P0 5.2 (7.7), P3 5.9
(7.4). The user reports 18-19 pictures/s in the landscape and the rest of the tutorial much lighter. A landscape
window: the grid's checks ~146-173 ms (~236), 15,800 of 16,100 cells with no entry check; natjcb 3,607 draws from kept
lists (16,321 runs), 80 diverged; the joins' time still ~235 ms (the vertex ring's index bytes were not most of it: the
tests, the batch key and each run's matrices into the uniform ring are); natjc 254 no room in 8 MiB.

**Where the GS worker's time is** (a landscape window, ~1,700 ms busy): `gs blocks` ~523 ms, of which IMAGE pieces
taken again as the same bytes ~4,500 of ~4,530: "other same bytes" ~33 MB in ~374 ms (kh1_gsmem_image_same: the source
compared with its copy, or hashed whole) and "from kept blocks" ~28 MB in ~143 ms (kb_try). The compare is NEON with
prefetches already (bytesame.h); it is memory bound (~64 MB read a window).

**0.0.64 (gsmem.c, config `imgtrust=N`, host `KH1_HOST_IMGTRUST`; default 8).** An upload into the same rectangle from
the same source (address and size) as the last one found the same whole is taken as the same with a sampled check
(one word in 64, its own hash) instead of the whole compare / hash; the whole check is made one frame in N (the
rectangles in turn), and every time for 60 frames after a room change, a disc read or a GS store into main memory
(gsimage.c: a capture's buffer is written then). New bytes (kh1_gsmem_image_kept) are checked whole once before they
are trusted. `kh1_gsmem_trust_bad` counts trusted uploads that the whole check then found changed: the log's
`imgtrust=` line shows whether any source changes in place without a load.

### Step 4 on the Vita: never taken in 0.0.64, fixed in 0.0.65; where the GPU thread's time is

**0.0.64 on the Vita** (two builds, the user's runs): `imgtrust=8: 0 uploads taken as the same by a sample, ~3,300 /
~10,000 checked whole` in every landscape window. The rule that every GS store into main memory restarts the 60 quiet
frames kept the trust off: Destiny Islands' sun (the lens flare reads the GS back, gsimage.c PlatGsExecStoreImage) stores
every frame. The host's jump has no such store, so the host took 96,706 uploads by trust (subhash the same). So the
GS worker's same-bytes work stayed ~510-550 ms a window, and the landscape bin stayed ~17.6 pictures/s (game 48.2, GS
worker 47.9, GPU thread 51.9 ms a picture).

**0.0.65.** A GS store records the main-memory range it wrote (gsmem.c `kh1_gsmem_stored`, a ring of 64); an upload
is not trusted when a store since its last whole check wrote any of its source (`stored_since`), and the stores no
longer touch the quiet frames. A source whose whole check finds it changed while nothing was loaded is never trusted
again (`tvol`). `kh1_gsmem_trust_bad` counts trusted sources the next whole check found changed (the host: 52 before
tvol, with the subhash the same in both runs).

**The GPU thread is the limit** (0.0.64, a landscape window, ~2,010 ms of recording ops on the thread): the frame's
submit (r_frame) ~1,380 ms, of it ~307 ms waiting at the frame's start for the GPU (37 waits), vitaGL's `draw` ~314 ms
for ~14,560 draws (~22 us a draw), transfers ~219, scenes ~76, the target uploads written by the CPU ~112, the CLUT
readbacks ~99; renderer B's payloads (r_nat_dir) ~630 ms. So:
- **vitaGL's per-draw cost (item D)**: ~430 draws a picture at ~22 us; renderer B's runs not joined "after another
  command" ~10,000 a window (a texture or state command between two parts).
- **The GPU itself** now holds the thread ~15 % of the window: the internal resolution (Debug tab) is worth
  measuring again from this build on.

### Item D, first: the native draws through the fork's packed draw (0.0.66)

**What a native draw cost** (0.0.64's landscape window: vitaGL's `draw` ~314 ms for ~14,560 draws, ~22 us each, and
the GPU thread the limit). With natvb each native draw's vertices start at another place in the arena, so:
- vitagl.c's `attributes()` set them again for nearly every draw (`vertex attributes 12,580 set, 1,984 kept`): up to
  11 glEnable / glDisableVertexAttribArray and 5 glVertexAttribPointer calls, each through vitaGL's checks;
- vitaGL (SAFE_DRAW=1, STRICT_DRAW_COMPLIANCE) then took each VBO attribute as a stream of its own: one
  sceGxmSetVertexStream an attribute, and the vertex program patched for that many streams.
SAFE_DRAW=0 with the layout cache was tried in 0.0.40 (slower, stretched triangles) and is not used.

**0.0.66.** The vitaGL fork has `vglDrawElementsPackedKH1(mode, count, type, index_offset, vertex_base)` (branch
`kh1-fastdraw`, b583a08, on d9bf1b6): the bound program's enabled attributes from one interleaved VBO, their offsets
inside the vertex as set with base 0; the draw passes the first vertex's byte offset and the indices' offset into the
bound element buffer. One stream, the vertex program by its layout (the patcher cache's MRU while the layout holds),
the fragment program, textures and uniforms as glDrawElements sets them; GL_FALSE (nothing drawn) when the state is not
that shape. vitagl.c (config `vgldirect=`, default 1) sets the attributes once at base 0 (attrcache keeps them) and
draws each native run with it, falling back to glDrawElements. The `vgldirect=` line counts both. Not checkable on the
host (the host has no vitaGL): the Vita run decides; `vgldirect=0` is 0.0.65's path.

### The plan for 30 in the Destiny Islands landscape, revised after main's merge (0.0.67)

**What merged (0.0.67).** origin/main to fdd634d: natbjoin (renderer B's natone chains drawn a chain at a time on
the GPU thread; Traverse Town GPU thread -4.5 % a picture, +3.6 % pictures/s), the VU0 effect builders as C (vu0r),
the worlds sweep and the motion-index fix (decomp pinned at kh1-decomp PR 250). Conflicts only in cmdbuf.h / cmdbuf.c
(main's kh1_cmd_native_bj beside natjc / natjcb; natbjoin's draws take the in_xj path, which natjcb does not follow).
vitaGL: the fork's master 0a7602f (our vglDrawElementsPackedKH1, PR #2, and upstream's NPOT YUV fix).

**Where the landscape stands** (0.0.64-0.0.65 on the Vita, ms a picture at ~17.5 pictures/s; 33 needed for 30):

| thread | ms a picture | its largest parts (ms a 2 s window) |
|---|---|---|
| GPU | ~52 | the frame's submit ~1,380 (of it ~300 waiting for the GPU; vitaGL's draws ~314 for ~14,500; transfers ~220; target uploads ~110; CLUT readbacks ~100), renderer B's recording ~630 |
| game | ~48 | the game's own code ~850-960, the walks ~850 (grid ~400, renderer B mesh ~230-290, other VIF1 ~100, GIF ~50) |
| GS worker | ~48 | same-bytes image checks ~520 (imgtrust: 0.0.65), w_block_ref ~500, w_block ~370, w_kick ~270, w_load ~190 |

**What this says about the plan.** It does not need to start over, but two things changed it:
1. **The game's own code is the game thread's floor.** ~850-960 ms a window is ~25 ms a picture of game logic (not the
   walks). With every walk at zero the game thread would still be ~25 ms; with the walks as they are it is ~48. So
   30 needs both: the walks halved (grid, renderer B mesh) and the game code itself cut (stage 9: NEON / C overrides of
   its hottest functions, ranked with pcprof on the Destiny Islands jump).
2. **The GPU itself shows up.** ~300 ms a window waiting at the frame's start (15 %): the GPU's own work (the map's
   translucent layers' overdraw, the slot capture and off-screen passes, the CPU-written target uploads) now bounds the
   GPU thread too. The internal resolution (Debug tab) is worth measuring again from 0.0.66 on.

**The order from here** (each with its own switch and a host check where the host can):
1. **GPU thread** (~52 -> ~40): vgldirect (0.0.66: no attribute calls a native draw, one stream); natbjoin's lists kept
   in natjc's GPU memory (xi32 2: no memcpy into the ring, r_nat_chain ~150 ms a window); vitaGL's uniform upload
   (the whole ~2 KB default buffer copied on every changed draw, ~8,800 a window): a fork call that writes only the
   rows a draw changed.
2. **GS worker** (~48 -> ~35): imgtrust (0.0.65); then the w_block_ref / w_block blocks of the same texture uploads
   (texture by source, not by bytes).
3. **Game thread** (~48 -> ~33): the walks (grid chain-level replay of the whole chain when its REF list repeats;
   renderer B's mesh walk); the game code (stage 9 with pcprof).
4. **GPU** (the ~300 ms of waits): resolution A/B, the slot capture / off-screen passes' cost, P3's overdraw.
5. **Item B again** once the three threads are near 35 ms (three ring slots, doubled frame copies, a core away from the
   sound).

Expected: 1 + 2 ~22-24 pictures/s in the landscape; 30 needs 3 and 4 as well.

**Open, ours (from main's worlds sweep): the Olympus arena he03 is tinted green on the Vita with natgrid on** (right
with natgrid=0 and in Vita3K; he03 is the first room in those routes with P2 / P3). To look at: the cells' F / fog for
an outdoor room (grid_f is the chain's, the cells' own I may differ), natvb3's fog row, a CLUT read as another's.
Reproduce: `PAD=tests/host/pads/he_vita.txt frames=14100 renderer=native fps=1 shot=13990,1,1`, then natgrid=0, and
natgrid3=0 / natgridmerge=0 / natgridchain=0 one at a time. 2026-11-10: looked at again ("he03, looked at again"
under "Playthrough status: Wonderland, ..."): the tint is a blend like fog, not a CLUT; the old natgrid=0 picture is
of another moment; 0.0.917 logs the fog inputs; the A/B commands are there (not run yet).

### 0.0.67 on the Vita: the Dive door's crash, the effects' cost; 0.0.68

**The crash (fixed in 0.0.68).** At the Dive's door (eventse/dh_003.dat loaded, frame ~17,580) the main thread
stopped with a data abort (0x30004) at pc 0x811b8e08: `vr_sd64` (host/port/vu0r_ops.h) in `kh1_vu0r_func_001afac0`,
the translated VU0 builder (main's vu0r, 0.0.51), storing to 0xa1812cb0. The builder ORs 0x20000000 into a game
pointer for the EE's uncached mirror of the same RAM (`r2 = 0x20000000; r4 = r3 | r2`, then stores at r4); on the
Vita the game's memory is the user range below 0xA0000000, so 0x81812cb0 became the unmapped 0xa1812cb0. The same
class of fault as kh1-decomp PR 250's motion tables. 0.0.68: on the Vita (KH1_VITA) `VR_P` takes bit 29 off a pointer
in 0xA0000000 - 0xBFFFFFFF (the mirror of the game's 0x81-0x9F range); the host is unchanged. The constant is not
dropped in the translator: elsewhere 0x20000000 is a DMA tag or a value's high word. (Read from the psp2core dump: a
gzip'd ELF core, THREAD_INFO / THREAD_REG_INFO notes; the runtime pc was 0x3c000 above build/work/vita/kh1.elf's.)

**The effects' cost (main's VU0 builders draw what the stubs did not).** The same Dive frames (12,700-13,700) on
0.0.64 (stubs) and 0.0.67 (vu0r=0xff): 30 pictures/s against 14-17, and **the GPU thread waiting for the GPU itself
~1,100-1,500 ms a window** (0.0.64: ~0-75) with ~70-110 draws a picture and fewer triangles. func_001ab0e0 (a ppp
model builder) runs ~1,300-1,800 times a window there, with ~4,000 scratchpad copies (~7 MB). So the effects are the
GPU's fill (large blended sprites drawn over each other through the GS path), not the CPU: the game thread is
~1.0-1.7 s, the GS worker ~0.6-0.9, the GPU thread ~0.5-1.0 of each window.

0.0.68 measures it: `fillstat=` (cmdbuf.c) adds up the GS path's draws' bounding boxes a window (blended apart).
What to do with that number, in order:
1. A/B on the Vita: `vu0r=` bits (0x01 ab0e0 off, the rest on) and the internal resolution (rscale 0.75 / 1): if the
   GPU waits scale with the pixels, the effects are fill-bound.
2. Fill-bound effects: draw them in a smaller off-screen target (half resolution) and composite once; or merge the
   sprites of one emitter into one draw with additive blending kept; or cap overlapping full-screen layers. Each is a
   look change to check against Vita3K's picture.
3. CPU side, if the game thread grows with them: the translated builders' VU0 ops (vu_* on the PlatVu0 register file,
   one call an op) inlined and in NEON, and the scratchpad copies by reference (as gifref does for GIF images).

**natbjk (0.0.68, cmdbuf.c / pipes.c; config `natbjk=`, host `KH1_HOST_NATBJK`; default 1).** natbjoin's chain entry
also writes its joined 32-bit indices once into natjc's GPU memory (`kh1_cmd_jc_put`, entries of kind 2, out of the
lookup); each repeat draws the chain's parts from there (KH1Cmd.xi32 2, `kh1_cmd_native_bjk`) instead of copying them
into the ring. The copy lives while a draw read it within 4 frames (`kh1_cmd_jc_live`); when it was taken back it is
written again, and the ring copy stays the fallback. 0.0.67's host jump had the vertex ring at 350 MB over 7,000 frames
again (natbjoin's memcpy), against natjcb's 143 MB in 0.0.66.

### The hardware-level performance plan (after 0.0.68's Vita run)

**0.0.68 on the Vita, Destiny Islands' landscape** (the user's run, 589 windows; ms a picture). With the effects main's
VU0 builders now draw, the landscape fell from 0.0.64's ~17.6 to ~13-15 pictures/s:

| landscape windows | pictures/s | game's own code | game thread | GS worker | GPU thread | b8198 calls | fill (M px a window) |
|---|---|---|---|---|---|---|---|
| few effects (44) | 22.4 | 26.0 | 36.7 | 26.8 | 29.9 | ~0 | 131 |
| many effects (50) | 15.0 | 41.6 | 63.0 | 59.9 | 57.3 | ~108 | 69 |

The particles and trails (src/ppp: pppKeShpTail's func_001b8198, the model builder func_001b3870) nearly double every
thread, and not by fill (the GPU waits ~34 ms a window there). The path is the emulated one, paid per particle object:
- **game thread:** the builders, translated VU0 macro code (one C call an op on the PlatVu0 register file), then
  func_00181b30 sends **one GIF DMA a particle object** (~6,400 a window, ~250 a picture, ~0.8 KB each);
- **GS worker:** each send parsed register by register (func_00181b30's blocks ~305 ms a window);
- **GPU thread:** the GS path's primitives recorded and batched (r_prim ~250 ms a window).
Beside them, the texture stream is still the worker's largest item: renderer B's uploads (func_0015ff78, ~2.6 M image
qwords a window) ~463 ms of w_block, of it ~240 ms comparing bytes that did not change. In every world the same
paths run (main's sweep: the GPU thread the limit everywhere), so what follows is not an island fix.

**How the hardware should be used** (what every step below follows):
- **CPU (4 Cortex-A9, NEON):** no per-item emulation on the hot paths: a draw, a particle or a texture costs one
  native operation with its data already in the GPU's form; vector math in NEON registers, not a register file in
  memory; per-frame work replaced by "kept from last frame, checked cheaply" (natvb, natgrid, natjc, imgtrust).
- **Memory:** GPU-visible memory is uncached for the CPU: write it in long sequential runs (one copy, NEON-wide),
  never read it back on a hot path (natvbixm's mirror); keep the hot tables compact and prefetched (natgridpld,
  natvbpld); GPU-read buffers that do not change (natvb's arena, natjc's lists, textures) are the ones worth placing in
  CDRAM, the per-frame rings stay where the CPU writes fastest.
- **GPU (tile-based):** few draws with few state changes (vitaGL's per-draw cost is CPU), few scene breaks (each loads
  and stores the tiles), overdraw of blended layers kept in check.
- **Cores:** the game, the GS worker and the GPU thread each on a core; the fourth (the sound's, ~25 % busy) takes
  work that is independent of the frame's order.

**The plan, in order of what it takes off the three threads:**
1. **The ppp particles native.** (a) One DMA send for all of a frame's particle packets (func_00181b30 sends each
   object's; the chain kept in order), so the walk, the worker op and the sync are paid once; (b) the GS worker reads
   those packets' PACKED vertex streams in bulk (as the VU1 kicks' fast path) or, better, the particles become a
   native op: their vertices converted once into the GPU's form and drawn per texture / blend state; (c) the builders'
   VU0 ops inlined and in NEON (vu0r_ops.h: a float32x4 per VF register, no call an op), their scratchpad copies by
   reference. Expected in effect-heavy windows: game -10 to -15 ms, worker -10 to -15, GPU thread -10 to -15.
   **0.0.71, experimental:** ordered owned GIF batches scoped to `func_00181b30`, plus bulk PACKED
   ST/RGBAQ/XYZ2 decode. Default 0 in 0.0.71; **default 1 from 0.0.72**, with `pppnative=0` for comparisons.
   The original builders remain; native GPU vertex storage and NEON builder math are pending.
   See [implementation and validation](ppp-native.md).
   The estimates above have not been measured for this implementation.
   **0.0.93 (`ppp-native`, below):** the particles' vertices of several a GIF loop in bulk (`gifbulk=`), the
   builders' VU0 ops inline and in NEON (`vu0rfast=`), the host's uncached-mirror stop fixed.
2. **The texture stream by source (item C).** Renderer B's textures uploaded every frame from the same EE memory:
   a texture kept by its source (address, size, imgtrust's sample) and its GS destination, uploaded to the GPU once;
   the GS memory model written only when something reads it back. The worker's ~460 ms a window is the target.
3. **The GPU thread's submit (item D continued, in the vitaGL fork).** Only the uniform rows a draw changed (the
   default buffer is copied whole, ~2 KB, on ~7,700 draws a window), the GS path's primitives batched before the
   recorder, fewer texture / program switches; then a native submit of a command segment in one fork call.
   **0.0.96 (`gpu-submit`, below):** `unirows=` (only the uniform rows a native draw reads, a new fork call),
   `primbulk=` (the GS path's primitives of an op joined in bulk: the host's recording -26 %, the same submit hash),
   `texpcache=` (no texture-mode calls when they are already set). The Vita's A/B is pending.
4. **The game's own code (stage 9).** ~26 ms a picture without effects is the game thread's floor: pcprof on the
   Destiny Islands jump, the hottest functions as NEON / C overrides (matrix and vector math first), compiler flags
   per unit (the game's optimisation level, inlining).
5. **The fourth core and item B.** Once 1-3 bring the threads near 35 ms: item B (recording beside the submit) with
   its fixes, or the worker's image checks moved to the fourth core.
6. **The GPU's own time** (the Dive's effect scenes, ~1.4 s a window waiting for the GPU): fillstat's numbers, the
   resolution A/B, and if fill-bound, the effects drawn at half resolution or merged per emitter.
   **0.0.97 (`gpu-fill`, [gpu-fill.md](gpu-fill.md)):** 0.0.93's fights log puts the waits on the *blended* fill
   (~1 s a window at ~300 M px blended in the stations, none at 2.8 G px mostly opaque), at only ~190 M blended
   pixels a second: each pixel is expensive (the shaders' exact GS steps, ~20 vector statements, and a dependent
   texel read). `fastfs=` (default 2): the fragment shaders' fast form, the same formulas without the rounding steps
   and the texel read straight from the interpolated coordinate (80 % of the Dive's draws); a colour within a few
   steps of 255 (host check, Vita3K captures). The Vita A/B (0.0.972): the Destiny Islands landscape from 26.8
   to **30.0** pictures/s (waits 36 % to 1.2 %); the fights' waits 24.8 % to 6.6 % (`rscale=0.75` alone: 4.4 %);
   the finishers ~15 to ~21 pictures/s but still ~1 s a window waiting at ~1 G blended pixels. `fastfs=2` beats
   `fastfs=1` in the heaviest stretch (22 % against 50 % waits), so the direct read counts too. Left for the
   finishers: the options that change the picture (half-resolution effects, merged emitters).

Expected: 1 + 2 bring the landscape with effects from ~15 to ~20-22 pictures/s; 3 + 4 to ~25-27; 5 + 6 toward 30.
Each step keeps its own switch and its host check (the same triangles / submit hash) before it reaches the Vita.

### Plan item 1 continued: the particles' vertices in bulk, the builders' VU0 ops in NEON (0.0.93, `ppp-native`)

Built on ggdrn's `feat/NEON_WORKER_GS` (0.0.73-0.0.75: PPP's ordered batches, `pppnative=`, and the bulk decoder of
PACKED `[ST, RGBAQ, XYZ2]`); merges after his PR. Three switches, each off giving the 0.0.75 path:

| config (host env) | default | what |
|---|---|---|
| `gifbulk=` (`KH1_HOST_GIFBULK`) | 1 | the GS worker's bulk vertex decoders take PACKED tags of any number of `[ST, RGBAQ, XYZF2]` (or, in PPP's batches, XYZ2) triples a loop, after any registers (A+D, TEX0) taken one by one; before, only a loop of exactly one triple |
| `vu0rfast=` (`KH1_HOST_VU0RFAST`) | 1 | the seven VU0 builders' translation a second time (host/port/vu0r_fast.c) with vu0r_ops.h's ops forced inline and, on ARM, the FMAC / FTOI / ITOF / CLIPW / MOVE ops as NEON on PlatVu0's registers |
| `pppstrip=` (`KH1_HOST_PPPSTRIP`) | 1 | PACKED XYZ2 TRISTRIPs through the worker's strip path (gs_strip, one op a strip, as the VU1 kicks' XYZF2 since session 151); no route here sends any (below) |

**(b) What the particles' packets are.** 0.0.75's bulk XYZ2 decoder never ran: a census of the GIF tags in PPP's batches
(the Dive's fights, fight_en.txt to 18,000, ARM build) shows the builders write `[ST, RGBAQ, XYZF2]`, three a loop
(TRIANGLE, nreg 9) or four (TRISTRIP, nreg 12), often after three A+D or a TEX0 (nreg 15, 12, 14), up to ~7 loops a
tag, while both bulk decoders (session 147's XYZF2 and 0.0.75's XYZ2) took only a loop of one triple. So every particle
vertex went through gif_qword register by register (a switch, the value list, kh1_gs_packed a register). With
`gifbulk=1` a tag whose loop ends in triples of one kind is decoded a vertex run at a time by kh1_gs_packed_stq_xyzf,
which already hands a TRISTRIP's vertices to the GPU thread as one strip op (gs_strip) and a TRIANGLE's through the
per-kick fast path; the registers before the first triple, and a block that ends inside a vertex, still go one by one.
Fights to 18,000: 4.37 M particle vertices in bulk (none before): 3.35 M of tags made only of triples, 1.02 M after a
prefix. That is the "read in bulk" half of (b); the "native op" half (vertices converted once into KH1GpuVert by the
game thread and drawn per texture / blend) is not done: the strip op is already one conversion of a strip's
vertices on the GPU thread, and how much of the worker / GPU thread's time is left there is for the Vita to say.

**(c) The builders' ops.** The Vita's ELF had vu_fmac (1.2 KB, a switch and two four-lane loops), vu_ftoi, vu_itof,
vu_clipw and vu_move out of line: each of the ~1,600 FMACs, ~600 FTOI / ITOF and ~230 CLIPW in the builders a call
with constant arguments. vu0r_fast.c compiles the same translation with `KH1_VU0R_FAST`: every op `always_inline`
(the switches fold), and on ARM four NEON lanes: vaddq / vsubq / vmulq (MADD / MSUB as a multiply then an add, two
roundings, as the scalar form), MAX / MINI as a compare and select (the scalar form's choice on equal or unordered
operands, not vmax / vmin, which differ on ±0), FTOI / ITOF by vcvtq (saturating, NaN to 0, as the VFP's), CLIPW's
six judgments as two compares; the registers read and written as plain 4-byte-aligned vectors (not vld1q / vst1q,
which gcc's alias analysis does not see through: ~25 % fewer reloads), MAC flags (the few FMACs a cfc2 reads) through
the scalar vu_flags. Two things found on the way:
- **gcc 15 does `vcgtq_f32` / `vcltq_f32` as four scalar compares** (vcmpe + vmrs + a mask through the stack) unless
  -funsafe-math-optimizations is on (NEON's flush to zero is not IEEE); vaddq / vmulq / vcvtq / vbslq stay NEON. The
  ops use `vcgt.f32` by inline asm. host/ovr/forms.h (the clip codes) and host/port/vu1.c use vcgtq_f32 too: told to
  the stage 9 round 3 session.
- **Exactness rests on the Vita's flush-to-zero** (FPSCR.FZ, host/vita/main.c): NEON always flushes, and with FZ the
  VFP does the same. tests/host/vu0r_ops_test.c (port_selftest.sh, x86 and qemu-arm) runs every FMAC op, field mask,
  broadcast and destination, the MAC flags, OPMULA / OPMSUB, MOVE / MR32, FTOI / ITOF at the four scales and CLIPW on
  random register files (±0, denormals, the largest floats, overflowing sums, signed integers for ITOF): 1,148,000
  checks, 0 bits differ; without FZ 107,771 differ, with vmaxq for MAX 26,475. NaN operands are left out: NEON's
  result is the default NaN where the VFP passes the operand's (the VU makes none; the builders do arithmetic only on
  converted values).

Code: b3870 52 KB inline (31 KB plus the calls before), the seven ~240 KB together; vu0r_fast.c takes ~4 minutes to
compile. The scratchpad copies (channel 8) are not by reference yet: in the fights and the Destiny Islands jump the
builders that use them (ab0e0 / ae010 / afac0 / b1ab8) hardly run; b3870 / b6910 / b8198, the ones that do, send
from the scratchpad, and 0.0.75's batches already own that data with one copy.

**The host faults.** Both were the uncached-mirror class or already gone:
- *The x86 host's di_start stop at ~26,200 (vr_sd64)*: afac0 / b1ab8's `lw +820; lui 0x2000; or; sq (r4)` writes
  through the EE's uncached mirror of the same RAM. 0.0.68 took bit 29 off such pointers on the Vita only (VR_P); the
  host's game memory can sit anywhere, so the address with the bit was unmapped. The translator now marks exactly
  those ORs (a `lui 0x2000` feeding an `or` whose result is a load / store base within a few instructions: 4 sites,
  afac0 and b1ab8 twice each; the other 0x20000000s are DMA tags) as `VR_UNC(bit)`: the bit on the Vita (VR_P still
  strips it, the same output as 0.0.68), nothing on the host. The ARM build runs di_start.txt to 27,000 clean;
  afac0's first calls on that route are in the window ending at 26,400.
- *The ARM build's fault in b3870 (vu_lq reading 0xa69c880, gbx_en 2,638 / fight_en 5,225)*: gone with ggdrn's
  descriptor alignment (1988e7b4, vu0r_params.h: the five LQ copies of the model descriptor read 16-byte-rounded
  addresses of an 8-byte-aligned C struct). Fights to 18,000 and Traverse Town to 10,100 with b3870 on: clean.

**Host checks** (the ARM build under qemu-arm, `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50
KH1_HOST_QUIET=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, plus the new `KH1_HOST_VU0RCHECK=50`: an FNV of every builder's
packet bytes and the VU0 registers it leaves, and of PPP's batches' GIF streams, every 50 frames; the packets' DMA
tags hold addresses, so it compares runs of one binary). All three switches 0 against the defaults:

| route | frames | GS digests | builder digests |
|---|---|---|---|
| fight_en.txt (the Dive's fights) | 18,000 | 360 / 360 the same (and against the final build's) | 360 / 360 the same (one binary) |
| gbx_en.txt (Traverse Town) | 10,100 | 202 / 202 the same | 202 / 202 the same |
| di_start.txt (to the Destiny Islands room) | 27,000 | clean (defaults only) | |

tests/host/ppp_render_test.c (port_selftest.sh) now also sends packets of three and four vertices a loop, with one
to three A+D before them, some split into two DMA blocks inside a loop and a vertex, and PPP's XYZ2 strips through
a strip hook: the walk with `gifbulk` 0 against 1, and against the batches, vertex for vertex. Broken on purpose
(no stop at the loop's end, bulk from inside a vertex, the XYZ2 strip's fog): each caught.

tests/port_selftest.sh passes in the kh1-host-tc image (its ps2mc_test fails there before and after these changes,
on files they do not touch; that image has no ARM tools, so the NEON half of vu0r_ops_test was run in kh1-armx).

**VPK 0.0.93** (build/VPK/KH-Vita-0.0.93.vpk, vitaGL 0a7602f, the branch's pin). Its link first failed on this
worktree's older vitaGL checkout (no vglDrawElementsPackedKH1); after `make deps` at the pin the package was linked
from that build's objects with only host/port/ppp.c recompiled (a host-only change), not a second 42-minute build.

**Vita3K** (0.0.93, magic_vita.txt to 6,000 in End of the World, `renderer=native fps=1`, the defaults against
`vu0rfast=0 gifbulk=0 pppstrip=0`): both reach `6000 frames: stop` with 0 bad DMA sends; the trails, smoke and
sparkles look the same; with the defaults ~93,000 particle vertices a window go in bulk, b8198 ~20,500 calls and b3870
~420 a window. Vita3K's milliseconds are its JIT's, not the A9's, so no speed is read from them.

**On the Vita: not run yet.** The measurement this item asks for (`fillstat=` and the window lines: game thread, GS
worker, GPU thread, b3870 / b8198 scopes, in the Dive's fights, Traverse Town and the Destiny Islands jump) is pairs
of 0.0.93 runs with `vu0rfast=0 gifbulk=0 pppstrip=0` and with the defaults, on the same view. Expected where the
effects are dense: the game thread's builder scopes (0.0.75: b3870 ~17 ms, b8198 ~5 ms a picture) well down, the GS
worker's PPP blocks down (no register-by-register decode of the particles), the GPU thread's r_prim down for the
TRISTRIPs (strip ops). Not measured.

Next, if the Vita shows the builders still heavy: the VF registers as locals of the translated functions (now each op
stores its result to PlatVu0 and the next reloads it), then the game thread's integer side (each EE register a u64
pair). If the GPU thread's particle draws are: the native vertex arena (part (b)'s second half).

### Plan item 3: the GPU thread's per-draw cost (0.0.96, `gpu-submit`)

Item 3 of "The hardware-level performance plan" (item D, order 1 of "The plan for 30 in the Destiny Islands
landscape"). Three switches, each on by default, each 0 giving 0.0.95's path:

| config (host env) | default | what |
|---|---|---|
| `unirows=` | 1 | a native draw names the `u_m` rows it reads (`u_m[4 mlo .. 4 nmat)`) with the vitaGL fork's new `vglVertexUniformRowsKH1`; vitaGL's upload, when the draw makes one, copies those rows into the draw's uniform buffer instead of the whole default buffer (`u_m[128]`, 2 KiB) |
| `primbulk=` (`KH1_HOST_PRIMBULK`) | 1 | the GS path's primitives of one recording op (pipes.c r_prim / r_strip) join the open draw in bulk once the batcher would only join them: one ring copy, the counts once, no key, signature or event a primitive |
| `texpcache=` | 1 | SET_TEXTURE skips its four `glTexParameteri` when the texture already has the same filter and wrap modes |

**What the 0.0.918 log said** (Traverse Town, the Vita, a 2 s window): the draw op 306 ms for 16,891 draws (~18 us
each); 9,043 of them made vitaGL copy uniforms (a program switch or a set uniform; the port's dedup keeps the rest);
the texture op 40 ms for 5,329 (~7.5 us each).

**unirows (the vitaGL fork, branch `kh1-gpu-submit`, 3d99a46).** vitaGL's `upload_uniforms()` reserved a fresh
default vertex buffer and copied the program's whole CPU-side buffer into it at every draw after a glUniform or a
glUseProgram. The native programs' vertex buffer is `u_m[128]` only (shadergen.c), and a native draw reads its own
matrix slots, `u_m[4 mlo .. 4 nmat)` (cmdbuf.c: the slots below `mlo` are zeroed and never read; gxm.c, the direct
GXM reference backend, already writes exactly those rows a draw). `vglVertexUniformRowsKH1(location, rows)` names them
for the next draw: its upload copies that range only (the rest of the reserved buffer is never read by it). The partly
filled buffer stays bound for the draws after it that set no uniform (matdedup's kept matrices), so the fork copies
again when such a draw reads rows outside the ones it holds, or names none (`kh1_vrow_stale`). The fragment buffer
(the four `u_*` float4s) is copied as before. The fork counts the partial uploads and their bytes; the log line
`unirows=` shows them. Not checkable on the host (no vitaGL there): Vita3K's picture and the Vita decide.

**primbulk.** The recording queue joins consecutive GS-path primitives with the same PRIM and vertex count into one
op, but r_prim / r_strip still handed them to the recorder one at a time: per primitive a batch key (a ~200-byte
struct built and compared), an FNV signature of its GS vertices, the batcher's column-group logic, an event and a
ring allocation. Once the batcher is recording a column group that can no longer merge (32 primitives in, or one
sampling its own target) under the same key and scissor (`kh1_batch_steady`), every further primitive of the op
does nothing but join the open batch; from there the op's GPU vertices are gathered (504 at a time) and joined with
`kh1_cmd_prims_put` (one ring copy, the pass flags, fillstat and the wide view's s as `prim()` does a primitive).
If the ring cannot hold them, they go one at a time as before. r_prim's vertex context is made once an op.
Checked by tests/host/primbulk_test.c (in port_selftest.sh): ops of up to 400 sprites, triangles, strips (IIP 0
too), column scissors and alternating textures, every frame's draws, vertex bytes, pass flags and counts hashed:
the same hashes with primbulk 0 and 1 (the bulk path took 2,343 of the 3,797 primitives); batch_test and
cmdbuf_test pass with both, with the same output.

**texpcache.** vitaGL resets a texture's filter and wrap bits only when the texture is made (vglInitLinearTexture,
without reapplying `tex->min_filter`); the port binds only textures it made (texture_store, target_make), so a
4,096-entry table by GL id keeps the modes last set and is cleared for an id at its glGenTextures.

**Host check (primbulk).** The x86 host runner (kh1fast VM, qemu-i386), the Dive with dive_en.txt to frame 14,000,
`KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=250 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1
KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_CLOCK=1 KH1_HOST_SUBHASH=1`, `KH1_HOST_PRIMBULK` 1 and 0
side by side in one container:

| run | subhash (the submit stand-in) | primitives in bulk | recording on the GPU frame's thread | submits |
|---|---|---|---|---|
| primbulk=1 | 14,000 frames (8,513 drawn), 32,052 passes, 1,398,138 commands (358,200 draws), 2,510,815 KiB of vertices, `0c9ca8e6` | 19,627,577 in 1,972,367 puts | 281.8 s | 35.8 s |
| primbulk=0 | the same counts, `0c9ca8e6` | 0 | 382.0 s | 34.9 s |

The same frames handed to the submit, and the recording -26 % (qemu's times: the ratio, not the milliseconds, is
what carries over). unirows and texpcache are vitagl.c's and the fork's (no vitaGL on the host).

**Vita3K** (0.0.960, dive_en.txt to 14,000, defaults against `unirows=0 primbulk=0 texpcache=0`): both runs reach the
end with the right pictures (the stained-glass floor, the skinned Sora and the Heartless with their matrices from
partial uploads). The counters per 2 s window in the Dive: `unirows=1: ~4,700-5,100 native draws named their rows,
~4,700-4,900 uploads copied only those (~4.8-5.1 MiB)`, about 1 KiB an upload instead of 2 KiB (joined draws carry
many matrices: the saving is about half the copy, not 15 / 16 of it); `primbulk=1: ~4,600-5,200 GS path primitives
joined in bulk` a window; `texpcache=1: modes set 22-63, kept ~3,300-3,500` (99 % of the binds). Vita3K's times are
not used: the Mac's load average was 27-36 during both runs (the host check above ran beside them), and Vita3K's
GPU calls are not the hardware's.

**The Vita** (2026-11-11, VPK 0.0.961 against itself, `build/hwab.sh`: hw_run.sh, `renderer=native fps=1`, one run
each way; Traverse Town with tt_vita.txt to frame 7,000, the Destiny Islands landscape with `distart=1` to 12,000; off
= `unirows=0 primbulk=0 texpcache=0`). All four runs reached `frames=`. The figures are the sums of every window's
log lines (85-86 windows in Traverse Town, 112 in the landscape):

| run | GPU thread a window | draw op (us a draw) | texture op | recording (all windows) | GPU waits (all windows) |
|---|---|---|---|---|---|
| Traverse Town, on | 1,027 ms | 12,008 ms / 709,110 (16.9) | 3,827 ms | 39.4 s | 40.9 s |
| Traverse Town, off | 1,089 ms | 13,017 ms / 716,804 (18.2) | 4,117 ms | 47.1 s | 39.1 s |
| landscape, on | 959 ms | 17,104 ms / 828,159 (20.7) | 2,470 ms | 41.2 s | 84.0 s |
| landscape, off | 970 ms | 18,211 ms / 823,753 (22.1) | 2,654 ms | 41.5 s | 82.8 s |

- **Traverse Town: the GPU thread -6 %** (62 ms a window). The draw op is 7 % cheaper a draw (unirows: ~5,700-6,000
  uploads a window copied only their rows, ~0.75 KiB each instead of 2 KiB), the texture op 7 % (texpcache: ~90 %
  of the binds kept their modes), and the recording 16 % (primbulk: 47,865 GS path primitives in 2,385 puts over the
  run, the town's effects).
- **The landscape: the GPU thread -1 %.** The draw op is again 6 % cheaper a draw and the texture op 7 %, but the
  thread spends ~750 ms a window waiting for the GPU itself (GPU waits above), so the CPU it saves goes into the wait.
  primbulk joined nothing there (no GS path op got past the batcher's steady check). The landscape is GPU-bound: its
  next step is fewer or cheaper fragments, not a cheaper submit.
- One run each way: differences of a few per cent are near the run-to-run spread; Traverse Town's draw op, texture
  op and recording all move the same way the counters predict. No fight was run (kept to four runs).

**Not done (item 3's rest).** Sorting draws by texture / program within what the order allows was not attempted:
the Traverse Town log has programs at 10 ms and textures at 40 ms a window against the draw op's 306, so the draw
op itself (vitaGL's per-draw state and sceGxmDraw, ~18 us) is the target, and that is the native submit of a command
segment in one fork call (vglDrawElementsPackedKH1 extended to take a run of draws with their stream bases and uniform
rows, the program / texture / fragment state set once). The Vita's numbers above keep it worth doing where the GPU
thread is the limit (Traverse Town: the draw op is still ~17 us a draw, ~140 ms a window), not in the landscape.

### Stage 6: renderer A's objects, profiled; their textures by reference (p2ref, 0.0.94, config.txt `p2ref=`)

**The profile first** (ms a 2 s window on Shay's Vita, averaged over each stretch's watchdog windows from the latest logs
with `walk by kind` / `walk senders`: stage4-texsrc's 0.0.921 Dive run and vu0-effects' 0.0.51 Traverse Town shop run;
there was no recent Destiny Islands log with these lines):

| stretch | grid | renderer B (header + program + mesh) | other VIF1 | of it, the draw list's node sends | GIF |
|---|---|---|---|---|---|
| Dive map 4,200-6,600 | 31 | 12 + 16 + 109 | 165 (VU1 35) | 151 (VU1 27), 13.7 MB, 11.7 MB of it DIRECT | 63 |
| Dive fights 10,000-11,500 | 6 | 14 + 16 + 140 | 82 (VU1 18) | 75 (VU1 14), 7.4 MB, 6.3 MB DIRECT | 95 |
| Traverse Town 8,100-9,000 | 167 + 40 | 33 + 33 + 259 | 82 (VU1 29) | 51 (VU1 7), 5.2 MB, 4.6 MB DIRECT | 60 |

(The draw list's node send is dmapool.c func_00106b98, the interrupt callback that sends a node's chain; the P1 shadows
are shadow.c's two senders, ~29 ms in Traverse Town and ~11 in the Dive.)

**What the object chains are** (host, `KH1_HOST_CHAINLOG=F0:F1`, a new diagnostic printing every VIF1 chain that is
neither the grid's nor renderer B's, tag by tag, with its DIRECTs; dive_en.txt frame 4,601, shop_en.txt frame 9,001).
They are renderer-spec 2.1's per-object chain: REF the program (MPG, 188-235 qw), REF 9 qw (the object's matrix), REF
42 qw (the projection and the init MSCAL), REF 2 qw (the model header's tag), then **one REF into the model file of
2,600-7,800 qw**, and END. That last block carries the object's textures inline: for each, a 5 qw DIRECT (TRXPOS / TRXREG
/ TRXDIR), a DIRECT of **1,025, 2,049 or 4,097 qw (the IMAGE tag and 1, 2 or 4 K qw of CT32 pixels)**, a 65 qw CLUT and a
4 qw DIRECT, then the mesh's batches. The P1 shadows are a set-up chain (the same first four REFs) and an END block of
36-120 qw sent on its own.

So in the Dive's map ~85 % of the object chains' bytes are texture pixels, which the walk copied qword by qword into the
GS worker's ring (direct_qwords: a skim and a copy). The batches are already natvb hits (stage 1): VU1's share is 27 ms of
the 151. Handing the batches over as native calls (natcall's shape for renderer A) would save part of ~30 ms in the Dive
and ~10 in Traverse Town; the copy is the larger part. Renderer B's mesh walk (natone's hand-overs) stays the largest walk
in Traverse Town and the Destiny Islands landscape: see "What is left" below.

**p2ref** (dmawalk.c `direct_run`, `w_qwords_p2ref`; config.txt `p2ref=`, host `KH1_HOST_P2REF`; 1 the default). In a
DIRECT's data from a REF / REFS / REFE tag whose words are the game image's (the walk's `where`, as gifref), the IMAGE
pixels go to the GS worker as a pointer and a length: the walk skims the GIF tags (copied as before, joined into the PATH2
stream), and each run of pixels of at least 16 qw becomes one op that runs w_qwords on those words. The worker's work,
the GS model and the GPU's input are the same; a packet whose pixels are in one block reaches img_piece whole (as p2join
makes it), so the same-bytes and kept-block paths apply as before. Copied as before: the tags and A+D data, runs under
16 qw, data under CNT / NEXT tags or outside the game image, natgrid's recording (its own `natgridref` path), and the
queue off. The words must not change before the worker reads them: as gifref, the vblank keeps at most the frame before
in flight, and a model's texture pixels change only when a load replaces the model. `p2ref=2` is the check mode: each run
hashed when put and again when the worker reads it, the watchdog's `p2ref=` line counting the differences. `p2ref=0` is
the copy.

**Checked.**
- Vita3K, VPK 0.0.940, dive_en.txt to 6,600, `p2ref=2`: 14,568 pixel runs (~12-20 MB a window in the map) handed over by
  reference, **0 changed** before the worker read them, 0 bad DMA sends.
- Vita3K, p2ref 0 / 1 (the same route): the same traffic (13,640 / 13,650 KiB DIRECT a window), the pictures at 4,600 and
  5,400 right in both (Vita3K's frame timing differs between runs, so not the same moment). The node send's walk on the
  M3 dynarec: 40 -> 22 ms a window, its non-VU part 25 -> 10 (indicative only).
- **Texsrc composes with it** (0.0.941, after merging stage 4's texsrc): the worker op sets dmawalk.c's `blk_by_ref`
  around its w_qwords, so with `texsrc=1` an IMAGE packet whose pixels came by reference is bound to its source as
  w_block_ref's blocks are, and stage 4's "PATH2's streams cannot be bound yet" is closed for the object textures. Vita3K,
  dive_en.txt 4,200-6,600, `texsrc=2`: **2,083 uploads bound a window with `p2ref=2`, 1,499 with `p2ref=0`** (~585 a
  window more, the objects' textures); texsrc's check compared ~1,016-1,020 textures a window decoded from their source
  with GS memory's decode, **0 differ**, and p2ref's check 14,836 runs, 0 changed; 0 bad DMA sends.
- Host (gxmcheck, `KH1_HOST_P2REF=1 KH1_HOST_TEXSRC=2`, dive_en.txt to 6,600): 15,022 pixel runs (377 MB) by
  reference; texsrc's check **23,529 textures, 0 differ** from GS memory's decode.
- Host picture hashes (gxmcheck, `KH1_HOST_GXM=100 KH1_HOST_GXM_HASH=1`, display and 3D targets), p2ref 0 against 2:
  **identical at every hashed frame**: 62 in the Dive to frame 3,099, 52 in Traverse Town (shop_en.txt) to 2,599, with
  `natvb13=2` and again with `natvb13=0` on the merged code. All these runs stop at the next hashed frame (3,199 / 2,699)
  with a segfault in gxm_mock.c's `vertex()` (a vertex attribute read past its stream), at the same place whichever p2ref
  and natvb13: a stand-in bug that `p2ref=0` reaches with none of p2ref's code running, so not this stage's. Starting the
  hashes later does not get past it (`KH1_HOST_GXM_START=3300` / `2800`, every 250th frame: the same fault at the first
  frame rasterised, 3,499 / 2,999), so the host pictures stop there until the stand-in is fixed; past those frames the
  check modes above (p2ref's hashes of every run, texsrc's decode compare) and the Vita3K captures are the evidence.
- **Vita hardware: not run yet** (the game-thread before / after numbers wait for a free Vita: p2ref 0 / 1 alternated,
  dive_en.txt to 11,600 and the Traverse Town shop).

**What is left on the game thread's walks** (after p2ref): renderer B's mesh sends (natone: in Traverse Town ~65 ms
the staleness tests, ~70 the runs, ~20 the hand-off, plus the header and program sends ~65), the grid (natgrid, ggdrn's),
and the object batches (~30 ms in the Dive). The next cut for the game thread is renderer B's: a kept chain whose
entries are unchanged handed on without re-hashing every packet each frame (as natgrid's pinned cells, 0.0.51 / 0.0.63).

### Stage 6, next: renderer B's kept chains pinned (natonepin, 0.0.99, config.txt `natonepin=`, `natonehash=`)

The cut named just above. natone (stage 5) keeps a renderer B mesh chain by its address and hands it over as one when
it comes again, but each time it ran the staleness test of every packet: the entry's key (live, findable, the same
address, length, program, colour, F, flags) and then **the sampled hash of the packet's words** (natvb=2's one qword
in 8, each sample a cache miss). That hash is most of natone's ~65 ms of staleness tests a Traverse Town window.

**What natonepin=1 does** (vu1.c `bd_pin_skip`, `kh1_vu1_bdraw`; natdraw.c `kh1_natvb_still_key` / `_words`,
`kh1_natvb_pld_pay1` / `_pay2`). The rule is natgrid's for its cells (natgridhash, 0.0.62), applied to a kept chain:
- the entries' keys are still tested for every packet every time (no word of the packet is read for that);
- a chain whose **last N full tests all passed** (N = `natonehash`, default 8) has its words hashed only **one frame
  in N**, the chains in turn ((frame + its slot) % N);
- **every frame** for 60 frames after a room change or a disc read (host/null/room.c's count, main.c's), as natgrid;
- a chain whose words were **ever found changed** (a hash that failed while the key held: a model whose words move in
  place) is hashed every time from then on (the mark stays with its address when it is kept again);
- a chain kept anew with other entries starts again at 0 passes.
- When the hash is left out, the payloads' sources the hash used to bring into the cache (each entry's stub records,
  its matrix plan and the matrices in the packet) are prefetched during the key tests (natvbpld's switch).

The risk is natgrid's: words of a trusted chain changed in place, with no room change and no disc read, would be drawn
as they were for up to N - 1 frames. A chain that changes every frame is caught in its first N tests and is never
trusted. `natonepin=0` is the old rule (every chain hashed every time). `natonepin=2` is the check mode: every chain is
hashed as before, and the hashes the pin would have left out are counted, with those that differed. The watchdog's
`natonepin=` line gives the chains hashed, the hashes left out and (mode 2) how many of those differed. Host:
`KH1_HOST_NATONEPIN`, `KH1_HOST_NATONEHASH` (the counts print with `KH1_HOST_CLOCK=1`).

**Checked.**
- tests/host/vu1one_test.c (port_selftest.sh) has three more passes of 24 frames (N 4, no quiet frames). With no vertex
  word changed, pin 1 hands on the same payloads and VU state as packet by packet, with 1,532 hashes left out. With
  vertex words changed from frame 10, the check mode hands on the same and counts 36 left-out hashes that would have
  differed. Pin 1 alone with those changes hands on different payloads: what the pin risks, so the check mode's count is
  a real one.
- **Vita3K check mode** (VPK 0.0.990, `renderer=native fps=1 wide=1`, `natonepin=2`): dive_en.txt to 7,600, **28,621
  kept chains hashed, 21,987 (77 %) of them would have been left out, 0 differed**. shop_en.txt (with the mc0 save)
  to 10,100: **89,049 hashed, 61,572 (69 %) left out, 0 differed**. 0 bad DMA sends in both.
- Vita3K pictures, natonepin 0 and 1 (0.0.990, the same routes, captures at 4,600 / 5,400 / 6,500 and 8,200 / 9,000 /
  9,800): right in both, at Vita3K's moments (its frame timing differs between runs). Pin 1 hashed 6,566 chains on the
  Dive and left out 21,939; in Traverse Town it hashed 27,222 and left out 61,189. 0 bad DMA sends.
- Vita3K time (indicative only: the M3's dynarec, with the host checks running on the same Mac). natone's staleness
  tests, summed over Traverse Town's windows, were 717 -> 419 ms (0.0.990). The 0.0.991 pairs (with the prefetches) were
  1,133 / 1,044 -> 570 / 790 ms. The runs moved by as much from pair to pair (654 -> 884, 1,064 / 1,044 -> 909 / 1,237),
  so Vita3K cannot tell whether the runs paid the misses the hash used to take.
- Host picture hashes, natonepin 0 against 1: see natbsend's section below (the same runs).
- **Vita hardware: not run yet.** The before / after (natonepin 0 / 1 alternated, shop_vita.txt to 10,100 and
  dive_en.txt to 11,600, `natone's time` and the walk by kind) waits for a free Vita. Expected: most of the ~65 ms of
  staleness tests a Traverse Town window, unless the runs take back the misses.
- **Not behind 0.1.0's flickering triangles** (2026-11-11, the tri-flicker session, branch `feat/tri-flicker`). The
  weapon pedestals in the Dive and the Destiny Islands boats flickered on the Vita and not in Vita3K or on the host: the
  fast fragment form's alpha test (shadergen.c, fastfs, 0.0.97) made As from the unrounded product of texel and vertex
  alpha, and the Vita's GPU hands those a few ULPs off, so As came out 0x7F against an AREF of 0x80 for whole triangles.
  Fixed there (As made from bytes, as the GS does). natonepin is unchanged: its risk is a chain drawn with words up to
  N - 1 frames old (whole triangles where they were), not triangles that come and go with the camera, and its check
  mode found no left-out hash that differed on either route.

### Stage 6: renderer B's header and program sends natively (natbsend, 0.1.41, config.txt `natbsend=`, host `KH1_HOST_NATBSEND`)

What is left of stage 6 on the game thread's walks, after natone, p2ref and natonepin, besides the grid (natgrid,
ggdrn's): renderer B's header and program sends, natone's runs and hand-off, and renderer A's object batches. This
part takes the first.

**What the two sends are** (mdlgs.nostrict.c, read from the ELF's static chains). Every renderer B draw sends, before
its mesh chain, the header (func_0015f798: `D_00272CF0`, one END tag of 18 qw: FLUSHA, NOPs, FLUSHA, `STCYCL 4,4`,
`UNPACK V4-32 9 -> 0` of the colour, light block and fog word the function writes into the chain's own data) and the
program (func_0015fc00: one of `D_00351BE0`'s 9 distinct chains or `D_00277E40` / `D_00278210`, one END tag of 53-294 qw:
1-3 MPGs, `MSCAL 0`, `BASE`, `OFFSET`). The 0.0.961 Traverse Town log (gpu-submit's `tt-on`) puts them at **~20 and ~30
us a send** on the Vita (793 of each a window, 16 and 24 ms, 9 of the 24 the MSCAL's set-up run), against ~136 us for the
mesh chain that follows with its VU1 work: for 18 qwords of data, most of a header send is what every send pays (the
send's op and the publish on the GS queue, a wake of the worker when it sleeps; the tag list; the VIF code reader).

**What natbsend=1 does** (dmawalk.c `bs_ok`, `bs_run`, `bs_send`, at the top of `dma_walk`). A VIF1 send at the header's
or a program chain's address, with the walk's line, trace and texture dump off and an after-send hook that does not read
the GS model, is handed to VIF1 / VU1 directly when its chain is one END tag whose words (the tag's upper words and the
data, contiguous) are only FLUSH / FLUSHE / FLUSHA / NOP / STCYCL / OFFSET / BASE / ITOP / MSCAL / MPG and UNPACK V4-32
with CL >= WL (read once without running them; else the chain is walked, counted as `walked`). Then each code goes to
`kh1_vif1_code` in order, each MPG's and UNPACK's data to VIF1 in one piece (`vif1_feed`, as the walk's runs), and the
MSCAL puts its PATH1 op first, as `vif_word` does: the same calls the walk makes, without its reader. Kept: the HUD
shift (`hud_send`), VIF1's end, the after-send hook (the Vita's send count). Left out: the send's op on the GS queue
(`w_send`: the worker's per-send logs and the PATH2 stream's reset, and these chains carry no GIF data) and the publish:
the ops put (the HUD shift, the MSCAL's PATH1 mark) go with the next send's, the mesh chain's, a few microseconds later.
`natbsend=0` walks them as before. `natbsend=2` is the check mode: each such chain is handed over first in a dry pass
(natcall=2's capture of kicks and payloads, nothing on the GS queue), VIF1 / VU1 put back, then walked for real, and the
two passes' kicks, payloads and VIF1 / VU1 state compared (the watchdog's `natbsend=` line counts them).

**The check modes' kept state now includes micro memory.** `kh1_vif1_keep` / `back` / `differs` (vu1.c) left out micro
memory and natone's MPG slots; natcall's and natone's checks never send an MPG, but natbsend=2's dry pass of a program
send does. The program it loaded stayed in micro memory when the state was put back while `micro_gen` / `tr_gen` went
back to the old program's, so the walk's pass ran the old program's translation over the new code: the first host run
of the check mode reported the VF registers and kicks differing from the Dive's frame 3,131 on. Micro memory and the MPG
slots are kept, put back and compared now (the check modes only).

**Checked.**
- Vita3K check mode (VPK 0.1.41, `renderer=native fps=1 wide=1 natbsend=2`): dive_en.txt to 7,600, **71,322 header and
  program sends compared, 0 differed**; shop_en.txt to 10,100, **271,989 compared, 0 differed**; none walked, 0 bad DMA
  sends.
- Host check mode (kh1-gxmcheck, en.iso, trace 2 with GSQ / GPUQ / RECQ / VU1 / NATIVE / WIDE, natvb13=2,
  `KH1_HOST_NATBSEND=2`): dive_en.txt to 11,600, **131,644 header and program sends compared, 0 differed**; shop_en.txt (mc0) to 10,100,
  **275,714 compared, 0 differed**. Before the micro memory fix above, the same Dive run reported differences from frame
  3,131 on.
- Vita3K pictures, natbsend 0 and 1 (0.1.41, the same routes, window captures at ~4,600 / 5,400 / 6,500 and 8,200 / 9,000
  / 9,800): right in both, at Vita3K's moments. (The game's own `shot=` captures come out black under Vita3K, whose
  target readback does not work, so they compare nothing there.)
- Host picture hashes (`KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`), natbsend 0 against 1 and natonepin 0 against 1: the
  same at every hashed frame up to 1,749 (title and menus, 14 frames); runs hashing the Dive from 3,300 to 6,600 and
  Traverse Town from 8,200 to 9,600 are still going (the shared VM runs ~15 containers).
- Vita3K time (indicative only): Traverse Town's header sends summed over the run 1,014 -> 723 ms, the program sends
  907 -> 881 ms; the Dive's 226 -> 207 and 248 -> 294 ms. The M3's dynarec moves these by as much from run to run.
- **Vita hardware:** measured since, in "Stage 6 closed" below (VPK 0.3.11: ~25-34 ms a window).
- (2026-11-11) This session's hardware runs (hw_run.sh, which uploads the eboot) were refused: the user
  installs VPKs. The before / after for the user: VPK 0.1.41, `natbsend=0` / `1` alternated, shop_vita.txt to 10,100
  and dive_en.txt to 11,600, the watchdog's `renderer B's VIF1 sends` (header / program ms), `walk phases` and the game
  thread. Expected: most of the ~40 ms a Traverse Town window that the two sends take outside their VU1 runs.

**What is left on the game thread's walks after this** (not done here):
- natone's runs and hand-off (~31 + ~8 ms a Traverse Town window in 0.0.961's log): per packet, the payload written
  from the entry (natdraw.c `kh1_natvb_payload`: the stubs, the matrices copied once) and, in the hand-off, the pool
  take and `nat_sum`'s walk over the payload's records. The summary is a function of the entry's stubs and could be kept
  with the chain; the payload's copy is natdraw.c's (ggdrn's). Both want the Vita's profile first.
- Renderer A's object batches as native calls. The object chain (renderer-spec 2.2's per-object chain: REF program, REF
  matrix, REF projection and MSCAL, REF the model header's tag, one REF into the model file, END) sends ~240 a Dive window
  and ~170 in Traverse Town. Its walk was 54 ms of a 0.0.961 Traverse Town window (7 of it VU1, 2.8 of its 3.7 MB the
  inline textures, copied then); p2ref (0.0.94) hands the textures over by reference since, and has not been measured on
  the Vita. What natcall's shape would leave out of the rest is the VIF reader over each batch's few codes, the data
  already going in runs; the large part natcall gained for renderer B (the cached runs' unpacks owed, the payloads
  straight into the pool, one hand-off a draw) is vu1_draw.h's hit path for P0 / P4, ggdrn's. So the next step is the
  Vita's numbers with p2ref (the `walk senders` line's dmapool sender), then decide.


### Stage 6 closed: P13 on the Destiny Islands' beach, natbsend / natonepin on the Vita (2026-11-12, `feat/stage6-p13`, VPK 0.3.11)

The brief: the user's 0.3.0 run (`build/hw/user-run-0.3.0/kh1.log`) on the beach (world 1 room 3 from frame 8,781)
logged `6,028 P13 runs handed back to the program` a cutscene window and ~23,000 a play window, with the game thread
pinned at ~1.9 s of every 2 s and `vu1 programs: P13 301 ms (23,264 runs)`. Find the rule that hands them back and make
them native, without touching ggdrn's maths.

**Nothing on the beach goes back to the program; the counter counted cache hits.** `kh1_vu1_nd13_fail` is counted in
vu1.c's `start_run` when a P13 run leaves `nd13_built` 0, and a natvb13 cache hit returns from `nd_13` without setting
it (natone's chain path even counts its hits there on purpose, "as start_run counts a hit"). In the user's windows the
"handed back" figure is the natvb13 hits plus a few hundred runs entered at another address than the draw entry (pc
!= 6: P13's set-up runs, ~5 instruction pairs each). P13 executed ~9 K instruction pairs over 23,264 runs a window. The
log line now says `P13 runs not parsed (cache hits included)`, and a new line splits the real hand-backs by reason.

**Where P13's time goes.** New counters (vu1_draw.h `nd13_learn` / `nd_13`, counters only; vu1.c's sampled time split
into parses and hits) on the Vita (VPK 0.3.11, the beach by the new `goto=` route below, 160 windows):

| beach window (Vita, 0.3.11) | P13 cache hits | runs parsed | `nd_13` time (hits + parses) | of it the parses |
|---|---|---|---|---|
| cutscene | 5,800-6,200 | 56-60 | 55-83 ms | 1-8 ms |
| play, heaviest | 13,000-19,400 | 700-890 | 196-293 ms | 52-88 ms |

So ~70 % of P13's game-thread time is the cache hits themselves (~10-12 us a hit: natone's or natcall's packet path,
the payload from the entry, the hand-off) and ~30 % the runs that are parsed every frame.

**Why those runs are parsed every frame: a vertex of 5 bones.** Every parsed run that natvb13=2 declined, on the
host and on the Vita, was declined by the bone count: the runs' most bones a vertex is 5 (host: 1,772 runs in the Dive
to 6,000, 27,516 on the beach; Vita: all of them, every window; none had 6-8, none failed on the stream, index or
matrix-source rules). natvb13=2's GPU forms take at most 4 (form 1: 2 bones, form 2: 4; nd13_core's "all bones" walk
returns 0 for `nb > 4`). A temporary probe on the host beach (frames 2,836-4,000) found ~3 such vertices in a run of
~30, each with **5 distinct matrices** (no duplicate bone to merge) and a fifth weight that is not negligible (a third
below 0.01, most above 0.05): no exact rewrite fits form 2. The fix is a 5-bone GPU form, which is in vu1_draw.h's
`nd13_core`, natdraw.c's entries and shadergen.c, ggdrn's: proposed below, not applied.

**`natp13w=1` on the beach** (the parse on the GS worker, off since 0.0.18), the same route and VPK, 188 windows: worse.
With it the natvb13 cache no longer takes the runs: ~12,300-12,800 P13 runs a window are parsed on the worker (~1.1-1.2 s
of it, 0 failed), and the game thread still spends ~255-265 ms walking them dry and ~120-155 ms copying 49-51 MiB of VU
qwords for them. The game thread's mean went 1,183 -> 1,434 ms, the worker's to ~1.78 s, the pictures 14.2 -> 12.1 a
second. It stays off; it would only help the 5-bone runs if it took the misses alone, and those are the 52-88 ms above.

**natbsend and natonepin on the Vita** (PR #54's switches, never measured on hardware). VPK 0.3.11, one run each way,
`renderer=native fps=1`; means of every 2 s window (ms):

| route, run | windows | game thread | B header | B program | B mesh | natone (tests + runs + hand-off) |
|---|---|---|---|---|---|---|
| beach (di3_vita + goto, 2,900-12,000), defaults | 160 | 1,183 | 13.3 | 21.7 | 217 | 100 |
| beach, `natbsend=0` | 161 | 1,195 | 27.7 | 32.8 | 210 | 100 |
| beach, `natonepin=0` | 162 | 1,204 | 12.8 | 21.4 | 241 | 135 |
| beach heavy windows (game > 1.5 s), defaults / `natbsend=0` / `natonepin=0` | 59 / 59 / 63 | 1,849 / 1,859 / 1,842 | 22.6 / 46.1 / 21.0 | 36.2 / 56.8 / 36.0 | 360 / 346 / 388 | 167 / 164 / 217 |
| shop_vita (Agrabah's storage, Traverse Town from 7,820; 3,000-10,100), defaults | 96 | 1,011 | 16.3 | 24.1 | 172 | 79 |
| shop_vita, `natbsend=0` | 95 | 1,034 | 36.5 | 37.8 | 169 | 76 |
| shop_vita, `natonepin=0` | 95 | 1,041 | 16.2 | 23.9 | 192 | 103 |

natbsend saves ~25 ms a window on the beach (~44 in its heavy windows) and ~34 in the shop_vita route, the two sends'
cost outside their VU1 runs, as stage 6's write-up expected; natonepin ~25-35 ms of natone's tests (~50 in the beach's
heavy windows: 93 of 825 kept chains hashed a window instead of 770). The game thread moves by about as much where it
is not pinned (1,011 -> 1,034 / 1,041 ms); in windows pinned at ~1.85 s the time saved goes to more frames. Both stay
on by default.

**Renderer A's object chains: not worth a native path.** Their sender (dmapool.c `func_00106b98`, the `walk senders`
line; each Vita run loads the code at its own base, so subtract the log's `image: code` base and add 0x81000000 for
`addr2line`) took 48.7 ms a shop_vita window (22.0 VU1) and 21.8 a beach window (8.9 VU1): 13-27 ms of walk outside
VU1, of a 1.0-1.2 s game thread. A natcall-shaped path would leave out the VIF reader over a batch's few codes (the
data already goes in runs, p2ref passes the textures by reference): ~5-10 ms a window, for a new parse-and-check path.
Not done; dma-walk's estimate (~1 % of the game thread) holds.

**New: a measuring route into any room.** `goto=W,R,E` (Vita config.txt; host `KH1_HOST_GOTO=W,R,E`; platform/room.h)
calls the game's own room change (roomload.c `func_00112b48(W, R, area, E)`, the area from `func_00111660`) once the
player has stood 120 frames in the field. tests/host/pads/di3_vita.txt loads the card's newest save (the user's 01, the
Seaside Shack: world 1 room 1) and `goto=1,3,10` then opens the beach the user measured: Vita frame 2,840, the room's
opening event, play from ~6,900 to the event that moves to world 2 at ~10,500. On the host, shop_en.txt with mc0's
save and `KH1_HOST_GOTO=1,3,10` reaches the same room (frame 2,836) from Agrabah.

**Checked.** No rendering path changed: the counters, the time split, the log's wording and `goto=` (off by default)
are all this branch adds to the game's run. Host (kh1-gxmcheck, trace 2, VITALIKE, natvb13=2): the Dive to 6,000 and
the beach route to 7,000 ran clean, the counters as above. Vita: the runs above (0.3.11), each ending at `frames=`,
the user's 0.3.0 put back after each series.

**What is left of stage 6, and it is ggdrn's.**
1. **P13's 5-bone runs on the GPU** (the beach's 52-88 ms a play window; the Dive's ~240 runs a window). Precisely:
   - vu1_draw.h `nd13_core`: the "all bones" walk (`all`) to accept 5 bones (`if (!nb || nb > 8 || (all && nb > 4))` ->
     `nb > 5`), with `KH1_NAT_ALLB_VQ` 5 -> 6 (a fifth position) and the fifth matrix index stored somewhere: the
     indices are below `KH1_NAT_MATS` (32) plus the entry's home, so five 6-bit fields fit qword 0's fourth word in place
     of four bytes, or a sixth qword's w. `nd13_learn`: `x->maxb > (sk ? 4u : 1u)` -> 5, form 3 for `maxb == 5`;
     `nd13_allb` / `nd13_clip_check` with the new stride.
   - natdraw.c: a form 3 `KH1GpuVertSk5` (form 2's 88 bytes plus `pos5`, 16, and `mi5`, 1: ~108 with padding) in
     `put_sk_all`, `sk_size`, `kh1_natvb_learn13sk` (`fm` 1-3) and `kh1_natvb_check13sk`.
   - vertex.h: `KH1_VERT_SKIN5` variants (7 more, `KH1_VERT_VARIANTS` 42 -> 49), `KH1_VTX_ATTRS` 11 -> 13 (the Vita
     allows 16); vitagl.c / gxm.c strides (`kh1_vertex_stride`); shadergen.c: `mi5` / `pos5` inputs and the bone loop to
     4 extra bones; tests/host/gxm_mock.c's parameter list.
   - Or natvb13=3's single-form idea at 5 bones: every cached run in form 3 (one vertex size, joins across a model).
   Expected: the beach's ~800 parses a play window become hits (the parse ~80 us each with its summed vertices; a hit
   ~10 us), ~50-70 ms a play window off the game thread, and the GPU thread's CPU-summed payloads become cached draws.
2. **The hit path itself** (~200 ms a beach play window at ~15,000 hits): the payload's matrix copies
   (`kh1_natvb_payload`) and the records' stubs are natdraw.c's; P13's per-packet path through natcall (hits that natone
   does not take) and the slots' 64-byte copies in `nd13_hit` are vu1_draw.h's. The Vita's sampled split above is the
   baseline; a qemu-arm profile of the host beach does not resemble the Vita's (VU0 effects dominate it), so it needs the
   Vita's own timing.
3. nd_23's z-plane rule (dma-walk's "For ggdrn"), and natgrid's clock reads, unchanged.


### Stage 6 finished: P2 / P3 past the far plane drawn natively, P13's five-bone GPU form (2026-11-13, `feat/stage6-ggdrn`, VPK 0.4.21; config.txt `natp23far=`, `natvb13b5=`, host `KH1_HOST_NATP23FAR`, `KH1_HOST_NATVB13B5`)

Items 1 and 3 above are now done. Both are on by default, and both have an off switch. Item 2, the hit path, is
renderer work that remains for a later stage. This stage changes ggdrn's maths in vu1_draw.h, natdraw.c and shadergen.c.
Each change is described below with its reason.

**1. P2 / P3's far plane (`natp23far=1`).** Before this change, `nd_23_build` handed a whole batch back to the VU1
program when one vertex had `cz > cw`: a vertex past the far plane (`why = 1`). P3 itself never clips that plane. Its
only clip test is `fcand vi01, 0x020820`, the three -z flags (z < -|w|), which is the near plane. Its Z output is
`FTOI4(S_z·c / S_w·c)`. The screen matrix's z row is (0, 0, -2^23, 2^23) and its w row is (0, 0, 0, 1); `natp23diag`
on the host and in Vita3K logs both. So GS Z = 2^23·(w - z)/w is proportional to (w - z)/w, and a vertex past the far
plane (z > w) gets a negative Z. The GS takes that value as unsigned and clamps it to its format's largest Z (depth.c
`kh1_depth_clamp`). Such a vertex is drawn at the far end of the depth range; it is not cut.

The native path now does the same:
- vu1_draw.h `z23_top` evaluates the program's own sum, `((sz·c)/w)·16 <= -1`: the vertex whose FTOI4 result is
  negative.
- `z23_put` marks such a vertex with `KH1_NAT_FTOP` (0x100 in the F word, above the 8-bit fog).
- natdraw.c `put0` moves the mark into bit 6 of the vertex's `mi` byte (`KH1_NAT_MI_TOP`). Bit 7 is already the
  record's "native" flag.
- shadergen.c's native non-skinned variants test that bit, remove it, and set `z = w × 0.99999994` (1 - 2^-24). After
  the divide and the depth range, that is the depth buffer's largest value.

With `natp23far=0`, the batch is handed back as before. A batch with a vertex behind the eye (`cw < 0`) is still
handed back with the switch on. ggdrn kept that rule on purpose: the program's CLIPW uses |w|, and a native draw
would need w-sign clipping that the GPU does differently.

**What the beach shows: the far plane is not why P2 / P3 go back.** The counters (`natp23far=` line, host and Vita)
split the hand-backs:

| route | P3 batches handed back (z planes) | drawn now with a vertex past the far plane |
|---|---|---|
| host, room 0 still view, 4,410 frames | 11,071 | 0 |
| Vita3K, room 0 still view, a 2 s window | 816-960 | 0 |
| host and Vita3K, the beach (`goto=1,3,10`) | all behind the eye | 0 |

On these routes every hand-back is a vertex behind the eye. The change is exact and tested, but it has nothing to do
on the beach, and the frame times there do not move. Rooms with long sight lines (Traverse Town's districts, Hollow
Bastion) are the places to check. The behind-the-eye rule is the larger remaining item; see below.

**2. P13's five-bone form (`natvb13b5=1`).** The 0.3.11 counters showed that every P13 run on the beach that natvb13=2
declined had 5 bones, with 5 distinct matrices and a fifth weight that is not negligible. Form 5 (cmd skin kind 5)
caches those runs and skins them on the GPU:
- vu1_draw.h `nd13_core`: the all-bones walk accepts `nb <= KH1_NAT_ALLB_BONES` (5). `KH1_NAT_ALLB_VQ` is 6 qwords.
  The matrix indices are five 6-bit fields in qword 0's w (`KH1_NAT_ALLB_MI`, 0x3F = no bone); before, they were four
  bytes. Unused bones are zero-filled up to 5. `nd13_clip_check` reads the new layout. `nd13_learn` allows `maxb` 5
  when `natvb13b5` is set, and picks `KH1_NAT_SK5` for those runs.
- natdraw.c: `put_sk_all` writes form 5 (`x5..w5`, `mi5`), and `sk_size(5)`. `learn13sk` takes forms 1, 2 and 5,
  checks each form's unused bones, and writes the form in the stub's word 3 (`KH1_NAT_VB_SKW`: bits 18-19 as before,
  and a third bit at 21).
- vertex.h: `KH1GpuVertSk5` is form 2's 88-byte layout with `mi4, mi5` in its padding and `pos5` at 88, 104 bytes in
  all. The variants `KH1_VERT_SKIN5` are 42..48 (`KH1_VERT_VARIANTS` 49). `KH1_VTX_ATTRS` goes from 11 to 12: `mi45` is
  a float2 at TEXCOORD8 and `pos5` is at TEXCOORD3, the one free input semantic.
- shadergen.c: the bone loop runs to 4 extra bones (`mi45.x`, `mi45.y`); the map, scroll and fog ranges exclude
  skin5. vitagl.c and gxm.c compile and load the skin5 variants separately (`kh1_vita_gxm_sk5_ok`). If those shaders
  are missing, main.c turns `natvb13b5` off.
- cmdbuf.c (stage 1's file; its session was told): `sk_stride(5)`, and in `prim()` the S offset for kind 5 (16, as for
  the other skinned kinds). gxmrec.c maps kind 5 to `KH1_VERT_SKIN5`.

Vita3K, VPK 0.4.21, the beach (`di3_vita.txt` + `goto=1,3,10`), ~104 windows each way:

| | P13 cache hits | of them five-bone | runs parsed for five bones | P13 sampled time, all windows |
|---|---|---|---|---|
| `natvb13b5=1` (default) | 1,001,887 | 25,120 | 0 | 6,558 ms |
| `natvb13b5=0` | 980,300 | 0 | 25,364 | 10,361 ms |

That is 24 form-5 entries, and no five-bone run was parsed again. P13's sampled time dropped by ~37 %. Vita3K's times
are only indicative, so the Vita's own figure is still to be measured. The pictures at frame ~7,620 look the same.

**Exactness.**
- tests/host/vu1p23vb_test.c's new `far_test`, over 4,000 random batches with real P3 code: 1,871 batches with a
  vertex past the far plane were drawn natively (289 of them also clipped at the near plane), and 35,927 vertices were
  marked. Every marked vertex is one whose program Z is negative. Every unmarked vertex matches the program's position
  and Z, and the 1,660 batches inside the planes draw the same as before.
- tests/host/vu1p13vb_test.c adds five-bone and six-bone runs and sweeps `b5` = 1 and 0. With b5=1: 827 runs cacheable,
  1,654 hits, 332 of them five-bone. With b5=0: 659 cacheable and 0 five-bone hits. Six bones are never cached. The
  GPU sums match the program's.
- tests/host/shadergen_test.c checks the Sk5 layout, the mi bits 7 + 6, and a five-bone sum (42 checks).
- All of these run on x86 and on ARM / NEON under qemu-arm (tests/port_selftest.sh), and agree: 0 differ.

**Host gxmcheck (kh1-host-tc, VITALIKE), each route with every switch on and with `natp23far=0 natvb13b5=0`:**
- The room 0 still view, natvb3=0, 4,410 frames: 17 / 17 GS digests and 16 / 16 picture hashes identical.
- The beach (shop_en + `KH1_HOST_GOTO=1,3,10`) to frame 7,000: 28 / 28 GS digests identical; 12 of 14 picture hashes identical.
  The two that differ (the 3D target at frame 4,999 and the display at 5,999) differ in one pixel each, at the same
  spot (x 221), by 1 in one channel. With `natvb13b5=1` those 27,468 five-bone hits are summed in the vertex shader;
  with it off the same runs are summed on the CPU each frame, in another order. A one-ulp position difference moves
  one pixel's edge coverage. Counters: P13 hits by form 367,082 / 179,560 / five bones 27,468 (off: 0), entries
  272 / 123 / 24; P2 441 and P3 16,012 batches handed back for the z planes either way, none of them past the far plane.

**Also fixed: `goto=`.** On main, both `goto=W,R,E` and `goto=E@F` parsed every value, so `goto=1,3,10` read as
entrance 1 and went to room 0. room.c and main.c now leave values with a comma to the W,R,E parser.

**Limits.**
- `0.99999994` is exact for a 24-bit depth buffer. For a 32-bit one it is one f32 ulp below the largest value.
- pipes.c's bj join does not take Sk5 draws (`sk > 2`). They are drawn one record at a time.
- Cached natvb3 hits never take a batch with a far vertex, because those batches are rebuilt each time.

**Vita A/B: not run.** The eboot upload was blocked for this session, and the Vita is on hold after a freeze in
another session's run. Both switches are config-only. Once the user has installed 0.4.21, the A/B is `natp23far=0
natvb13b5=0` against the defaults on `beach_vita.txt`, and on `di3_vita.txt` with `goto=1,3,10`.

**Nothing cherry-picked from `origin/feat/NEON_WORKER_GS`.** That branch has the same z-plane rule and the four-bone
limit, so it had nothing to take for either item.

**What is left after stage 6.**
1. **P2 / P3's batches with a vertex behind the eye** (`cw < 0`): all of the beach's hand-backs. Drawing them natively
   needs the program's |w| clip done on the CPU (near-plane clipping per triangle in `z23_clip`, with w < 0 handled the
   way CLIPW does) or the GPU's own clip with matching results. This is ggdrn's maths.
2. **The P13 hit path** (item 2 above).

### P2 / P3 behind the eye drawn natively (2026-11-13, `feat/near-clip`; config.txt `natp23eye=`, host `KH1_HOST_NATP23EYE`)

This is item 1 of "What is left after stage 6". Before this change, `nd_23_build` handed a P2 / P3 batch back to the
VU1 program when one vertex was behind the eye (`cw <= 0`). On the beach that rule covered every z-plane hand-back: on
the host, P2 441 and P3 16,012 batches to frame 7,000.

**What the program does** (`find_vu1.py --disasm 3`; P2's listing has the same structure):
- The main loop sends a triangle to its clipper when one of its three vertices has CLIPW's -z flag
  (`fcand vi01, 0x020820`). CLIPW compares with |w|, so the flag means z < -|w|. Behind the eye that is z < w.
- The clipper (0x15e) runs five passes over the closed polygon: -z, -x, +x, -y, +y. For each edge a -> b:
  - In or out is decided by CLIPW's flag for that plane.
  - The distance uses the signed w: d = c - (w × s), with s = vf30.x = ±1.
  - The new point's t is |Q|, where Q = d_from / (d_to - d_from). If a is in and b is out, the new point is computed
    from a (0x174 / 0x184). If a is out and b is in, it is computed from b (0x16e / 0x19f).
  - Every value of the new point is (to - from) × t + from. That covers the clip-space position, the colour (the
    integers FTOI0 left, as floats again) and the scrolled ST.
- Its output stage (0x10e) applies vf01-04 to each point and computes Q = 1 / w, XYZ × Q and F = A + B × Q. It
  outputs the points as a fan. A fan is culled when the cross product of any three consecutive points, times the flag
  word, sets the MAC bit that the flag selects.

In the game's clip matrix (natp23diag), the z column is the w column minus 2: z = w - 2. Every point behind the eye
therefore has the -z flag, and the near-plane pass removes it. The new points land at w = 1.

**The native path (`natp23eye=1`, default):**
- `nd_23_build` marks a vertex for the clipper by CLIPW's -z flag (`z23_nflag`), whether it is in front of the eye or
  behind it.
- `z23_clip` follows the program's -z pass (`z23_plane_vu`, `z23_lerp_vu`): the same in / out test, the same t, the
  same edge orientation, each step rounded as the VU writes it (`z23_vr` = fin(fo())), and the integer colours.
  `z23_put` computes F for the new points with the output stage's arithmetic.
- The other four passes (x and y against |w|) are left to the GPU's own clip, as for every native batch. That is
  equivalent only while each point left has w > 0.
- So a batch still goes back to the program in two cases, and `kh1_vu1_nd23_eyeback` counts them:
  - a vertex behind the eye with no -z flag (z >= w: the program divides by that negative w and draws the result);
  - a clipped polygon that keeps a point with w <= 0 or a screen w <= 0.
- With the switch on, natp23clip's triangles (all of their vertices in front of the eye) are clipped the same way. In
  plain float they could differ from the program by an ulp, and a colour by 1.
- `natp23eye=0` gives 0.4.21's behaviour: Sutherland-Hodgman in plain float, and behind-the-eye batches handed back.
- Counters: the host's `natp23eye=` summary line and the Vita log's `natp23eye=` line. Each shows the batches drawn
  with a vertex behind the eye, those vertices, and the batches still handed back.

**Exactness.**
- `tests/host/vu1p23vb_test.c` has a new `eye_test`. Its reference is the -z pass written from the listing (0x174 /
  0x16e register by register), over 6,000 random batches whose w crosses 0. Two thirds of them use the game's clip
  matrix (z = w - 2), and the rest use a random one, so some vertices are behind the eye with no flag. In total, 2,538
  batches have a vertex behind the eye:
  - 1,989 are drawn: 29,912 triangles were clipped, 2,331 of them kept some area, giving 3,325 fan records. Every
    record matches the reference to the bit: the object-space position (the same t), the colour bytes, S, T, F and
    the far mark. The strip's flag words are cleared on exactly the clipped triangles.
  - 549 go back to the program, exactly where the reference says the program divides by w <= 0.
  - 2,879 batches with nothing behind the eye give the same strip with the switch on and off.
  - With `natp23eye=0`, no batch with a vertex behind the eye is drawn.
  - `far_test` is pinned to `natp23eye=0` (stage 6's rules), and so is the natvb3 cache test. Both still pass with
    0 differ.
- Mutation check: three injected faults each fail the test (5, 466 and 470 differ): a signed-w flag, the new point
  computed from the wrong end, and unrounded colours.
- x86 (`gcc -m32`) and ARM / NEON (`arm-linux-gnueabihf-gcc`, qemu-arm) give identical counts with 0 differ.
  `vu1rest_test` (P7 uses `nd_23_build`) and `vu1p13vb_test` pass.

**In-game check against the program (`KH1_HOST_NATPCHECK=1`, native renderer off), new for P2 / P3.**
- Each batch `nd_23_build` draws is built, then the translated program runs. Its kicks are compared in two ways:
  - The strip uses `nck_p0`, as P7's does.
  - Each polygon left after the near plane (captured from `z23_clip`) is taken through the program's other four
    passes and its output stage, worked out in `vu1_draw_rest.h` (`nck23_fan`). The program's fan must match it bit
    for bit: X, Y, Z, F, RGBA, S, T and Q. A culled or empty polygon must have no fan.
- Triangles that cross only the x / y planes (drawn natively in the strip, clipped by the GPU) are walked the same
  way, to keep the fans aligned.
- It also counts points whose native F (vf30.w / vf12.w, vf31.w) is not the program's. P3's clipper reads its fog A
  and B from qw 4 / 5, not from vf30 / vf31.
- Run it with `KH1_HOST_TRACE=2 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATPCHECK=1` on the beach (`shop_en.txt` +
  `KH1_HOST_GOTO=1,3,10`). The summary line is `natpcheck P3 clip:`.

**Not run yet.**
- The host gxmcheck A/B on the beach (`natp23eye=1` against `0`, to frame 7,000).
- The `NATPCHECK` beach run.
- The Vita A/B.
For both host runs, `natp23eye=0` should reproduce stage 6's `b3-on` digests and hashes, and `natp23eye=1` should
show the 16,453 beach hand-backs drawn natively (`natp23eye=` line).

### Stage 7: the GS worker retired

After stages 4-6 the GS worker's remaining work is the 2D GIF traffic and the frame's GS-side bookkeeping
(registers, targets, the frame copies of renderer-spec 4.15-4.17). That is small enough to run where it is
produced.

- The register file and target bookkeeping move into the recording (the GPU thread) as ops, and the GS worker
  thread is removed. Core 1 is then free: the sound's tick and mix threads move there (`sndcore=1`), and the
  game thread no longer waits on the worker.
- The GS memory model stays for what reads it back (stage 4's lazy stores, the frame copies), as a library the
  recording calls, not a thread.
- **Gain**: the game thread's ~0.4 s of waiting for the worker; one whole core for sound and headroom.
- **Tested by**: worker-order digests replaced by recording-order digests over the Dive, the title, the menus
  and Destiny Islands; every gxmcheck picture identical to stage 6's.

### Stage 7, first: the worker's map-stretch time is textures (2026-11-06)

After natvbmap the GS worker is the busiest thread in the Dive's map stretches (~1.67 s a window), but averaging its
`gs worker ops:` over the natvbmap=1 Vita log (frames 4,200-6,600) puts ~1.5 s of it in texture traffic: w_qwords
(PATH2 image qwords) 424 ms, w_block 412, w_load 334, w_load_big 321. The rest is w_native_dir 167, w_kick 130,
w_gpu_frame 64. Retiring the thread now would move those 1.5 s onto the game thread (~1.6 s) or the GPU thread
(~1.5 s), so the texture side (stage 4's) comes first, on the CPU, with no gxm.c change.

**Large uploads by their generation's kept blocks** (gsmem.c `kh1_gsmem_image_same`, config.txt `biggen=`, host
`KH1_HOST_BIGGEN`, on by default): the Dive's ~104 large uploads a window are all unchanged (gsimage.c load_big
matches them by generation), but their pages (the slot capture's, 0x3600) were stored to since, so each one went
through the part store, pixel by pixel. Now an upload matched by its generation whose rectangle is whole blocks copies
the blocks kept for that generation (the texblk pool, kb_*) by the source hash recorded when the generation's bytes
were first stored, so the source is not read again. Blocks still holding their bytes are left alone, as in kb_try.
With no kept entry it makes the part store as before, then keeps the blocks. The Vita watchdog logs
`biggen=N: X large uploads from kept blocks (B blocks), P part stores (K of them kept)` a window.

**Checked**: gsfast_test's new section (two whole-block slots sharing pages, uploads by generation and by bytes,
draws and pixel writes between; biggen 0 and 1 leave the same pixels, marks, stamps, targets and signatures; NEON and
plain C; a one-byte corruption of a copied block fails it).

**Vita A/B (Shay's Vita, hw_run.sh, dive_en.txt, `frames=11600`, biggen=0 then =1, one run each, ms a window)**: both
reached 11,600 with 0 bad DMA sends; with biggen=1 every large upload in the map came from kept blocks (0 part
stores).

| | biggen=0 | biggen=1 |
|---|---|---|
| map 4.2k-6.6k: w_load_big; gs worker; pictures/s | 399; 1,717; 29.4 | **210; 1,588**; 29.5 |
| map 7.7k-9k: w_load_big; gs worker; pictures/s | 396; 1,734; 29.8 | **251; 1,597**; 29.8 |
| fights 10k-11.5k: w_load_big; gs worker | 200; 1,381 | 124; 1,364 |

The worker lost ~130 ms a window in the map; the frame rate did not move, since the game thread (~1.6 s) and the GPU
thread (~1.47 s) are close behind. Next on the worker: w_qwords and w_block (~420 ms each in the map).

### PATH2's split images joined, and kept blocks copied when read (2026-11-07, config.txt `p2join=1`, `kblazy=1`)

**Where w_qwords and w_block went.** The p2same build's hardware A/B (branch claude/path2-image-same, Dive to 11,600,
p2same=0 then 1, unmerged) showed no change: w_qwords 439 / 440 ms a window in the map. Its `texblk=` lines say why:
with p2same=0 the map's GIF images are all kept-block or same-bytes hits (0 KiB stored), and with p2same=1 the
**~13 MB a window still stored are PATH2's** (w_qwords), at ~50 MB/s, with 0 kept-block misses and 0 kept: the PATH2
images never reach the whole-packet paths. The host's `KH1_HOST_IMGLOG=1` (en.iso, dive_en.txt, frames 4,500-4,700)
shows them: CT32 64 x 128, 128 x 128 and 128 x 64 at 0x3600, each with its 16 x 16 CLUT at 0x3A00, the same few
textures several times a picture (one 128 x 128 three times in frame 4,601), and **every one in pieces of 1,023, 1,024,
..., 1 qwords**. The pieces are the GS queue's: a joined op is published every 16 KiB (gsqueue.c `PUBLISH`), and after
a publish the next DIRECT chunk starts a new op. So img_piece saw `whole` 0 and stored every byte. The GIF channel's
images (w_block) were already hits, at ~52 MB/s: their remaining cost is the kept blocks' copy into GS memory (and the
source hash), not a store.

**p2join** (dmawalk.c `direct_qwords`, gsqueue.h `kh1_gsq_hold`): while the walker's own count of the PATH2 stream says
an IMAGE packet of up to 256 KiB is still coming, the put holds the publish (up to a quarter of the ring), so the
packet reaches the worker as one op and img_piece takes it whole: the same-bytes skip, the kept blocks and
kh1_gsmem_image_kept now apply to PATH2. No copy is added. `p2join=0` (host `KH1_HOST_P2JOIN=0`) publishes as before.

**kblazy** (gsmem.c `lz_*`): a kept-block hit (kb_apply, also biggen's) sets each block's page stamp, version, drawn
bits and content hash as the copy would, but leaves its 256 bytes waiting (`lz_s[b]`: the kb_pool slot). Whatever
reads or stores those bytes copies them in first: a store into the upload's pages (kh1_gsmem_image), a pixel, block or
rectangle read (so tex_read's decodes and the 8-bit CLUT load), clut_kept's compare, the raw words and their in-place
compare, a block hashed for a signature, a local copy, a sprite, kh1_gsmem_read_tex, the kept pool's restart and the
frame copy (kh1_gsmem_snap_take, so the GPU thread always reads every byte). A block streamed over again before then
(the slot at 0x3600's A, B, A) is never copied. "Changed" is decided as kb_put decides it (the hashes when the block's
is known, else its bytes compared, not stored), so stamps and versions move exactly as before. Textures over TB_MAX
blocks (the 256 x 256 T8 over the PATH2 uploads' pages) get a signature from all the blocks of their pages, so their
stamp misses hit by hashes instead of a raw compare that would copy the blocks in. `kblazy=0` (host
`KH1_HOST_KBLAZY=0`) copies at once; the GPU frame on the worker (the frame copy failed) turns it off.

**texcheck** (pipes.c `tex_check`, config.txt `texcheck=1`, host `KH1_HOST_TEXCHECK=1`): every texture a lookup hands
the GPU (the cache's answer, or the last lookup's again under texskip) is compared with gsmem's decode of the same
TEX0 (tex_read, which copies any waiting block in first). The Vita prints `kblazy=N p2join=N: K kept blocks left to
copy, C copied when read, F flushes of all; texcheck=N: T textures checked, D differ` a window; the host the same at
the end. It is slow (a decode a lookup), and it copies waiting blocks in, so measure with it off.

**Checked**:
- tests/host/gsfast_test.c: textures streamed through slots that share pages (CT32 / Z32 / T8 / T4) with draws, pixel
  writes, single-pixel and block reads, CLUT loads, raw words, signatures, rectangle reads and the frame copy between:
  kblazy 0 and 1 give the same answer at every read and the same pixels, marks, stamps, targets and signatures; a
  directed case leaves a CLUT's blocks waiting through several pool restarts. A second build with a small kept pool
  (`-DKB_BLKS=1024`, `gsfast_test lz`, 38 restarts) runs it too. Each of these fails when its flush is removed: the
  rectangle read's, the CLUT load's, the frame copy's, the pool restart's. NEON and plain C (arm64 clang, x86).
- Host (en.iso, dive_en.txt, the gxmcheck binary in the Vita's order: `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1
  KH1_HOST_GSQ_CHECK=50 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1`, to frame
  11,600: the title, the menus, the Dive's map stretches and its first fights), `KH1_HOST_P2JOIN=0 KH1_HOST_KBLAZY=0`
  against the defaults: **all 232 GS worker digests (state and memory) identical**, the same 361,960 texture lookups and
  227 decodes. With the switches on: 123,555 uploads from kept blocks (118,612 off), 8.6 M blocks left to copy and
  5.3 M copied when read (38 % never), the texture cache's 7,778 raw hits all signature hits (52,479 -> 60,257), and
  blocks hashed at a lookup 192,626 -> 11,511. With `KH1_HOST_TEXCHECK=1 KH1_HOST_TEXVERCHECK=1` on top: the same 232
  digests, **329,597 textures checked against GS memory's decode, 0 differ**, and every signature hit's words compared
  with the entry's, 0 wrong. The GPU pictures (`KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`, the same
  order with `KH1_HOST_GSQ_CHECK=250`, to 11,600): **all 92 target hashes (display and 3D, 46 checkpoints) identical**,
  and that run's 46 digests too. (The 32-bit host binary runs under qemu-i386 in the kh1fast colima VM; with the GPU
  stand-in it is ~5-20x slower than the digest runs, so those cover the long ranges.)
- Vita3K (one build, dive_en.txt, renderer=native): `texcheck=1` to frame 9,000: every window 0 textures differ
  (~2,100-2,700 checked a window). Without it, to 11,600 with the switches on and off: both reach the end; in the map
  (frame ~5,000) PATH2's stores fall from ~14.5 MB a window to 5-130 KiB (all kept-block or same-bytes hits now), and
  ~113,000 blocks a window are left waiting, of which ~75,000 are copied in later (a third never are). Vita3K's times
  are not the Vita's.

**To measure on the Vita** (VPK 0.0.25, `hw_run.sh` dive_en.txt `frames=11600`, one run each of `p2join=0 kblazy=0`,
`p2join=1 kblazy=0`, and the defaults; windows map 4.2k-6.6k and 7.7k-9k, fights 10k-11.5k): w_qwords (~440 ms now)
should drop most (its stores become a source hash and metadata), w_block's images (~170 ms of kept-block copies)
and w_load_big less; the `texblk=` line's "stored" KiB should be near 0 in the map, and the kblazy line gives the
copies avoided. Then `texcheck=1` once for correctness (differ 0). If the worker drops well below the game thread
(~1.6 s) the frame rate will still not move: the step after this is stage 7 itself.

**Measured on the Vita** (2026-11-07, VPK 0.0.25, dive_en.txt, `vu1=1 renderer=native wide=1 frames=23600`, as
0.0.26's a1-default; runtime/hw-0.0.25). GS worker busy, ms a 2 s window, off -> `p2join=1` only -> both (the defaults):

| Frames | Worker | w_qwords | w_load_big | w_block |
|---|---|---|---|---|
| map 4.2k-6.6k | 1514 -> 1400 -> 1171 (-23 %) | 442 -> 285 -> 201 | 205 -> 185 -> 32 | 406 -> 418 -> 325 |
| map 7.7k-9k | 1502 -> 1387 -> 1185 (-21 %) | 443 -> 285 -> 191 | 234 -> 190 -> 29 | 400 -> 377 -> 255 |
| fights 10k-11.5k | 1234 -> 1197 -> 1116 (-10 %) | 132 -> 117 -> 87 | 129 -> 134 -> 13 | 705 -> 688 -> 657 |

The game thread's wait for the worker in the first map window: 117 -> 62 -> 35 ms a window (the others were already
~0-20). The game thread itself (~1.5 s) and the vblank wait barely move: the frame rate is not the worker's yet, as
expected. The off run was cut at frame 21,660 by a hand on the Vita, after every window above. `texcheck=1` on the
Vita runs at ~3 fps (every texture decoded again on the worker; the game thread waits 1,986 ms of 2,000): stopped at
frame 2,160 with 45,294 textures checked, 0 differ. Vita3K's texcheck (to 9,000) and the host's (to 11,600) cover
the rest.

### Stage 7: the worker's thread made optional, measured, kept on by default (2026-11-11, config.txt `gsworker=`, host `KH1_HOST_GSWORKER`)

**What the GS worker still does** (Vita, VPK 0.1.20 with `gsworker=1`, i.e. today's main; `hw_run.sh`, `renderer=native
fps=1`; ms of each 2 s watchdog window, averaged over the stretch; the op times are the watchdog's `gs worker ops:` line,
1 op in 8 timed, named from the ELF):

| | title + menus (dive_en 1.3k-4.7k) | Dive, walk (4.8k-6.7k) | Dive, rest (7k-11.6k) | Traverse Town (tt_vita) | Destiny Islands (distart) |
|---|---|---|---|---|---|
| GS worker's CPU (threads line) | 693 | 1,004 | 1,029 | 1,136 | 937 |
| `w_block` (GIF channel: 2D GIF, its images, kicks) | 241 | 158 | 257 | 420 | 334 |
| `w_qwords_p2ref` + `w_qwords` (PATH2 images) | 122 | 191 | 182 | 189 | 220 |
| `w_load` + `w_load_big` (the game's image loads) | 152 | 337 | 320 | 265 | 188 |
| `w_gpu_frame` (frame op: copies, waits for the GPU thread) | 215 | 498 | 170 | 405 | 106 |
| of it the frame copies; waiting for the GPU thread | 42; 170 | 119; 330 | 105; 66 | 69; 346 | 55; 55 |
| `w_ppp` / `w_block_ref` / the rest (send, path1, x shift) | 10 / 17 / ~30 | 154 / 32 / ~25 | 75 / 40 / ~25 | 130 / 54 / ~35 | 4 / 45 / ~35 |
| GS blocks; image KiB through the worker | 9,527; 13,739 | 9,860; 27,094 | 9,865; 28,103 | 14,325; 25,099 | 9,415; 24,507 |

So after stages 4-6 the worker's own work is still **~0.7-1.1 s a window**: the GIF channel's blocks, PATH2's image
qwords and the image loads are ~0.5-0.75 s of it (GS memory: stores, bindings, kept blocks), the register file and target
bookkeeping are inside those ops, and the frame op is its copies (~40-120 ms) and its waits for the GPU thread.

**The switch** (gsqueue.c `kh1_gsq_start_gq`, host/vita/main.c, host/null/main.c): `gsworker=0` makes the GS queue with no
worker thread; the GPU frame's thread runs its ops, in the order put, as its third kind of work (after a posted job and the
recording queue's ops), timed into the same `gs worker` counts. Then there is no recording queue (a GS op's recording ops
run where they are put, so the recording is in the GS ops' order), no frame copies (pipes.c `kh1_pipes_snap` 0: the frame's
hook runs inside the frame op and reads the live model; gxm.c / vitagl.c key a loose texture by its pages' content version,
`kh1_gsmem_tex_ver`, as the copy's take version was), and the kicks and strips are handed on as with `recq=1`. The GS memory
model is the library those ops call. The sound's tick and mix threads go to the freed second core (`sndcore=1`) unless
`sndcore=` is set. `gsworker=1`, the default, keeps the worker. No change in the renderer maths.

**Vita A/B** (same VPK, `gsworker=1` then `0`, one run each; ms a window):

| | title + menus | Dive, walk | Dive, rest | Traverse Town | Destiny Islands |
|---|---|---|---|---|---|
| game thread | 970 / 965 | 1,078 / 1,022 | 1,135 / 1,062 | 1,386 / 1,307 | 1,268 / (not run) |
| GS worker + GPU thread | 693 + 966 / **1,440** | 1,004 + 1,256 / **1,882** | 1,029 + 1,235 / **1,788** | 1,136 + 1,329 / **1,836** | 937 + 1,156 / - |
| the game waiting for the GS side | 66 / 160 | 220 / 544 | 47 / 356 | 463 / 904 | 37 / - |
| sound (tick + mix; short buffers) | 454 (0) / 448 (0), core 1 | 434 / 414 | 417 / 399 | 473 / 455 | 383 / - |
| **pictures/s** | 44.4 / 44.4 | 29.6 / **28.4** | 29.5 / **28.0** | 26.3 / **21.5** | 36.5 / - |

All runs reached their frames= with 0 bad DMA sends. (The Destiny Islands `gsworker=0` run could not be made: the Vita's FTP
stopped answering.)

**What it shows.** One thread doing the GS side, the recording and the submit costs ~0.2-0.6 s a window *less* CPU than
the worker and the GPU thread together (no frame copies, no queue between them, no waits of one for the other), but it is
one thread: at ~1.8-1.9 s of every 2 s it is the frame's limit, so the game's waits for it do not disappear, they double
(Traverse Town 463 -> 904 ms), and the pictures drop where the GPU thread was already busy (Traverse Town -18 %, the Dive
-4 to -5 %; the title, capped, unchanged). The freed core holds only the sound (~0.45 s). So `gsworker` stays 1 by default.
The retirement pays once the GPU thread's own work (~1.2-1.3 s a window, the submit) shrinks by about the worker's
remaining ~0.6 s, or once the worker's GS memory work (`w_block`, `w_load`, `w_qwords_p2ref`, ~0.5-0.75 s) moves to the
game's side of the queue; the switch is there to re-measure then.

**Checked**:
- Vita3K (0.1.20, `gsworker=1` vs `0`, picture dumps `shot=`): the Dive (title, menus, Dive to 11,600) 34 of 34 dumps
  byte-identical; Destiny Islands (distart, to 12,000) 22 of 22; Traverse Town (tt_vita, to 7,000) 22 of 22 against a second
  `gsworker=1` run (the first fell on the neighbouring frames from 3,000 on: Vita3K's timing, not the switch).
- Host (gxmcheck binary in the Vita's order, `KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 ... KH1_HOST_GSQ_CHECK=250
  KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`, `KH1_HOST_GSWORKER=1` vs `0`): the GS digests in the recording's order
  (GSWORKER=0: the digest op runs on the GPU frame's thread among the recording's) against the worker's order, and the GPU
  pictures' hashes: identical between the two orders in all three runs (Dive, Traverse Town, Destiny Islands
  scenarios), 6 digests and 12 pictures each, but only to frame 1,500 (boot and title; the qemu runs were stopped there,
  the Mac's load). The scenes themselves are covered by the Vita3K dumps above.
- Not done: the worker's ops are not turned into recording ops nor made native; `gsworker=0` runs them unchanged on the GPU
  frame's thread. The GS memory model's cost stays until the source binding (stage 4) and the walk (stage 6) bypass it.

### Stage 7, second: the GS memory work on the game's side (2026-11-11, config.txt `ldgen=`, `lzcopy=`; host `KH1_HOST_LDGEN`, `KH1_HOST_LZCOPY`)

**Where the worker's GS memory time is.** The stage 7 Vita logs (0.1.20, `gsworker=1`; ms of a 2 s window, the worker's
`gs senders` and `gs worker ops` lines averaged, names from the ELF) and stage 4 finish's 0.1.30 Dive log:

| | Traverse Town | Destiny Islands | Dive |
|---|---|---|---|
| `w_block`: renderer B's texture uploads (`func_0015ff78`, bound to their source: 28 MB in ~63 ms) | 128 | 169 | 116 |
| `w_block`: texanim's local->local copies (`func_001019c8`, ~1 a frame, no pixel data) | 104 | 131 | - |
| `w_block`: the 2D GIF (`func_00237018`) | 84 | 20 | 22 |
| `w_load` (small loads; in the Dive ~2,500 a window, all unchanged, ~18 MB) | ~190 | - | 270-370 |
| `w_qwords_p2ref` (PATH2 object textures, ~20 us an op) | ~200 | - | ~190 |

What can run where the game thread puts the op is what depends only on the source's bytes: the same-bytes decision. The
rest (the stores, the source bindings, the kept blocks' stamps and versions, the register file) is GS state that the
draws read in order, so it stays in the queue's order on the GS side.

- **ldgen** (gsimage.c): the small loads are kept on the game thread as the large ones are (load_big's table, a second
  one of 256 rectangles and an 8 MiB budget). The same bytes again (ldsmall's dense sample under ldtrust's rules, or a
  whole compare one frame in imgtrust's N) go to the worker as `w_load_gen`, naming the kept copy's generation: no
  sample, no compare, no copy into the ring. New bytes are copied into a kept copy first. `ldgen=2`: the trusted ones
  compared whole too, the misses counted. `0`: as before (ldsmall).
- **lzcopy** (gsmem.c `kh1_gsmem_trxdir`): a local->local copy copied in every block still waiting anywhere (kblazy's
  kept blocks, texsrc's bound ones) before copying: TT's log has ~29 such flushes of all a window, the texanim copies.
  Now only the blocks the copy's rectangles touch (the source's by the pixel reads, the destination's before its first
  store). A block copied in keeps its stamp and version, so only the bytes' time moves. `0`: as before.

**Checked**: tests/host/gsimage_test.c (x86, 60 checks): ldgen's repeats taken on the game thread with no sample on the
worker, a missed change caught within imgtrust's frames, a sampled one at once, the source changed right after the put,
a random stream with pixel writes between (GS memory the source after every load), more keys than the table and more
bytes than its budget, check mode; lzcopy 0 / 1 copying out of and into blocks waiting in a source, overlapping with
DIR 3, the same pixels, other blocks left waiting.

**Not done yet** (to be added here): the host gxmcheck digests and picture hashes with the switches on and off and
`gsworker` 0 / 1 past frame 1,250; Vita3K dumps (Dive, Destiny Islands, Traverse Town); the Vita A/B. `gsworker` stays
1 by default until those show `gsworker=0` winning.

**What still blocks gsworker=0.** Moving work between threads only pays as balance: in Traverse Town with
`gsworker=0` the game thread does ~1.05 s of work a window and the GPU frame's thread ~1.9 s, so even perfectly
balanced over two cores the gain over the worker is ~3 % unless the work itself shrinks, which ldgen (no ring copy,
no worker check) and lzcopy (no whole flushes) do. What remains on the GS side and cannot move: PATH2's object
textures (`w_qwords_p2ref`, ~200 ms: block binding bookkeeping, in order with the draws), renderer B's uploads' binding
(~60-170 ms), the 2D GIF's register traffic and the recording and submit (~1.2-1.3 s). The freed core then holds only
the sound.

### GS memory, natively: the profile corrected, the local copies (2026-11-12, `feat/gs-native`, config.txt `cpfast=`, host `KH1_HOST_CPFAST`)

**The worker's op profile was wrong past 11 functions.** gsqueue.c keeps the worker's time by op function in
`KH1_GSQ_OPS` slots, and the last slot takes every op beyond them under the name of the first op that landed there.
With 12 slots that name was `w_qwords_p2ref` in every log since stage 6, so the "PATH2 object textures, ~200 ms" of
stage 7's tables was the sum of everything after the eleventh op (`w_bdraw`, `w_native_dir`, `w_path1`, `w_qwords_ref`,
`w_kick`, `w_qwords_p2ref` itself...). Now 32 slots and 1,400-character log lines (`gs worker ops:`, `recording ops:`).
Vita3K's Traverse Town log of 0.2.30 (tt_vita, frames 3,000-7,000; Vita3K's times are not the Vita's, the counts are)
lists `w_qwords_p2ref` at 68 ops and ~2 ms a window; the rest bucket's real members are `w_bdraw` (renderer B's draw
hand-off), `w_native_dir`, `w_qwords*`, `w_path1` and the per-send ops. PATH2's object textures are therefore **not**
one of the GS side's large items, and the stage-7 list of "what still blocks gsworker=0" overstated them.

**Where the worker's time is in the user's 0.2.0 run** (build/hw/user-run-0.2.0 in the main checkout: ~950 s of play,
mostly Destiny Islands (world 1), 475 watchdog windows; op addresses named with the 0.2.0 ELF, which the log's
`image: code 81001000+` offsets by 0x1000; ms a 2 s window averaged over the run):

| | ms a window |
|---|---|
| GS worker's CPU (threads line); its busy time | 923; 1,524 (of it 541 the frame op waiting for the GPU thread) |
| `w_block` | 319 |
| of it by sender: renderer B's uploads (`func_0015ff78`) / texanim's local copies (`func_001019c8`) / the 2D GIF (`func_00237018`) | 155 / 86 (peaks 200+) / 55 |
| the 12th slot ("`w_qwords_p2ref`", really the rest) | 318 |
| `w_load_gen`, `w_block_ref`, `w_ppp`, `w_qwords`, `w_load_big` | 68, 63, 60, 25, 22 |
| the frame op's copies for the GPU thread | 62 |
| inside the ops: texsrc's bindings / blocks stored from a source when read / CLUT loads / texture lookups | 59 / 79 / 100 / 163 |

The texanim copies stood out per op: ~50 a window, each 2-4 ms (212 ms in a 108-block window): a copy of a texture
animation's frame into the texture's place (TRXDIR 2), a pixel at a time through `kh1_gsmem_addr` twice,
`kh1_gsmem_read_pixel`'s waiting-block check and `put_at`.

**cpfast** (gsmem.c `cp_fast`): a local->local copy whose source and destination rectangles share no GS block is done
from both rectangles' address tables (`addr_rect`, the swizzle once a block, as the uploads' `trx_addrs`): every source
block and every destination block still waiting (kept blocks, texsrc bindings) copied in once, under the same reader
counts, then the pixels moved through `put_at` (CT32 / Z32 to the same format: `wr32` straight). With no block in both
rectangles no store can reach a pixel still to be read, so TRXPOS.DIR's order cannot change the result; overlapping
copies (and rectangles past 2,048 or over 128 K pixels) keep the old loop. The watchdog's `lzcopy=` line now also gives
`cpfast=N: C local copies (P K pixels), F by their address tables, T ms`. `cpfast=0` is the old loop.

**Checked**:
- tests/host/gsimage_test.c: 400 random copies over a region filled in four layouts, in ten PSMs (CT32, CT24, CT16,
  CT16S, T8, T4, T8H, T4HL, T4HH, Z32), the same and mixed formats, every TRXPOS.DIR, overlapping or not: with cpfast 0
  and 1 every one of the 16,384 blocks holds the same bytes and the textures' stamps and content versions are the
  same; 356 of the 400 took the tables. Removing the overlap test fails it (and lzcopy's overlapping case). The lzcopy
  cases (copies out of and into waiting blocks) pass with cpfast on. tests/host/gsfast_test.c passes.
- Host (en.iso, the gxmcheck binary in the Vita's order: `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1
  KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_NATVB13=2 KH1_HOST_GSQ_CHECK=250`), the
  di_start.txt route to frame 30,000 (title, New Game, the Dive's rooms; its room 5 from frame 28,123 is the first
  scene of any host route with texanim's copies), `KH1_HOST_CPFAST=1` against `0`: **all 120 GS digests (state and
  memory) identical**, 9 of them after the copies start; 836 local copies (5.1 M pixels), all 836 by their address
  tables with cpfast=1. No other host route has a local copy (the Dive's dive_en, Traverse Town's shop_en and the
  other sessions' routes all count 0; the build/mc0 saves are End of the World and Agrabah).
- Picture hashes (`KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`, same order): identical to frame 1,800 (14 checkpoints,
  before the copies); the run to 30,000 is in progress (build/gsn/runs/gx-c*.log).
- Vita3K: not a check here. Its `shot=` dumps are blank (the same bytes at every frame), and with `distart=1` or
  `pad=tt_vita.txt` an 8,000-frame run is still on the title menu (window screenshots), so no copy is made.
- **Vita: not run.** The Vita wedged (boots stopped at a disc read) and Vita runs were put on hold before any of this
  session's runs reached it. To run (VPK 0.2.30, `hw_run.sh`, alternated): `tt_vita.txt frames=7000` and
  `distart=1 frames=12000` with `cpfast=1` / `0`, then `gsworker=0` / `1`; the watchdog's `lzcopy=` line gives the
  copies' ms, the `gs worker ops:` line now names every op.

**What still keeps GS memory alive** (after this change; ms a window from the 0.2.0 run above unless said):
1. **Texture lookups' validation** (~163 ms, on the worker): the texture cache knows a texture is unchanged by GS
   memory's page stamps, content versions and block signatures, so every texture the GS path or a native draw binds
   is checked against the model. Retiring it means keying textures by their source (the game's buffer, texsrc's
   bindings) instead of by GS addresses.
2. **Renderer B's uploads** (`func_0015ff78`, ~155 ms of `w_block`: tags and A+D registers per upload, texsrc's binding
   ~59 ms, blocks stored from a source when read ~79 ms). Already bound to their source, not stored; what is left is
   per-upload GS bookkeeping (BITBLTBUF / TRXPOS / TRXREG, the binding, the CLUT load). The native draw could take the
   texture from the model's buffer directly, but the blocks' state must stay right for any later GS reader of those
   addresses (the next renderer B draw's CLUT load reads them), so this needs the native draw and the CLUT loads moved
   together.
3. **CLUT loads** (~100 ms): the palettes are read from GS memory (clutsrc keeps those whose blocks wait in one source).
4. **Local->local copies** (texanim, ~1 a frame per animated texture): cheaper with cpfast, still a CPU copy in GS
   memory, because the destination is an ordinary texture the cache decodes. A GPU copy would need the destination
   texture to be a GPU-side texture the cache hands out without decoding.
5. **Targets read as textures and the frame copy** (the frame op's copies ~62 ms; `pal readback`, `target upload` on the
   GPU thread): the GS-path draws that read a target go through the stored frame; the GPU thread's uploads into
   CPU-written targets (the slot capture's ~61,700 blocks a window) come from GS memory or a source (pendsrc).
6. **The font in the Z buffer's top byte** (T8H / T4HL / T4HH reads of a Z32 page) and **partial or unaligned uploads**
   (not whole blocks, so no binding): stored as before.
7. **The 2D GIF** (`func_00237018`, ~55 ms, up to ~210 ms in a busy window): register traffic and GS-path primitives;
   GS state rather than GS memory, but it runs in the worker's order.

Not on the list any more: PATH2's object textures (`w_qwords_p2ref`), a few ms a window once named correctly.

### Stage 7: textures keyed by their source, and the Destiny Islands cutscene's slowdown (2026-11-12, `feat/stage7-texsrc`, VPK 0.3.20-0.3.23, config.txt `texkey=`, `tgtclamp=`, `clutkept=`, `goto=`)

**The slowdown** (the user's 0.3.0 run, frames ~8,865-9,100, 6.5-7 pictures/s; the 0.2.0 run's frames 20,500-28,600 are
the same scene): the GPU thread at ~1.9 s a 2 s window, `gpu ops: texture 1458 ms (1073)`, `57344 KiB of textures
converted`, the texture cache with 0 decodes. `recording ops: 811086a1` is pipes.c `r_frame` (the 0.3.0 log's code
base is 8100f000: address - 0xF000 for addr2line on that ELF). Every heavy window is Destiny Islands world 1 room 3
(di04, entrance 10), its events di04_n041 / n042 / n043. Those events sample the 3D target (TEX0 `a8021a00 00000002`:
TBP 1a00, TBW 8, CT32, 1024 x 1024). cmdbuf.c `sampled()` decides whether a texture is a target's picture by checking
that no CPU upload landed in its pages since the target was drawn; it clamped the rows to the target but not the
columns, so a 1024-texel-wide texture over a 512-wide target was checked over pages outside it, where the game's
uploads land, and it became a *loose* texture: vitagl.c `loose_texture` (gxm.c `tex_loose` on the host), read out of
GS memory and converted each shown frame its key moved. 57,344 KiB = 14 shown frames x 4 MiB.

Found with two diagnostics kept in the tree: host/vita/looselog.h (the watchdog's `loose textures: N converted from GS
memory (K KiB)` line; `kh1-loose:` lines naming the first big ones' TEX0 and GS memory's target for their pages) and
a room jump, host `KH1_HOST_GOTO=ENTRANCE@FRAME` / Vita config.txt `goto=ENTRANCE@FRAME` (host/null/room.c: once,
from that frame with a player on the field, the current world's entrance asked for as a door would). With the user's
save 01 (Destiny Islands, world 1 room 1) loaded by load_en.txt, `goto=10@3500` walks into room 3 and its event.

**The changes** (each on by default, each with its off switch):
- **tgtclamp** (cmdbuf.c `sampled`): the columns checked are clamped to the target's row length (TBW x 64) as the rows
  already were. `tgtclamp=0` / `KH1_HOST_TGTCLAMP=0` is the old check.
- **texkey** (texcache.c, on ggdrn's 0.0.76 layout index, already in main; nothing to cherry-pick from
  `feat/NEON_WORKER_GS`): a lookup that is exactly one live texsrc binding (gsmem.c `kh1_gsmem_tex_src_direct`: the
  source pointer, its bytes, the source's stamp and tag) is answered by an index (source key, layout) -> slot, checked
  against the slot's layout and full key, right after the stamp hint. In 0.3.0's Destiny Islands windows 5,423 lookups
  a window went to the hint, then ~2,000 to the layout's stamp scan over ~27 entries, then the stage 4 source path's
  scan of all 256 slots. An index miss falls back to that scan and indexes what it finds (0.3.22 skipped the scan and
  decoded again: Traverse Town's lookups 161 ms against 123 ms off, fixed in 0.3.23). `texkey=0` /
  `KH1_HOST_TEXKEY=0`. The watchdog: `texkey=1: N lookups of one binding by its source key, A answered`.
- **clutkept** (gsmem.c): 512 kept CLUTs (`clut_hash` 9 bits) instead of 64 direct-mapped. Renderer B's palettes are
  source-keyed (clutsrc), but with 64 slots they evicted each other: in the user's 0.3.0 Destiny Islands windows ~1,307
  source-keyed CLUT loads a window were found the same 0 times; 0.3.20, ~45%. With 512, ~95%. `clutkept=64`.

**Checked**:
- tests/host/texcache_index_test.c `source_keys`: 40,000 lookups over mock sources with texkey 0 and 1, the texels
  handed out always the fresh ones, decodes and source decodes with texkey 1 never more. Dropping the full-key check
  in `sidx_find` fails it.
- Host (en.iso, the gxmcheck binary in the Vita's order, as in the sections above):
  - save 01 + `KH1_HOST_GOTO=10@3400` to frame 4,400, `KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1` from 3,300: texkey and
    clutkept on against off, **44/44 pictures and 17/17 GS digests identical**. tgtclamp 0 against 1: digests identical,
    10 of 44 pictures differ, frames 3,499-3,699, the event's first frames: the event's picture of the 3D target is
    now the target (PPMs at 3,549 compared, below).
  - The Dive (dive_en.txt) to 11,600, all three on against all three off: **46/46 GS digests identical** (state and
    memory). Pictures (`KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`): 90 of 92 identical; frames 10,249 and 10,499 differ,
    and runs with one switch off at a time put it on tgtclamp alone (texkey off and clutkept=64 give the all-on
    pictures). From frame 4,089 with `tgtclamp=0` the Dive's light on the floor reads TEX0 `a8020000 00000002`
    (TBP 0, the frame's own target, 1024 x 1024 over a 512-column target) as a loose texture out of GS memory; with
    tgtclamp it reads the target the GPU drew (frame 10,249's 3D picture: 44,625 bytes differ, the glow on the floor
    under the block). A run hashed only from frame 10,000 (`KH1_HOST_GXM_START`, no pictures drawn before) gives the
    same picture both ways.
  - The room-3 event at frame 3,549, `tgtclamp=0`: dark blotches over the sun in the 3D picture (GS memory's copy of
    the region the event reads); with tgtclamp the sun is clean.
- tests/port_selftest.sh passes in kh1-host-tc with three workarounds for main, none in a file this change touches:
  ps2mc_test's memory card checks fail in the container (`save: delete file`, `one save left`), dmawalk.c's test
  links lack `kh1_dma_cur_kind` / `kh1_clocksmp` (a stub object added), and vu0r_translate.py is run from the
  temporary directory without `--root` (given as `$ROOT/decomp`).
- Vita3K: not a check here (its `shot=` dumps are blank and a run stays on the title menu, as in the sections above).

**Vita** (`hw_run.sh`, renderer=native fps=1 wide=1; "off" = `texkey=0 tgtclamp=0 clutkept=64`; ms a 2 s window,
averaged over the frames given):

| route, frames | VPK | pictures/s on / off | what moved (on / off) |
|---|---|---|---|
| beach room 1, 2,600-3,480 | 0.3.22 | 27.1 / 27.2 | CLUT loads 68 / 94 ms; found the same 1,006 / 417 of ~1,000; layout scan 8.8 / 13.6 ms |
| room 3's event, 3,600-4,400 | 0.3.22 | **16.3 / 11.7** | loose 0.2 / 26,504 KiB; GPU texture ops 25 / 704 ms; the game's wait for the GPU 46 / 569 ms |
| room 3, 4,400-7,500 | 0.3.22 | **20.8 / 12.4** | loose 4 / 34,753 KiB; GPU texture ops 23 / 909 ms; the game's wait 5 / 789 ms |
| the Dive's walk, 4,800-6,700 | 0.3.22 | 28.8 / 28.7 | worker 722 / 743 ms; CLUT 37 / 57; layout scan 12 / 19; loose 60 / 301 KiB |
| the Dive's rest, 7,000-11,600 | 0.3.22 | 29.5 / 29.5 | lookups 84 / 92 ms; CLUT 34 / 43; layout scan 9.5 / 17 |
| Traverse Town, 3,000-7,000 | 0.3.22 | 21.6 / 21.7 | lookups **161** / 123 ms (index misses decoded again) |
| Traverse Town, 3,000-7,000 | 0.3.23 | 21.9 / 21.7 | worker 1,009 / 1,042 ms; lookups 112 / 123; layout scan 8.6 / 19.2; CLUT 90 / 106, found the same 1,335 / 631 of ~1,450; texkey answers 863 of 882 tries |

With the fix room 3 is bound by the game thread (~1,780 ms a window), no longer by the GPU thread.

**gsworker=0** (all three on): beach room 1 24.2 pictures/s (27.1 with the worker), room 3's event 13.7 and 18.9
(16.3, 20.8); the Dive's walk 28.6 (28.8), the rest 28.5 (29.5), the GPU thread at ~1.6 s a window (1.85-1.99 s in
room 3); Traverse Town 19.1 (21.9; 0.3.23, GPU thread ~1.87 s). The worker stays on by default.

**What still keeps the GS worker alive** (after this change): without it the GPU thread does the GS ops, the
recording and the submits at 1.6-2.0 s a window, so every scene that is not game-bound loses 1-3 pictures/s; the
worker's own ops are ~0.7-1.3 s a window. What is left on it:
1. **Texture lookups** (~70-190 ms a window): texkey answers the single-binding ones by their source; the rest
   (GS-path textures, several bindings, CLUT-indexed textures whose CLUT moves) are still validated against GS
   memory's stamps, versions and signatures.
2. **Renderer B's uploads' bookkeeping** (`func_0015ff78`: BITBLTBUF / TRXPOS / TRXREG, the binding, the CLUT load):
   bound to their source, not stored, but still run in the worker's order because a later GS reader of the same
   addresses (the next draw's CLUT load) must see them. Moving it needs the native draw to take the texture and
   palette from the model's buffer, a change on ggdrn's side (natdraw.c / vu1_draw.h `nd_*`): a proposal, not done here.
3. **CLUT loads** (~35-115 ms): clutkept finds ~95% the same, but each load is still a GS-memory read when it is not.
4. **texanim's local copies, targets read as textures and the frame copy, the font in the Z buffer, partial uploads,
   the 2D GIF** (`func_00237018`): unchanged, as in "GS memory, natively" above.
5. **Loose textures that are not targets**: Traverse Town still converts ~1.5 MB a window from GS memory (`kh1-loose:`
   TEX0 `20113600 00000006`, TBP 3600, 256 x 256 CT24, no target over its pages; with or without these switches). Why it
   has no cache slot is the next thing to look at.

### Stage 7: the GS ops on the game thread, measured; the worker stays (2026-11-12, `feat/stage7-retire`, VPK 0.4.30 / 0.4.31, config.txt `gsworker=2`, host `KH1_HOST_GSWORKER=2`)

**The question.** `gsworker=0` (the GS ops on the GPU frame's thread) loses 1-3 pictures/s because one thread then does
the GS side, the recording and the submits. The other way to drop the worker is to run the GS ops where they are put:
on the game thread, with no queue between. That removes the syncs (the game's waits for the worker: 450-570 ms a window
in the Dive's walk and Traverse Town), the cross-core hand-off and the worker's own waits for the GPU thread (the user's
0.4.0 run: up to 826 ms a window in slow windows). The recording and the submits stay on the GPU frame's thread as with
the worker.

**The change** (gsqueue.c `kh1_gsq_start_inline`, host/vita/main.c, host/null/main.c): `gsworker=2` makes the GS queue
with no consumer thread. A publish (every 16 KiB, `kh1_gsq_flush`, a sync, a wait, a full ring) runs the ops published so
far on the producer's thread, timed into the same `gs worker` counts. Then, as the worker does when it runs dry, it runs
the pool's idle hook and publishes the recording queue to the GPU thread. The ring, the joins and `kh1_gsq_hold`
(p2join) are the worker's, so every op sees the same data in the same order; only the thread differs. The frame copies
(`kh1_pipes_snap`) and the recording queue stay as with `gsworker=1`, and the sound goes to the free second core as
with `gsworker=0`. `gsworker=0` keeps its meaning (the GS ops on the GPU thread), and `gsworker=1` stays the default. VPK
0.4.30 had 0 and 2 the other way round; 0.4.31 has them as written here, and the tables below use these names.

**Vita A/B** (VPK 0.4.30, `hw_run.sh`, renderer=native fps=1 wide=1, one run each, every run to its `frames=` with 0 bad
DMA sends; ms of a 2 s window averaged over the frames given; "GS ops" is the queue's ops' run time, which on the worker
includes the frame op's waits for the GPU thread):

| route, frames | pictures/s: worker / game thread / GPU thread | game thread (worker / game thread) | GS ops (worker / game thread) | GPU thread (worker / game thread) | the game waiting for the worker |
|---|---|---|---|---|---|
| title + menus (dive_en 1.3k-4.7k) | 44.2 / **43.6** / - | 590 / 1,035 | 776 / 618 | 898 / 1,080 | 282 |
| the Dive's walk (4.8k-6.7k) | 28.7 / **28.7** / - | 915 / 1,545 | 1,303 / 824 | 1,150 / 1,252 | 456 |
| the Dive's rest (7k-11.6k) | 29.5 / **28.2** / - | 1,013 / 1,598 | 801 / 659 | 1,157 / 1,303 | 50 |
| Traverse Town (tt_vita 3k-7k) | 21.8 / **18.2** / 18.7 | 1,321 / 1,816 | 1,458 / 934 | 1,376 / 1,235 (1,872 with the GS ops) | 568 |
| Destiny Islands (distart 4k-12k) | 29.3 / **26.7** / - | 1,291 / 1,837 | 1,044 / 726 | 1,308 / 1,375 | 98 |

(The first `gsworker=1` Traverse Town run lost the Vita's FTP at 540 s, before the game wrote its log; the table's run
is the second, the same VPK and settings.)

**What it shows.** On the game thread the GS ops cost **0.6-0.95 s a window**, much less than on the worker (1.0-1.46 s,
which includes its waits for the GPU thread), but the game thread already has ~0.9-1.1 s of its own. Together they fill
the window (1.8 s in Traverse Town and Destiny Islands), so the game thread becomes the limit. It loses about as much as
`gsworker=0` does with the GPU thread at the limit (Traverse Town 18.2 against 18.7). Where the game thread had room (the
Dive's walk) it ties. Measured per shown picture in Traverse Town, the game thread's own work is ~24 ms and the GS ops
~26 ms; for the inline path to tie the worker (21.8/s, 46 ms a picture), the GS ops need to lose ~4 ms a picture
(~0.17 s a window), and to reach 30/s, ~17 ms a picture (two-thirds of them). Stage 1's cuts to the GPU thread help
`gsworker=0`, whose limit is the GPU thread (1.87 s in Traverse Town), not `gsworker=2`, whose limit is the game thread.
**`gsworker` stays 1 by default.**

**What the GS ops are, on the game thread** (`gs worker ops:`, named with the 0.4.30 ELF, whose log's code base 8103b000
is 0x3b000 above the link address; ms a window):

| op | Traverse Town | the Dive (4.8k-11.6k) | Destiny Islands |
|---|---|---|---|
| `w_block` (the GIF channel's blocks: texanim's local copies `func_001019c8` ~80, the 2D GIF `func_00237018` ~74, renderer B's uploads `func_0015ff78` ~62, in a TT window) | 275 | 166 | 253 |
| `w_gpu_frame` (the frame op: the frame copies for the GPU thread, the wait for the frame before's submit) | 166 | 127 | 109 |
| `w_ppp` (the particles' GIF blocks through the GS register path, one op a frame, ~2.4 ms each) | 131 | 80 | under 26 |
| `w_native_dir` (native payloads' hand-off to the recording) | 79 | 67 | 73 |
| `w_load_big` + `w_load_gen` (the game's image loads, kept by generation) | 138 | 116 | 77 |
| `w_block_ref` + `w_qwords_ref` + `w_bdraw` (DIRECT blocks and renderer B's draws by reference) | 113 | 69 | 159 |
| the rest (`w_kick`, `w_qwords`, `w_path1`, `w_send`, `w_qwords_p2ref`...) | 43 | 63 | 63 |
| **total** | **945** | **688** | **734** |

**Checked**:
- Host (en.iso, the gxmcheck binary in the Vita's order as in the sections above: `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1
  KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_NATVB13=2
  KH1_HOST_GSQ_CHECK=250 KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`), dive_en.txt, the worker against the GS ops on the
  producer's thread (the binary of 0.4.30's naming: `KH1_HOST_GSWORKER=1` against `0`): **11 of 11 GS digests (state and memory) and 22 of 22 picture hashes
  identical**, to frame 2,750 (boot, the title and its menus). The runs were stopped there: under qemu, with the Mac
  shared, they had slowed to ~250 frames in 50 minutes. The Dive's scenes are covered by Vita3K and the Vita below.
  Being the same ops in the same order on another thread, the mode cannot change what the ops compute. What it can
  change is when the game thread's own reads of GS state see it (they still sync first: a sync now runs the ops), and
  the digests check that.
- Vita3K (0.4.30, window screenshots; `shot=` dumps are blank in Vita3K, as noted above): the Dive to 11,600, Traverse
  Town (tt_vita) to 7,000 and Destiny Islands (distart=1) to 12,000 reach their `frames=` both ways. The Dive's pictures
  at frames 2,000-10,000 and Traverse Town's fight at 5,000 show the same scenes both ways (only the frame a capture
  lands on differs). Destiny Islands stays on the title menu in Vita3K, as before.
- The Vita runs above: every route to its `frames=` both ways, 0 bad DMA sends.
- VPK 0.4.31 (the final names): one Traverse Town run with `gsworker=2` logged `GS side: the game's thread at each
  publish ... (gsworker=2: no GS worker)`, then stopped at frame 1 after the first disc reads and timed out at 1,500 s.
  That is the Vita's wedged-boot symptom (the sections above). 0.4.30 ran the same mode to 7,000 frames an hour earlier,
  and 0.4.31 changes only the names. Not retried; the Vita needs a restart before the next run.

**What still blocks retiring the worker** (exactly). Both no-worker modes put ~0.7-0.95 s a window of GS ops onto a
thread that already does ~1-1.3 s. Retirement pays when one of these holds:
1. **The GS ops shrink by ~0.2 s a window to tie, or by ~0.6 s for 30/s in Traverse Town (at today's picture rate)**, so that they fit beside the game on
   the game thread (`gsworker=2`). The table names the parts. They are the GS path's own draws (`w_ppp`'s particles and
   the 2D GIF's register traffic and primitives: recording ops made from the builders' records instead of GIF packets
   decoded through gsregs.c), the frame op's copies (`kh1_pipes_snap`: needed while the GPU thread reads GS memory, so
   the targets read as textures and the GPU thread's uploads into CPU-written targets must come from their sources
   first), texanim's local copies, renderer B's uploads' bookkeeping, and the image loads. None of these moved in this
   change; each is its own piece of work in ppp.c / dmawalk.c / gsimage.c / pipes.c.
2. **Or the GPU thread's recording and submits shrink** (stage 1, `feat/stage1-batch`) by ~0.15 s a window to tie the
   worker in Traverse Town (`gsworker=0`: 1.87 s at 18.7/s, ~4 ms a picture over) or by ~0.6 s for 30/s, so that
   `gsworker=0` fits on it. Re-measure `gsworker=0` against 1 on top of stage 1's merge.
3. **Or the game thread's own work shrinks** (the walk, the VU1 programs, the game's code), which helps `gsworker=2`.

Until then the worker is the cheapest way to use the second core: it runs ~1.0-1.5 s of GS ops and waits beside the game.
The switch stays so each of the three can be re-measured as the work lands: `gsworker=0` (GPU thread), `gsworker=2`
(game thread), `gsworker=1` (the worker, the default).

### The GS ops shrunk (2026-11-13, `feat/gs-ops-shrink`, VPK 0.5.32, config.txt `cluthash=`, `clutlazy=`, `cpblk=`, `srchash=`, `kbpages=`; host `KH1_HOST_CLUTHASH`, `KH1_HOST_CLUTLAZY`, `KH1_HOST_CPBLK`, `KH1_HOST_SRCHASH`, `KH1_HOST_KBPAGES`)

**The question.** The section above ends with what blocks retiring the GS worker: run on the game thread
(`gsworker=2`) the GS ops must lose ~0.17 s a window to tie the worker in Traverse Town and ~0.6 s to reach 30/s. This
section re-measures the ops on 0.5.0 and cuts five pieces of work that repeated every op or every frame. The host
checks and a first Vita A/B follow; the final VPK's Vita runs and the `gsworker=2` run are still owed (the Vita
wedged twice during this session).

**The ops on 0.5.0** (the user's run of main, build/hw/main-0.5.0-tt in the main checkout: tt_vita, `frames=7000
renderer=native fps=1 wide=1`, the 51 windows of frames 2,907-7,000, 22.0 pictures/s; `gs worker ops:` named with the
0.5.0 ELF, whose log's code base is 0x1b000 above the link address; ms a 2 s window, the worker's thread):

| op | ms | ops a window | what it is |
|---|---|---|---|
| `w_gpu_frame` | 472 | 81 | the frame op: 358 waiting for the GPU thread, 74 the frame copies, the rest the marks |
| `w_block` | 358 | 5,913 | the GIF channel's blocks; by sender: renderer B's uploads (`func_0015ff78`) 116, the 2D GIF (`func_00237018`) 86, texanim's local copies (`func_001019c8`) 80, six smaller ones ~75 |
| `w_ppp` | 145 | 66 | the particles' GIF blocks |
| `w_load_big` | 109 | 52 | the large image loads (every one unchanged), ~2.1 ms each |
| `w_native_dir` | 103 | 5,378 | native payloads handed to the recording, with their state and texture lookups |
| `w_load_gen` | 77 | 1,810 | the small image loads kept by generation |
| `w_qwords_ref` + `w_block_ref` + `w_bdraw` | 147 | 5,783 | DIRECT blocks and renderer B's draws by reference |
| the rest | 45 | | `w_qwords`, `w_send`, `w_path1`, `w_qwords_p2ref`, `w_kick`, `w_path1n` |
| **total** | **1,456** | | 1,098 without the wait; the thread's CPU time is 1,017 |

Inside the ops (the watchdog's own counters, the same windows): texture lookups 131 ms (89 the cache's get: 42 the
block signatures, 18 the decodes, 8 the stamp scan); CLUT loads 93 ms on pipes.c's side (12,085 loads, ~150 a frame;
gsmem.c's side of a load, `kh1_gsmem_tex0` and `clut_kept`, is not in that number); 12,504 blocks stored from a
source (83 ms): 9,566 for "uploads", 2,290 for signatures, 635 for rectangle reads; cpfast's local copies 92 ms for 33
copies of ~5,900 pixels, **2.8 ms each** (Destiny Islands: 55 a window, 150 ms; cpfast had never run on the Vita).

**A host profile of the GS side** (the ARM build under qemu-arm, `tools/vita/build.py --linux-arm`, `KH1_HOST_PCPROF`,
with `KH1_HOST_GSWORKER=2` so the GS ops run on the profiled game thread and `KH1_HOST_GSQ_CHECK=250` so the recorder
runs; Traverse Town's First District by `KH1_HOST_GOTO=3,0,0` with tt2_en.txt, frames 4,200-7,000; qemu's samples
rank instructions, not the A9's cache misses). The GS side is 28 % of that thread's samples. Its largest cluster,
~18 %, is the CLUT loads: `kh1_palcache_get` (the hash of 256 entries and the scan of the 256 palette slots),
`clut_kept` (four swizzled addresses and the compare of up to 1 KiB of block words), `kh1_gsmem_tex0`'s 256-entry copy
into the CLUT buffer, `kh1_gsmem_clut` and 1 KiB copies. Then the GIF path a vertex (`gs_strip`, `gif_qword`,
`kh1_gs_packed`, `kh1_gsmem_draw`), `tex_scan` and `prim_state`. The report of blocks stored from a source now splits
the "uploads" reason in three (over part of a block, in pieces, from kept blocks): on that route 548,772 of the
559,000 were **uploads from kept blocks** storing the bound block under them only to compare it.

**The five cuts** (all in gsmem.c, each on by default with a 0 that is the code as before):

- **`cluthash`** (`clut_kept`). A CLUT load whose blocks are in GS memory was kept one palette an address and found
  again by comparing the blocks' words. The fields' textures go through the same few slots with their palettes (A, B,
  A at one CBP), so most loads found another palette's words: the entries were read through the address tables,
  converted and hashed for the palette cache again. Now the key is the CLUT's address and format with its blocks'
  content hashes (`blk_h0` / `blk_h1`: the block uploads leave them; a block stored otherwise is hashed once, as a
  texture's signature does), 512 slots, a slot a palette with its entries and their conversion. pipes.c's table of
  the palette slot each kept conversion was got for (`pal_ids`) is now by kept slot, not by the id's low 6 bits, so
  two live palettes no longer take each other's place there (each time one did, `kh1_palcache_get` hashed and
  scanned). The entries are a function of the blocks' words; the words are known by 64 bits of hash a block, as the
  texture cache's signatures. `cluthash=2` is the check mode: a load found by its hashes also reads its entries as
  before and compares them.
- **`clutlazy`** (`clut_flush`). An 8-bit load from a kept slot copied its 256 entries into the CLUT buffer (512
  16-bit stores), though with the slot's conversion kept nothing reads the buffer for most loads. The copy now waits
  until something reads or partly writes the buffer: a texel's value, a conversion made from the buffer, a 4-bit
  load, an 8-bit load of a 16-bit CLUT (it leaves the high halves), or the kept slot's entries about to be replaced;
  a CT32 8-bit load writes all of the buffer, so it simply takes a waiting copy's place. `clutlazy=2` is the check
  mode: a shadow buffer is written at every load as before and compared with the buffer at every read.
- **`cpblk`** (`cp_blocks`). A local->local copy in one format whose rectangles are whole blocks (texanim's frames,
  64 x 64 and 128 x 64 out of an atlas) is done a block at a time: a block's pixels lie in it the same way wherever
  the block is, so the destination's 256 bytes are the source's. Each block is compared and copied when it differs,
  and its page and block state left exactly as the pixels' stores leave them (the page touched; with a byte changed
  the block's version and the page's stamp moved; the drawn bits cleared when a byte changed or a draw had marked the
  page). cpfast's rules for the rest: no block in both rectangles, every waiting block copied in first. Formats whose
  pixels own their words (CT32, Z32, the 16-bit ones, T8, T4); anything else, and anything not aligned, is cpfast's.
- **`srchash`** (`sbm`). A block bound to its source (texsrc) had no content hash until something stored it, and
  three readers stored it only to learn that hash. The hash a store finds is now kept by what the block's bytes are a
  function of: the binding's source, size, sample and generation (the texture cache's source key), its PSM and row
  length, and the block's place in the rectangle. The memo is by binding: an entry a key, found once a bind, with a
  hash pair for each of the rectangle's blocks from a 48 K-pair pool that starts again when full. A block bound
  again under the same key has its hash at once: a texture's signature reads it without storing the block, a CLUT
  load hashes nothing, and an upload from kept blocks compares hashes and leaves the kept block waiting in its place
  without decoding the source. The trust is texsrc's own (a source with the same address, size and sample holds the
  same bytes). `srchash=2` is the check mode: every hash taken from the memo is compared with the block decoded from
  its source and hashed. (0.5.31 had the memo as one table with a probe a bound block. Traverse Town binds ~100,000
  blocks a window, and on the Vita the probes took the bindings from 59 to 114 ms a window, most of what the cut
  saved; 0.5.32 is the form above.)
- **`kbpages`** (`kb_apply`). An unchanged upload matched by its generation whose pages were stored to since (a CLUT
  uploaded beside the texture each frame) went through every kept block of its rectangle to find all but a few
  unchanged. `kh1_gsmem_image_same` already knows which pages were stored to; the blocks in the others are passed
  over (they are as the last upload left them, and their pages' drawn bits are cleared by the caller as before).

The report lines: the watchdog's `cluthash=`, `clutlazy=`, `srchash=`, `kbpages=` lines and `cpblk=N: C by whole blocks`
at the end of the `lzcopy=` line (the host prints the same at the end of a run); `blocks stored from a source, by
reader:` has the three new reasons.

**Checked on the host**:
- tests/host/gsimage_test.c, a new block for cpblk: 600 random local copies in CT32, T8, T4 and CT16 over four filled
  regions (the same region or another, overlapping or not, 1 in 8 not block-aligned), with texture stamps, versions
  and signatures asked between them: with cpblk 0 and 1 every one of the 16,384 blocks holds the same bytes and every
  stamp, version and signature asked is the same; 464 of the 600 went by whole blocks. (Two things about that file
  found on the way: the cpfast block before it asks its stamps with TEX0's high word 7, a height of 2^12, for which
  `kh1_gsmem_tex_stamp` and `_ver` return 0, so its "same stamps and versions" check compares nothing - left as it is,
  the new block asks 256 x 128 and 64 x 64 textures; and a reset keeps the stamp and version counters going while the
  fills' uploads are stored on the first pass, kept on the second and copied from kept blocks from the third on, so
  two passes come first and the stamps are taken relative to the first region's.) gsimage_test and gsfast_test pass
  with all five on (their texsrc, kblazy, lzcopy and clutsrc cases run with the new defaults). tests/port_selftest.sh
  does not link gsimage_test on main (`kh1_clocksmp` and `kh1_dma_cur_kind` are undefined there): run here with a
  two-line stub, not fixed in this change.
- The ARM build under qemu-arm in the Vita's order (`KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1
  KH1_HOST_VU1=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_NATVB13=2 KH1_HOST_GSQ_CHECK=250 KH1_HOST_GSWORKER=2`),
  build/mc0's save, tt2_en.txt with `KH1_HOST_GOTO=3,0,0` (the title, the load, Traverse Town's First District from
  frame 2,838) to frame 7,000, all five on against all five 0: **28 of 28 GS digests (state and memory) identical**,
  and identical to the build before the change. The counts of that run: 3,606,724 CLUT loads by their blocks'
  hashes, 3,504,683 found kept (97 %), 216 blocks hashed for them; 1,026,891 8-bit loads left their buffer copy
  waiting, 573,417 copies made for a reader; 4,064,793 bound blocks took their hash from the memo (8,178,465 had
  none: blocks nothing ever stored), 625,020 not stored under an upload from kept blocks, the memo never full;
  706,208 kept blocks passed over by kbpages (0.5.31's run); blocks stored from a source 942 K -> 174 K (for uploads
  from kept blocks 542,796 -> 736, for signatures 208,894 -> 10,098, for rectangle reads 180,320 -> 153,104).
- The check modes on the same route (`KH1_HOST_CLUTHASH=2 KH1_HOST_SRCHASH=2 KH1_HOST_CLUTLAZY=2`): **0 of 3,504,683**
  CLUT loads found by their hashes had other entries than the blocks give; **0 of 4,064,793** hashes taken from the
  memo differed from the block decoded from its source and hashed; **0** reads of the CLUT buffer found it other than
  the shadow written at every load; the 28 digests again identical.
- Every texture a lookup hands the GPU compared with GS memory's own decode of the same TEX0 (`KH1_HOST_TEXCHECK=1`,
  the same route; cluthash, cpblk, srchash and kbpages on, 0.5.31's code): **2,410,502 textures (1.70 G texels), 0
  differ**, the 28 digests identical.
- qemu's profile cannot size the change: the same frames gave 210 K to 370 K samples from run to run with the VM
  shared by five sessions, and the route has no local copy at all (only di_start past frame 28,123 has, as the cpfast
  section says). It names what moved (`clut_kept`, `kh1_palcache_get`, the stores from a source down; the bindings
  up by the memo's lookup); the Vita runs below size it.
- Picture hashes (the x86 gxmcheck binary, `KH1_HOST_GXM_HASH=1`): **not run** (its build and a Traverse Town run take
  hours under qemu-i386 with the VM shared by five sessions). What stands in for it: the digests cover every byte of
  GS memory and the register file; the textures and palettes the recorder is handed come from that state through the
  texture and palette caches, whose new hit paths the three check modes compare entry by entry.

**Vita A/B** (VPK 0.5.31: cluthash, cpblk, srchash in its first form and kbpages, no clutlazy; `hw_run.sh`, tt_vita,
`frames=7000 renderer=native fps=1 wide=1`, on against `cluthash=0 cpblk=0 srchash=0 kbpages=0`, one run each, both to
their `frames=` with 0 bad DMA sends; the windows of frames 2,910-7,000, ms a 2 s window; `gs worker ops:` named with
the 0.5.31 ELF):

| | off | on |
|---|---|---|
| pictures/s | 22.00 | 22.35 |
| game thread / **GS worker** / GPU thread (the `threads:` line) | 1,308 / **1,027** / 1,363 | 1,322 / **901** / 1,380 |
| the GS ops' run time; of it waiting for the GPU thread; **without the wait** | 1,428; 361; **1,067** | 1,393; 474; **918** |
| the game waiting for the worker | 546 | 521 |
| `w_gpu_frame` (of it the wait, the frame copies) | 433 (361, 84) | 566 (474, 88) |
| `w_block` | 354 | 231 |
| `w_ppp` | 144 | 147 |
| `w_native_dir` | 114 | 104 |
| `w_load_big` | 112 | 85 |
| `w_load_gen` | 74 | 30 |
| `w_block_ref` | 59 | 104 |
| `w_qwords_ref` | 56 | 40 |
| `w_bdraw` | 35 | 33 |
| the rest (`w_qwords`, `w_path1`, `w_send`, `w_qwords_p2ref`, `w_kick`, `w_path1n`) | 48 | 53 |

Inside the ops, off -> on: the local copies 103 -> 2 ms (all 33 a window by whole blocks); blocks stored from a
source 12,358 (83 ms) -> 815 (7 ms), for uploads from kept blocks 9,457 -> 381 and for signatures 2,321 -> 93; the
CLUT loads on pipes.c's side 91 -> 65 ms (10,529 of 10,768 loads found kept by their hashes; palettes looked up in the
palette cache 4,548 -> 3,047, of which ~2,700 either way have no kept conversion to be found by);
texture lookups 132 -> 117 ms (the block signatures 42 -> 25); 11,008 kept blocks a window passed over by kbpages.
Against that, **the bindings went from 59 to 114 ms** (`w_block_ref` 59 -> 104): 0.5.31's memo was probed once a
bound block, ~100,000 a window. 0.5.32 has it by binding (one lookup a bind, the hashes read in a row); that form is
checked on the host and **not yet run on the Vita**.

**What it shows.** The worker's thread does 126 ms a window less (1,027 -> 901) and its ops without the wait 149 ms
less (1,067 -> 918). With the worker the picture rate does not move beyond a run's noise (22.0 -> 22.35): Traverse
Town's limit there is the GPU thread, and what the worker saves it spends waiting for it (361 -> 474 ms). One thing
moved onto that thread: blocks left waiting in their source at the frame copy are decoded by the copy's readers when
read, 1,024 -> 2,676 a window (the frame copies' notes 1,188 -> 2,846); its busy time read 1,363 -> 1,380, inside a
run's noise, to be watched in the 0.5.32 runs. For the inline path the stage-7 arithmetic asked ~170 ms a window off
the ops to tie: 0.5.31 gives 149, and 0.5.32 should give the bindings' ~55 back and clutlazy's part on top. That is
an estimate from one pair of runs on the worker, not a `gsworker=2` measurement.

**Not measured, and why.** The Vita wedged at the first disc read twice during this session (13:16: another session's
run stopped at `PlatCdRead lsn 68448, 26 sectors, frame 1` and timed out, then came back about 13:34; again from
15:31, two runs in a row past their boot until timeout). The 0.5.31 pair above ran in the window between; this
session's 0.5.32 queue never got the lock (it is not first come first served: one session's batch held it for five
runs) and was taken out both times, so none of its runs touched the Vita. Still owed, each `hw_run.sh` with
`renderer=native fps=1 wide=1`, off = `cluthash=0 clutlazy=0 cpblk=0 srchash=0 kbpages=0`, VPK 0.5.32 from build/VPK of
this worktree:
1. tt_vita `frames=7000` off, then on: the table above again (the bindings' ms in the `texsrc=` line should be back
   near 59, `w_block_ref` with it).
2. The same two with `gsworker=2`: the inline path's pictures/s against the worker's ~22, which is the number this
   work is for.
3. `distart=1 frames=12000` on and off: cpblk's copies are 55 a window there (150 ms in the 0.5.0 log).
`gsworker` stays 1 by default; nothing here measures a reason to change it yet.

### Stage 1 again: fewer, bigger draws (2026-11-12, `feat/stage1-batch`, VPK 0.4.10, config.txt `xjoin=`, `drawstat=`, host `KH1_HOST_XJOIN`, `KH1_HOST_DRAWSTAT`)

**Why.** The user's 0.4.0 Vita run in Destiny Islands (`build/hw/user-run-0.4.0/kh1.log`, the window ending at frame
11,037, 25 pictures in 2 s): the GPU thread is busy the whole window, 2,011 ms (`recthread=0`: recording 1,080 ms, the
submit 930 ms), and the GS worker waits 826 ms for it. 17,960 draws a window (~690 a picture, two frame ops a picture),
16,022 of them native draws from natvb's memory; `gpu ops: draw 311 ms` (17.3 us a draw), and the per-draw state
(texture, uniforms, programs, regions) and the recording's commands ("the batcher and new commands" 251 ms, "the joins"
173 ms) scale with the draws too. vitaGL's packed draw already keeps the last vertex program (an MRU), and the port's
uniform, attribute and texture-mode caches keep most state: what is left a draw is GXM's own work. So the draw count.

**Why draws are not joined: `drawstat` (host/port/drawstat.c, opt-in).** At each frame's end, for each draw command
after the first of its pass, the first difference from the draw before it: the kind (native or GS path, vertex form,
cull), the pipelines, the texture binding, the palette alone, sampler, uniforms, scissor; with none, a native draw's
matrices (its home before the draw before's end), a kept index list, or something else. Then what lies between them
(uploads, copies, CLUT loads filled / read back / only bound, texture decodes), and a ceiling for sorting: within a
pass, between barriers (a blended draw, no depth write or test, an upload, a copy, a CLUT read back), each material
counted once. config `drawstat=1` (a line a watchdog window), host `KH1_HOST_DRAWSTAT=N` (a line every N frames).

Host, main + ggdrn's picks below (kh1-gxmcheck, trace 2, VITALIKE, native, wide), a 50-frame window:

| | draws a frame | kind | pipeline | texture | palette | matrices | other |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Destiny Islands beach, still (`beach_still_vita.txt`, the user's card, ~4,200) | 144 | 1,150 | 961 | 1,900 | 0 | 2,050 | 950 |
| Traverse Town (`load_en.txt`, save 07 only, ~5,100) | 189 | 650 | 1,075 | 1,475 | 0 | 2,175 | 3,500 |

- **Palette: none.** ggdrn's 0.0.99 result (every CLUT boundary a real palette change) holds in another form: two
  neighbouring draws never differ in the palette alone; when the palette changes the texture does too.
- **Other: all GS path draws**, the same material, kept apart only by transfers between them (a CLUT load for another
  texture and back, a texture decode, an upload into GS memory): 19 a frame on the beach, 70 in Traverse Town (19 of
  them only CLUT bindings of the same slot). Exactly what `xjoin` below takes.
- **Matrices**: of the 2,050 on the beach, 650 have identical overlapping matrices (pairs vb_join is not asked about:
  a chain's part or a kept list's draw), 225 would fit side by side in u_m's 32 matrices if re-homed, 1,175 need more
  than 32 together. In Traverse Town 1,800 of 2,175 need more than 32. Re-homing alone (a run's vertices' matrix indices
  rewritten into a copy of its entry) would gain the "fit" ones only (~5 a frame); the rest needs a bigger u_m
  (shadergen.c, `KH1_NAT_MATS`), which doubles the vertex uniform buffer each native draw reserves. Not done here;
  measured for the next step (drawstat's `matrices:` part: instances, kept lists, matrices needed 64 / 96 / 128).
- **Sorting** by material between barriers would give at most 148 -> 126 draws a frame on the beach and 189 -> 177 in Traverse Town (before xjoin):
  most draws are blended or write no depth (the game's alpha blend even on opaque models), so the painter's order
  pins them. No sort.

**ggdrn's commits taken** (`origin/feat/NEON_WORKER_GS`, cherry-picked with `-x`, his authorship kept):
`009bc0f8` Join cached draws with identical matrix overlap (`natvboverlap=`), `91d6b4f7` Classify cached draw boundary
rejections, `011fcc81` Classify cached draw CLUT boundaries, `62443b9f` Classify kept index-list boundaries,
`37f619da` Extend compatible natjc kept lists (`natjcext=`). Changed in the merge: main's `KH1Cmd.sk` replaced `wtex` in
vb_join's checks (wide-fixes), so his three new checks use `c->sk != 0.0f` too; the docs index lines merged. Not taken:
`b67f725a` Reduce vertex uniform uploads per draw (main's `unirows=` from gpu-submit does it; his own `6970151d` dropped
his copy for main's), `89055887` the natjc entry capacity (needs his `jcdiag` diagnostics; in the 0.4.0 log natjc is
full by bytes, 8,187 of 8,192 KiB with 3,607 entries, not by entries), `00a49bfe` primprep (his 0.0.79 Vita result: no
gain; main's primbulk covers the GS path's bulk). On the host the overlap join takes the beach from 148 to 144 draws a
frame (matrices 2,225 -> 2,050 a window).

**`xjoin` (cmdbuf.c `xjoin_ok`, default 1; config `xjoin=0`, host `KH1_HOST_XJOIN=0`).** A GS path primitive whose batch
opened only because transfers came between (batch.h's break: an upload or copy in GS memory, a CLUT load, a texture
decode) goes on in the open draw command when it would make the same command: the same batch key, texture entry, palette
slot (an indexed texture's), u stretch; no target sampled; the open command still the last to take vertices (the ring's
head right after them); no column group held; the pass not split. The commands between then run after the draw on the
GPU, which is exact because none of them writes a target or reads one (target uploads, copies and CLUT read-backs refuse
the join) and none fills the texture entry or palette slot the draw reads (the caches never refill what a draw of the
frame uses; checked anyway). Native draws never join this way (vb_join / natjc / natbjoin keep theirs).

| | draws a frame, off | on | |
| --- | ---: | ---: | --- |
| Host, the beach still | 144 | 125 | -13 % |
| Host, Traverse Town | 189 | 119 | -37 % |
| Vita3K, the beach still (VPK 0.4.10, the window to 4,410; all new switches off / on) | 122 | 108 | -11 % |

On the Vita's heavy Destiny Islands view the GS path is only ~1,940 of 17,960 draws a window (the rest native), so
xjoin's share there is smaller than on the host's beach (estimate: ~1,000 draws a window, ~5 %); Traverse Town, with
more GS path draws, gains more.

**Checks.**
- cmdbuf_test: 93 checks (3 new: the join across a CLUT binding and another entry's decode; xjoin=0; no join when the
  open draw's entry is filled between). batch_test and primbulk_test pass.
- Host GS digests (`gsq digest` state and memory, every 250 frames) identical with xjoin 0 and 1 on the beach to 4,300.
- Host picture hashes, all new switches on against off (`KH1_HOST_XJOIN=0 KH1_HOST_NATVBOVERLAP=0 KH1_HOST_NATJCEXT=0`):
  identical. The beach still to 4,400 (a picture every 1,000 frames, then each of 4,396-4,400): 16 hashes, all GS
  digests; Traverse Town (`load_en.txt`, save 07) to 5,200: 18 hashes, 20 digests; the Dive (`dive_en.txt`) to 11,600:
  30 hashes, 46 digests (the Dive: 104,099 GS path primitives joined by xjoin).
- Vita3K (VPK 0.4.10, the beach still, `shot=4400,1,3`): the six dumps byte-identical on and off.

**The Vita (not measured).** The first run (VPK 0.4.10, the beach route, the user's card copy in `mc_sb`) froze at the
first disc read (the log ends at `PlatCdRead lsn 68448, 26 sectors, frame 1`) and timed out; hw_run put the user's
files back. As agreed, no retry: the Vita A/B (`xjoin=0` against the default, Destiny Islands room 0 and Traverse Town)
and `recthread=1` with the new numbers are still to do (`build/sb/hw.sh` in the worktree has both routes). Note the
eboot upload went through: the Vita has 0.4.10's eboot, not 0.4.0's.

**How much GPU-thread time is left, and gsworker=0.** Without a Vita run, an estimate from 0.4.0's window: ~1,000
fewer draws of ~52 us of the GPU thread each (the submit's 930 ms over 17,960 draws, plus ~25 us of recording a
command) is ~60-75 ms of the 2,011 ms, so the GPU thread stays at ~1,940 ms a 2 s window: still the limit, and the GS
worker still waits for it. `gsworker=0` (the GS work on the GPU thread) cannot pay while that thread is full; it needs
the GPU thread under ~1,200 ms a window first (stage 7's numbers: the worker's ~1,000 ms would move onto it). What would
get there: the matrices reason (a 64-matrix u_m with re-homed entries, up to ~30 % of the beach's draws), and the two
frame ops a picture (item B's note: the second is recorded and submitted whole).

### Stage 8: sound on the Vita natively

**Steps 1 and 2 done 2026-10-31** (sound-spec 6, "The driver as C and the mix in passes"): the whole driver is
translated to C at build time rather than function by function, and the mix runs in passes with NEON sums; host
output byte-identical, ~2.5x fewer ARM instructions. **Measured on the Vita and cut further 2026-11-09 (0.0.47)**:
see "Stage 8 on the Vita" below. No short buffers anywhere; the sound threads' time down by a third; step 3 not
needed. **Closed 2026-11-13 (0.4.70)**: every switch timed on the Vita, all kept on (the sound threads -38 to -40%
against 0.0.44's sound, no underruns); see "Stage 8 on the Vita, closed".

Three steps, cheapest first; each stops if the sound line shows no short buffers and its threads' time is small:

1. **More of the driver as C**: profile the IOP instructions per function on the Vita (the interpreter counts
   them), and turn the hot ones into C the way func_00150 / 00434 / 004f0 / 0d8dc were (patched only on a
   matching hash, `KH1_HOST_IOP=nonative` turns them off). The per-tick sequencer and voice loop are the
   candidates. Gain: the tick thread's time roughly halved.
2. **The mix in NEON**: spu2.c's ADPCM decode, the 4-point interpolation and the volume mix four or eight
   samples at a time, and the reverb's taps. Gain: the mixer thread's time roughly halved (the title's music kept
   it busy ~1.2 s per 2 s).
3. **The Vita's own voices (optional)**: sceNgs plays PS-ADPCM (VAG) voices and has a reverb, so the SPU2's voices
   could map to NGS voices and the mix leave the A9. It does not match the SPU2 exactly (ADSR rates, the reverb
   algorithm, no pitch modulation), so it is a choice to make only if 1 and 2 are not enough.

- The driver itself (sequences, banks, the SE table) stays the disc's: rewriting it from its formats is not
  planned (sound-spec 6 explains why the port runs it).
- **Tested by**: tools/host/sndplay.c's WAV over music110 and the Dive run's WAV byte-identical for steps 1-2 (a
  NEON mix may differ by rounding: then within one LSB, checked by a sample compare); the Vita's sound line.

#### Stage 8 on the Vita (0.0.47, 2026-11-09): the first numbers, the callbacks as C, the mix in NEON

**How it was measured.** One VPK (0.0.47) with every change behind a switch, and the switch flipped every watchdog
window inside one run (`sndneonab=1`, `iopcbab=1`, below), so "off" and "on" see the same scenes a window apart.
Two pad scripts on Shay's Vita (renderer=native, the sound on cores 0-2 above the game's threads, sndprio=-4: core 3
was refused, no CapUnlocker): dive_en.txt to frame 11,600 (the title and its music, New Game, the Dive) and
shop_vita.txt to 10,100 (the title, a save, the world map, Depart, a Traverse Town walk). Every number is a mean of
the 2 s windows in a stretch; "ms" is the thread's wall time in the driver or the mix per 2 s window (preemption
included); "pics" the pictures shown in the window.

**The first numbers (everything off, as main 0.0.44 ran).**

| stretch | voices | tick ms | mix ms | short buffers | IOP instructions (interpreted) |
| --- | --- | --- | --- | --- | --- |
| title, idle (dive_en 0-1,000) | 0 | 28 | 158 | 0 | 2.1 M (0) |
| title music (dive_en 1,800-3,000) | 23 | 152 | 660 | 0 | 10.5 M (15 K) |
| the Dive (dive_en 8,000-11,600) | 14 | 240 | 453 | 0 | 9.1 M (0.98 M) |
| world map, Depart (shop_vita 4,400-8,000) | 15 | 173 | 533 | 0 | 9.3 M (0.61 M) |
| Traverse Town walk (shop_vita 8,000-10,100) | 21 | 190 | 626 | 0 | 9.7 M (0.44 M) |

No buffer came out short in any window of any run, at sndprio=-4. The two threads took ~700-820 ms of the 2 s in
the busy stretches (the mixer about two thirds of it), on the same cores as the game, the GS worker and the GPU
thread. The tick thread never waited for the lock (0-1 ms a window: the game's own RPCs are short).

**Step 1: the driver's callbacks as C** (tools/host/iop_translate.py). The sound line's new count of the
instructions the interpreter still ran (0.98 M a window in the Dive) pointed at the translator, not at the driver's
hot functions: a profile (iop.c built with `-DKH1_IOP_PROF`, the host runner over the Dive, `KH1_HOST_IOPPROF=FILE`)
put 97% of them in +0x2a10 ... +0x2fb8, a dozen functions the driver keeps in a table in its data (+0xecc8) and calls
with jalr: the sequencer's event handlers. The translator only took `jal` targets and lui / addiu pointers, so these
ran on the interpreter, nested, at every queued send. It now also takes every code pointer in the data that starts
right after a `jr ra` and that no function found before reaches: 263 of 269 functions as C (was 93 of 98; 170 of
them callbacks; the 6 left can block). The functions found before are checked to come out the same, and the
translation marks the callbacks so they can be switched: config.txt `iopcb=0` (host `KH1_HOST_IOP=nocb`) leaves them
to the interpreter, `iopcbab=1` switches them every window (iop.c `kh1_iop_set_callbacks`, under the sound lock).

**Step 2: the mix in NEON** (host/port/spu2.c, config.txt `sndneon=MASK`, host `KH1_HOST_SNDNEON`, 7 by default;
`sndneonab=1` alternates it with 0 every window):
- bit 0, the interpolation (wave_pass_lin): the samples a voice's stretch steps into are first copied out of the
  ADPCM blocks into one line (block ends, loops and a stop at the same points as before), then four outputs at a
  time take their four inputs from the line and their weights from the table; the sum in 32 bits and the
  saturating narrow are the C's clamp exactly. The copy works a block's run at a time.
- bit 1, the reverb (reverb_run4): both cores' left and right as four lanes (each lane its side's taps and
  coefficients, loads and stores per lane), the C's arithmetic in the C's order. A core's two sides share a work
  area and the lanes read a stage's taps for both before storing either, so the preset's offsets are checked once a
  stretch for a store that lands on a tap the other side reads in the same stage; then (or when the cores' reverbs
  are not both on and in step) the C runs.
- bit 2, the master volumes and core 0 into core 1, four samples at a time.
- Not done: the ADPCM decode. Each sample depends on the two before it (the filter), so only the nibble's shift
  could go four wide; the decode is ~15 ARM instructions a sample and 14% of what is left of the mix.
- qemu-arm instruction counts (3 s of music110): interpolation pass 94.5 M -> 33.7 M, reverb 54 M -> 30 M, the
  volumes 14.9 M -> 1.5 M; the whole sndplay run 306 M -> 183 M.

**The A/B on the Vita** (same runs, all off = `sndneon=0 iopcb=0`, all on = the defaults):

| stretch | tick ms off -> on | mix ms off -> on | both threads | pics / 2 s off -> on |
| --- | --- | --- | --- | --- |
| title, idle | 28 -> 30 | 158 -> 77 | 186 -> 107 | 121 -> 113 (the logos; noise) |
| title music | 152 -> 147 | 660 -> 374 | 812 -> 521 (-36%) | 139 -> 146 |
| the Dive | 240 -> 167 | 453 -> 270 | 693 -> 437 (-37%) | 57.1 -> 62.8 |
| world map, Depart | 173 -> 125 | 533 -> 311 | 706 -> 436 (-38%) | 43.2 -> 45.6 |
| Traverse Town walk | 190 -> 157 | 626 -> 379 | 816 -> 536 (-34%) | 25.9 -> 27.1 |

Each switch alone (dive2 / tt2 for iopcb, dive / tt for sndneon): the callbacks take the tick thread's queued sends
from ~88 to ~19 ms a window in the Dive (the interpreted instructions from ~1 M to ~2 K) and leave the mix alone; the
NEON passes take the mix from 461 to 258 (Dive), 661 to 376 (title music), 629 to 381 (TT walk) and leave the ticks
alone. The frame rate gains are a few percent and noisy (the windows alternate, and a stretch's scenes are not all
alike), but the sound now takes ~0.25 s less of the three cores every 2 s.

**Checked.**
- tools/host/sndplay.c, 30 s of music110: the same WAV (SHA-1 970a4d9b...) from main's code and from every mask and
  iopcb setting, on x86 (`-m32`) and on ARM (cortex-a9 NEON, `-mfpu=neon`, under qemu-arm); the same IOP instruction
  count (110,962,475). All 38 music .dat files on the disc, 20 s each, ARM NEON, masks 7 and 1 against main's code:
  identical (the NEON mix is exact, no 1-LSB slack needed).
- The host runner over dive_en.txt to frame 91,000 (`KH1_HOST_SND=wav:`): the 291 MB WAV (SHA-1 d7f5d0ef...) and the
  log the same for sndneon 0 and 7 with the 93-function translation, and for the 263-function one with and without
  `KH1_HOST_IOP=nocb`; the same 2,013,470,563 IOP instructions. The x86 host has no NEON, so this run checks the
  passes' C forms and the callbacks; the NEON forms are checked by sndplay on ARM.
- The Vita: no short buffers in any window of the six runs. Nobody has listened to 0.0.47 yet: the samples are the
  host's, the Vita's ears are still to come.

**What is left.** Per 2 s in the busy rooms: ~150-170 ms of ticks (the driver's own C now: its memory helpers check
bounds and alignment on every access) and ~270-380 ms of mixing (what is left: the wave pass ~33%, the reverb ~30%,
the ADPCM decode ~25%). Step 3 (sceNgs) is not needed for the sound to play clean; it would only give back that
time, at the cost of the SPU2's exact behaviour.

**The tools.** The sound line now reads `... I IOP instructions (J interpreted) ..., sndneon=M; ticking: L ms waiting
for the lock, D ms in the queued sends (Q IOP instructions), iopcb=C`. tools/vita/sndab.py averages a run's windows by form and stretch
(`python3 tools/vita/sndab.py kh1.log 0,1800,3000,8000,11700 --cb`).

#### Stage 8, what was left (2026-11-11): the driver's fast form, four more mix forms, the equality test

**The equality test.** host/port/iop.c can now record everything the driver takes from outside, in order
(`kh1_iop_rec`): the module, libsd's presets, each RPC's bytes, each tick, the bytes each sceSifGetOtherData pulled
from the EE, and, in the Vita's deferred mode, the ENVX answers the driver got. The Vita records with config.txt
`sndrec=1` (ux0:data/kh1/sndrec.bin, flushed every watchdog window, off by default); tools/host/sndplay.c with
`SNDPLAY_REC=FILE`. tests/host/snd_test.c replays a recording through the driver and the mix once per setting
(`SNDNEON:IOPMEM`), each in its own process, and compares every output sample and the IOP instruction count with the
first setting's (the plain C, `0:0`). It also prints how often each form ran, so a pass says what it covered. A
recording holds disc bytes, so none is in the repo: `KH1_SNDREC=FILE[:FILE]` makes tests/port_selftest.sh run it
(x86 and, with the cross gcc and qemu-arm, cortex-a9 NEON).

**The changes**, each behind a switch, on by default:

- config.txt `iopmem=1` (host `KH1_HOST_IOPMEM`): the build translates the driver twice (iop_translate.py's output
  is included twice by iop.c). `iopmem=0` is the old checked form. The fast form:
  - masks each access into the 2 MiB. The IOP's RAM mirrors itself every 2 MiB, so in-range accesses are the same,
    and the checked form reports any access outside RAM (none in any recording);
  - hands a "closed" callee (all of its calls stay in translated C: 114 of 263) only the registers it and its
    callees keep, and takes back only those they write;
  - calls the SPU2 model directly for libsd imports. Before, each import was a full hand-over plus hle()'s
    string-compared dispatch.
  - `iopmemab=1` alternates the two forms every watchdog window.
- config.txt `sndneon=` new bits (127 by default; 7 is 0.0.47's mix; `sndneonb=MASK` sets the mask `sndneonab=1`
  alternates with, 0 by default):
  - bit 3: the ADPCM decode in two parts. NEON shifts all 28 nibbles first, then the filter runs with an `ssat`
    clamp; a filter-0 block is the shifted values.
  - bit 4: the envelope pass. Its division by the increment (always a power of two; the A9 has no divide) is a
    shift, and its constant runs are stored four at a time. In the instruction profile this pass was the largest
    single cost of the mix (~29%), almost all of it the one-at-a-time fill.
  - bit 5: the reverb's memory moved more cheaply, with reverb_run4's arithmetic unchanged. Each tap is a pointer,
    remade only when a tap reaches its buffer's end, in place of 56 masked addresses a step. The wet and dry sums
    move four frames at a time through a 4x4 transpose.
  - bit 6: a noise-generator stretch in which the timer does not run out is applied at once. Its level is written
    only when a voice plays the noise.
- Looked at and not done: a constant-weight interpolation for voices at exactly 48 kHz. No voice in the recordings
  plays at step 0x1000 (92% upsample), so it would never run.

**Checked.**
- snd_test over two sndplay recordings: music110 and music100, 30 s each, 7,210 ticks, 111 M and 39 M IOP
  instructions. Settings 0:0, 7:0, 7:1, 127:0 and 127:1 give the same samples and the same instruction count on:
  - macOS arm64 (NEON);
  - arm-linux-gnueabihf cortex-a9 NEON under qemu-arm.
- Every new form ran in those comparisons: 7,210 reverb_run4b calls, 604 K split decodes.
- Two deliberate breaks are caught: the decode's filter-0 history off by one sample (33 K samples differ), and one
  reverb tap's pointer off by one (941 K differ).
- music110's WAV from sndplay is still SHA-1 970a4d9b..., as in 0.0.47.

**Host numbers.** ARM instructions under qemu-arm, 960 ticks of music110, by pass, 0.0.47's mix
(`sndneon=7`, checked driver) -> this one (`127`, `iopmem=1`):

| | 7:0 | 127:1 |
| --- | --- | --- |
| the whole replay | 17.6 M | 15.7 M before bits 4 and 6 |
| env_pass | 4.96 M | 4.66 M before bit 4's NEON runs |
| __udivsi3 (the envelope's divide) | 0.76 M | 0 |
| the reverb | 0.68 M (run4) | 0.59 M (run4b) |
| the driver's hot functions (0a2a8, 04568, 00650, 09e14, 04980) | 2.84 M | 1.24 M |

Under qemu-arm the driver's ticks over the whole 30 s took 10.7 s checked and 6.4 s fast (before the direct libsd
calls). The x86 / macOS wall times are not worth quoting: the machine ran at a load of ~56 during this work.

**On the Vita.** Measured 2026-11-13 with VPK 0.4.70: see "Stage 8 on the Vita, closed" below.

#### Stage 8 on the Vita, closed (0.4.70, 2026-11-13)

**How it was measured.** VPK 0.4.70 (main 290f25d9, every stage 8 switch on by default), on the user's Vita,
renderer=native fps=1 wide=1. The sound runs on cores 0-2 (core 3 still refused). Two routes, each switch alternated
every 2 s watchdog window inside one run, as in 0.0.47:
- `di`: distart=1 to frame 8,000. The title and its music (1,000-3,000), then the Destiny Islands room from ~3,600.
- `dive`: dive_en.txt to 11,600. The title music, the Dive's map, then the floor breaking and the first fight
  (10,000-11,700).

The "threads ms" columns come from the `threads:` line: the scheduler's run time per window for the game, GS worker,
GPU and the three sound threads (ticks + mix + out). tools/vita/sndab.py has two new switches:
- `--all` groups the windows by sndneon / iopcb / iopmem together;
- `--threads` adds the threads columns. The threads line is printed at the end of the same watchdog pass as the
  sound line, so it is the same window's.

**Everything off vs everything on** (`sndneonab=1 sndneonb=0 iopcbab=1 iopmemab=1`: 0.0.44's sound against today's):

| stretch | tick ms off -> on | mix ms off -> on | sound threads ms | game ms | GPU ms | pics / 2 s |
| --- | --- | --- | --- | --- | --- | --- |
| DI: title music | 121 -> 75 | 585 -> 328 | 780 -> 473 (-39%) | 391 -> 350 | 731 -> 711 | 121 -> 114 |
| DI: the room (3,600-8,000) | 210 -> 101 | 395 -> 229 | 690 -> 415 (-40%) | 1,143 -> 1,191 | 1,195 -> 1,235 | 57.7 -> 57.5 |
| Dive: title music | 127 -> 83 | 627 -> 354 | 827 -> 512 (-38%) | 465 -> 472 | 818 -> 890 | 119.6 -> 120.4 |
| Dive: the map (3,000-8,000) | 207 -> 102 | 429 -> 247 | 718 -> 431 (-40%) | 883 -> 912 | 1,120 -> 1,119 | 59.5 -> 57.5 |
| Dive: floor, fight (10,000-11,700) | 227 -> 118 | 468 -> 283 | 775 -> 482 (-38%) | 1,013 -> 1,048 | 970 -> 1,033 | 58.1 -> 59.1 |

**0.0.47's sound vs today's** (`sndneonab=1 sndneonb=7 iopmemab=1`: the four new mix forms and the driver's fast
form together; iopcb stays on):

| stretch | tick ms (iopmem 0 -> 1) | mix ms (sndneon 7 -> 127) | sound threads ms |
| --- | --- | --- | --- |
| DI: title music | 120 -> 75 | 354 -> 327 | 548 -> 473 |
| DI: the room | 137 -> 101 | 234 -> 229 | 454 -> 414 |
| Dive: the map | 140 -> 102 | 257 -> 246 | 480 -> 430 |
| Dive: 8,000-10,000 | 140 -> 102 | 242 -> 234 | 465 -> 421 |
| Dive: floor, fight | 156 -> 117 | 282 -> 282 | 519 -> 480 |

**Each new mix bit alone** (`sndneonb=` 127 without bit 3, 4, 5 or 6; `di`): in the room, where the two forms' windows
play the same voices (11.5 a window), each bit is worth 0-3 ms of the mix per 2 s. That is within the noise:
- bit 3 (the split ADPCM decode): 233 -> 230;
- bit 4 (the envelope runs): 229 -> 230;
- bit 5 (the reverb's pointers): 227 -> 230;
- bit 6 (the noise stretch): 231 -> 230.

Over the title music the "off" windows happened to fall on more voices (23 vs 21), so that stretch does not split
the bits fairly.

**What it shows.**
- No short buffer in any window of the eight runs (~300 windows): no underruns, with or without the switches.
- Stage 8 as a whole takes ~0.28-0.31 s of the three cores' time back every 2 s in busy rooms (-38 to -40% of the
  sound threads).
- The pictures and frames per 2 s do not move. Destiny Islands and the Dive run at the 30 fps cap with fps=1, so here
  the time freed shows as idle time, not as FPS. The game and GPU threads' own ms are within their window-to-window
  noise (±5%).
- iopmem=1 (the driver's fast form) is the biggest of the 2026-11-11 changes: the tick thread -26 to -28%
  (137-156 -> 101-117 ms).
- The four new mix bits together give 3-8% of the mix (5-27 ms per 2 s); one at a time they are below the noise.

**Defaults.** Every switch wins or ties, and every form is exact (the equality test below), so all stay on:
- `sndneon=127`, `iopcb=1`, `iopmem=1`;
- the off switches stay for comparisons: `sndneon=0` or a mask, `iopcb=0`, `iopmem=0`, and `sndneonab` /
  `sndneonb` / `iopcbab` / `iopmemab` for A/B runs.

**The equality test.** tests/host/snd_test.c, main's code, macOS arm64 (NEON), over the stage8-mix recordings of
music110 and music100 (30 s each). These settings give the same samples and the same 110,962,475 IOP instructions
as the plain C (`0:0`): 0:1, 7:1, 127:0, 127:1, each new bit alone (15, 23, 39, 71) and 127 without each new bit
(119, 111, 95, 63). A `sndrec=1` run (`di`, 8,000 frames) recorded the Vita's own driver input. That recording is
17 MB: the title, its music and the Destiny Islands room, 33,396 ticks (139 s), 550 M IOP instructions. Over it,
settings 0:0, 7:0, 7:1, 127:0, 127:1, 119:1, 111:1, 95:1 and 63:1 give the same samples and instruction count.
Every form ran: run4b 33,371 times, the split decode 1.8 M blocks. The recording holds disc bytes, so it is not in
the repo.

**Listened.** Nobody has listened on the Vita in this session; the runs were unattended. The sound line's short
buffers (0) and the equality test are the checks. A listen on the user's next play is still the one to make.

**What is left of stage 8: nothing worth doing now.**
- Step 3 (sceNgs voices) is not needed: no underruns, and the sound threads are at ~0.42-0.48 s per 2 s on
  three cores whose other threads keep the game at its cap.
- A constant-weight 48 kHz interpolation would never run (see above).
- The ADPCM filter cannot go wider than bit 3 does: each sample depends on the two before it.
- Core 3 (`sndcore=3`, refused without CapUnlocker) would move the sound off the game's cores. It is a choice for the
  user's setup, not a stage 8 change.

### Stage 9: NEON in the game's hot math

Last, because it only matters once the game thread's own code (~0.66 s per 2.4 s in the Dive) is the limit.

- First a profile of game code on the A9 (the qemu instruction counter of session 143 per function, then a Vita
  log): matrix and vector helpers (libvu0.c's sceVu0 calls, port code already), the skeleton build
  (func_00163490 and P21's Euler to matrix, renderer-spec 2.4), collision (mapcoll / colobj), particles (ppp).
- libvu0.c is port code: NEON it directly. For game functions, a **port override table**: the Vita build links a
  hand-written NEON function in place of the matching C by name, listed in one file, with the matching C kept
  and a host test comparing both on recorded inputs (bit-exact, or within the tolerance the caller allows, as
  vu1nat=2 does for the VU1 programs).
- **Gain**: game thread −0.1 to −0.2 s; more in busy rooms with many skeletons.
- **Tested by**: per-function differential tests on inputs captured from a Dive run; the census and pad
  scripts reaching the same frames with the same positions (dive_en.txt to 91,000).

#### Stage 9, first part (0.0.40, 2026-11-08): the profile, the override table, four NEON overrides

**The profile.** host/null/pcprof.c (`KH1_HOST_PCPROF=F:N:FILE`, Linux only) samples the game thread's pc and lr
every millisecond of that thread's CPU time (a CLOCK_THREAD_CPUTIME_ID timer aimed at the thread). tools/host/pcprof.py
maps the samples to functions with nm: self time, plus the leaf helpers (libvu0, PlatVu0, libm) under their callers.
The ARM build under qemu-arm (`KH1_HOST_GSQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, dive_en.txt, frames 4,000-18,000:
the Dive's map, the floor breaking, the fights) gave 232,966 samples. qemu's time is not the A9's (its VFP and NEON
are emulated, so float code weighs more than it does on the Vita), so take it as a ranking only. The VU1 programs
(`nat_*`, `tr_*`), the walk, the GS model and the ring copies are other stages' areas. Of the rest, the game's own
math:

| function | what | share | |
| --- | --- | --- | --- |
| func_00162c5c | a 4x4 product (the game's asm; port C in asm_c.c), mostly the skeleton build's | 2.43 % | override |
| func_001606d0 | mdldraw: a model's draw lists (the bone matrices into its packets) | 1.18 % | too big |
| func_001636d0 | the skeleton's IK pass (unmatched, shift/unmatched) | 0.96 % | asm |
| PlatVu0RotRows + libm | P21 (func_00162cd0): a bone's Euler angles to its matrix, six sinf / cosf a call | ~0.9 % | override |
| func_00115940 | mapcoll: a map triangle against the query box | 0.76 % | override |
| func_0015fd20 | mdlgs: a model's GS packets | 0.71 % | |
| sceVu0RotMatrix | libvu0 (already NEON, #18), xs_dh_break's shards | 0.62 % | |
| func_001655e0 | objmotion | 0.48 % | |
| func_00162848 | a point (w 1) through a matrix (the bone's position) | 0.46 % | override |
| func_00107ab8 | three points' clip test (VU0 asm) | 0.43 % | |
| sceVu0FTOI4Vector | libvu0, xs_dh_break's shard corners | 0.38 % | |
| func_00183be0, func_0011ab88 (colobj), func_00120ef0 | ppp's world matrices, object collision, vecutil | 0.35-0.38 % each | |

By stretch: the Dive's map (4,000-9,000) and the fights (12,700-18,000) look alike (func_00162c5c 3.0 % / 2.2 %);
the floor breaking (10,000-12,600) adds xs_dh_break's own code (4.0 %), sceVu0RotMatrix (3.8 %) and
sceVu0FTOI4Vector (2.5 %). The particles (ppp*) are each under 0.2 %.

**The port override table** (host/ovr/overrides.tsv): the game functions an ARM build (the Vita, and
`tools/vita/build.py --linux-arm`) replaces by name. The game's object is compiled as always; then
tools/vita/build.py runs objcopy on it: `--weaken-symbol=func_X` and `--add-symbol kh1c_func_X=<the same
code>`. host/ovr's strong func_X then takes every call (those from the game's own file too: their relocations name
func_X), and calls kh1c_func_X when its bit of `kh1_ovr_mask` is 0. func_00162c5c is port code, so asm_c.c names
its C kh1c_func_00162c5c and makes func_00162c5c a weak alias. src/ and kh1.elf are untouched. The x86 host links no
host/ovr, so it runs the matching C as before.

- config `neon=MASK` (host `KH1_HOST_NEON`): bit 0 P21, 1 the 4x4 product, 2 the point, 3 the box test; every bit
  by default, `neon=0` runs the matching C for all.
- config `neonprof=1` (host `KH1_HOST_NEONPROF`): times 1 call in 16 of each, either form, and adds a watchdog line:
  `neon=0x...: p21 N calls M ms; mtxmul ...` (M estimated for every call).
- host `KH1_HOST_NEONCAP=DIR[:N]`: each override runs the matching C and records its inputs and results
  (host/ovr/capture.h) for tests/host/ovr_test.c.

**The forms** (host/ovr/forms.h) are pure functions, shared by the overrides and the test. Each lane does the C's
operations in the C's order: a multiply rounded, then an add rounded. VMLA is not fused, and -ffp-contract=off keeps
the C unfused too. So the bits are the C's except where an operand or a result is denormal: ARMv7's NEON flushes those
to a signed zero, as for libvu0.c's 0.0.33 forms.

- func_00162c5c: four rows of vmul / vmla by lane, every load before the stores (d may be a or b).
- func_00162848: the same, with the C's `m[3] * 1.0` as an add of m[3] (exact).
- func_00162cd0: PlatVu0RotRows's two 3x3 products as three-term sums from 0 over the whole factors (zeros and
  ones included, so even zero signs match). The six cosf / sinf are remembered by the angle's bits: a direct-mapped
  table of 4,096, the same arguments and libm's same results, as libvu0's memo. A skeleton keeps most of its angles
  from one frame to the next.
- func_00115940: the C's six sign-flag tests (box max − the vertices, the vertices − box min, per axis) have no side
  effects, so they are taken at once. A triangle's unused fourth lane is forced set, as the C's 0xe0 mask leaves it.

**Checked.**
- tests/host/ovr_test.c compares each form with the port's matching C (PlatVu0RotRows from vu0.c, src/hand/vu0.c's
  bodies, asm_c.c's, mapcoll.c's tests through PlatVu0SubFlags) bit for bit, on random cases (signed zeros, ones,
  cancellations, 2^-20 to 2^20, faces of the box) and on 1.46 M calls recorded in a Dive run (`KH1_HOST_NEONCAP`,
  frames 0-18,000).
  - The x86 host (`-m32 -msse2 -mfpmath=sse`, as census.py builds the game): 0 differences.
  - arm-linux-gnueabihf (Cortex-A9 NEON) under qemu-arm: 0 differences, 7 product cases that differ only by a
    denormal.
  - aarch64 (macOS arm64): 0 differences.
  - The recorded ARM results equal the x86 C's too, P21 included (glibc's sinf / cosf on both).
  - Four deliberate breaks (`-DKH1_OVR_BREAK=1..4`: the product's sum reassociated, the point's last two terms
    swapped, the memo trusting a slot without its angle, the box test reading a triangle's unused lane) are each
    caught on all three. tests/port_selftest.sh runs the x86 and qemu-arm sets and fails if a break passes.
    (A −0 start to P21's sums was tried as a break first: no output can differ, since each sum adds a +0 or a
    nonzero term after the first.)
- The ARM build under qemu-arm, dive_en.txt to frame 18,000 with GS digests every 50 frames
  (`KH1_HOST_GSQ_CHECK=50`): all 360 digests identical with every override on and with `KH1_HOST_NEON=0`, and with
  each bit alone to 5,200. Two runs with the overrides off agree with each other too.
- Vita3K (0.0.40, dive_en.txt to 11,600): runs clean to `frames: stop`, 0 bad DMA sends, the default and
  `neonprof=1` alike. With neonprof, a 2 s window holds about 5-15 K P21 calls, 42 K products, 38 K points and
  16-24 K box tests (Vita3K's ms are its JIT's, not the A9's).
- **A host-only finding**: under qemu-arm with `KH1_HOST_NEONPROF=1`, the run crashes at frame 4,741 in mapcoll
  (func_00119128 -> func_00104eb0 reads a triangle index far out of range). It crashes with `KH1_HOST_NEON=0` too
  (the matching C, only the timing added), and it does not crash with the clock reads replaced by a count, or with
  glibc's clock_gettime replaced by the raw system call. A run slowed another way (the capture's writes) does not
  crash, but its digests leave the others' at frame 13,500 (the fights). So the host has a path that depends on
  wall-clock time. It is not the overrides'. `KH1_HOST_SEGVPC=1` (pcprof.c) prints a fault's pc / lr.
- **Vita A/B (2026-11-08, Shay's Vita, hw_run.sh, VPK 0.0.40, dive_en.txt to 11,600, `vu1=1 renderer=native
  wide=1`, off / on / off / on, one run each)**: every run reached `frames: stop`. The `split:` line's "the rest
  (the game's code)", ms a 2 s window:

  | run | neon | all 101 windows | windows 31+ (the map on) |
  |---|---|---|---|
  | 1 | 0 | 778.9 | 811.4 |
  | 2 | default | 740.2 | 752.3 |
  | 3 | 0 | 770.4 | 795.9 |
  | 4 | default | 749.9 | 773.4 |

  Off 774.6 against on 745.0: −30 ms a window, 3.8 % of the game's code (windows 31+: −41 ms, 5.1 %), a little more
  than qemu's shares suggested (the A9's scalar VFP is slower against NEON than qemu's). About 0.015 s of game
  thread a second, so well short of the stage's −0.1 to −0.2 s.
- `neonprof=1` (run 5, windows 31+): a window holds about 8.1 K P21 calls, 37.7 K products, 33.3 K points and
  19.4 K box tests. Its ms (24 / 46 / 35 / 26 a window, 1-3 µs a call) are mostly the timer: each timed call reads
  sceKernelGetProcessTimeWide twice, a system call of about a µs, so they are an upper bound, good for the counts
  and for spotting a function gone slow, not for the saving. The run's game code was 766.8 ms a window, between the
  off and on runs'.
- Next candidates by the profile: func_001606d0's matrix products (VU_MUL_MTX), sceVu0FTOI4Vector and the
  remaining libvu0 calls (port code: NEON in libvu0.c directly), func_00107ab8.

#### Stage 9, round 2 (0.0.71, 2026-11-09): Traverse Town, the Gummi flight, the fights; three more overrides

**The profiles.** The ARM build under qemu-arm (`KH1_HOST_GSQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, pcprof as in the
first part) over three routes: Traverse Town's First District walk (gbx_en.txt, frames 8,000-10,050, 15,771
samples), the Gummi flight (gummi_en.txt, 8,400-11,000, 7,682) and the Dive's fights (fight_en.txt, 12,700-18,000,
15,973). Two things about this host first:

- qemu-arm now runs in the kh1fast VM on an aarch64 host. It emulates each NEON instruction by a helper and delivers
  the profile's signal only at the end of a translation block, so a NEON callee's time lands on its caller's return
  address: func_001636d0 (the IK pass) showed 15.9 % "self" in Traverse Town, 2,307 of its 2,504 samples on the
  instruction after a call, most of them after `bl func_00162c5c` (the round 1 product). Counting return-address
  samples as the callee's: func_00162c5c 12.3 % / 1.2 % / 9.3 % (TT / Gummi / fights), sceVu0MulMatrix 5.4 / 24.6 /
  2.7 %, sceVu0RotMatrixX/Y/Z 2.8 / 20.7 / 1.7 %. Those are NEON already (round 1, libvu0's 0.0.33 forms) and far
  heavier under qemu than on the A9; the ranking below is of the scalar code only.
- With vu0r on (the VU0 packet builders, default 0xff) the ARM build faults at gbx_en.txt's frame 2,638 and
  fight_en.txt's 5,225 in kh1_vu0r_func_001b3870 (vu_lq reading 0xa69c880): reported to the vu0-effects session;
  these runs use `KH1_HOST_VU0R=0xef` (that one builder off).

Self time, return-address samples apart, of the game's own scalar code (the vu0r builders' translated ops, vu_fmac /
vu_clipw / vu_ftoi / vu0_set, are another stage's: 14.8 % + 3.7 % + 3.0 % + 1.7 % in the fights):

| function | what | TT | Gummi | fights | |
| --- | --- | --- | --- | --- | --- |
| func_00107ab8 | grideff: a map grid cell's box, eight corners through the camera and clipped (VU0 asm, port C) | 18.5 % | 2.3 % | 1.8 % | override |
| func_001606d0 | mdldraw: a model's bone matrices through the camera (VU_MUL_MTX, four PlatVu0Apply a bone) | 4.4 % | 0.8 % | 4.2 % | override |
| func_00162cd0 | P21 (round 1's override, its cosf / sinf) | 3.7 % | 0.5 % | 4.1 % | done |
| func_0015fd20 | mdlgs: the bone matrices copied into the GS packets (memcpy) | 2.3 % | 0.4 % | 2.0 % | a copy |
| aabb | mapcoll's box test (round 1's override) | 1.7 % | 0.2 % | 1.1 % | done |
| func_0024edf0 | the same eight-corner test for objvis / ppp / the shadows / the rooms (port C, asm_c.c) | 1.2 % | | 0.3 % | override |
| func_00164768, func_001627d0 | a motion curve's value, a vector helper | 0.5 % each | | 0.7 / 0.3 % | |

func_001636d0 (the IK pass) keeps 1.2 % / 0.8 % of its own once its callees' samples move to them, the Gummi's wm.x
code (wm_00f65480, wm_00f5dd78, wm_00f3be50) under 1.4 % each: their time is libvu0's. The gummi-perf branch
(feat/gummi-perf, not merged) changes VU1 draws only, none of these.

**The overrides** (host/ovr/overrides.tsv, bits 4-6; `neon=0xf` runs round 1's alone, `neon=0` none):

- **bit 4, func_00107ab8** (src/hand/vu0.c, weakened by the table; host/ovr/clip.c) and **bit 5, func_0024edf0**
  (host/port/asm_c.c, now kh1c_func_0024edf0 with a weak alias, as func_00162c5c): forms.h's ovr_clip8. The C runs
  eight PlatVu0Apply and PlatVu0ClipW, six VFP compares a point, each a vcmpe and a vmrs into the flags (48 a call).
  The NEON form takes four points a pass: the four products as round 1's rows (a multiply, then three
  multiply-adds by lane: the C's order, VMLA unfused), a vtrn to x, y, z and w of the four, then the six tests as
  lane compares against vabs(w) and its negation, ANDed and ORed across the lanes. The C's w (|w| but a −0 or NaN
  kept) and vabs's give the same compares. func_00107ab8 counts the first seven corners' +z only: the second pass
  masks the eighth lane.
- **bit 6, func_001606d0** (host/ovr/mdl.c): the function's C copied from src/model/mdldraw.nostrict.c with only
  VU_LOAD_MTX / VU_MUL_MTX changed: the product is ovr_mtxmul (row i of d = vu_mtx applied to row i of s, the
  macro's four PlatVu0Apply). tools/host/ovrcopy.py (in port_selftest.sh) checks that every other line of the copy is
  still the source's text; a change to the source's function fails it until mdl.c follows (a deliberately changed
  line was caught). mdldraw's own time is nearly all in that loop (about 1,280 of its 1,374 TT and fight samples, on vu.h's
  PlatVu0Apply lines and the loop's).
- Not taken: func_0015fd20 (the matrices' copy is a memcpy into uncached packets: no arithmetic), the IK pass (its
  time is its callees', overridden in round 1), libvu0's MulMatrix / Rot* (NEON since 0.0.33), wm.x's callers of them.

**Checked.**
- tests/host/ovr_test.c: clip8 / cull8 against src/hand/vu0.c's func_00107ab8 body and asm_c.c's func_0024edf0 on
  random boxes (a random matrix, or a scaled identity so that corners sit exactly on ±|w|; w 1, random, ±0; the
  answers 0 / 1 / 2 a third each) and on 284,622 + 73,915 calls recorded from gbx_en.txt to 10,100
  (`KH1_HOST_NEONCAP`): 0 differences on the x86 host (`-m32 -msse2`), arm-linux-gnueabihf NEON under qemu-arm (and
  176 product cases that differ only by a denormal, round 1's tolerance) and aarch64. Break 5 (the eighth corner's
  +z counted) is caught on all three; port_selftest.sh runs breaks 1-5.
- The ARM build under qemu-arm with GS digests every 50 frames (`KH1_HOST_TRACE=2 KH1_HOST_GSQ_CHECK=50`),
  `KH1_HOST_NEON=0xf` against every bit: gbx_en.txt to 10,100 (202 digests), gummi_en.txt to 11,000 (220) and
  fight_en.txt to 18,000 (360) all identical, and the runs' logs (Sora's positions on the pad's goto lines) the same.
- **Vita A/B** (Shay's Vita, hw_run.sh, VPK 0.0.71, `renderer=native fps=1`, `neon=0xf` (round 1) against the
  default (every bit), the pad scripts tt_vita.txt to 7,000 (the walk 3,400-5,600), gummi_vita.txt to 11,500 (the
  flight 8,400-11,000) and fight_en.txt to 18,000 (the fights 12,700-18,000)). Every run reached `frames: stop`. The
  split's "the rest (the game's code)" in ms a 2 s window and pictures a second, averaged over the stretch's windows:

  | route (stretch) | run | game code, neon=0xf | every bit | pictures/s, 0xf | every bit |
  | --- | --- | --- | --- | --- | --- |
  | Traverse Town walk (3,400-5,600, 38 windows) | 1 | 1056.1 | 1047.0 | 14.40 | 14.44 |
  | | 2 | 1058.0 | 1041.0 | 14.40 | 14.40 |
  | the Dive's fights (12,700-18,000, 50-51 windows) | 1 | 1076.6 | 1053.8 | 26.58 | 26.00 |
  | | 2 | 1068.6 | 1084.2 | 26.50 | 25.92 |
  | the Gummi flight (8,400-11,000, 74-75 windows) | 1 | 280.4 | 273.6 | 8.69 | 8.59 |
  | | 2 | 271.3 | 283.0 | 8.59 | 8.70 |

  - Traverse Town: −13 ms a window (1057.1 → 1044.0, −1.2 %), the same in both pairs. Pictures/s do not move: the
    walk is held by the GPU thread (tt-perf's finding), and in a sample window of the stretch the game thread's 2 s
    were ~635 ms of DMA walks, ~780 ms of the frame's commands, the game's own code most of the rest.
  - The fights: −4 ms (1072.6 → 1069.0), inside the runs' spread (the second pair went the other way). Both "every
    bit" runs took one 2 s window more for the stretch (pictures/s −0.6); the GS digests say the frames are the same,
    and the game thread's CPU time moved by less than its spread (1,254 / 1,241 ms a window against
    1,258 / 1,271), so I read it as noise but did not settle it. A third fight pair: not run yet (the first attempt hung at boot,
    below; the Vita is the user's again, further checks in Vita3K and on the host).
  - The Gummi flight: noise (+2 ms). It runs 8.6-8.7 pictures/s with only ~280 ms of game code a window: the flight
    is not held by the game thread (gummi-perf's area), so no game-math change can move it.
- Calls a window (Vita3K, `neonprof=1`, fight_en.txt to 14,000, the fights): clip8 2.0-2.4 K, cull8 0.4-0.5 K,
  mdldraw 0.2-0.36 K (a model each, its bones' products inside), against round 1's 39-45 K products and 29-37 K
  points. The hardware's `neonprof=1` runs (TT and the fights) both stopped with the Vita not answering FTP for
  180 s and no log, while the plain runs before and after (and another session's in between) were clean; one more
  plain run then hung at boot (frame 4, 23 min), so the Vita itself needed a restart. Vita3K runs the same build
  with `neonprof=1` to `frames: stop`.
- **Gain**: about 1 % of Traverse Town's game code, nothing measurable in the fights or the Gummi flight. qemu's
  18 % for func_00107ab8 was mostly its emulation of VFP compares and vmrs, as round 1's shares overweighted the
  float code: on the A9 a few thousand eight-corner tests a window (2.0-2.4 K in the fights) are
  a few ms whichever form runs. With rounds 1 and 2 the game's math
  is no longer where the game thread's time goes on these routes; what is left on it is the DMA walks, the frame's
  commands and (in effects) the vu0r builders' translated VU0 ops, each another stage's.
- Next, if stage 9 goes on: a NEON pass over host/port/vu0r_ops.h's vu_fmac / vu_clipw / vu_ftoi (with vu0-effects:
  ~23 % of the fights' qemu samples, scalar code); otherwise stage 9 is done for the game's own math.

#### Stage 9, round 3 (0.0.95, 2026-11-10): the Destiny Islands room; NEON compares that were not; three overrides; per-unit -O3

**The profiles.** The ARM build under qemu-arm (as round 2: `KH1_HOST_GSQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`,
`KH1_HOST_VU0R=0xef`: with b3870 on the build still faults in vu_lq at the jump's frame 4,957), pcprof at 1 ms of the
game thread's CPU, over two routes:
- **The Destiny Islands jump** (the 0.0.67 plan's "~26 ms a picture without effects"): tests/host/pads/di_prof.txt with
  `KH1_HOST_WARP=runtime/di_start.sav`, frames 6,000-12,000. The save image comes from this English disc
  (`KH1_HOST_SAVEDUMP` on di_start.txt, the door at frame 28,123, hash 0de1f233; runtime/, out of git). The room loads
  at 4,893; after the intro's CIRCLEs Sora walks 5,750-6,550 and then stands by the islanders (the later gotos no
  longer move him): the room's map, its four skeletons and their collision, no effects.
- **Traverse Town**, gbx_en.txt 8,000-10,050 as round 2 (it needs the card: `KH1_HOST_MC=build/mc0 KH1_HOST_CD=go`;
  without it the run sits at the title and gives 373 samples).

tools/host/pcprof_ra.py counts a sample on the instruction after a `bl` / `blx` as that call's target (round 2's
caveat: qemu delivers the signal at a translation block's end, so a callee ending its block in NEON / VFP code shows on
its caller's return address), drops excluded names and sums by game object (`--units`). The game's own scalar code
(the vu0r builders' ops, the walks, the port's renderer and the earlier overrides excluded), share of all samples:

| function | what | DI room | TT | |
| --- | --- | --- | --- | --- |
| func_0015fd20 | mdlgs: the bone matrices copied into the GS packet, a word at a time | 3.6 % | 2.7 % | override (bit 8) |
| func_00164768 | a motion curve's value (binary search, Hermite: two divides) | 2.4 % | 1.2 % | |
| func_0010a4d8 | objwin's quads: four vertices through a matrix, / w, to 12.4 (VU0 asm, port C) | 2.1 % | — | override (bit 7) |
| func_001655e0 | objmotion: the curves of a model's channels, its joints | 1.8 % | 0.9 % | -O3 (motion.nostrict.c) |
| func_001636d0 | the IK pass (its own time; its callees' are libvu0's and round 1's) | 0.8 % | 0.6 % | |
| func_00116368 | mapcoll's tree walk: each node's box against the query box, 12 VFP compares | 0.7 % | 0.9 % | override (bit 9) |
| func_001627d0, func_00162c20 | VU0 helpers (xyz product, normalize): call cost | 0.7 / 0.4 % | 0.6 / 0.6 % | |

By object: motion.nostrict.c 4.5 / 2.5 %, mdlgs.nostrict.c 4.0 / 3.1 %, hand/vu0.c 3.2 / 1.3 %, mapcoll.c 2.9 / 2.8 %,
then nothing above 0.8 %. So the game's own code is diffuse: no function left is a large share, which is why the gains
below are a few percent. Above all of it sat round 2's clip8 (21 % / 17 %), which led to the finding below.

**The NEON compares were scalar.** gcc's arm_neon.h (gcc 13 and vitasdk's gcc 15.2 alike) writes `vcgtq_f32`,
`vcgeq_f32`, `vcltq_f32` and `vcleq_f32` as generic vector compares (`a > b`), and without
`-funsafe-math-optimizations` gcc does not put float vector operations on ARMv7's NEON (it flushes denormals): it
splits them into a scalar `vcmpe` + `vmrs` and lane moves each. Round 2's clip8 and cull8 were built that way: 24
`vmrs` a call each and no NEON compare, in the ARM Linux build and in the Vita's (round 2's text says otherwise; that
is what the source asked for, not what gcc made). The results were right (scalar compares are IEEE), only slower.
forms.h's `ovr_cgt` / `ovr_cge` are the instructions themselves (inline asm on 32-bit ARM; on AArch64 the intrinsics,
whose NEON is IEEE): clip8 and cull8 now have 6 `vcgt` / `vcge` and no `vmrs`. Only the four compares are affected;
the arithmetic intrinsics (vmulq, vmlaq, vaddq ...) are real NEON builtins. Like every NEON form here they see a
denormal as a zero of its sign (round 1's tolerance).

**The overrides** (host/ovr/overrides.tsv, bits 7-9; `neon=0x7f` runs rounds 1-2 alone, `neon=0` none):
- **bit 7, func_0010a4d8** (src/hand/vu0.c, host/ovr/draw.c, forms.h `ovr_objwin`): the four lanes of each vertex by
  NEON (round 1's lane order, VMLA unfused), w again by VFP in the C's order for its exact `1 / w` (taking the lane out
  of the NEON register goes through the core, slow on the A9; the first version did), the 12.4 positions by
  `vcvt.s32.f32 #4` (`ftoi0(x * 16)`: the scaling is exact, both truncate and saturate, a NaN gives 0 on ARM).
- **bit 8, func_0015fd20** (src/model/mdlgs.nostrict.c, draw.c, `ovr_mdlgs`): the same walk of the packet's list, each
  matrix copied in qwords (`vld1` / `vst1`, 4 or 7 a matrix) instead of the C's 16 / 28 `ldr` + `str`. Plain copies:
  the bytes are the C's on every target.
- **bit 9, func_00116368** (src/coll/mapcoll.c, host/ovr/coll.c, `ovr_nodebox`): the function's C copied with only
  its two static box tests replaced (tools/host/ovrcopy.py checks the copy, as round 2's mdl.c): one NEON test of the
  node's box gives both "overlap" and "inside" (4 compares, one move to the core) for the C's 12 compares and `vmrs`.
- Not taken: func_00164768 (scalar Hermite with two divides: nothing for NEON; its order must stay), func_001655e0
  (game logic around calls; -O3 below), the VU0 helpers (their cost is the call).

**Per-unit flags** (tools/vita/build.py `UNIT_OPT`, `KH1_VITA_UNITOPT=0` builds without): `-O3` on the four objects
above (motion.nostrict.c, mdlgs.nostrict.c, hand/vu0.c, mapcoll.c) after the game's `-O2`. No float result changes (no
`-ffast-math`, `-ffp-contract=off` stays, and gcc makes no float vector code for ARMv7 NEON without unsafe math).
apply_overrides now refuses a clone (`.constprop` / `.isra` / `.part`) of an overridden function: at -O3 mapcoll.c
gets four clones, none of them of func_00115940 / func_00116368, whose calls stay relocations to their symbols.

**Checked.**
- tests/host/ovr_test.c: objwin, mdlgs and the node test against the source's C (copied into the test) on random cases
  (w 1 and projected, ±0 and 0 w, NaN and out-of-range ftoi inputs; packets with every tag; boxes sharing faces, ±0,
  NaN) and on calls recorded from the room (`KH1_HOST_NEONCAP`, di_prof.txt to 12,000: 193,154 objwin calls and
  186,759 node tests, beside rounds 1-2's 351,500 clip8, 115,833 cull8, 557,343 products ...; and from gbx_en.txt to
  10,100: 188,817 node tests, 285,622 clip8, 74,915 cull8): 0 differences on the
  x86 host (`-m32 -msse2`), arm-linux-gnueabihf NEON under qemu-arm and aarch64, and the recorded ARM C results equal
  each host's C. Breaks 6-8 (objwin's colour by w, a 112-byte copy one qword short, "inside" with <=) are caught on all
  three; port_selftest.sh runs breaks 1-8 and the copy checks of mdl.c and coll.c.
- The ARM build under qemu-arm with GS digests every 50 frames (`KH1_HOST_TRACE=2 KH1_HOST_GSQ_CHECK=50`): di_prof.txt
  to 12,000, all 240 digests identical for round 2's build (default), this build with every override and this build
  with `KH1_HOST_NEON=0` (the per-unit -O3 and the matching C); gbx_en.txt to 10,100, all 202 identical for the same
  three.
- The build's calls: every game call of the three goes to the override (`bl func_X` at the override's address, the
  `kh1c_` names called only from the dispatch).

**Host numbers** (qemu-arm, game thread's CPU in ms over the stretch: 6,000 frames of the room, 2,050 of TT). The VM
is shared with other sessions' builds and runs, which inflates thread CPU time by up to ~20 % (a round 2 binary run
under heavy load gave 23 % more samples in code that no change touches), so each run is also scaled by the samples of
that untouched code (round 1's NEON forms and libvu0) to the route's mean: "normalised". Two runs of the same binary
agree within 0.5 % normalised.

| route | run | samples | normalised | |
| --- | --- | --- | --- | --- |
| DI room | round 2 build, clip8 / cull8 off (`0x4f`) | 50,633 | 43,236 | |
| | round 2 build, default | 41,051 | 42,777 | **before** |
| | this build, `0x4f` | 41,318 | 42,964 | -O3: −0.6 % |
| | this build, `0x7f` (rounds 1-2) | 38,070 | 39,703 | the NEON compares: −7.6 % |
| | this build, default (every bit) | 37,377 | 39,155 | round 3's overrides: −1.4 %; **after: −8.5 %** |
| TT | round 2 build, `0x4f` | 23,624 | 19,794 | |
| | round 2 build, default (two runs) | 18,615 / 18,542 | 19,300 / 19,210 | **before** |
| | this build, `0x4f` | 18,999 | 19,618 | -O3: −0.9 % |
| | this build, `0x7f` | 17,368 | 18,112 | the NEON compares: −7.7 % |
| | this build, default | 17,412 | 17,821 | round 3's overrides: −1.6 %; **after: −7.4 %** |

By function (DI, before → after): clip8 8,736 → 5,236, cull8 402 → 232, func_0010a4d8 675 → 461, func_0015fd20
868 → 767, func_00116368 207 → 17 (+ 239 in the copy's own name), func_001655e0 761 → 493 (-O3). qemu emulates VFP
and NEON by helpers, so these shares overweight float code against the A9: the hardware's saving is likely a smaller
share of its 26 ms. On the A9 the compares fix removes 48 `vmrs` (each waits for the VFP pipeline to drain) from each
of the 2-2.4 K clip8 and 0.4-0.5 K cull8 calls a 2 s window (round 2's counts in the fights).

**Vita: not run yet** (the Vita was not free for this round). VPK 0.0.95 (build/VPK/KH-Vita-0.0.95.vpk, vitaGL at the
committed pin 0a7602f) is the build to A/B with: `neon=0x7f` (rounds 1-2 with the fixed compares) against the
default, and against round 2's `neon=0x4f` for the compares; the per-unit -O3 needs a second VPK built with
`KH1_VITA_UNITOPT=0`. In the Vita's ELF clip8, cull8 and the node test have the NEON compares and no `vmrs`.
- Vita3K (0.0.95, di_start.txt to 28,950, `renderer=native fps=1 neonprof=1`): runs clean to `frames: stop`, 0 bad DMA
  sends, through the Dive's three stations (Vita3K's slower loads leave the route short of the door). The busiest 2 s
  window held 3.6 K objwin calls, 1.8 K mdlgs copies and 1.3 K tree walks, beside 2.7 K clip8 and 54 K products (the
  ms are Vita3K's JIT and the timer's, not the A9's).
- **Gain**: on the host, game thread −8.5 % in the Destiny Islands room and −7.4 % in Traverse Town (normalised), most of
  it the compares fix of round 2's forms; round 3's three overrides −1.4 / −1.6 %, per-unit -O3 under 1 %. The A9's
  numbers wait for the Vita. With this round the game's own math has no function left above ~2.5 % of the room's
  qemu samples; what remains of the game thread's ~26 ms a picture is spread over the motion, collision and object
  code, and the vu0r builders' ops (another stage's).

#### Stage 9, round 4 (0.5.50 / 0.5.52, 2026-11-13): the Vita's own function profile; the overrides' A/B there; no new override

Rounds 1-3 ranked functions under qemu, which overweights float code, and round 3's Vita A/B was never run. This
round measures on the A9 itself.

**The profiler (fnprof, opt-in twice).** A VPK built with `KH1_FNPROF=1 make vpk` compiles the game's files,
host/ovr and the port files the game calls into with `-finstrument-functions` (tools/vita/build.py; the inline
helper headers are excluded, which cut the hook sites from 37,089 to 8,866). The hooks (host/vita/fnprof.c) keep two
words: the function just entered, or the address a call returned to, and the call site. With config.txt `fnprof=1`
(`fnprofstart=` / `fnprofend=` bound the frames) a thread on the system core reads them every 440-503 µs, counts the
pair only when the game thread's status is RUNNING, and prints `kh1-fnprof: s FN SITE COUNT` lines at `frames: stop`.
`tools/vita/fnprof.py RUN/kh1.log --elf <that build's unstripped kh1.elf> --units` names and ranks them; the Vita
loads the eboot at another address each run, so the script takes the slide from the profiler's own init line. A
regular build has no hooks and never starts the thread. The hooks cost: Traverse Town's game code 839-861 → 923 ms a
window, 22.2 → 20.7 pictures/s; call-heavy small functions are weighted up, so the table is a ranking, not ms. Time
in callees that are not instrumented (libm, memcpy, vitaGL) counts for the instrumented caller.

**Routes** (`renderer=native fps=1 wide=1`): TT = tests/host/pads/tt_vita.txt, `frames=7000`, frames 3,000-7,000;
TT2 = tt2_vita.txt, `frames=6800 goto=3,1,0` (the Second District, fought as fight_en.txt does), frames 4,200-6,600.
summon_fight_vita.txt never reaches its fight room on the Vita (last room change world 8 room 2 at 3,858), and
fight_en.txt with the first profiling build stopped logging near frame 7,600; neither was used.

**Ranked, share of the samples taken while the game thread ran** (0.5.52; TT 91,639 samples, TT2 42,937):

| function (file) | TT | TT2 | what it is | NEON |
| --- | --- | --- | --- | --- |
| dma_walk and the rest of host/null/dmawalk.c | 15.8 % | 34.7 % | the DMA walks | port code, other work |
| func_001b3870 / func_001b8198 + host/port/vu0r* | 10.3 % | 4.8 % | the native VU0 builders | already (vu0r_v4.h) |
| func_001636d0 + its helpers in host/ovr/skel.c, func_00267e90, func_002675a8 | 9.1 % | 3.2 % | the IK / bone pass | helpers already (bits 1, 2, 9); the pass left, see below |
| nd_out, kh1_vu1_bdraw (host/port/vu1_draw.h) | 6.5 % | 5.9 % | VU1 draws issued in the walk | port code |
| kh1_host_vblank | 6.2 % | 1.4 % | the vblank hook (its waits) | not math |
| clip8 + host/ovr/clip.c | 4.7 % | 5.6 % | the map grid's clip | already (bit 4) |
| func_00180ab8 / func_00180b40 (src/ppp/pppsys.c) | 3.7 % | 5.8 % | GS image loads of the effects | not math |
| PlatCdRead | 3.6 % | 0.2 % | disc reads | not math |
| func_0015fd20 (host/ovr/draw.c) | 3.4 % | 3.3 % | the models' packet copy | already (bit 8) |
| func_00164768 + func_001655e0 (motion) | 3.3 % | 1.1 % | keyframe curves | left, see below |
| kh1_natgrid_replay + natgrid.c | 2.6 % | 4.2 % | the native grid | port code |
| aabb, overlap, func_00116368 (host/ovr/coll.c) | 2.4 % | under 0.5 % | collision boxes | already (bits 3, 7) |
| PlatGsExecStoreImage, func_0010c4b0 (fldtext) | 3.3 % | 2.0 % | GS image store, font upload | not math |
| host/port/libvu0.c + src/hand/vu0.c (every scalar VU0 helper) | 5.3 % | 3.0 % | 30-odd small helpers, none above 0.7 % | left, see below |
| func_00107548 / func_00107120 (src/gfx/grideff.c) | 0.2 % | 2.5 % | grid effects | left: under 1.2 % each |

**No new conversion.** On the A9, as under qemu after round 3, the game's own math is spread thin and its hot loops
are the forms rounds 1-3 already made. What is left above 1 %:
- func_001636d0 (3.1 % in TT, 1.1 % in TT2): per-bone branching (which constraint, which axis) around calls that are
  already NEON forms; its own body has no loop over lanes to vectorise.
- func_00164768 (2.3 % / 0.7 %): one Hermite value a call, with divides. ARMv7 NEON has no IEEE divide (`vrecpe` is an
  estimate, not bit-exact), so only the VFP scalar form matches, and that is what it runs now.
- The scalar VU0 helpers: 3-multiply bodies called from hundreds of sites; no single one reaches 0.7 %, and
  `vu0inl=` already inlines the builders' share of them.
The larger rows are the port's own code (walks, builders, VU1 draws, the native grid) and GS traffic, which belong
to the walk / GS / renderer work, not to this stage.

**The existing overrides on the Vita, same VPK (0.5.50 = main 9961219b), `neon=0` against the default** (2 s windows
averaged; "game code" is the split line's rest):

| route | `neon=` | pictures/s | game thread ms | game code ms | walks ms | GPU thread ms |
| --- | --- | --- | --- | --- | --- | --- |
| TT | default | 22.34 | 1,291 | 839 | 518 | 1,352 |
| TT | default (main's 0.5.0 VPK) | 22.16 | 1,304 | 861 | 506 | - |
| TT | 0 | 21.67 | 1,343 | 928 | 481 | 1,331 |
| TT | 0 (second run) | 21.64 | 1,338 | 906 | 498 | 1,328 |
| TT2 | default | 24.22 | 1,320 | 625 | 876 | 1,830 |
| TT2 | 0 | 24.12 | 1,365 | 678 | 887 | 1,822 |

- TT: the overrides save 45-67 ms of game code a window (7-10 %) and 47-52 ms of the game thread; +0.5-0.7
  pictures/s (2-3 %).
- TT2: 53 ms of game code (8 %), 45 ms of the game thread; pictures/s within noise (+0.1), the room is bound by the
  GPU thread (1.8 s of each 2 s) and the walks.
- **Measured on the Vita**: both profiles, the six A/B runs above. **Not measured**: a second default run on 0.5.50
  in TT and the whole second pair in TT2 (the Vita hung at launch on the seventh run, log at `log open`; TT2's
  figures are one run a side); the builders' ms with `vu0rtime=1`; any per-bit split of `neon=`; a route with a
  boss or summon fight. No host exactness run was needed: no form changed.

**What stage 9 has left.** Nothing ranked: no function of the game's own math is above ~3 % of the game thread on the
A9 without already being a NEON form, and the two that are near it cannot be made bit-exact or have nothing to
vectorise. The game thread's remaining time is the walks (0.5-0.9 s a window) and the port's builders and draws.
Worth doing only if a later profile shows it: a fight-heavy route (the IK pass and collision rise with the number of
actors), and the repeat runs above. fnprof stays as the tool for that.

### The GPU thread's recording, split (2026-11-03)

Fights in the Dive (dive_en.txt, frames 18k-23k) run ~22-23 pictures/s on the Vita with the GPU frame's thread the
limit (~1.9-2.0 s busy of a 2.17 s window). Two watchdog lines now split its recording (host/vita/main.c):
`recording ops:` (gsqueue.c, the recording queue's ops by function, 1 op in 8 timed; map the addresses with
arm-vita-eabi-nm on that build's out/vita/kh1.elf) and `recording's native draws:` (pipes.c nt_mark and cmdbuf.c
kh1_cmd_mark, the native ops by part, in the same sampled ops). The 3 Nov hardware split, ms a window:

| part | ms |
| --- | --- |
| r_frame (the frame op): the submit 900 (CPU uploads into targets 311, 287 of it the frame-start flush; transfers 195; scenes 161; draws 114; vertex copy 101; calls 36), the passes ~90 | 1036 |
| r_nat_dir + r_nat_dend (native): records' assembly 270-450, joins 300, triangles 115, batcher and new commands 91, fold 36, matrices 11 | 790 |
| GS path: r_prim 89, r_strip 61, r_state 16, the rest ~30 | ~200 |

Vita3K's split is not the hardware's (there the record ops are under half of the recording and the Dive caps at 30
pictures/s), so these need a hw_run.sh log.

**natvbbulk** (cmdbuf.c vb_index32, config natvbbulk=0 / host KH1_HOST_NATVBBULK=0 for the old path): the joins
read each cached run's 16-bit indices from natvb's memory, which is uncached for the CPU on the Vita
(USER_RW_UNCACHE), one bus read each (~2 M a fight window). Copying them into a cached buffer 512 at a time first
(memcpy's multi-word loads) cut the joins 309 -> 157 ms a window (Vita A/B, 4 Nov); the host's GXM hashes are the
same either way. Pictures/s moved within the run-to-run noise (records' assembly alone varied 271-454 ms between
runs), so more of the thread must go before fights reach 26-28. Candidates, largest first: the records' assembly
(r_nat_dir copies every record into nat_op before r_native reads it: reading the payload in place would skip the
copy) and the frame-start flush of CPU uploads into the slot capture and off-screen targets (~620 whole blocks a frame).
Making natvb's memory cached instead was rejected: the GPU then needs a cache clean after each entry, and the
user-mode calls for that (sceKernelSyncVMDomain) are for VM blocks, with nothing in Vita3K to show a missed clean.

**Records read in place** (pipes.c r_nat_dir / r_native_op, config natinplace=0 / host KH1_HOST_NATINPLACE=0 for the
old path, 4 Nov): with natdirect the GPU thread used to copy every record of a payload into nat_op (r_nat_rec) and
then list its triangles from there. Now an op keeps its records as runs (NatSeg: where they are in the pool, how
many, and a joined P13 run's matrix offset, which r_nat_rec used to add into the copy and kh1_nat_tris_at /
kh1_nat_tris_skin_at now add as they list). Only the op's 2-qword header and its matrices are still copied (the joins
compare and append to them). nat_crq still counts the qwords a copy would have taken, so every op ends exactly where
it did and the draws are the same. The pool is freed up to a payload only after the op that reads it is drawn: an
open op holds at most NAT_QW (4096) qwords of records out of the 4 MB pool, and the worker always ends it
(r_nat_dend) before any other recording op, so the game thread can't end up waiting on it.

Vita A/B (fight_en.txt, frames 18k-23k, two runs each, `recording's native draws:` ms a window):

| | assembly | triangles' listing | GPU thread busy | pictures/s |
| --- | --- | --- | --- | --- |
| natinplace=0 (the copy) | 307 | 109 | 1827 | 23.1-23.2 |
| natinplace=1, natpf=0 | 182-189 | 182-205 | 1784-1820 | 23.4-23.5 |
| natinplace=1, natpf=1 (the default) | 187-189 | 106-115 | 1735-1766 | 23.8-23.9 |

The copy was not the cost: reading what the game thread just wrote on another core is (each new cache line a miss).
Without the copy those misses moved into the triangles' listing; natdraw.c's prefetch (natpf, 512 bytes ahead of
the vertex being converted) hides them there. What is left of "assembly" (~185 ms) is mostly r_nat_dir's own walk
over the records' first qwords (a miss each) to count their qwords for the op's ends. Next: skip that walk for a
payload whose records all fit in the open op (its records' length is in its header), or prefetch it.

**Payloads taken whole** (pipes.c r_nat_dir, config natwhole=0 / host KH1_HOST_NATWHOLE=0 for the walk, 5 Nov): a
payload whose records all fit in the open op (or in a new one) now goes into it as one run, its length from its header
(h[3], the records' qwords), without reading each record. No record could have ended or opened the op, so the ops and
draws are the same; the only per-record value the walk set, a cached stub's add of 0, is never read (kh1_nat_tris_at
and _skin_at skip stubs). Nearly every fight payload qualifies (host dive_en.txt to 6,000: 465,804 of 468,318 taken
whole). Host GXM hashes identical with natwhole 0, 1 and 2 at all 48 checkpoints; natwhole=2 also walks and found 0
payloads whose header length differed from their records'.

Vita, dive_en.txt frames 18k-23k, `recording's native draws:` ms a window and the GPU thread:

| | assembly | listing | joins | native parts | GPU thread | pictures/s |
| --- | --- | --- | --- | --- | --- | --- |
| natwhole=0 (two "fast" runs) | 275-279 | 159-179 | 151 | 792-819 | 1807 | 24.8 |
| natwhole=1 (three "fast" runs) | 124-130 | 164-178 | 236-249 | 735-772 | 1769-1780 | 25.0-25.2 |

A small win (~30 ms of the GPU thread), not the +1-2 fps hoped for: about 80 of the ~145 ms saved in assembly
reappears in the "joins" part, so the walk's misses were partly the first touch of lines the next reader needs anyway.
Two prefetches were tried and dropped: prefetching each payload taken whole up front (natwpf, 4 or 16 KiB: assembly
back up to 227-273) and prefetching the cached run's stubs 16 ahead in r_native_op (no change in "joins").

**Hardware runs are not one population**: identical settings give "slow" runs (54 windows over 18k-23k, ~21 pictures/s,
stop after 480 s) and "fast" ones (46-47 windows, ~25 pictures/s, 450 s), whichever way the data segment loaded
(0x81300000 or 0x81400000). Two natwhole=1 runs out of six were faster still (native parts ~550 ms, GPU thread
1575-1643 ms). Compare like with like, and run settings alternately (0, 1, 0, 1).

**The frame-start flush, one clock read a flush** (gxm.c pend_flush_sel, 2026-11-04): the flush read
sceKernelGetProcessTimeWide twice for every block it wrote (for the `uploads into targets written by the CPU` line), and
a read costs ~0.68 us on the Vita (`kh1-vita: clock:`), so ~1.4 us of each block's ~6 us was the timer. It now reads the
clock once after the flush's wait and once at its end. Vita, dive_en.txt to 23,000, the last 24 windows: 6.09 and 5.58 us
a block before (PR 230's two runs) -> 4.48 and 4.49 us (two runs), so the frame-start flush ~346 -> ~240 ms a window at
the fights' ~60-70 K blocks (their count varies 49-69 K between runs). GPU thread 1,957 -> 1,758 ms and 22.2 -> 23.5
pictures/s, but both are inside the run-to-run noise. Host GXM hashes identical (dive_en.txt to 6,000).

**The stores are not the price**: gxm_init now logs the CPU's store rate in 32-byte runs (`kh1-gxm: CPU stores in 32-byte
runs:`): CDRAM ~640 MB/s, LPDDR uncached ~860, cached ~890. A block's 256 bytes into CDRAM is ~0.4 us of pend_write's
~4.5. Putting the slot capture and the off-screen buffer in LPDDR (tried as `pendlp=1`) changed nothing measurable (4.48
against 4.49 us a block) and was dropped. The rest (~4 us a block: the snapshot's 256-byte read, 64 conversions, the
pend_list walk over pend_own / pend_mask / pend_24) needs a sampled split on the Vita before the next change; skipping
blocks whose words and pixels are unchanged needs to know which pixels the target's scenes drew (the slot capture is
drawn twice every fight frame).

#### The Vita kept awake (0.5.70, 2026-11-14): power ticks, `awake=`

**What was seen.** On 2026-11-13 the scripted hardware runs (`tools/vita/hw_run.sh`, a pad script, nobody at the console)
kept stalling after one to two hours back to back: the log stopped at a disc read that never returned (`PlatCdRead lsn
68448` at frame 1, others at frames 1-4 or mid-run, one at `log open`), the run timed out and the FTP link was gone.
They were written up as the Vita "wedged" or "hung at launch". They were not: the console had gone into power saving
(Shay, 2026-11-14) and had to be woken by hand each time.

**Why.** The idle timers (screen dimming, screen off, auto-suspend) are reset by button presses and by the application
saying it is in use, `sceKernelPowerTick`. A pad script presses nothing, and the port never made the call: no
`sceKernelPowerTick` / `sceKernelPowerLock` in host/, in vita-port-kit, or in vitaGL (`third_party/vitaGL/source` has
no power call at all, so nothing is doubled). The same would have hit a player in a long cutscene or movie. A suspend
during a `sceIoRead` is what a "read that never returns" looks like from the log; the Wi-Fi goes down with the console,
which is the FTP link dropping.

**The fix** (host/vita/main.c, `awake_start`): a thread of its own, `kh1_awake`, calls `sceKernelPowerTick` once a second.
- Not in the vblank handler: the game thread stops there for seconds in a load or a stalled read. Not in the watchdog:
  it writes the log, so it can block on the card. The tick thread only sleeps in a timer; ~1 us of work a second.
- It starts right after config.txt is read, before the shader cache and the first disc reads.
- `awake=1` (the default): `SCE_KERNEL_POWER_TICK_DEFAULT`, every idle timer cancelled: no dimming, no screen-off, no
  auto-suspend. `awake=2`: `SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND` only, the screen may dim and go off while the
  game runs on (meant for unattended batches; not tried on the hardware). `awake=0`: no ticks, as before.
- While the mod menu is open the ticks stop, so a console left paused there still sleeps. The power button and the
  system's own menus suspend it as always.
- Log: at start `kh1-vita: awake=1: auto-suspend, screen dimming and screen-off ticked off once a second (first tick
  00000000)` (the first tick's return value; non-zero is a refusal), and every 5 minutes `kh1-vita: awake=1: N power
  ticks, M refused`.

**What was not changed.** `scePowerSetConfigurationMode` is not called by the port or the kit, so the console stays in
its default mode, which leaves the wireless on (the modes that trade the WLAN for GPU clock are the ones to avoid; the
kit sets the clocks directly, `vpk_clocks_set`). `scePowerSetUsingWireless` is not needed for the same reason. Nothing
found says the Wi-Fi drops on its own with the console awake, so the FTP drops are taken to be the suspend; if the link
still drops with `awake=1` and the log's tick count still rising, that is a separate fault (then look at the Vita's
Settings > Power Save Settings > "Use Wi-Fi in Power Save Mode" and at vitacompanion).

**State.** Builds as a VPK (0.5.70); Vita3K takes the call (it has no idle timers to cancel). Not yet run on the
hardware. The test, with nobody touching the console and the Vita's own auto-standby left at its usual setting:
1. Install 0.5.70; no config change (`awake=1` is the default).
2. Either leave the title screen idle, or start a long scripted run (e.g. `tt_vita.txt` with a large `frames=`), for
   30+ minutes; ideally several runs back to back for the one to two hours it took before.
3. Pass: the screen never dims, the console never suspends, kh1.log's `watchdog` lines go on to the end, and the
   `awake=1: N power ticks, 0 refused` lines appear every 5 minutes with N ~300 higher each time.
4. Control, if wanted: `awake=0` in config.txt should dim and suspend the console at the system's usual times.

## Beyond speed: the rest of the game native (added 2026-11-02)

Stages 0-9 make the Dive fast. They do not make the whole game run: some of it still has no native code, and
the port stops when it gets there. These tracks are about reaching the end of the game on the Vita, not
about frame rate. They are separate from the speed stages and can run alongside them, one thread each.
Same rules apply: kh1.elf, src/ and every overlay build stay byte-identical; the port's code lives in
host/port, host/vita and ovl/NAME/'s tables.

### Track A: the other nine overlays as native modules

**State (2026-11-13): all 12 overlays run as native C** in the host and Vita builds (native-overlays.md "The
summons and xl_limit.x native"): wm.x, gb.x, the six summons and xl_limit.x as well as dktitle.x, dkmovie.x and
xs_dh_break.x. Their near-miss drafts (187 in wm.x, gb.x, the summons and xl_limit.x) have been run by PCSX2 in place
of the originals and compared with an identity control on ten routes (native-overlays.md "The drafts against the
originals, both in PCSX2"; the list is tests/host/ovl_drafts_checked.tsv): seven drafts that did not do what their
originals do were fixed (wm func_00f46cb8, func_00f3e988, func_00f28a68, func_00f6b7c8, func_00f5d8e0; gb
func_00f43d70, func_00f39eb0). Each summon has been cast from the real command menu in a real fight on the host
(tests/host/pads/summon_fight_en.txt) and in PCSX2. What is left: the drafts no route reaches (listed `not-run`), the
Vita runs of the summon fight, and matching more drafts (overlay-plan.md), which shrinks the list. The paragraphs
below are the track's history.

Before 2026-11-03 only dktitle.x, dkmovie.x's front end and xs_dh_break.x ran as native C. wm.x (the
world map), gb.x (the Gummi ship), the six summons (xs_bambi, xs_dumbo, xs_genie, xs_mushu, xs_simba,
xs_tink) and xl_limit.x (limits) had none, so a call into one stopped the port (vita-build.md, "Saves").
The mechanism is done (ovl.h, ovl.c, relocs.tsv, drafts.tsv, ovlnative.py); each overlay needed its tables
and C for every function its entry and data reach.

- **Status (session 142)**: wm.x runs as native C on the host from a save to "Select World", Depart and
  back into the field (native-overlays.md "Session 142", tests/host/pads/wm_en.txt). 31 of its 123
  drafts run on that route (tools/host/draftcov.py); none is checked against PCSX2 yet.
- **Status (session 145)**: gb.x links as native C on the host; its drafts and the gb / wm C got rule
  10 / 11 and struct-return fixes. The Gummi flight and the garage turned out to be wm.x's code
  (tests/host/pads/gummi_en.txt, garage_en.txt run with no crash); gb.x itself (game mode 6, "Run Gumi
  Edit") was never reached, and no PCSX2 or Vita3K check was made (native-overlays.md "Session 145").
- **Order**: wm.x first (no world past Traverse Town without it), then gb.x (the Gummi flights between
  worlds, and gumisave.c's func_001b9c60 calling the editor through a stored pointer), then xs_simba /
  xs_genie / xs_dumbo / xs_bambi / xs_mushu / xs_tink as each summon is reached, xl_limit.x with the first
  limit.
- **Per overlay**: `tools/ovl/relocs.py NAME` for relocs.tsv; drafts.tsv rows for every unmatched function
  (session 141 left a near-miss draft for each one: overlay-plan.md "Stopping point"); the SDK calls it makes
  defined in sdk_host.c (the host link lists the missing ones); its tasks' pointers checked as
  native-overlays.md "What a port still has to do" says.
- **Near-miss drafts are not proven correct.** A matched function is the original's code; a draft that is
  a few words off is usually the same behaviour, but not always (valaudit.py found two drafts passing the
  wrong argument). Before an overlay goes native, the drafts it uses get a check: run the overlay's room
  on the host with each draft against a PCSX2 run of the same pad script (positions, script state, GS
  digests where the host has them), and keep a list of drafts that have been checked this way. Matching
  more of them (overlay-plan.md) shrinks the list.
- **Hard parts in the overlays**: gb.x's VU0 / sq functions and any MMI asm need C or NEON equivalents for
  the ARM build, as dkmovie.x's mpeg_mmi.s did; wm.x is 1,105 functions, so a whole-overlay native run is
  bigger than the three done so far put together.
- **gb.x / wm.x's five Gummi VU1 programs** (renderer-spec 2.5) first run as translated VU1 programs, like
  P1-P8 today (vu1tr=1); moving them to the GPU follows stage 3's pattern once the Gummi ship plays.
  *2026-11-03:* done for the translation (P100-P104, vita-build.md "The world map's Gummi programs as C"); the
  world map screen reaches Vita3K's 30 cap, the part after Depart is still VU1-bound (C0 / C1).
- **Tested by**: a pad script for each overlay (world map open and a world chosen, one Gummi flight, each
  summon and a limit), reaching the same frames on the host and the Vita as in PCSX2.

### Track B: movies

**Done** (branch feat/movies). The choice: decode the PS2's own files on the Vita, from the disc image the
player already installs, so the ISO is all they need. (A first version, 0.0.30, transcoded them to H.264 on the
user's computer for sceAvPlayer; dropped, as it asked the player for ffmpeg, a conversion and 470 MB more.)

- **The files** (read from dkmovie.x's player, ovl/dkmovie/hand and nonmatchings/session141/dkmovie): the six
  movies are files in KINGDOM.IMG under movies.c's names (0 `opn.dat` 191 s, 1 `end.dat` 750 s, 2 `end2.dat`
  85 s, 3 `demo.dat` 218 s, 4 `end3.dat` 188 s, 5 `ffx2.dat` 185 s), uncompressed, not PSS: a header (picture
  size, frame count, data offset), a table of each picture's chunk offset, and chunks of packets. Type 3 is a
  picture, the IPU's intra stream (IDEC, 640 x 368 / 272 / 448 / 352 / 416 by movie, the front end's +0x1C is its
  y in the 448-line frame) with IPU_CTRL in its header: the same stream as Sony's `.ipu` files. All six use
  intra_dc_precision 2, intra_vlc_format 1 (table B.15), the non-linear quantiser scale and zigzag scan. Type 4 is sound, every 4
  pictures: 6,400 stereo samples at 48 kHz in 25 pairs of 256-sample L / R blocks, mode 2 packed per block
  (func_00f21a20 / func_00f21998: a start value and 7- or 15-bit deltas). So 30 pictures a second.
- **The decoder** (host/port/moviedec.c, portable C, MIT): the container, the sound (bit-identical to the
  PS2 player's unpacking) and the pictures: MPEG-2 intra macroblocks as 13818-2 codes them, the standard's VLC
  tables, an LLM inverse DCT in 13-bit fixed point (NEON on ARM, 4 lanes of 32 bits; C elsewhere). Checked
  against ffmpeg's `ipu` decoder on 600 pictures of opn.dat and demo.dat: 66 / 75 dB PSNR (rounding only).
  ffmpeg was not used: vitasdk's package builds none of its MPEG decoders, libmpeg2 is GPL, and pl_mpeg is
  MPEG-1 only. tools/vita/mvdtest.c runs it on the desktop (a .dat from tools/shift/extract_kingdom.py).
  Cost on an M-series Mac: ~1.0 ms a picture for the opening (9 coefficients a block), ~0.5 ms for the demo.
- **On the Vita** (2026-11-08, this build, the user's config): the opening (640 x 368) 26 ms a picture on each
  decoder thread (30 at most), 5,516 of 5,740 pictures shown, all 191.6 s of sound, then the Dive; the attract
  demo (640 x 448, sparser) 29 ms (34 at most), 6,329 of 6,540 shown, all 218 s of sound, then the title. Two
  threads give ~70 pictures a second against the 30 needed; the ~4 % not shown are pictures a decoder took
  late or the screen passed over. Vita3K (JIT, no NEON timing) also plays them, with Vita3K's default modules.
- **The player** (host/vita/movie.c): the file found through the game's KINGDOM.IDX (func_00120190) and read
  through a second reader of the image (host/port/cd_image.c, its own file handle); a reader thread (chunks in
  order: sound to a 1.4 s ring, pictures to a queue), two decoder threads on alternate pictures into six
  GPU-mapped frames (YUV420P3, BT.601), the sound thread on the BGM port (mixed by the hardware with the game's,
  which the game pauses during a movie) as the clock: the picture shown is the one its samples have reached,
  and a picture already late is dropped, never the sound. display.c's draw shows it over the whole screen,
  letterboxed (the PS2 display's pixel, 448 / 480). kh1.log's close line gives the decode time a picture (mean
  and worst), the pictures dropped and shown. host/port/movie.c keeps the PS2 player's status flow on any back
  end (host/include/platform/movieplay.h): 2 once open, 3 / 1 while playing, 4 at the end, 5 a step later; the
  table's frame count and current picture; entry 5 (the title's skip) fades the sound and stops 11 calls later,
  as func_00f27a78 does. The game decides every skip (title states 13 / 18); the script's movies have none.
  `movies=0`, a pad script without `movies=1`, or a host build keep the stub (each movie ends at once).
- **Not done**: the game's own drawing into the movie picture (`D_002BBE18`, objwin's FRAME_1 = the movie
  buffer): not seen used; the credits are in the movie pictures. The sound command 0x32 the PS2 player sends
  (0x50 at a skip, 0xEF 30 pictures before the end) fades its stream voice, which the port does not have, so it
  is not sent. dkmovie.x plays only these six (movies.c's names): the worlds' arrivals are not among them (event scenes, not
  movies).

### Track C: the gaps the Vita runs still show

From vita-build.md: loading a save, the HUD's party portraits and panels are garbled textures and the Load
Menu's windows and text do not draw (the GPU path's 2D). These are renderer bugs, not missing code, but a
playable port needs them fixed; they go to whichever thread has the 2D path at the time.

*2026-11-08:* under vitaGL neither reproduces: the Load Menu's windows, text and slot list draw, and the HUD's
portraits and panels are right (Vita3K, main 901f85fa). What the route sweep below found instead is in
"Playthrough status".

### Playthrough status (2026-11-08)

A route sweep past the Dive, each route a pad script from the title (tests/host/pads/; the `_vita` ones for the
Vita's own card, which has saves 01 and 07 too: the load list opens on the newest, 01 since the evening of
2026-11-08, so they count DOWNs from there). Vita3K v0.2.1 on an M3 Mac, `renderer=native fps=1`, the user's saves;
pictures from Vita3K window captures. Vita3K caps at 30 pictures/s in the field and is not a hardware proxy; the
"pictures/s" column is pictures shown a second over the route's part, from kh1.log's watchdog lines.

| Route (pad script) | Reaches its end | Pictures/s in Vita3K (main / this branch's build) | Open issues |
| --- | --- | --- | --- |
| Load a save from the title (load_en, tt_vita) | yes | title 52, Load Menu 40, field 24-29 | save names in kanji draw as blocks (below) |
| Walk Traverse Town (tt_vita: save 07; gbx_en: the First District from the world map) | yes | 17 / 24-28 | after gb.x, back in tw01: 13, Cid's menu in a view native P0 / P4 draws wrong (below) |
| World map and Depart (wm_en, gbx_en) | yes | Select World **9 / 30**; Depart's load 1.5 / 28-30 | none seen |
| Gummi flight (gummi_en) | yes, back in Agrabah | flight 20 (10-30), after it 29 | none seen |
| Gummi editor, gb.x (gbx_en) | yes, Garage / Exit back to tw01 | menu **2.6 / 43** | none seen |
| Summon (summon_en, Dumbo) | yes | 30 | none seen |
| Shop and field menu (shop_en, shop_vita) | yes | shop 28; field menu 27-45 | field menu background was noise: fixed in 0.0.72-0.0.723 (below) |

**Fixed: the Gummi programs ran on the interpreter in every vitaGL-era VPK.** census.py translates wm.x / gb.x's
C0-C4 (P100-P104, vita-build.md "The world map's Gummi programs as C") only when it finds the two overlays in
`$KH1_OVERLAYS` or out/overlays, and scripts/build_vpk.py's en flow never put them there (none of the worktrees'
builds had them). The world map, Depart's load, the flights and the Gummi editor were VU1-bound again (the
watchdog's `vu1:` 0.9-2.2 s a 2 s window with an empty `vu1 programs:` list). build_vpk.py now extracts only wm.x
and gb.x from `--iso`, `$KH1_ISO`, runtime/ux0/data/kh1/kh1.iso or out/en.iso into build/overlays-en and passes
`KH1_OVERLAYS`; nothing from the disc goes into the VPK. Without an image it warns and builds as before, and
build/reports/VERSION.json says which (`gummi_vu1_programs`). Not a renderer path, so no switch (`vu1trovl=0`
still sends them to the interpreter).

**Fixed (0.0.72-0.0.723, branch feat/menu-bg-fix): the field menu's background was noise.** shop_en.txt /
shop_vita.txt at ~12,600-13,100, or any save and START in the field (~3,900 with load_en + START at 3,500). Opening
the menu, src/screen/capture.c func_0010a3e8 draws the display shrunk into the slot capture (GS 0x3600, 256 x 192,
packet D_002B6760 -> D_002B66C0: a sprite texturing from block 0 as CT32, 512 x 448 -> 256 x 192) and reads it back
with `PlatGsExecStoreImage` into D_002B6778; func_0010a470 loads it back into 0x3600 every menu frame. The same store
is in func_0010a058 (512 x 384 at 0x1A00, the fade's capture, loaded back by func_00109f88) and menubg.c
func_0020a8f0 (two pixels of the display for the gradient's colours). Two bugs:
- host/null/gsimage.c's store read the GS model, which the GPU renderer never writes. Now gsimage.c calls
  `kh1_gs_store_hook` after the model's bytes; the Vita's (host/vita/main.c gs_store) takes CT32 / CT24 stores whose
  first page and width are a GPU target's, ends the frame's recording so far as a frame op that shows no picture,
  waits for the GS worker, the recording and the GPU thread, and reads the target on the GPU thread
  (vitagl.c kh1_vita_gxm_store) with the uploads' pixel mapping (pend_write's), so a store loaded back lands where it
  was drawn. Option (a) of the earlier plan; the null host leaves the hook unset (its output unchanged).
- The capture sprite reads the display as CT32, but the display target is keyed CT24 (FRAME's PSM), so
  host/port/cmdbuf.c sampled() missed it and the draw textured from GS memory (zeros): the slot came out black even
  with the store fixed (a fdump= scene with a draw and no `set_texture target N` is the sign). A CT32 texture at a
  CT24 target's address now finds that target.
After the capture the game clears the 3D target, so the display (and the gradient's two pixels) read black from then
on; on the Vita (0.0.722) the fade capture read the field (mean colour 47 / 36 / 25).
**Vita3K cannot show this fix:** it does not write GPU render targets back to guest memory, so every CPU read of a
vitaGL target is zeros there (the readback, and also `shot=` PPMs). In Vita3K the menu goes from noise (0.0.50) to
black (0.0.723); with `renderer=gs` the field draws as on 0.0.50 and the stores read the targets the same way. **Stall** (the game thread's wait per store, Vita, 0.0.72, before the capture fix): menu open
(256 x 192) 274 ms, the fade's capture 152 ms (at room transitions), the gradient's pixels 19 ms + 0.2 ms. Vita
screenshots of 0.0.723 (the shrunk field behind the menu) and its stall: **not run yet** (the Vita was taken for the
user's own use).

**Open, small:**
- The Load Menu's save names: saves 04-06 were written by the Japanese disc and carry kanji names in system.bin
  (save 04 "最後の休息 [ショップ]"); the English patch's font draws the kanji as orange blocks (の, which it has, draws). Save 07, written by
  the English run on the Vita, is "Accessory Shop". Probably the PS2 with the patch does the same: not checked.
- tw01 after the Gummi editor: see "Open: tw01 after gb.x" below (not gb.x's doing: native P0 / P4 in one view; 2026-11-10:
  "tw01 after gb.x: P0 / P4 and the near plane", P0's part fixed, P4's sky open).

**Hardware (PS Vita, 0.0.41, `renderer=native fps=1`, 2026-11-08 evening; the Gummi rows again on 0.0.45, 2026-11-09).** One route at a time with
tools/vita/hw_run.sh, each `_vita` script first run in Vita3K on a copy of the Vita's card. Pictures/s from the
watchdog lines, leaving out the 2 s windows a `shot=` stalls (each PPM write holds the game 4-6 s).

| Route (pad script) | Reaches its end | Pictures/s on the Vita | Open issues |
| --- | --- | --- | --- |
| Load a save and walk (tt_vita: save 01, Destiny Islands) | yes, frame 7,000 | title 57, Load Menu 29, field 10-19 (walking 14), field menu 20 | none seen; the pictures right |
| World map and Depart to Traverse Town (gbx_vita / shop_vita up to ~8,200) | yes | world map 21, Select World 18-27, Depart's load 15 | none seen |
| Walk Traverse Town (gbx_vita, shop_vita) | yes | 12 (9-16); 0.0.46: 13.3; 0.0.48 (natbjoin): 14.1 | slow: the GPU thread is the limit, not the walk ("Traverse Town on the Vita" above, 2026-11-09) |
| Gummi flight (gummi_vita) | 0.0.41: no, the app died; **0.0.45: yes**, the flight and back in Agrabah to 16,200 | world map 21-31, Select World 18, the flight 6.5 (0-30), Agrabah after it 14; **0.0.49: the flight 11.0** | fixed: the coroutine stacks (below); the flight: C3 native and masked unpacks ("The Gummi flight on the Vita") |
| Gummi editor, gb.x (gbx_vita) | yes, Garage / Exit back to tw01 | menu 19, Garage 17 | **tw01 after gb.x: 5** (13 in Vita3K): Cid's menu in a view native P0 / P4 draws wrong (below; 2026-11-10: P0's near plane fixed, P4's sky open) |
| Summon (summon_vita, Dumbo in End of the World) | yes | field 19, the summon 21-30 | none seen |
| Shop and field menu (shop_vita) | yes | shop 12, field menu 18 | field menu background is noise, as in Vita3K |

**Fixed (0.0.45): the app died after Depart into a Gummi flight on the Vita (not in Vita3K): the coroutine stacks.**
gummi_vita.txt (save 06, Agrabah; the Save Menu's Gummi Ship; Select World "Warp Hole"; Normal Drive, Depart) died
three times on 0.0.41, each time ~3 s into the flight (frames 7,313-7,672; worldmap/test/dc_6101.knm the last file
loaded), with a psp2core dump whose main thread (KHDC00001) was stopped with reason 0x10006 at a random place in
ordinary code (wm_00f3ba08, tr_100, func_001d3710), every other thread in a kernel wait, GPU_ACT_INFO empty. Each
log has, a few lines before its end, `vpk-costack: the coroutines' stack pool is used up (12287 KiB): malloc'd
stacks from here on`. That is the known way the Vita stops an app (the kit's costack README, native-overlays.md
"The route into gb.x"): the game's threads and tasks run as coroutines on stacks cut from the main thread's own
stack, because the kernel stops an app that makes a system call with SP outside its thread's stack; when the
12 MiB pool runs out a stack is malloc'd, and the first system call from it stops the app (Vita3K does not check).
Why the pool ran out (host/port/tasks.c, counted with a new log line per stack, `kh1-port: task stack N made (...)`):
every task slot kept a 0x40000 stack, and a flight runs up to ~140 task.c tasks at once (its enemies and shots, all
in slots 16-399, which the EE gives 0x9b0 bytes): 40 were made in the flight's first 3 s, 138 small ones by its end.
Painted stacks (a Vita3K run of gummi_en) went no deeper than 4.6 KiB in any task. Two changes:
- task.c's small slots (16-399) get 16 KiB stacks (all 384 fit in 6 MiB of the pool); sa_task contexts and slots
  0-15 keep 0x40000. The lowest 64 bytes of each task stack hold a pattern every yield and task end checks: an
  overflow stops with `kh1-port: ... ran past the end of its stack` instead of corrupting the stack below it.
- sa_task contexts give their stacks back when their group is freed: sa_task.c mallocs a group's block per scene
  (func_0024b958) and frees it after (func_0024b5c8), and tasks.c kept a SaCo and a stack per context address, so
  each new group at a new address took new ones (tests/host/satask_test.c: 200 groups at new addresses, 11 stacks;
  the old code aborts out of SaCo slots).
On the Vita (0.0.45, gummi_vita, `renderer=native fps=1`): title, Agrabah, the world map, the flight (frames
~7,100-10,600) and back in Agrabah (al08.ard at 10,668), to 16,200 with no dump; 146 task stacks, 4,256 KiB in all.
The flight ran at a median 6.5 pictures/s there (Vita3K ~20); 0.0.49: 11.0 ("The Gummi flight on the Vita"). After a crash like these the Vita
stopped every launch at frame ~180 (the Disney logo) until it was restarted (seen twice).

**Open: tw01 after gb.x is native P0 / P4 drawing one view wrong (stage 3; for ggdrn).** The "5 on the Vita, 13 in
Vita3K" was never the room as such: when gb.x's Exit returns to the First District, the game reopens Cid's menu
("What do you need?") with a camera behind his counter looking out across the town, and gbx_en / gbx_vita end there
(their `waitplayer` never returns while the menu is open). In that view the game sends ~540 map cells a frame (P0:
538-549 cells a send, on the GS path too, so that is the view, not a leak), against 21-232 on the walk before; and
with `renderer=native` the picture is wrong: the night sky over everything, a few stray map pieces, no Cid, Sora or
Goofy (Vita3K captures, 0.0.44 main). Bisected in Vita3K (gbx_en to frame 12,900): `renderer=gs` right; `natgrid=0`
still wrong (and the replays are not it); `natp0=0 natp10=0 natp23=0` right; **`natp0=0` alone right**. So nd_0 (host/port/vu1_draw.h, P0 / P4 as native
payloads) draws this view wrong; the sky dome is P4. Most likely not state gb.x leaves: after the same return, the Gummi shop's
close-up of Cid draws right at 24-27 pictures/s, and the first talk to Cid before gb.x (camera behind Sora, into
the shop) is right too (no run has reached this view without gb.x). Likely: P0's vertices go to the GPU with z unclamped for it to clip at 0 and w
(natdraw.c put0's mi bit 7, shadergen.c "z not clamped"), where the VU's P0 clips only triangles that cross its
guard box and the GS clamps Z. In this view the sky dome (P4) ends up in front of everything the map and models
draw, or they are clipped away. To reproduce: `PADSRC=tests/host/pads/gbx_en.txt`, frames=12,960, a window capture at
12,900; on the Vita gbx_vita's `shot=` near 12,900. Frame rates there: Vita3K natp0=1 13-24 (wrong picture),
natp0=0 11-13 (right picture); the Vita (0.0.45, gbx_vita) 5 with natp0=1 and 4-4.5 with natp0=0 (535 cells a
send in both). The extra cells are the game's, so the fix (ggdrn's) brings back the picture at about this view's
real cost, not the 12-14 of the walk: what this view needs is the map grid's cost per cell (stage 6), as any wide
view of the district does.

**tw01 after gb.x: P0 / P4 and the near plane (2026-11-10, stage3-pictures; config `natp0near=`, host
`KH1_HOST_NATP0NEAR`; a Vita3K fault: the Vita draws this view right).** Three faults in this one view, found apart
in Vita3K; the first is fixed there. **On the Vita none of the three shows** (the Vita A/B below: the default and
`natp0near=0` give the same picture pixel for pixel, with Cid, Sora and Goofy right and the sky behind the town), so
`natp0near` is 0 in the Vita build from 0.0.918 (Vita3K runs it too: set `natp0near=7` there) and 7 on the host.

*How it was looked at.* Vita3K, gbx_en, window captures. **Frame 12,900 is not one moment:** the pad's waits follow
the loads, so at 12,900 one run has Cid's menu up and another is still opening it (the bubbles without their
backgrounds, the field's command menu up). The comparisons below are at 13,250 (`frames=13400`, shots 13,100 /
13,250), when the menu has stood still for a while. Reference: 0.0.702 `natp0=0` (right). Captures in the side-session
notes, `stage3-pictures-shots/`.

*What the diag found (0.0.910, a temporary per-vertex count over frames 12,898-12,901 with natgrid=0).* P0's screen
matrix gives GS Z = 2^23 (w - z) / w (vf01-04's z row (0, 0, -2^23, 2^23), w row (0, 0, 0, 1)), and its clip matrix
vf13-16 gives z = w - 2. So the VU's near plane (z = -w) is w = 1, its far plane is never reached, and **every vertex
inside the VU's box has a GS Z inside Z24** (2,706 .. 160,951): the GS's Z clamp against the GPU's clip, the lead
above, is not it, the two planes are the same. What stands out: 1,499 of 36,144 P0 vertices (and 184 of P4's 354)
behind the eye, in batches that cross the near plane next to the camera. On the GPU the folded z is the constant 1
(2^24 x 2^-24 for Z24), so the VU's near plane is the GPU's z = w plane, and **the GPU does not clip there** (vitaGL /
GXM clamp the depth; Vita3K draws it the same way): a triangle with a vertex behind that plane is drawn whole, its
far side folded across the screen at the nearest depth. Native's notes (native-renderer.md "No z clamp for P0") had
taken the GPU to clip at 0 <= z <= w.

*Fault 1, fixed: P0 / P4 batches against the near plane* (vu1_draw.h `nd_0`, `nd0_clip`; natdraw.c keeps a P0 entry's
bounds; vu1.c / natgrid.c for the replays). Each batch is placed against the VU's near plane in its own clip space
(a cached batch by its entry's bounds, one corner a plane, then by its vertices):
- wholly in front: drawn on the GPU as before;
- wholly behind (or behind the eye): **dropped**, as the program draws none of it (each triangle has all three vertices
  outside that plane), the run left as the program leaves it (qw48.y, the idle PC);
- across: built and **clipped at the plane here**, as natp23clip clips P2 / P3's (Sutherland-Hodgman in the clip
  space, colour and ST interpolated; extra 3-vertex records, the original's flag on each third vertex); not kept in
  natvbmap;
- natgrid replays a P0 cell only when each of its batches is wholly in front (kh1_vu1_grid_visible), else walks it.
Switch bits: 1 P0, 2 P4, 4 natgrid; default 7; 0 is the old behaviour. The log's line: `natp0near=7: batches across
the near plane clipped P0 n (t triangles) P4 n (t), wholly behind it dropped P0 n P4 n, given to the program P0 n P4
n` (the last only when a clipped batch does not fit the payload). Pictures (13,250): with natp4=0 (below), natp0near=0
has the counter's near part over the left half; natp0near=7 has the counter gone and Cid, Sora and Goofy back
(`tw01-13250-0.0.916-*`). **Not the whole fix**: with P4 native the picture stays wrong (fault 2).
First tries, for the record: handing every batch with a vertex outside the plane to the program (0.0.911) also sent
the cells behind the camera there (400-800 batches a window on the Traverse Town walk, thousands in the Dive);
leaving the wholly-behind ones on the GPU (0.0.913) put the sky back over the picture (the GPU draws a triangle wholly
behind the eye too); handing the across ones to the program (0.0.914) cost ~4,500 VU pairs a sky batch, ~540 sky
batches a window on the walk (~100-250 ms a window at the Vita's 30-70 ns a pair), hence the clipping here.

*Fault 2, open: P4 (the sky dome) drawn natively covers the view.* 0.0.915 / 0.0.916 with natp0near=7: the night sky
over the picture (with natgrid=0: the stars over everything, the map gone, even the bubbles' backgrounds; only the 2D
text on top). New config `natp4=0` (host `KH1_HOST_NATP4=0`) puts P4 alone back on its program: the sky is gone from
the picture. P4's in-box vertices have a GS Z of 2,434 .. 9,251, nearer than the town's far part (from 2,706): on the
GS the sky can only stay behind the town if it is drawn first without a Z write, so a native sky that writes depth, or
is drawn later than the program's, would do this in a wide view only (in the walk the visible map is nearer than the
sky). Not looked at further: the sky's ZBUF / TEST / PRIM as the native op records them against the GS path's.
`natp4=0` is not a default: on the walk ~840 P4 runs a window at ~4,500 pairs each.

*Fault 3, open: with P0 native (natp0near=7, natp4=0) a few things are still wrong at 13,250*: a green / yellow beam
from the top left, Goofy's and Cid's textures partly wrong, the speech bubbles drawn three times offset. Not in the
`natp0=0` reference; not looked into.

*Elsewhere, unchanged* (Vita3K, 0.0.915 against 0.0.702): the Traverse Town walk (gbx_en 9,000 / 9,600), the Dive
(di_start 5,200, 7,600, 11,000, 20,000) and the Dive's Destiny Islands room (29,000): the same pictures (the frames'
timing aside). What it costs (Vita3K's counts, the walk 8,300-9,500): P0 clipped 130-780 batches a window (0.8-5.5 K
triangles), P4 ~540 (~3.4 K triangles), P0 dropped 110-1,700; natgrid walks 380-710 cells a window against 120-290 on
0.0.702 (a cell with a batch across the plane or behind it is walked).

**Vita A/B (2026-11-10, Shay's Vita, tools/vita/hw_run.sh, VPK 0.0.917, gbx_vita.txt, `renderer=native fps=1
frames=13400 shot=13250,1,1`).** Pictures a second from the watchdog's `shown`, each run alone:

| Frames | natp0near=7 (tw-a, tw-a2) | natp0near=0 (tw-b, tw-b2) | natp4=0 (tw-c) |
| --- | --- | --- | --- |
| 4,000-8,000 | 21.4, 21.5 | 21.5, 21.5 | 21.4 |
| 8,000-10,000, the walk | **18.4, 18.3** | **19.0, 19.0** | 18.2 |
| 10,000-12,000 | 23.0, 23.1 | 23.2, 23.2 | 22.9 |
| 12,000-13,400, Cid's menu | 15.6, 15.4 | 15.7, 15.8 | 15.4 |

- The walk is ~3.5% slower with 7, the same in both pairs; the rest is within a run's spread. On the walk natgrid
  walks ~2x the cells (e.g. 283 against 140 a window), P0 clips 40-490 batches a window, P4 280-420, P0 drops up to 630.
- **Pictures at 13,250** (tw-a3 the default, tw-b3 natp0near=0, tw-c natp4=0; one run each, the shots fetched after
  each run as they share a name): all three right, tw-a3 and tw-b3 the same pixel for pixel. No counter, no sky over
  the view, no beam, Goofy's and Cid's textures right, one set of bubbles. Faults 1-3 are Vita3K's here (its depth
  clamp and the GPU's own differ; not looked into further), so the Vita build's default is `natp0near=0` (0.0.918); in Vita3K,
  set `natp0near=7` to get the right picture.
- **0.0.918 on the Vita** (after a Vita restart; the runs before it stalled at frame 4 with 0.0.917 too): to 10,500
  with the default, the log's `natp0near=0`, the walk (8,000-10,000) 18.8 pictures a second (one run).

*Checked on the host:* vu1chain_test places 20,000 random boxes (0 wrong) and clips 5,000 random strips with nd0_clip
(each new record's vertices in front of the plane, the strip's flags cleared exactly where a vertex is behind, the
matrix kept: 0 wrong); its natchain passes run with natp0near=0 (their made-up batches are mostly across the plane).
natgrid_test's hidden-batch modes now run on P0 chains too (3,080 cells walked, all accounted). vu1feed, vu1p13w,
vu1rest, vu1p13vb, vu1p23vb, vu1p12vb, vu1owe, vu1one and natdraw tests pass (the selftest script stops earlier at
mc_test / ps2mc_test in the kh1fast container, as on main).

### Playthrough status: Wonderland, Deep Jungle, Olympus Coliseum, Agrabah (2026-11-09)

The sweep above, carried on to the next worlds. Routes in tests/host/pads/ (aw_, dj_, he_, al_; `_en` for the
Vita3K card, `_vita` for the Vita's card), each from the title through a save; run with 0.0.47 (main) in Vita3K and
on the Vita, then the fix below in 0.0.50.

**The saves, and the worlds they reach.** Every save on both cards is the user's late game except the Vita's 01:

| Save | Where (system.bin's name) | Card |
| --- | --- | --- |
| 01 | Destiny Islands, Seaside Shack (a new game, ~1 h) | the Vita's only; the newest there, so its load list opens on it |
| 04 | End of the World, 最後の休息 (Final Rest) | both; the Vita3K load list opens on it |
| 05 | End of the World, 闇への入口 | both |
| 06 | Agrabah, 物置部屋 (Storage) | both |
| 07 | Traverse Town, Accessory Shop | the Vita's only |

So no save stands in Wonderland, Deep Jungle or Olympus, but the late-game saves have every world visited and the
Warp Drive: all four routes start from 06 (Agrabah) and warp from the Save Menu's Gummi Ship, as gummi_en.txt does;
Agrabah's own field is 06's. On the Vita's card 06 is five DOWNs from 01 (past the empty 02 / 03), two in Vita3K.

**Select World by pad.** The destination moves along wm.x's node table, not by screen direction: func_00f7d0a8
(nonmatchings/session141/wm) reads the pad's direction bits (the left stick sets them), func_00f7c220 makes a
direction 0-7 of them, and func_00f7c078 walks `D_00FB6168[node]` (24 bytes a node: the next node, and two
route ids that must be open, for each direction), through warp holes 21-27 that are not stops, to the next node
whose `D_00FB64AC` byte has bit 4. The table, read from wm.x at file offset 0x96168: Agrabah (8) up 22, down 24,
up-right 17; warp hole 22 up 21; 21 left 3 (Traverse Town), right 4 (Wonderland); 4 down 5 (Deep Jungle); 5 down
23; 23 left 11 (Olympus Coliseum). A 3-frame stick tap is one step; the first tap is lost before the map's
fly-in ends (D_0108F6D4), so the routes tap from 7,000, 250 frames apart. A visited world offers only Warp Drive.

**Planning a route on the host.** A host run (out/host/kh1-host in the kh1fast colima VM) reaches frame 12,000
in about two minutes; `KH1_HOST_COLL=FRAME` dumps the room's collision and tools/host/collmap.py `map` draws it,
`KH1_HOST_POS=64` gives the positions and room arrivals. Exits are not marked in the collision: they were found
by a fan of straight `goto` runs from the arrival point (8 at once). Vita3K window captures (the scratch runner's
`screencapture` of its window) showed who is who; `shot=` gives black pictures in Vita3K.

| Route | Rooms and what it does | Reaches its end: Vita3K / the Vita | Pictures/s in Vita3K | Pictures/s on the Vita (0.0.47) | Limiting thread (the Vita) | Rendering |
| --- | --- | --- | --- | --- | --- | --- |
| aw (Wonderland) | aw01 Rabbit Hole (the save point, the round room, the corridor) to aw03 Bizarre Room at ~10,840 and back to aw01 | yes / yes | 6-14 | aw01 18 (11-27), aw03 9 (5 windows), aw01 again 14 | gpu (1.9 s of 2) | right |
| dj (Deep Jungle) | tz15 (the Camp's tent) to tz13 Camp at ~10,300, up the north-east trail to tz03 Bamboo Thicket at ~11,700; a fight there (two large flying Heartless; the command menu offers Counter) | yes / yes | 4.5-9 | tz15 12, tz13 16, tz03 20 (the fight) | gpu (1.6-1.9 s) | right |
| he (Olympus) | he01 Coliseum Gates to he02 Lobby at ~10,700, Talk to Phil, a cup's "Enter together", the arena he03 at ~12,800: seeds of Yellow Operas / Black Ballades, then a Large Body with Red Nocturnes, to 16,950 | yes / yes | 10-22 | he01 20, he02 20, he03 16 (to 27) | gpu (1.7-1.8 s) | **the arena he03 has a green cast on the Vita** (right in Vita3K; below) |
| al (Agrabah's field) | al08 Storage north through its door to al03 Main Street at ~4,100 (attacks there break pots; no Heartless seen), south to al06 at ~6,450 | yes / **0.0.47 first run: no, a data abort at frame ~4,830 (fixed below)**; 0.0.47 second run and 0.0.50: yes | 9-12 | al08 17, al03 10 (0.0.50: 7.5), al06 10-11 | gpu (1.6-1.9 s) | right |

The Vita3K numbers were taken with the Mac's CPU shared (another session's VPK build and two colima jobs): read
them as "it runs", not as speed. The Vita's are the watchdog's pictures shown a second per window, median over the
room, leaving out the windows a `shot=` stalls. In every room of these worlds the GPU thread is the limit, as in
Traverse Town ("Traverse Town on the Vita"); Agrabah's field (10) is the slowest seen yet outside the Gummi flight.

**Fixed (0.0.50): the game died in a fight in Agrabah's Main Street (a game-code issue off the EE).** al_vita on
0.0.47, its first run: a psp2core dump at frame ~4,830, CIRCLE pressed every 40 frames among the street's pots, Donald and Goofy following (no Heartless in the pictures). The
main thread stopped with a data abort (0x30004) in obj/objmotion.nostrict.c func_00130398, at
`ldr r0, [r2, r3, lsl #2]` with r2 = the object's motion table (`o->f1d4`, 0x84584340) and r3 = 0x08000002.
func_00130398 is the motion change with the walk / run blend: for an object of kind 3 (`o->f6`; which object it was is not known) changing between motions
1, 2, 172 and 173 it reads the new motion's entry `o->f1d4[r]`, where r is func_00130190's answer with its tags
still on (func_00130070 tags a type-0 table entry with 0x08000000). On the EE, r * 4 turns bit 27 into +0x20000000,
the uncached mirror of the same RAM (and bit 29, a raw motion, into kseg0), so the PS2 reads the right entry; on
the Vita it reads 512 MiB past the table. Vita3K does not fault there, and the same route on 0.0.47 ran clean a
second time (the fight's timing decides whether that blend happens). The fix (kh1-decomp, src/obj/objmotion.nostrict.c,
kh1-decomp PR 250, merged; the EE build unchanged under KH1_PS2) drops the two mirror bits off the EE, which
reads what the EE reads. Its siblings (objbone.c func_001301d8 / the f1d4 reads in objmotion.c) already mask the
answer with 0xffff. Not a renderer path, so no switch.

**0.0.50 on the Vita** (the fix's build): al, dj and he run to their ends with the same numbers as 0.0.47 (al08
17, al03 7.5, al06 11; tz15 12, tz13 16, tz03 20; he01 19, he02 20, he03 16). aw was not rerun on 0.0.50: the Vita
was held by other sessions' runs and then its vitacompanion stopped answering FTP (`hw_ftp: ls ux0:data/kh1: timed
out`); it needs a restart before the next hardware run.

**Open: the Olympus arena (he03) is tinted green on the Vita (natgrid; for ggdrn).** he_vita, frame ~14,000 (the
first round's seeds): the arena's floor, walls and stands are drawn olive green instead of sandstone, on 0.0.47 and
0.0.50 alike; the characters and the HUD are right. Vita3K draws the same frame in the right colours, and the gates
he01 and the Lobby he02 are right on the Vita. With `natgrid=0` (0.0.50, he_vita to 14,100, `shot=13990,1,1`) the
arena's stone is its right colour, so the map cells' native path is what tints it. That same picture had no HUD and
faint vertical lines every ~64 pixels, which may be the GS path's own (not looked into). Not done, because the Vita
stopped answering: `natp0=0`, `natp23=0` and `renderer=gs` runs of the same frame. he03 is the first room in these
routes that runs P2 and P3 (the VU1 programs' list there: P18, P2 at 184 µs a pair, P10, P3, P0, P1, P11, P4; the
Lobby runs P18, P11, P10, P1, P4, P0). Likely cause, not proved: the cells' colour or fog for this room (its lights
are outdoors, the gates' and Lobby's are not) or a texture's CLUT read as another one's on the Vita only. To
reproduce: `PAD=tests/host/pads/he_vita.txt`, `frames=14100 renderer=native fps=1 shot=13990,1,1`, then the same
with `natgrid=0`.

**he03, looked at again from the code and the host (2026-11-10, stage3-pictures; still open, the Vita A/B not run
yet).** No Vita run was made: the Vita is the user's. What the old pictures and logs say (playthrough-worlds'
`h50-he` = 0.0.50 natgrid on, `ab-natgrid-0` = natgrid=0):
- **The two pictures are not the same moment.** The green one (frame 14,000) and the right one (13,990) have the
  camera in different places and the fight in a different state: the runs had diverged (the pad's waits follow the
  Vita's loads). "natgrid=0 removes it" rests on one run each; the A/B below repeats each setting.
- **The tint is a blend, not a CLUT.** Sampled: a wall at (91, 71, 43) right is (99, 110, 55) green; the floor (98,
  114, 62); the stands (58, 64, 31). Every map surface moves the same way, about half way toward an olive colour,
  whatever its texture or distance; the characters, their shadows and the HUD do not. A CLUT read as another one's
  changes texels unevenly. The shape fits fog (the GS's F x C + (255 - F) x FOGCOL with F ~ 128 everywhere and an
  olive fog colour; he03 is outdoors) or a colour applied to every map batch.
- **What natgrid replayed there in 0.0.50: P0's cells only** (`natgrid=2: 400 map cells replayed (2025 batches)`,
  P2 / P3 not yet: they came in 0.0.52). The map is mostly P2 (the fogged mesh A: 4,400 batches a window against P0's
  2,050). he00_03's mesh A batches (tools/vu/amesh_survey.py --regs on the disc's file) all have FGE on, with TEX0_2
  PSMT4 / PSMT8 and CLD 1: P0's F is the I register's low byte (MULI.w, FTOI4), and P0's MSCAL 0 set-up loads
  `loi 255`; P2's set-up loads its A / B (vf12.w, vf31.w) from qw 4 / 5. So a fog-like tint from natgrid would have
  to come through P0's F or the state P0's replays leave for P2.
- **Ruled out from the code:** the memory the GPU reads is uncached on the Vita (natvb, tram); the shader's
  registers are zeroed (shadergen.c regs); bytesame.h's NEON compare matches memcmp; no `KH1_VITA` branch in
  natgrid.c / natdraw.c's P0 / P2 / P3 paths; natvb's lookups compare the colour scale (vf31 / vf27) and F exactly.
  Vita3K replays the same P0 cells there (`v3k-xhe4`, 683 cells, 0 walked) and is right.
- **Not related, found on the way:** tw01's near-plane fault (below) is a GPU-against-VU difference that Vita3K
  reproduces, so it does not by itself explain a Vita-only colour.

**What 0.0.917 adds for the A/B:** a log line each window, `kh1-vita: fog inputs: P0 F walked a-b (n) replayed a-b
(n); P2 A .. B .. (n) replayed ...; P3 ...`: the range of P0's F (the I register's low byte) and of P2 / P3's A and B
each path drew with (vu1_draw.h `kh1_vu1_fogseen`). If the green run's replayed P0 F (or P2's A) differs from the
walked one, or from the right run's, that is the cause; if they match, the fog is ruled out and the CLUT / colour
leads stay.

**Vita A/B (2026-11-10, Shay's Vita, VPK 0.0.917, he_vita.txt, `frames=14100 renderer=native fps=1
shot=13990,1,1`; he-a1 / he-a2 the default, he-b1 natgrid=0).**
- **The fog inputs match.** The default run's `fog inputs` lines: P0's F 255 walked and 255 replayed; P2 / P3 A 179.05,
  B 189,873 replayed. natgrid=0's: P0 F 255, P2 / P3 the same A and B, walked. So the cast does not come through P0's
  F or P2 / P3's A / B: the fog inputs are ruled out.
- **Pictures (the shot lands at 13,991):** natgrid=0 (he-b1) has the fight in the arena, colours right. The default
  (he-a2) is a different moment (a close-up of Goofy, the runs diverged again) and the whole map is washed toward a
  flat brown, the statue at the left see-through: the cast is still there with natgrid on, but the two shots are not
  the same moment, so this is one more pair, not a proof.
- **Still to run:** the other four natgrid switches from the list below, each twice, and if the cast follows natgrid
  alone, `natp0=0`, `natp23=0` and `renderer=gs`. The lead now is the state a replay leaves (blend / alpha / texture
  function) rather than the fog's inputs.

```
VPK=$PWD/build/VPK/KH-Vita-0.0.918.vpk PAD=$PWD/tests/host/pads/he_vita.txt tools/vita/hw_run.sh build/hw/he-c1 2400 frames=14100 renderer=native fps=1 shot=13990,1,1 natgrid3=0
VPK=$PWD/build/VPK/KH-Vita-0.0.918.vpk PAD=$PWD/tests/host/pads/he_vita.txt tools/vita/hw_run.sh build/hw/he-d1 2400 frames=14100 renderer=native fps=1 shot=13990,1,1 natgridmerge=0
VPK=$PWD/build/VPK/KH-Vita-0.0.918.vpk PAD=$PWD/tests/host/pads/he_vita.txt tools/vita/hw_run.sh build/hw/he-e1 2400 frames=14100 renderer=native fps=1 shot=13990,1,1 natgridchain=0
VPK=$PWD/build/VPK/KH-Vita-0.0.918.vpk PAD=$PWD/tests/host/pads/he_vita.txt tools/vita/hw_run.sh build/hw/he-f1 2400 frames=14100 renderer=native fps=1 shot=13990,1,1 natgridsort=0
```
The shots share one name (`vgl-shot-13991-*.ppm`): fetch each run's before the next.

**Not reached, and why.** Wonderland's first two rooms have no Heartless on these saves (the bigger part of the
Bizarre Room needs the shrinking bottle, which these routes do not drink), so aw has no fight. Agrabah's Storage
door opens only near x = 0 (further west the door frame holds Sora). Apart from the arena's tint, no picture of
the four routes showed a fault in the GS worker's paths, the VU1 programs or the map cells.

### The VU0 effect builders (2026-11-09, `vu0-effects`, config.txt `vu0r=`)

Why magic and particles were missing: seven routines of the original are hand-written VU0 macro-mode assembly
(src/asm/vu0_render_1.s / _2.s, ~14,900 instructions) with no C. Session 62's first link made them stubs that
returned the packet pointer unchanged (vita-port-plan.md 5.1b), so everything drawn through them drew nothing: the
trails and particles of pppKeShpTail (func_001b8198), and the ppp models that opdma.c's func_001aaf88 sends to one
of six model builders by their flags (bit 2: func_001b3870 / func_001b6910, which send to the GS themselves; else
func_001ab0e0 / func_001ae010 / func_001afac0 / func_001b1ab8 by bits 7 and 8-9).

**What changed.** tools/host/vu0r_translate.py writes the seven as C at build time, instruction by instruction from
their disassembly, into out/gen/vu0r_tr.c (never committed, as iop_rec.c and vu1_tr.c), which host/port/vu0r.c
includes in place of the stubs. Being a translation, each writes exactly the original's packets, so the DMA walk,
renderer B and the GS worker take them unchanged:

- the EE's registers are 128 bits (two u64 locals; non-MMI instructions write the low half), the VU0 registers are
  vu.h's PlatVu0 (the same file the vu2c-translated asm of src/ppp/ uses), memory is the host's (32-bit addresses
  on every port platform); delay slots and likely branches in place; the four `jr` jump tables become switches
  over the targets src/data/data_0048.s names;
- **two pipeline details** the code relies on: a vdiv / vsqrt's result reaches Q at vwaitq or 7 instructions later
  (func_001b8198 reads the *old* Q one instruction after a vdiv, at 0x001B83B4 and 0x001B91DC: the fog of the
  vertex before); the MAC flags a `cfc2 $vi17` reads are always those of the FMAC just before it (macro mode
  interlocks on the data hazard), so only those 2-15 FMACs a builder compute flags;
- **the builders drive DMA by register**: func_001b3870 / func_001b6910 / func_001b8198 kick channel 2 (TADR = the
  scratchpad block | 0x80000000, QWC 0, CHCR 0x105) after polling it idle; the model builders copy each finished
  scratchpad block to the packet buffer with channel 8 (SADR, MADR, QWC, CHCR). Loads and stores whose base can
  hold a 0x1000xxxx address go through kh1_vu0r_hw_rd / _wr: the channels always read idle, channel 8 copies at
  once, channel 2 is PlatDmaPutGifTadr / PlatDmaPutGifChcr (the overlays' path in plat_null.c, a scratchpad chain
  walked synchronously);
- one EE-ism patched: `(p + 63) & 0x0FFFFFC0` on the packet pointer (four builders) keeps the high bits on the
  port (a Vita pointer is 0x8xxxxxxx).

func_001aa1f8 (16 x 16 image loads, ~100 instructions, text_001aa1f8.s) is written by hand in vu0r.c; its only
caller, opimage.c's func_001aa420, has no caller in the main executable's C, so it may never run (the log counts it).

**Switches.** `vu0r=` (host `KH1_HOST_VU0R`) is a bit mask, default 0xff: 1 ab0e0, 2 ae010, 4 afac0, 8 b1ab8, 0x10
b3870, 0x20 b6910, 0x40 b8198, 0x80 func_001aa1f8; a bit off is the old stub. The log's `vu0r=` line (each 2 s
window on the Vita, every 300 frames on the host) gives each builder's calls, the GIF sends by register and the
channel-8 copies.

**Checks.** tests/host/vu0r_test.c runs the translator on a hand-written fixture (delay slots, a likely branch, a
jump table, the Q latency, the MMI shuffles, the MAC and clip flags; port_selftest.sh). Which builders run (Vita3K,
0.0.510): in the Dive's fights (fight_en.txt to 17,000) func_001b8198 ~105,000 calls, func_001b3870 / func_001b6910
~21,000 each; at End of the World's save point (magic_en.txt) func_001b8198 ~12,000 a window (the save point's
sparkles and the smoke over the pool) and func_001b3870 ~250 a window. The four flag-0 model builders did not run
on these routes. Vita3K pictures, the same route and frame with `vu0r=0` and `vu0r=0xff`: the save point's ring,
the smoke column and Fire's fireball draw only with the builders on (before, nothing at all).

**On the Vita** (VPK 0.0.511 = 0.0.51's code, tests/host/pads/magic_vita.txt into the card's save 05, End of the World,
Fire from the command menu; frames 3,800-7,000, pictures a second from the watchdog's `shown`, two runs each,
alternated):

| `vu0r=` | pictures/s, the field | during the casts (4,300-5,200) | game thread's own code (split's "the rest") |
| --- | --- | --- | --- |
| 0 (the stubs: no effects) | 21.9, 21.7 | 21.7, 21.5 | 768 ms a 2 s window |
| 0xff (the default) | 18.5, 18.5 | 18.3, 18.3 | 1,202 ms |

The builders cost the game thread ~430 ms a window there (func_001b3870 ~970 calls a window, func_001b8198 ~120,
~3,000 scratchpad blocks sent on channel 2 by register), which makes the game thread the limit (the GS worker's wait drops
from 199 ms to 0): -15 % pictures a second in that scene. 0 bad DMA sends, no `kh1-vu0r:` warning, both runs to
frame 7,000. The Dive on the Vita (dive_en.txt, 0.0.51) to frame 17,000: 0 bad DMA sends, no warnings,
func_001b8198 ~108,000 calls, func_001b6910 ~20,000, func_001b3870 ~18,000. The other routes on the Vita (0.0.51), each to its
end with 0 bad DMA sends and no warnings: tt_vita.txt to 7,000 (func_001b8198 ~131,000, func_001b3870 ~48,000),
summon_vita.txt to 5,600 (~149,000 / ~60,000), shop_vita.txt to 9,000 (~109,000 / ~27,000).

**The host** (out/host/kh1-host, magic_en.txt to 5,200 with `KH1_HOST_VU0R=0xff` and `0`): the same builders run
(func_001b8198 ~52,000 calls / 300 frames, ~7,000 GIF sends by register), no warnings, no bad sends. Its GS-model
shots (`KH1_HOST_SHOT`) draw only sprites, not the effects' triangle strips, so on / off pictures are the same there:
the pictures are Vita3K's.

**Next** (not done here): the cost. The translation runs every VU0 instruction on the global PlatVu0 and every EE
instruction on 64-bit halves; a local copy of the VU0 file per call (written back at calls and the return) or a
hand-written C func_001b3870 / func_001b8198 (the two that run in every scene seen) should take most of the 430 ms.
The four flag-0 model builders (ab0e0, ae010, afac0, b1ab8) only ran in the Dive (func_001b3870-family scenes aside:
func_001ab0e0 8 calls a window in a fight there, its blocks copied out by channel 8); a route that uses them more
(ryjmbmodel, ryjmplace) would check them further.

### The VU0 builders as native C (2026-11-11, `vu0-native`, config.txt `vu0rnat=`)

Builds on ggdrn's b3870 matrix kernels and path counters (`feat/NEON_WORKER_GS`, cherry-picked: `vu0rmat=`,
`vu0rcover=`, docs/vu0r-matrix-0.0.77.md, docs/b3870-mac-projection-0.0.78.md). His heavy-view measurement found the
nine kernel sites never ran there although b3870 ran 6,862 times: per-site kernels only help where the scene happens
to take that path. This replaces the two builders that run with whole functions instead.

**Which builders run.** The user's 0.2.0 log (`build/hw/user-run-0.2.0/kh1.log`, 475 windows): func_001b8198 933,175
calls, func_001b3870 174,141, the other five 0. In the busiest windows b8198 runs ~6,000-8,900 times and b3870
~1,150-1,420 times a window; the game thread's own time ("the rest" in the split line) is 1,108 ms a window on
average where b3870 runs more than 500 times, 651 ms where neither runs.

**What changed.** host/port/vu0r_native.c has func_001b8198 and func_001b3870 written by hand from their
disassembly, with the translation (out/gen/vu0r_tr.c) as the reference for every detail:
- the VU registers are C locals (host/port/vu0r_v4.h: four NEON lanes on the Vita, four floats elsewhere), written
  back to PlatVu0 once at the end; the EE's integer side is plain 32-bit C (no 128-bit register pairs, no
  hardware-address test on every load and store); the control flow is loops;
- b8198 (1,544 instructions): the six sprite loops (two or four corners; the fog form, a second matrix for z, or
  one matrix) and the packet's header, linked into the ordering table or sent on channel 2;
- b3870 (3,112 instructions): the vertex projection paths (floats or s16 triples, with or without the second
  matrix, the light-vector path of flag 0x40), the normals' lighting, the per-call header, and the command list's
  nine loops (types 0-7 and 32: triangles or quads, lit by normal or flat, textured or not) as one parametrized
  loop, eight triangles a batch, each batch sent on channel 2 as the original does.

Exact, not approximate: each one leaves what the translation leaves, bit for bit: the memory it writes (packets,
scratchpad, ordering table, globals), the channel-2 register reads and writes in the same order, the return value,
and PlatVu0 (every VF register, ACC, Q with the divider's latency, the MAC and status flags of the last flagged FMAC
with the sticky bits of all of them, the clip flags of the last vclipw). Quirks kept: a count of 0 still draws one
sprite (b8198's loops test at the bottom), the fog reads the Q of the corner before, b3870's fourth quad corner
takes its z through the first matrix, the polled CHCR word masked to 0 before it is written back.

**Switch.** `vu0rnat=` (host `KH1_HOST_VU0RNAT`) is a mask in vu0r='s bit order: 0x10 func_001b3870, 0x40
func_001b8198; default 0x50 (both). 0 runs the translation (`vu0rfast=` still picks its form). The vu0r log line adds
`vu0rnat=0x50: b8198 N sprites, b3870 N commands N triangles` (counted by the native functions). `vu0rtime=1`
(opt-in) adds each builder's milliseconds a window and the part spent in the channel-2 sends they start.
ggdrn's `vu0rmat=` NEON / scalar counts and the `b3870 coverage` line count the translation only: with vu0rnat's 0x10
bit set they stay at 0.

**Checks.** tests/host/vu0r_native_test.c (port_selftest.sh) builds random calls and runs each three times from the
same state: the translation with plain ops (vu0rfast=0), with its inline / NEON ops (vu0rfast=1), and the native
function, comparing everything above. Half the calls are shaped like the game's (a perspective matrix, geometry
around the screen centre), half any finite floats (signed zeros, denormals, the largest floats, negative w). The
ARM run uses the Vita's flush-to-zero.

| run | b8198 cases (sprites drawn) | b3870 cases (triangles written) | differ |
|---|---|---|---|
| x86 (-m32, SSE) | 4,000 (8,487) | 4,000 (12,499), all nine command types | 0 |
| ARM (qemu-arm, NEON, FZ) | 20,000 (44,193) and 4,000 (8,594) | 4,000 (13,700) | 0 |

Nine deliberate faults (`KH1_VU0RN_BREAK=1..9`: the fog with the new Q, the fourth corner's z through the other
matrix, the sticky status bits, a clip term, a delay-slot ACC write, the cull's sign, a quad's ADC bit, a texture
offset, the light-vector transpose) are each caught. One difference is expected and masked: on the normals path
b3870 saves its stack pointer (the light matrix's address) into the scratchpad; each copy has its own stack.

**Host, the game's own calls** (out/host/kh1-host, fight_en.txt to 14,000: the Dive and its Shadows; `KH1_HOST_TRACE=2
KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_VU0RCHECK=50`, `KH1_HOST_VU0RNAT=0` against
`0x50`, one binary): all 280 GS digests (state, memory, commands) and all 280 builder digests (every call's packet
bytes and the PlatVu0 it leaves) are the same; the native side wrote 34,645 sprites and 12,128 b3870 commands
(122,468 triangles) on the way.

**Vita3K** (0.2.41, fight_en.txt to 12,000, `vu0rnatab=1`): `12000 frames: stop`, 0 bad DMA sends, no `kh1-vu0r:`
warning; the native windows drew 14,199 sprites and 53,812 triangles (6,360 commands), with 81,741 channel-2 sends by
register against the translated windows' 82,073. Vita3K's milliseconds are its JIT's; no speed is read from them.

Not yet measured on the Vita: the console was wedged when this landed (boots froze at a disc read). The A/B to run
is `vu0rnatab=1 vu0rtime=1` on End of the World's magic route (`tests/host/pads/magic_vita.txt`): each log window
flips between the native and translated builders, and `vu0rtime=` gives the milliseconds of b8198 and b3870 per window
next to the game thread's rest. The native builders are on by default (`vu0rnat=0x50`); `vu0rnat=0` is the off switch.

### Triangles flickering on the Vita (2026-11-11, 0.1.0 -> 0.1.1, `feat/tri-flicker`)

**Seen** (the user, VPK 0.1.0 = main f2102fba, no config.txt): on some models whole triangles go and come back from
one picture to the next: the Dive's weapon pedestals, Destiny Islands' boats.

**Where it shows.** Not in Vita3K: 0.1.0 through `dive_en.txt` with `hold=` at 5,200-5,207 and 6,500-6,514, and
80 window captures of the free-running game from 6,000 (the walk up to the sword's pedestal, the jump), show the
pedestals whole. On the Vita it shows in every run: `shot=6300,2,30` (the display target after the GPU finished, 30
pictures while Sora walks up the sword's pedestal) has quads of the pedestal's faces missing, a different set in each
picture, and the same set at the same frame from run to run (deterministic, not a race).

**Bisect** (the Vita, the installed 0.1.0 with config.txt only: no package installed or replaced; same route and shots):

| config.txt | pedestal |
|---|---|
| (defaults) | broken |
| `neon=0 natonepin=0 fastfs=0 p2ref=0 texsrc=0 snapsrc=0 natp5..8=0 natp16=0 natp14=0` | whole |
| `neon=0 natonepin=0 fastfs=0` | whole |
| `neon=0` | broken |
| `natonepin=0` | broken |
| `fastfs=1` (the fast form, every texel read as before) | broken |

So `fastfs` (PR #45, the fragment shaders' fast form, `docs/gpu-fill.md`), and its arithmetic, not its direct texel
read. Pictures (crop of the pedestal, three consecutive pictures a row): `docs/img/tri-flicker-bisect.jpg`.

**Cause.** The fast form's alpha test made As as `floor(At x Av x 255/128 x 255 + 0.001)` from the unrounded 0..1
values: 0.001 of a step to spare. The models' usual alpha test is As against an AREF equal to it (0x80 against 0x80,
texel and vertex alpha both 0x80), where the exact product lands on its integer. The Vita's GPU hands the shader its
colour varying and texel a few ULPs off (Vita3K and the host compute in exact fp32), so As came out 0x7F for whole
triangles (a vertex alpha a hair low covers its triangles), and which ones moved with the camera. The exact form
rounds At and Av to their bytes first (half a step to spare), which is why `fastfs=0` is whole.

**Fix** (host/port/shadergen.c `frag_fast`): with an alpha test, As is made as the GS makes it: Av and At each
rounded to its byte, `floor(At x Av / 128)` (MODULATE), `min(At + Av, 255)` (HIGHLIGHT), At (DECAL, HIGHLIGHT2), Av
(no texture or TCC 0): the exact form's steps on `.w` alone, 3-5 scalar statements in keys with an alpha test; the
colours keep the fast form. The switch stays (`fastfs=0/1/2`, default 2).

**The check that would have caught it** (tests/host/shadergen_test.c `fast`): 0.0.97's test let a discard differ when
As was one step from AREF, and its random AREF seldom equalled As. Now no discard may differ, AREF is set at the exact
As half the time, and each run with an alpha test is run again with every input (colour, texel) x (1 -/+ 1/2048),
fp16-sized errors, requiring the exact shader's discard. On 0.1.0's shadergen.c: 12,808 of 113,440 nudged runs discard
the other way (FAIL); with the fix 0 (PASS, 39 checks).

**Vita3K, 0.1.1** (`build/VPK/KH-Vita-0.1.1.vpk`, this branch): `dive_en.txt`, `hold=` 6,500-6,514: the pictures are
right and the pedestal whole (Vita3K never showed the fault, so this says only that the fix breaks nothing there; its
runs drift a few frames, so the pictures are compared by eye, not by bytes).

**The Vita, 0.1.1** (`hw_run.sh`, `dive_en.txt`, `shot=6300,2,20`, defaults): the pedestal whole in every picture
fetched (6,300-6,316; the FTP stopped answering for the rest), where 0.1.0 had quads missing at the same frames:
`docs/img/tri-flicker-0.1.1.jpg` (0.1.0 above, 0.1.1 below).

**Still to do.** Destiny Islands' boats (not run here: the route is ~70,000 frames; the same alpha test is the likely
cause), by eye on 0.1.1. The fast form's
written alpha (`min(As x 255/128, 1)`) is still unrounded; nothing here showed it matters (a DATE pass reads bit 7, at
As 0x80 the written value is 1.0 within a few ULPs and the target rounds it to 255).

### The walk's own cost, and P2 / P3 handed back on the Destiny Islands' beach (2026-11-12, `feat/dma-walk`, VPK 0.2.20)

The brief: cut the game thread's DMA / VIF walk, "~1.5 s of every 2 s" in the user's 0.2.0 log
(`build/hw/user-run-0.2.0/kh1.log`), without touching the native renderer's maths (natdraw.c, vu1_draw.h's `nd_*`,
shadergen.c, natgrid's replay: ggdrn's).

**Reading the log's addresses.** The Vita loads the eboot 0x1000 above its link address (the log's `image: code
81001000`, the ELF's LOAD at 0x81000000), so a `walk senders` / `gs senders` address names its function with
`addr2line -e out/vita/kh1.elf 0x<address - 0x1000>`. In 0.2.0: `8102db07` is dmapool.c **func_00106b98** (the draw
list's node send: renderer A's object chains, as in "Stage 6: renderer A's objects"), `81069c83` mdlgs func_0015ff78
(renderer B's textures on the GIF channel), `81034cc1` / `81034d21` shadow.c, `810300f5` gspkt.

**The 1.5 s window is not the walk's overhead.** From frame 35,889 to the log's end (the beach, world 1 room 0 =
di00_01, after an event ended and xl_limit.x was loaded again; `room change` lines) natp23 drew **0** P2 / P3 batches:
every one, ~12,300 P3 and ~1,250 P2 a window, went to the VU1 interpreter with "a vertex outside the z planes". P3's
runs took ~640-670 ms and P2's ~240-250 ms of each 2 s window, ~880 of the walk's 1,490 ms (the `grid P3` kind's 627 ms
of VU1 and `8102db07`'s 244), and the pictures fell from 30 to 9.5 a second. Before that frame, in the same room
(frames 3,077-15,917 and 35,461-35,885), P2 / P3 drew natively with ~5-10 % handed back. The rule is nd_23_build's
(vu1_draw.h, 0.0.41): a batch with any vertex past the far plane (z > w in the VU's clip space vf13-16), behind the
eye (w <= 0), or with the screen w <= 0 goes to the program; only a vertex in front of the eye past the near plane is
clipped there (natp23clip). See "For ggdrn" below.

**Where the rest of the walk goes** (0.2.0, the 340 windows with more than 300 ms of walk before frame 35,889; ms a
2 s window, VU1 in brackets; the walk 650 in all):

| kind | ms (VU1) | sends | outside VU1 |
|---|---|---|---|
| renderer B header / program (natbsend) | 18 (0) / 28 (12) | 1,454 each | 18 / 16 |
| renderer B mesh (natone) | 207 (163) | 1,454 | 45 |
| grid P0 / P2 / P3 | 110 (13) / 36 (7) / 156 (79) | 42 / 5 / 42 | 96 / 29 / 78 |
| other VIF1 (renderer A's objects ~70 %, shadows) | 51 (22) | 365 | 29 |
| GIF | 42 | 2,729 | 42 |

natgrid's replay parts (its own line) were checks 89, hand-offs 42, flushes and runs 53: most of the grid's time
outside VU1 is natgrid.c's, not the walk's. The phases of a send: 30 ms set-up and tags, 560 the data, 23 VIF1's end,
7 the publish, 5 the line and hook.

**Profiles of the walk under qemu-arm** (the `--linux-arm` build with the new `KH1_HOST_VITALIKE=1`, which starts the
recorder and the native renderer at trace 2 as the Vita does, so natcall / natone / natbsend run; pcprof, self time,
% of the game thread):

| function | Traverse Town (shop_en, 8,500-9,500) | the Dive's map (4,200-6,600) |
|---|---|---|
| dma_walk (the tag list, the reader, the DIRECT runs) | 2.7 | 2.1 |
| q_put (the GS queue's puts) | 1.2 | 0.8 |
| kh1_vif1_code / kh1_vif1_data_n | 0.9 / 0.9 | 0.8 / 0.9 |
| nat_sum (natone's hand-off summary) | 0.9 | - |
| kh1_dma_walk / vif_word / bs_run / where | 0.7 / 0.6 / 0.6 / 0.4 | - / 0.9 / - / - |
| for scale: nd_0 / natvb payload / natgrid replay | 3.3 / 1.0 / 1.5 | 10.5 / 0.6 / 0.5 |

So the walk's own code is ~5-8 % of the game thread; the rest of the "walk" time is the native renderer's work done
inside it (nd_0, nd_23, natvb, natgrid), which is ggdrn's.

**What changed** (each on by default, with its off switch; host env in brackets):
- **`clocksmp=1`** (`KH1_HOST_CLOCKSMP`): the Vita's clock is a system call (the log's `clock:` line: 678-685 ns a
  read). `kh1_dma_walk` read it twice on every send (~15,000 reads a window), natone's `kh1_vu1_bdraw` four times a
  chain (~5,800), and the GS worker's `w_block` / `w_block_ref` / `img_piece` twice a block or piece (~15,000-25,000 on
  the worker). Now 1 in 8 of each is timed, picked by a generator as the VU1 runs are, and counted x8; the counts stay
  exact. Expected ~10-14 ms a window off the game thread and ~15-25 off the worker. `clocksmp=0` times every one.
- **`hudmemo=1`** (`KH1_HOST_HUDMEMO`): with `wide=1` every send put an x stretch and an x shift op on the GS queue
  (`hud_send`); both only set gsregs.c's state, which nothing else writes once the game runs, so an op equal to the last
  one put is left out. Host: 1,074,676 of 1,125,854 left out over the Dive to 11,600, 1,846,810 of 1,893,222 in the
  Traverse Town shop route. `hudmemo=0` puts every op.
- `wk_slot` (the `walk senders` slots) remembers the last slot found.
- **Diagnostics** (cheap, on the already sampled sends): `walk phases by kind` (the phases per kind, and of the data
  phase renderer B's mesh hand-over), `VIF1 feeds by kind` (MPG / UNPACK / other feeds and the held unpacks written late,
  by kind). **`natp23diag=1`** (off by default; `KH1_HOST_NATP23DIAG`; host/port/z23diag.h, called from vu1.c, nothing in
  vu1_draw.h): each P2 / P3 batch the native path gave back re-tested from VU memory with nd_23_build's matrix and
  tests, counted by rule (behind the eye, past the far plane and how far by z / w, past the near plane, screen w,
  too many vertices), with the world / room / area and the last batch's clip matrix and fog, one line each a window.
- Host: `KH1_HOST_VITALIKE=1` (above); the `--linux-arm` link on main was broken by KH1_HOST_SBWHY's report (an i386-only
  diagnostic), now guarded.

**Checked.**
- Host (kh1-gxmcheck, trace 2, GSQ / GPUQ / RECQ / VU1 / NATIVE / WIDE / natvb13=2, `KH1_HOST_GSQ_CHECK=250
  KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`), defaults against `KH1_HOST_CLOCKSMP=0 KH1_HOST_HUDMEMO=0`: the Dive to 11,600,
  **46 GS digests and 92 picture hashes identical**. With `KH1_HOST_VITALIKE=1` (natone / natcall / natbsend on, as on
  the Vita), same on / off pair: Traverse Town (tt_vita.txt) to frame 5,749 (23 digests, 46 picture hashes) and the
  Destiny Islands start (distart) to frame 8,249 (34 digests, 68 picture hashes) **identical**; both runs were stopped
  there when the PR went up (qemu-i386 is slow).
- Vita: not run. The Vita hung at boot (frame 4, `PlatCdRead lsn 35904`) for this session's 0.2.20 and for other
  sessions' builds alike, so the A/B in the Dive, Traverse Town and the Destiny Islands (defaults against
  `clocksmp=0 hudmemo=0`) and the beach's natp23diag run are still to do on the merged main build. The lines to read
  are `walk phases by kind`, `VIF1 feeds by kind`, `hudmemo=` and `threads`.

**Not done, and why.**
- Renderer A's object chains (`8102db07`) natively: outside VU1 they are ~15-25 ms a window (Dive ~25, Traverse Town
  ~15), and the profile puts the reader they would skip (`vif_word`, the codes) at ~1 % of the game thread; their
  batches' cost is nd_0's (natvbmap hits). The VU1 time `8102db07` showed in the heavy window is P2's fallback above. A
  natcall-shaped path for them would save a few ms for a new parse-and-check path; left until nd_23 is settled.
- natone's `nat_sum` (~1 % in Traverse Town): the summary is a function of the entries' stubs and could be kept per
  entry, but the entries are natdraw.c's; left.
- natgrid.c's flush timers read the clock unsampled (~1,000 a window): natgrid.c is ggdrn's; left.

**For ggdrn: P2 / P3 on the beach after frame 35,889.** Which rule fires: nd_23_build's z-plane test, `why = 1`, for
every batch (P2 and P3; 0 drawn, 0 clipped by natp23clip). Where: Destiny Islands' beach (world 1 room 0, di00_01)
from the end of the event at frame 35,889 on, with the gameplay camera; the same room before the event drew natively.
Cost: ~880 ms of every 2 s window on the game thread (P3 ~650, P2 ~245, all interpreter), 30 -> 9.5 pictures/s.
natp23diag's split by rule: still to run on the Vita (needs the user's save there; the host has no save in world 1).
Suggested change, once the split confirms the far plane is the obstacle (every batch having a far vertex points at a
far plane, or the clip matrix, that moved when the event ended): do not hand a batch back for vertices past the far
plane; draw it natively with those vertices' depth clamped just inside the far plane (the PS2 program does not clip
there, 0.0.41's note, and the GS keeps what Z it is given), so the GPU neither cuts the triangles nor hands them to the
interpreter. If instead it is `w <= 0` / the screen w for whole batches, the camera's matrices after the event are
the thing to look at, not the rule. Not applied here.

### Ground layers flashing on the Vita (2026-11-12, 0.3.0 -> 0.3.30, `feat/ground-glitch`, config.txt `zlift=`)

**Seen** (the user, VPK 0.3.0, no config.txt): on Destiny Islands (world 1, the Seaside Shack then the beach, rooms 1,
0 and 3) some ground textures flash in and out, and lines sometimes show between ground textures.

**The route.** The user's own card, copied read-only from the Vita into `runtime/vita-mc0` (out of Git): its newest
save (01) is the Seaside Shack. A pad script loads it as `tt_vita.txt` does, the stick down leaves the shack (room 1
-> room 0, the beach di00_01, at ~3,440), then left: Sora runs circles on the sand (tests/host/pads/beach_vita.txt);
or he stops at (1184, 543) by the shack's wall from ~4,020, a still view (beach_still_vita.txt). Planned on the host
(`KH1_HOST_POS`, ~15 s to frame 5,500); the same frames in Vita3K and on the Vita.

**Where it shows.**
- Vita3K and the host stand-in: never. Their depth compare hides it (below).
- The Vita, a still view at frame 4,400: the defaults and `natvb3=0`, `unirows=0`, `vgldirect=0`, `natgrid3=0`,
  `natgrid=0`, `fastfs=0` all draw the beach's translucent layer (P3: the wet band at the foot of the shack's walls, the
  moss on the sand) the same, pixel for pixel but for the waterfall. `natp23=0`, every P3 batch through its VU1
  program and the GS path, cuts the band where it covers the foot of the wall, with a hard line along the cut
  (`docs/img/ground-glitch-vita-handback.jpg`, rows 1-2 of `docs/img/ground-glitch-zlift.jpg`).
- That is what a P3 batch looks like on the frames it is handed back to the program: nd_23_build gives a batch back
  when a vertex lies past the far plane (0.0.41), which changes with the camera; the user's 0.3.0 log has 210-1,360
  P3 batches handed back each 2 s window on the islands (`natp23=1: ... P3 N drawn, M handed back (z planes)`). So as
  Sora and the camera move, a decal's batch switches between the native draw and the program's, and the decal pops
  in and out, leaving a line at its edge. The Vita's runs are not frame-identical from run to run (the camera lands
  in one of two places), so the bisect compared runs in the same view.

**Cause.** vitaGL's depth buffer is a float (DF32M): a native draw (P0's ground, the walls, P3 drawn natively) stores
its exact clip-space depth. The GS path's vertices carry the GS's integers, XY truncated to 1/16 pixel and Z to its
integer (the program's FTOI4 / FTOI0). On the PS2 both the floor and its decal are truncated alike, so the decal's
ZTST GEQUAL ties pass. On the Vita a decal coplanar with a natively drawn surface lies up to one Z step plus 1/16
pixel of its slope behind that surface's exact depth and fails. Vita3K draws the native P3 in those frames as well (it
never handed these batches back in the frames captured) and the host stand-in stores depth as a rounded 24-bit unorm,
which turns most of the deficit into ties; neither showed it.

**Fix** (port code, not ggdrn's: host/port/vertex.c `kh1_vertex_lift`, host/null/pipes.c `r_prim` / `r_strip`):
a GS-path triangle drawn with ZTE, ZTST GEQUAL and ZMSK 1 (an overlay: it tests and does not write) is raised by what
the truncation can have taken: its depth slope (|dz/dx| + |dz/dy| in the GPU's pixels) times 1/16 GS pixel, plus
three Z steps (the truncated Z, the f32 rounding of the lifted value, the GPU's interpolation of two different
triangles; an f32 ULP above 0.5 is a Z24 step). Lines and points get the three steps. Draws that write Z, or test
GREATER / ALWAYS, are untouched, so nothing the overlays leave in the depth buffer changes. `zlift=0` (host
`KH1_HOST_ZLIFT=0`) puts the old depth back; the watchdog's `zlift=` line counts the triangles lifted. The overlays
lifted are also the shadows and the effects' GEQUAL passes over native ground: they gain the same margin.

**Limit.** A sliver (under ~256 square pixels) with a steep depth slope: truncating its vertices tilts its plane more
than the slope's bound, and it can still miss by a few Z steps (vertex_test counts 892 such of 45,072 and leaves them
out). Map decals on screen are large triangles.

**Checked.**
- tests/host/vertex_test.c `lift` (`-m32`, as port_selftest builds it): 44,180 random planes (slopes up to 4,096 Z
  steps a pixel, Z24 and Z16S, scales 1 and 1.4167), each truncated as the program leaves it and lifted: at 706,880
  points inside, none behind the exact plane or within a step of it; none lifted by more than a pixel's slope and
  four steps; unlifted, 453,511 points behind (the fault). PASS (19 checks).
- tests/host/gxm_mock.c `KH1_HOST_GXM_DF32=1`: the stand-in keeps depth as a float per pixel, as the Vita does. On the
  still route (`tests/host/pads/beach_still_vita.txt`, host kh1-gxmcheck, trace 2, VITALIKE, natvb13=2, wide,
  `natp23=0`), frame 4,400: `zlift=0` cuts the band at the wall's foot as the Vita does; `zlift=1` draws it as the
  Vita's native P3 (`docs/img/ground-glitch-zlift.jpg`, rows 3-4). The difference is 1,445 pixels, all on that strip.
- GS digests: the same two runs, 17 digests (frames 0-4,250), identical (vertex.c is not part of the GS model).
- The host stand-in skips every natvb3 draw: gxm.c never loads the map vertex variants, and host/null/main.c does not
  turn natvb3 off without them ("kh1-gxm: skipped so far: N no pipeline"). Its pictures of P2 / P3 with natvb3 on are
  not the Vita's; use `KH1_HOST_NATVB3=0` or `natp23=0` there.
- The Vita: not yet with 0.3.30 (below).

**Seams (b).** The line the user saw between ground textures matches the hard edge a cut decal leaves (the second row
of `docs/img/ground-glitch-vita-handback.jpg`). It comes and goes with the same hand-backs, which have existed since
natp23 (0.0.27), so it predates the recent changes, as the user thought. No other seam was found: in the frames
compared (Vita3K and the Vita, the shack and the beach) the opaque ground's cells meet without gaps.
`renderer=gs`, `wide=0` and the older VPKs were not compared.

**Still to do.**
- The Vita run of 0.3.30 by the route: the user installs `build/VPK/KH-Vita-0.3.30.vpk`. A config-only A/B on the
  installed package then needs no upload:
  `PAD=tests/host/pads/beach_still_vita.txt` with `frames=4410 shot=4400,1,3 natp23=0` and `zlift=0` / `1` (the band
  whole with 1), and the user's own route by eye.
- The Vita3K "spikes": swimming at the water's edge (frame ~4,100), Vita3K draws huge stretched triangles near the
  camera; the host does not. Probably Vita3K clamping depth where a GPU clips (native-renderer.md, P0's near plane).
  Not checked on the Vita.

### The main ELF's last six functions: the drafts checked against the original (2026-11-12, `feat/elf-drafts`)

6,982 of the main ELF's 6,988 functions byte-match; the six left are near-miss C drafts (decomp `shift/drafts.tsv`).
What the port does with each, and the evidence, is in `tests/host/elf_drafts_checked.tsv`:

| function | words off | the port runs | evidence |
|---|---|---|---|
| func_0010d470 (field text layout) | 179 | the draft | draftcheck, 1,000 cases, retail and English ELF |
| func_001636d0 (two-bone IK, skeleton update) | 394 | the draft | draftcheck, 1,000 cases, retail and English ELF |
| func_001c62a0 (camera path load) | 14 | the draft | draftcheck, 1,000 cases, retail and English ELF |
| func_00200e28 (a 2D window frame packet) | 23 | the draft | draftcheck, 1,000 cases, retail and English ELF |
| func_00110618 (the camera's six matrices) | 90 | host/port/view.c | tools/host/viewcheck.py (0 over 4 ulp; worst 2) |
| sceGsDefDispEnv | 4 | PlatGsDefDispEnv, a no-op | not run off the PS2 (host/null/plat_null.c) |

**Why not a byte match.** Every draft's header names what is left, and it is the same family each time: gcc 2.96's
register allocation and scheduling (global-alloc priority order, a spill it chooses differently, the issue order of
two loads), not the code's meaning. They have had many passes already (sessions 7 to 144, the permuter on
func_001c62a0, a statement-order climb on func_00200e28). Another pass might close the 4- and 14-word ones, but for
the port a match changes nothing: the port compiles the C, not the bytes. So this item proves the C instead.

**The check: `tools/host/draftcheck.py`.** Each draft is compiled with the original compiler and flags (the
`tools/shift/drafts.py` rule) and linked away from the original. Both run in a small EE interpreter
(`tools/host/eeinterp.py`: the integer ISA with the EE's 64-bit and 128-bit moves, the three-operand mult, the second
multiplier pipe, unaligned loads and stores, the FPU with the EE's rules: no NaN or infinity, round toward zero,
saturation, denormals flushed). They start from the same RAM: the user's ELF loaded at its address, plus generated
inputs. Callees are not run. Each is modelled as a function of its inputs: a hash of the arguments, and of the bytes
behind any pointer its spec says it reads, gives the return value and whatever it writes through its output pointers.
A few small callees the drafts depend on are modelled exactly: the text code reader `func_0010d438`, the `%d`
formatter `func_0010d388`, strlen, memcpy. The two runs must agree on:

- every call, in order: its target, its arguments (pointers into the stack and strings by content), and the state of
  all RAM outside the stack at that moment, so a store moved across a call is caught;
- all RAM outside the stack on return;
- the callee-saved registers on return.

The generated inputs must also reach every reachable branch direction of the original, or the check fails. The 12
directions left out are listed in the harness with the reason each cannot be reached: the >= 2^31 half of
float-to-unsigned conversions, gcc's divide-by-zero traps and switch range checks.

Results with `--cases 1000`, retail and English ELF:

```
func_00200e28: 1000 cases agree, 11,000 calls compared; 389/389 instructions (no branches)
func_001c62a0: 1000 cases agree; 287/287 instructions, 8/8 branch directions
func_0010d470: 1000 cases agree; 926/992 instructions, 78/88 branch directions (10 unreachable)
func_001636d0: 1000 cases agree, ~44,000 calls compared; 1048/1062 instructions, 74/76 branch directions (2 unreachable)
(the same four on the English patch's ELF, the drafts built with KH1_EN_TARGET)
```

**Is the check sensitive?** Five mutants, each a one-token edit of a draft, all fail:

- a constant in func_00200e28's packet (1000 -> 1001): RAM differs at the next call;
- func_001c62a0's `D_003C5500` store moved after its call: RAM differs at that call;
- one product in func_001636d0 reassociated, `a * (b * c)`: an argument differs by 1 ulp;
- func_0010d470's `col == 255` -> `254`: RAM differs at the next call;
- func_001636d0's `xC & 0xC` -> `& 0x8`: the call sequence differs.

**What it does not cover.** A callee writing memory outside its spec is not modelled. The drafts would see the same
RAM anyway, unless one keeps a value in a register across the call where the original reads it again; C compilers do
not do that with memory a callee may reach. The interpreter's floats are deterministic but not bit-exact EE floats
for every operation, so the floats show agreement between the two runs, not agreement with a real EE. The check covers
the C as ee-gcc reads it. The port's clang reads the same C, which is the same trust every matched function gets.
func_0010d470's English side (`KH1_EN`: the space is 8 wide instead of 12) is checked against the English patch's own
code. Its other paths are the same in both ELFs.

**Running it.** `--build-only` compiles and links the drafts (needs the decomp toolchain: ee-gcc and
mips-linux-gnu-ld, so run it where decomp's `make` runs). The check itself is plain Python:
`python3 -I tools/host/draftcheck.py --cases 1000 --en-elf ENGLISH_SLPS_251.98`. `--draft NAME=FILE` checks another C
file as NAME's draft, which is how the mutants above ran. `make test` runs `tests/host/eeinterp_test.py`, the
interpreter's own test (no game data).

**On the Vita.** The game code in the VPK does not change: this item adds tools and tests only. `build/VPK/KH-Vita-0.4.60.vpk`
is built from this branch. Its smoke run (boot to the Destiny Islands, 900 frames) waits for the user to install it:
`hw_run.sh` uploads the eboot, and AGENTS.md leaves installing to the user. Once it is installed, a config-only run
(no upload) is enough.

**`make test` in the colima VM.** `eeinterp_test` passes. Two earlier steps fail on main as well, and neither is in
this change. `ps2mc_test`'s mc_test fails only as a 32-bit binary under qemu-i386 (directory reads); built 64-bit it
passes all 26 checks. `dmawalk_test` no longer links (`kh1_dma_cur_kind` and `kh1_clocksmp` undefined: the test's
file list is older than host/null/dmawalk.c). The script stops there, so the steps after it did not run.

### Busier scenes: Traverse Town and the fights (2026-11-13, `feat/busy-profile`, VPK 0.4.80-0.4.81, config.txt `vu0inl=`, `vu0rflags=`, `vu0rclip=`)

"Where that should end" below says the busier scenes need headroom that the Destiny Islands measurements did not
show: Traverse Town, and fights with many skinned enemies. This section profiles the game thread in those scenes,
ranks what is left there, and converts the three hottest spots that are not another stage's. The run files and
scripts are in the busy-profile worktree's build/bp/ (out of Git).

**The routes.**
- Traverse Town, the First District: `gbx_en.txt` (the world map, then tw01), frames 8,000-10,050 (stage 9 round 2's
  window).
- Traverse Town, the Second District with its Heartless: new `tests/host/pads/tt2_en.txt` (host) and `tt2_vita.txt`
  (the Vita's card). They load the newest save, jump with `goto=3,1,0` (world 3 room 1 entrance 0; room 0 is the First
  District), and from 4,000 fight as `fight_en.txt` does (the stick round the four ways, CIRCLE 3 frames in 5, CROSS
  once a cycle). On the host the room loads tw02.ard and three enemy model sets (xa_ex_2230, 2280, 2320) at ~2,900.
  The fight runs from ~4,200 (VU1 runs 219 K / 300 frames) and fades out by ~6,600: from there the counts are the
  same every 300 frames, which looks like the party down. Use 4,200-6,600.
- The Dive's fights: `fight_en.txt`, 12,700-18,000 (the Shadows), with two stretches that run builders nothing
  else runs: 15,500-16,600 (finishers: func_001ab0e0, 700-6,700 calls / 300 frames, 4-16 MiB copied out of the
  scratchpad) and 17,300-18,000 (func_001b6910, 450-750 calls / 300 frames).

**`goto=` on main was broken.** #64 added `goto=W,R,E` (stage6-p13) and #66 added `goto=ENTRANCE@FRAME` (stage7-texsrc)
under the same config.txt key and host variable. On the Vita the first branch took `goto=1,3,10` as entrance 1 from
frame 0 and the second was dead code; on the host both parsers ran on the same string. host/null/room.c now tells
them apart by the comma (one key, one parser); the Vita's duplicate branch is gone. main fixed the same in parallel
(b6960c40, each parser skipping the other's form); the merge keeps the one parser in room.c, with the Vita's config
handing it either form.

**The Vita: not measured.** VPK 0.4.80 (main + the goto fix) hung at boot, frame 3, at a disc read (`PlatCdRead lsn
165215`) on 2026-11-13 ~00:10. The run before it on the same console (stage1-batch's 0.4.10) hung the same way at
frame 1, and the run after it (stage7-retire's 0.4.31) at frame 1 too: the console needs a restart, and the Vita
profile runs (tt2 and fight_en with `vu0rtime=1`) and the A/B below are still to do. So the ranking is the host's.

**The host profile.** The ARM Linux build under qemu-arm (`KH1_HOST_PCPROF`, 1 ms of the game thread's CPU;
`tools/host/pcprof_ra.py`, a return address's samples counted as its callee's), main at 290f25d9. qemu emulates NEON
and VFP by helpers, so float code weighs more than on the A9 (stage 9's caveat): read the shares as a ranking. The
renderer, walk and VU1 programs (`nat_*`, `tr_*`, the VIF / DMA / GS queue, other stages' areas) and libc are left
out; "of the game" is the share of what is left.

| function | what | TT First District (8,000-10,050) | TT Second District, the fight (4,500-6,600) | the Dive's fights (12,700-18,000) |
| --- | --- | --- | --- | --- |
| (left out: renderer, walk, VU1, libc) | | 75 % of all | 70 % | 82 % |
| func_00162c5c | the skeleton's 4x4 product (NEON, round 1) | 13.6 % of the game | 11.7 % | 11.4 % |
| clip8 | grideff's eight-corner test (NEON, round 2) | 11.0 % | 15.8 % | 1.3 % |
| libvu0 (sceVu0*, all) | MulMatrix / Rot* NEON since 0.0.33; the rest small helpers | 22 % (5.2 % of all) | 19 % (5.3 %) | 16 % (2.6 %) |
| mdldraw_neon, func_0015fd20, func_00162cd0, func_00162848 | rounds 1-3's overrides | 17 % | 14 % | 18 % |
| kh1_vu0rn_* | b8198 / b3870, native since #63 | 3.6 % | 6.9 % | 3.2 % |
| kh1_vu0rf_func_001ab0e0 | a translated VU0 builder | — | — | 7.2 % |
| kh1_vu0rf_func_001b6910 | a translated VU0 builder | — | — | 3.9 % |
| PlatVu0Fmac, vu0_set, PlatVu0Ftoi | VU0 macro ops called by pppKeMdlDttDraw | — | — | 5.6 % |
| func_00164768, func_001655e0, func_001636d0 | motion curve, objmotion, IK pass (scalar) | 3.3 % | 2.8 % | 4.0 % |

Traverse Town's game code is what the Destiny Islands' was: the overrides of rounds 1-3 and libvu0, NEON already and
heavy only under qemu, with nothing else above 1.5 % of the game. The scalar game math left (func_00164768, a Hermite
with two divides; func_001655e0; the IK pass's own code) is under 1.5 % each: no stage 9 candidate worth a round.

The fights are different by stretch:

| stretch | first | second | third |
| --- | --- | --- | --- |
| finishers, 15,500-16,600 | kh1_vu0rf_func_001ab0e0 21.2 % of the game | PlatVu0Fmac + vu0_set + PlatVu0Ftoi 17.0 % (from pppKeMdlDttDraw) | func_00162c5c 8.9 % |
| last, 17,300-18,000 | kh1_vu0rf_func_001b6910 24.0 % | func_0015fd20 9.4 % | func_00162c5c 6.4 % |

By line (addr2line on the samples' pcs), ab0e0's samples are the flagged FMAC of its vertex loop and the flags
(`vu_fmac(..., 1)` and vu_flags: ~660 of 1,283), the six vclipw of each triangle (~470) and the divide; b6910's the
divide, the flags (~150 of ~650) and the vclipw. The flags were computed by storing the NEON result and testing each
field with a VFP compare (`vcmpe` + `vmrs`), and each vclipw moved its judgment out of NEON on its own: on the A9 both
are NEON-to-core transfers, which stall. Hand-writing ab0e0 (3,019 instructions) and b6910 (1,569) as #63 did b3870 and
b8198 would take most of their time; that is a session each and they run only in these two stretches, so this round
takes the ops they share instead.

**The conversions** (all on by default; each switch 0 is the code before):

1. **`vu0inl=`** (host `KH1_HOST_VU0INL`): the VU0 macro ops of the translated ppp code (src/ppp/kemdl.nostrict.c's
   pppKeMdlDttDraw, keshpdtt.nostrict.c: 205 calls of PlatVu0Fmac, Move, Ftoi, Itof, Div, all with constant
   arguments) inlined. Each was a function with a lane loop around a switch on the op and a second loop for the flags.
   host/include/platform/vu0inl.h has always-inline forms of the same C over vu.h's names; tools/vita/build.py's new
   `UNIT_INC` forces it into the two files (`-include`), so the game's sources and the decomp submodule stay as they
   are. The op, mask, registers and broadcast fold away: what is left is the same float operations in the same order
   (on the Vita, straight VFP with the flags). The two objects grow from 7.9 KB to 41 KB of code (each call keeps a
   cold fallback).
2. **`vu0rflags=`** (host `KH1_HOST_VU0RFLAGS`): vu0r_ops.h `vn_flags`, the MAC / status flags of a flagged FMAC in the
   translated builders taken on the NEON result as integer masks (zero: the bits shifted left by one all 0; the sign:
   the top bit), joined into one word with one transfer. A NEON result is never a denormal (NEON flushes them), so
   "all 0 but the sign" is exactly `r == 0.0f`, and a NaN is neither: the same flags.
3. **`vu0rclip=`** (host `KH1_HOST_VU0RCLIP`): tools/host/vu0r_translate.py's `fuse_clips` turns a run of 2-4
   consecutive vclipw (the translation has 39 runs of four and 39 of two: a triangle's six tests) into vu_clipw2 / 3 /
   4. The NEON form judges each test as vu_clipw does, puts it in its six bits of the run and moves the run to the
   clip register once; the scalar form (the plain translation) is the vclipw one after another.

**Checked.**
- tests/host/vu0inl_test.c: random ops (every op, destination ACC / vf0 / any, every mask, broadcast and Q, frac 0 /
  4 / 12 / 15) and the two files' 205 calls with their own constant arguments (taken from the sources by
  port_selftest.sh), each against host/port/vu0.c's function from the same state, the whole PlatVu0 bit for bit:
  1,384,701 ops, 0 differences on x86 (`-m32 -msse2`) and on ARM (qemu-arm, cortex-a9 NEON). Four deliberate faults
  (the sticky status bits, MAX writing vf0, Ftoi's field mask, MSUB's order) are each caught on both. One tolerance:
  when two *different* NaNs meet in one op, which comes out is the compiler's choice of operand order for a
  commutative op (on ARM gcc 13 took them the other way round in the function and in the inline form), so the test
  makes every NaN the one NaN before each op. The VU has no NaNs; integer words read as floats are where the game
  could meet them.
- tests/host/vu0r_flags_test.c (ARM, the Vita's flush-to-zero): vn_flags against vu_flags on 400,000 NEON results
  (adds, subtracts, multiplies, multiply-adds of zeros, denormals, the largest floats, infinities, NaNs), every field
  mask: 0 differences; and vu_clipw2 / 3 / 4 against the same vclipw one after another on 300,000 runs: 0. Five
  deliberate faults caught.
- tests/host/vu0r_native_test.c now also runs func_001b6910's translation in its two forms (b3870's inputs with
  opdma.c's flags for it): 4,000 cases, 0 differences on ARM and x86, with the flags and clip switches on and off;
  b8198 and b3870 as before, 0. func_001ab0e0 faults on b3870-shaped inputs (it reads other fields), so the game's own
  calls check it (next).
- The game's own calls (the ARM build under qemu-arm, `KH1_HOST_VU0RCHECK=50 KH1_HOST_GSQ_CHECK=50`: every builder's
  packet bytes and the PlatVu0 it leaves, and the GS state, memory and commands, every 50 frames): Traverse Town's
  Second District to 8,100 with each switch alone off, all on (twice) and all off: all 324 digests the same in every
  run. The Dive's fights to 17,700 (through ab0e0's ~15,000 calls and into b6910's stretch), all on, all off and
  vu0rflags alone off: all 708 digests the same.
- A host finding: runs with the pcprof sampler on can leave the others' builder digest (one Traverse Town run at 7,950,
  the two profiled fight runs at 17,550 and 17,700) while their GS digests stay the same to the end; the same
  configurations without the sampler match. Stage 9 found that the host has a path that depends on wall-clock time
  (its slowed runs diverged too); the sampler's signals are another way to hit it. Compare digests from runs without
  `KH1_HOST_PCPROF`.

**Host A/B** (the fights, the ARM build under qemu-arm with pcprof from 15,500 to 18,000, all three switches on against
all three off; samples are 1 ms of the game thread's qemu CPU time, per frame of the stretch):

| stretch | what | all off | all on | |
| --- | --- | --- | --- | --- |
| finishers (15,500-16,600, ~560 frames) | pppKeMdlDttDraw and the VU0 op calls it makes | 1.86 a frame (38 + 997) | 0.68 (370 + 14) | −63 % |
| | func_001ab0e0 (translated) | 2.09 | 2.03 | −3 % (noise) |
| last (17,300-18,000, ~355 frames) | func_001b6910 (translated) | 1.63 | 1.83 | noise |

vu0inl's cut is the calls, the switch and the loops gone, which the A9 pays as well. vu0rflags and vu0rclip do not
move qemu's numbers: qemu runs each NEON instruction as a helper call and a NEON-to-core move costs it no more than
anything else, while on the A9 such a move waits for the NEON pipeline to drain (the reason for both changes). Whether
they pay is for the Vita A/B to say; they stay on by default as AGENTS.md asks, with their off switches for it.

**On the Vita** (still to do; VPK 0.4.81 in the busy-profile worktree's build/VPK has all three on): tt2_vita.txt
with `goto=3,1,0 frames=10000` and fight_en.txt to 18,000, each with the defaults and with `vu0inl=0 vu0rflags=0
vu0rclip=0`, alternated, plus `vu0rtime=1` on one pair for the builders' milliseconds. Read the split's "the rest"
over 4,200-6,600 (tt2) and over 15,500-16,600 and 17,300-18,000 (the fights).

**For the stage1-batch session (the GPU side):** nothing new here. In the fight stretches the game thread's builders
are a few hundred ms a window at most; the finishers' ~1 s a window of GPU waits at ~1 G blended pixels (gpu-fill's
finding) is still the larger limit there.

### Traverse Town's waits: what limits it when no thread is full (2026-11-13, `feat/tt-handoff`, VPK 0.5.11-0.5.13, config.txt `waitprof=`, `wptl=`, `zstore=`, host `KH1_HOST_ZSTORE`)

0.5.0's Traverse Town run (`tt_vita.txt`, `frames=7000 renderer=native fps=1 wide=1`) read as 21.9 pictures/s over
frames 3,000-7,000 with the game thread at 1,310 ms, the GS worker at 1,017 and the GPU thread at 1,371 of each 2 s:
no thread full. This section accounts for the rest of each window.

**The answer.** That average is four stretches with four different limits, and in none of them is a thread waiting
for nothing:

| frames | what | pictures/s | the limit |
| --- | --- | --- | --- |
| 3,030-4,070 | the save's room | 28.8 | none: the game waits for the vblank (379 ms a window) |
| 4,450-5,700 | the First District, walking | 22.2 | **the game thread**: 38.1 ms of work a picture plus 7.0 ms in one wait that is not needed (below) |
| 5,745-6,095 | the pause menu over it | 21.7 | **the GPU itself**: the GPU thread waits 30.9 ms a picture at the frame's start for the picture before (205 M blended pixels a window: gpu-fill's subject) |
| 6,560-6,950 | the First District, the busier view | 16.1 | **the GPU thread**: 60.5 of each 62 ms recording (29.3) and submitting (31.2); the game thread right behind it at 52.9 |

So it is not "the GPU thread plus its waits" in the stretch the 22 comes from: there the GPU thread is idle 8 ms of
each 45 and nobody waits for it. It is the game thread, and a fifth of its period was a wait for the GS worker made by
the lens flares' depth read-back. With that wait removed (`zstore=1`, below: 22.1 -> 24.2 on the Vita) the limit there
*is* the GPU thread plus its waits, with the game thread 1.6 ms a picture behind it.

**What the 0.5.0 log already said** (step 1; `build/hw/main-0.5.0-tt/kh1.log`, means of the 2 s windows; the `split`,
`gs worker`, `recording`, `rec/submit`, `gpu waits` and `threads:` lines):

| ms of a 2 s window | save's room | First District | pause menu | busier view |
| --- | --- | --- | --- | --- |
| game: DMA walks | 670 | 540 | 178 | 709 |
| game: its own code ("the rest") | 750 | 1,148 | 147 | 977 |
| game: waiting for the GS worker | 296 | 312 | 1,676 | 315 |
| game: vblank wait | 285 | 0 | 0 | 0 |
| GS worker: busy (its waits in it) | 1,772 | 1,087 | 2,008 | 1,504 |
| of that, waiting for the GPU thread | 589 | 0 | 952 | 342 |
| GPU thread: recording / submit | 723 / 1,179 | 750 / 883 | 284 / 1,720 | 969 / 1,008 |
| of the submit, waiting for the GPU | 160 | 2 | 1,322 | 4 |
| run clocks: game / GS worker / GPU | 1,269 / — / 1,623 | 1,577 / ~1,050 / 1,571 | 634 / ~1,000 / 657 | 1,638 / ~1,130 / 1,729 |

The game thread's window was always whole (walks + code + waits = 2,002); its run clock reads ~110 ms lower because
the sound's threads share its core. What the log could not say: which call makes the game's ~7 ms wait a picture in
the First District while the GS worker is idle 45 % of the time, how much of each thread's missing time is sleep and
how much preemption, and the order of events inside a picture.

**The profile** (step 2; `waitprof=1`, off by default; host/null/gsqueue.h `kh1_wp_*`). Every wait reports itself: the
GS queue's tail (a sync, a wait for a position, a full ring) with its caller's address, the recording queue's the
same, a GPU job, the pool, the two consumers' idle sleeps, the vblank, the GPU's fence waits by place (the frame's
start, an upload, a CLUT readback, a blit), the vitaGL lock and the swap. A wait is counted whole and as the part
spent in the kernel's wait ("asleep"; the difference is the polls before the sleep, which are CPU). The watchdog prints
a `waitprof` line a thread and the callers; `tools/vita/waitprof.py LOG --frames LO-HI [--elf ELF --offset 0x74000]`
joins them with the `threads:` line, so each thread's row is run clock + asleep by reason + the rest, and sums to the
window. (The offset is the module's load address less the ELF's and changes with the build: 0x74000 in
0.5.11, 0x42000 in 0.5.13; take `w_gpu_frame` among the `gs worker ops` against `nm`.) `wptl=F1,F2,...` captures a timeline from each of those frames (4,096 events or 2.5 s: every wait, and marks
for the vblank handler, the frame op's put, the op on the worker, the submit and the present), printed as `wptl` lines;
`waitprof.py --timeline` turns it into a row a picture. Cost: 22.2 pictures/s in the First District with it on,
against 22.0 in 0.5.0's log.

**The wait table** (step 3; VPK 0.5.11 = main + the profile, one run, `build/hw/wp-0.5.11-tt` in the worktree; ms of
a 2,004 ms window):

| | save's room | First District | pause menu | busier view |
| --- | --- | --- | --- | --- |
| **game: running** | 1,252 | 1,586 | 632 | 1,638 |
| asleep: GS queue (caller) | 209 (put_frame) | **258 (PlatGsExecStoreImage)** | 1,321 (put_frame) | 236 (PlatGsExecStoreImage) |
| asleep: vblank | 379 | 0 | 0 | 0 |
| the rest (preempted) | 164 | 161 | 51 | 130 |
| **GS worker: running** | 1,122 | 1,041 | 1,006 | 1,132 |
| asleep: idle | 271 | 872 | 0 | 606 |
| asleep: recording queue (rq_frame: the GPU thread still has the frame before) | 510 | 0 | 937 | 184 |
| the rest | 101 | 92 | 60 | 83 |
| **GPU thread: running** | 1,608 | 1,570 | 640 | 1,728 |
| asleep: idle | 79 | 210 | 0 | 29 |
| asleep: the GPU at the frame's start | 155 | 5 | 1,342 | 2 |
| the rest | 162 | 219 | 22 | 245 |

Every row group sums to the window. "The rest" is preemption: the three threads' rests add up to 472 ms in the First
District and the sound's three threads ran 484 ms there (`threads:`), on the same three cores at a higher priority.
There is no wait left unnamed. The swap is 0.2 ms a picture, the vitaGL lock is never waited for, the pool and the
ring never fill.

**The picture's path** (the First District, 79 pictures from frame 4,900; means, ms):

| step | ms | who the picture waits on |
| --- | --- | --- |
| the game builds the frame and walks its sends | 38.1 | the game thread (24.6 its code, 13.5 the walks) |
| inside that: the lens flare's depth store syncs with the GS worker | 6.6-7.8 | the GS worker, draining the picture's sends so far |
| the frame op is put; the worker reaches it | 2.1 | the GS worker (it was idle 19.4 ms of the period) |
| the frame op on the worker (the copies for the GPU thread) | 2.1 | the GS worker; 0.0 waiting for the GPU thread |
| the op's end to the submit's start | 4.0 | the GPU thread, finishing the frame's recording |
| the submit | 18.6 | the GPU thread; 0.0 waiting for the GPU |
| the present | 0.5 | — |
| put to shown | 27.3 | latency, not rate: the next picture's game frame runs beside it |

The period is 43.5-44.9 ms and equals the game thread's own loop: 38.1 of work + the store's wait. The GPU thread is
busy 36.9 ms of it (16.8 recording + 20.1 submit) and idle 7.7-8.1; the worker busy 24. In the busier view the period
(62-64 ms) is the GPU thread's: the worker's frame op waits 7.0 ms a picture for the GPU thread, the submit starts
23 ms after the op ends (the recording still running) and takes 31.4, and the GPU thread idles 1.2 ms. In the menu
the game runs one frame a picture and waits 38.8 ms of each 46 for the worker, which waits 22.1 for the GPU thread,
which waits 31.0 for the GPU.

**The store's wait, removed** (step 4's small change; `zstore=1`, the default; 0 is the code before; host
`KH1_HOST_ZSTORE`). The lens flares (kelnscls.nostrict.c func_00192958: Traverse Town's lamps, Destiny Islands' sun)
store a few Z pixels round each light every picture and count the ones in front of it. PlatGsExecStoreImage syncs
with the GS worker first, so the store sees every send before it: in the middle of the picture's sends that is a
5-9 ms wait, 1.3 of them a picture. But the model holds no depth: a depth pixel on a page the draws marked reads 0
(session 102), and a depth buffer's pages are marked by the first frame drawn and stay so (only an upload into them
unmarks them). Now each depth store also puts an op that has the worker note, at the store's place in the queue, which
64 x 32 cells of the buffer are marked. A store waits only for the op of an earlier frame (done long since) and, when
every cell its rectangle touches was marked in the same buffer, answers zeros at once; else it syncs as before. The
answer differs from the synced one only if an upload unmarked one of those pages within the last picture; the op that
follows finds that and counts it (`zstore=1: N depth stores answered with no sync, N synced, N answered that an upload
had changed`), and the next store syncs. Which op is read depends on frame numbers only, so a run's answers do not
depend on the threads' timing. Colour stores (the menu's captures) sync as before.

Checked: tests/host/zstore_test.c (in port_selftest.sh), the queue's worker running: the first store syncs, the next
frame's and a second one in that frame are answered with no sync, an upload into the depth buffer is counted by the op
after it and the next two stores sync and read the uploaded depth, drawn again the answers come back, a rectangle
over pages no draw marked syncs, a colour store syncs, `zstore=0` is the code before: 16 checks, three runs, on x86
`-m32`. **Not checked:** the game's own run on the host with the switch on against off (the host VM was full with the
sibling sessions' builds).

**The Vita A/B** (VPK 0.5.13, `tt_vita.txt frames=7000 renderer=native fps=1 wide=1 waitprof=1`, the defaults against
`zstore=0`, alternated, two runs each; `build/hw/z1-a`, `z0-a`, `z1-b`, `z0-b` in the worktree; pictures/s by stretch):

| | save's room | First District | pause menu | busier view |
| --- | --- | --- | --- | --- |
| `zstore=0` | 29.3 / 28.8 | 22.0 / 22.1 | 21.6 / 21.6 | 15.9 / 15.9 |
| `zstore=1` (the default) | 29.0 / 28.9 | **24.2 / 24.2** | 21.7 / 21.6 | **16.6 / 16.7** |

+2.1 pictures/s (+10 %) in the First District, +0.7 (+5 %) in the busier view, nothing elsewhere. Each on run answered
~1,420 depth stores with no sync, 0 synced, 0 that an upload had changed. The estimate above said ~26 for the First
District: it took the GPU thread's 36.9 ms a picture as its floor, and that left out what the thread loses when it
never idles. With zstore on the First District's window is (ms; 48.5 pictures):

| | running | asleep | the rest (preempted) |
| --- | --- | --- | --- |
| game | 1,705 | 80: the frame before last not yet through the worker (put_frame) | 219 |
| GS worker | 1,172 | 682 waiting for the GPU thread (rq_frame), 26 idle | 124 |
| GPU thread | 1,646 | 172 waiting for the GPU at the frame's start, 0 idle | 187 |

So with the store's wait gone **the First District's limit is the GPU thread plus its waits**: 33.9 ms a picture of its
own work (recording and submit), 3.5 ms for the GPU to finish the picture before, 3.9 ms taken by the sound's threads;
the worker's frame op now waits 14.4 ms a picture for it, and the game thread, at 35.2 ms running + 4.5 preempted of
each 41.3, is 1.6 ms behind. The two are level: a cut on one side alone buys at most ~1 picture/s before the other
limits. In the busier view the game's 9 ms a picture went the same way: the GPU thread's run clock rose from 1,731 to
1,822 ms of the window.

**The sound on the GS worker's core** (`sndcore=1`, config only, zstore on; one run, `build/hw/z1-snd1`): First
District 24.9 (+0.7), busier view 17.8 (+1.1), the room and the menu the same, 0 short buffers of ~75 a window. The
game thread's and the GPU thread's preempted time falls to 82 and 8 ms a window, the worker's rises to 398 (it has the
room: it was waiting 682 ms for the GPU thread). Not made the default here: one scene, and where the worker is the
busy side (the title's uploads, the Dive) it would cost; it wants Destiny Islands, the Dive and a fight first.

**What would raise the rate, and by how much** (the first row and `sndcore=1` measured; the rest estimates from the
tables, and the columns are 0.5.0's rates):

| change | First District (22.2) | busier view (16.1) | pause menu (21.7) |
| --- | --- | --- | --- |
| the store's wait gone (`zstore=1`, this branch; measured) | **24.2** (+2.1); the GPU thread is then the limit, the game thread 1.6 ms behind | **16.6** (+0.7) | 0 |
| a cheaper renderer B hand-over on the game thread (2.7 ms a picture, 119 ms a window) | after zstore ~0 on its own: the GPU thread limits; it pays 1:1 only together with GPU-thread cuts | 0 until the GPU thread is cheaper | 0 |
| a cheaper GPU submit (20.1 / 31.2 ms a picture) | after zstore +0.6 a ms saved for the first ~1.6 ms, then only with game-thread cuts | +0.26 a ms saved; at most ~18.9 (the game's 52.9 ms) | 0: the wait is the GPU's fill |
| cheaper GS ops | 0: the worker is idle 19 ms of 44 | 0: idle 20 of 62, and its waits are for the GPU thread | 0 |
| the recording off the GPU thread or cheaper (16.8 / 29.3 ms a picture) | as the submit | as the submit: the larger half there | 0 |
| queue depth, pacing, who presents | nothing: no ring fills, the swap is 0.2 ms, the vblank is not waited for, one frame is in flight | nothing | nothing |
| the sound off the game's and the GPU thread's cores (`sndcore=1`: the worker's; one run) | 24.9 (+0.7 over zstore) | 17.8 (+1.1 over zstore) | 0 |

For 30 in the First District both the game thread and the GPU thread must come under 33.3 ms a picture, waits and
preemption included: from zstore's 41.3 that is -8 ms on each side. `sndcore=1` gives ~4 of it on both at once; the
rest is the submit's and the recording's sessions on the GPU thread (33.9 ms of its own work) and stage 9's and
renderer B's on the game thread (35.2). The GS ops' session does not move Traverse Town's rate; its gain there is the
worker's core having room for the sound.

### Renderer B's mesh hand-over (2026-11-13, `feat/rb-handover`, VPK 0.5.40-0.5.41, config.txt `natonekey=`, `natonetpl=`, `rbtime=`)

What the game thread still pays for each renderer B mesh send (`B mesh` in the walk's line, ~130 ms a 2 s window in
Traverse Town), timed by part on the Vita, and the parts that repeated for unchanged meshes taken out. The map grid's
walk (`grid P0`, natgrid) is not touched. Run files and scripts are in the rb-handover worktree's build/rb/ (out of
Git).

**`rbtime=1` (opt-in; `rbtime=2` also splits the template's writes).** Exact timers round every mesh send in
`dma_walk` and `kh1_vu1_bdraw`, by part, and a count of every chain that falls back to the per-packet path by why.
Two lines a window in kh1.log. The timers cost ~15 ms a window themselves (`B mesh` 128.6 -> 143.2 ms), so read the
parts against each other, not against a run without them.

Traverse Town on the Vita (0.5.40, tt_vita.txt, frames 4,400-7,000, `natonekey=0 natonetpl=0 rbtime=1`), ms a 2 s
window, ~1,050 sends:

| Part | ms | What it is |
|---|---|---|
| payload writes of kept chains | 44.6 | natone's hit: ~6,900 packets' payloads (header, stubs, matrices), 6 us each |
| per-packet fallbacks | 34.1 | 217 chains: 72 none kept (20.8), 89 another key (7.5), 56 another program (5.8) |
| hand-off | 11.8 | 8.4 of it `nat_sum` (the per-chain summaries for natbjoin) |
| key tests | 11.5 | each packet's natvb entry against its source |
| hash | 7.7 | 1 frame in 8 (natonepin) |
| tags, shape, gate, end, refused | 17.3 | 7.0 / 3.9 / 1.6 / 3.5 / 1.3 |
| all | 130.1 | |

The fallbacks' reasons: "another key" is all colour (the same mesh sent twice a frame with two colours, each send
evicting the other's chain); "another program" is the same mesh under two B programs; "none kept" is two chains in one
table slot, plus one chain a frame with a packet nothing caches.

**`natonekey=1` (default).** natone's table holds a chain by address, length, program and key (colour, F, flags),
four to a set, the oldest replaced. A mesh sent with two colours or two programs keeps both chains.

**`natonetpl=1` (default; 2 = check mode).** A kept chain keeps a template: every packet's payload image and matrix
plan, in a 2 MiB arena. While the template stands (each packet's tag words unchanged and its natvb entry still pinned)
the hit path copies the image, patches the sequence numbers and writes the matrices, with no read of the natvb
entries' plans. On the frames natonepin leaves the hash out, such a chain is handed over before the walk's shape
test (`kh1_vu1_bdraw_trusted`), and its `nat_sum` summaries come from the chain instead of being recomputed.

The template does not make the payload writes themselves cheaper (6 us a packet either way, below): that cost is the
copy, not the scattered reads. What it saves is the fallbacks, the summaries and half the shape tests.

**Checked on the host.** `vu1one_test` runs every combination of the two switches and the check mode: payloads and
VU state identical, chains as one 8,618 keyed against 6,720. Check mode (`KH1_HOST_NATONE=2 KH1_HOST_NATONETPL=2`,
every hit re-made by the old path and compared): the Dive 31,908 chains, Traverse Town 131,889 chains, 0 differed,
0 template differences. GS digests on against off: the Dive identical; Traverse Town's state and memory identical
at all 40, the command counts apart by 1-4 in the last 9 (from frame 8,000) (the draws' batching follows how many chains go as
one). Picture hashes on against off (kh1-gxmcheck): the lines of all 46 pictures in Traverse Town (frames 7,899-10,099, display and 3D target)
and all 54 in the Dive (3,300-6,000) are the same: draws, triangles, pixels drawn, pixels apart from the GS model.
The check-mode and digest figures are from the code as merged; the picture pairs from the build before the last
rework (one lookup at the gate, the cached summaries), which the unit test, the check mode and the digests cover.

**On the Vita.** VPK 0.5.41, tt_vita.txt to 7,000, defaults against `natonekey=0 natonetpl=0`, alternated (off, on, off,
on), frames 4,400-7,000, per 2 s window:

| | off 1 | off 2 | on 1 | on 2 |
|---|---|---|---|---|
| pictures/s | 20.34 | 20.41 | 20.59 | 20.58 |
| game thread, ms | 1,342 | 1,341 | 1,332 | 1,330 |
| GS worker / GPU thread, ms | 1,026 / 1,338 | 1,028 / 1,343 | 1,028 / 1,332 | 1,028 / 1,330 |
| `B mesh` walk, ms (VU1 in it) | 131.9 (101.2) | 126.0 (100.9) | 115.2 (85.9) | 118.0 (84.6) |
| chains as one / per packet | 840 / 217 | 846 / 220 | 1,003 / 42 | 1,000 / 41 |
| natone's hand-off, ms | 10.3 | 10.5 | 4.4 | 3.9 |

Over the brief's 3,000-7,000: 22.00 / 22.05 pictures/s off, 22.22 / 22.23 on; game 1,314 / 1,306 against 1,304 /
1,304 ms. So `B mesh` is ~12 ms a window lower (129 -> 117), the game thread ~10 ms, and pictures +0.2/s (1 %): no
thread is saturated in Traverse Town (game ~1,340, GPU ~1,335, worker ~1,030 of 2,000 ms), so the game thread's
milliseconds hardly show as pictures there. main's 0.5.0 on the same window: 20.40 pictures/s, `B mesh` 128.6 ms.

By part with `rbtime=1` (0.5.41, off -> on, ms a window): all 129.4 -> 111.1; hand-off 12.4 -> 6.6 (summaries 8.7 ->
2.6); per packet 32.6 -> 22.3 (none 19.5 -> 17.0, key 7.1 -> 5.3, state 6.0 -> 0); key tests 11.1 -> 9.0; shape 3.9
-> 2.0; gate 2.1 -> 4.1; hash 7.9 -> 7.5; payload writes 44.6 -> 44.3. `rbtime=2` splits those writes: 209 K image
qwords in 30.4 ms and 41 K matrices in 17.6 ms a window (its two timers a packet add ~17 ms to the 44). Most of
what is left per packet (17 of 22 ms) is the 32 chains a window whose pass has a run that is not a cache hit, 15
packets each.

Destiny Islands (`distart=1 frames=12000`, frames 3,000-12,000), off against on: 29.34 / 29.35 pictures/s (the cap),
game 1,217 / 1,204 ms, `B mesh` 230.4 / 221.4 ms, natone's hand-off 21.7 / 9.3 ms; 1,570 of 1,669 chains a window
from their template. No regression.

**Not measured on the Vita:** the check mode (`natone=2 natonetpl=2`). Its one run stopped at frame ~1,011, at a
disc read in the menus before any mesh had been sent (0 chains in every window of its log), when the Vita wedged for
every session; it is still to run. Pictures were compared on the host only.

**Not done.**
- Stubs by reference (the payload pointing at the kept image instead of carrying a copy): the payload's layout is
  read by the GPU thread (natbjoin, pipes.c), which is the submit session's area. `rbtime=2` gives the split between
  image and matrices to size it first.
- The VU1 part: a kept chain already runs no VU1; the per-packet path's set-up run (P10) is a B program kind of its
  own and was left.
- The one chain a frame with an uncacheable packet (32 chains a window "a run not a hit").

### The GPU thread's submit in Traverse Town (2026-11-13, `feat/gpu-submit-cost`, VPK 0.5.21-0.5.23, config.txt `subtime=`, `pendskip=`, `pendlazy=`)

The submit to vitaGL is the largest single item on the GPU thread in Traverse Town. This section breaks it down on
the Vita, removes the one part that was plainly avoidable, and records what was tried and did not earn its place.
Route: `tests/host/pads/tt_vita.txt`, `frames=7000 renderer=native fps=1 wide=1`, figures per 2 s window averaged
over game frames 3,000-7,000. Run files and scripts: the worktree's build/gs/ (out of Git).

**The breakdown** (`subtime=1`, opt-in: a timer read at each step of `kh1_vita_gxm_frame`; 0.5.21, the old path,
21.6 pictures/s; threads: game 1,305 ms, GS worker 996, GPU 1,402):

| Part of the submit (1,154 ms a window) | ms | calls |
|---|---|---|
| Waiting for the GPU at the frame's start | 302 | 43 |
| Draws: matrices 42, native GL draw 55, uniforms 25, a scene's first draw 24, checks 16, pipeline state 16, ring draw 14, attributes 12, texture bind 9, program 8 | 221 | 8,517 |
| Uploads into targets, frame-start flush (the writes are in it) | 139 | 43 |
| CLUT readbacks: walking the pending list | 93 | 565 (35 really read, 4 ms) |
| Target upload ops: the block lists (`pend_add`) | 88 | 3,931 |
| Scene begin: uploads into the scene's targets | 61 | 272 |
| Texture ops: bind and palette | 40 | 5,164 |
| Scene end (flush) | 35 | 272 |
| The call list | 44 | |
| Vertex copy | 33 | 43 |
| Other (programs op, begin's binds, small ops) | ~40 | |

- **About a quarter of the submit is waiting for the GPU, not CPU work** (302 of 1,154 ms), and it comes in
  stretches: some windows have 1,300 ms of waits and ~400 ms of CPU, others no waits and 800-1,000 ms of CPU. No
  change here touches the waits; they were 302 ms off and 297 ms on.
- The rest is not dominated by the draws (221 ms for 8,500 draws, 26 us each, already deduplicated: uniforms
  "kept" outnumber "set" by far). **About 380 ms is the bookkeeping and writing of texture uploads that land in
  render targets**: the shadow code streams textures into the pages of its capture target (0x3600) and of the
  shadow buffer (0x3A00) several times a frame, ~56,000 64-word blocks a window (187 ms of the above is the block
  writes themselves).
- vitaGL itself is the "native GL draw" / "ring draw" / "first draw" rows (~95 ms) and the scene end's flush
  (35 ms). Nothing there stood out enough for a fork change; none was made.

**Removed: `pendskip`** (default 1; 0 = as before). A CLUT readback or the bind of a target as a texture asked for
one target's pending uploads and walked the whole pending list (~1,300 blocks, most of them another target's) even
when that target had nothing pending. Now it returns at once: ~780 such calls a window, the readback op 98 -> 5 ms.
It writes nothing differently (the walk it skips found nothing to write).

**Tried, opt-in: `pendlazy=1`** (default 0; 2 = with its check). No flush of every pending block at the frame's
start; a block is written when its target is next drawn into, sampled or read. It moves the frame-start flush
(139 ms) into the first scene begin that needs it (begin 62 -> 165 ms) and writes fewer blocks (56 K -> 39 K a
window, a block pended twice before its first use is written once): about 36 ms a window net. Its check (hashing
the blocks held over a whole frame) compared 2,100 blocks on the route in three moments; in one (near frame 5,700)
**756 blocks' words had changed with no new upload**, so the lazy write puts other words into the target than the
frame-start flush did. Not proved the same picture, so it stays off.

**Tried and removed** (in 0.5.22, not in the tree): `pendsame` (a whole block a target still holds is not written
again) and `pendclr` (pending blocks dropped at a scene that clears its target) each forgot **0 blocks** in the
7,000 frames: the capture scene's sprite covers the whole target in this room, and no cleared scene had uploads
pending.

**Vita A/B, Traverse Town** (0.5.22, each twice, alternating; "on" = `pendskip=1 pendlazy=1`, "off" = both 0;
pendsame / pendclr on in "on" but with no effect, see above):

| | pictures/s | GPU thread ms | submit ms | of it waits | game ms | GS worker ms |
|---|---|---|---|---|---|---|
| off | 21.9, 21.9 | 1,364, 1,364 | 1,077, 1,077 | 302, 301 | 1,313, 1,316 | 1,009, 1,012 |
| on | 22.5, 22.5 | 1,296, 1,295 | 962, 953 | 298, 296 | 1,343, 1,337 | 1,032, 1,035 |

+0.6 pictures/s (+2.7%), GPU thread -69 ms (-5%), submit -119 ms (-11%).
The tree's default is `pendskip=1 pendlazy=0`; from the ops above `pendskip` alone is about -93 ms of the submit and
`pendlazy` about -36 ms. **VPK 0.5.23 (the tree's code and defaults) was built but not run**: the Vita stalled at
its first disc read before its turn, so the default configuration has no A/B of its own yet.

**Destiny Islands** (`distart=1 frames=12000`, frames 6,000 on): incomplete. The 0.5.22 "on" run froze at frame
8,305 (every thread normal in its last window; the next run then stuck at the first disc read, frame 3, so it reads
as the Vita's stall, not proved) and the "off" run never started. Over frames 6,000-8,305: "on" 30.0 pictures/s,
GPU thread 1,333 ms, submit 796 ms (58 waiting); main's 0.5.0 over the same frames (another VPK, the old path):
30.0 pictures/s, GPU thread 1,347 ms, submit 1,418 ms (605 waiting). No regression seen in that stretch; the
same-VPK on / off pair is still owed.

**Not measured / not done.**
- The host picture checks (`tools/vita/gxmcheck.sh`) cover host/vita/gxm.c, not this backend (vitagl.c), and were
  not run. `pendskip` is argued, not checked by pictures: it only skips a walk that finds nothing.
- The draw path was left alone: no single step is large, and merging draws or caching buffers belongs to stage 1.
- Left for later: the block lists of the target uploads (88 ms: `pend_add` computes each upload's blocks again,
  ~22 us each, for uploads that repeat every frame) and the 187 ms of block writes themselves (the game uploads the
  same textures into the capture target's pages every frame; a content hash per upload could skip most).
- **The Traverse Town frame is as much GPU-bound as CPU-bound on this thread**: with ~300 ms of every 2 s spent
  waiting at the frame's start, cutting CPU work in the submit pays back only partly in pictures/s.

### The game thread's port work in Traverse Town (2026-11-14, `feat/game-thread-work`, VPK 0.6.40, config.txt `pppref=`, `ldback=`, `qwake=`; host `KH1_HOST_PPPREF`, `KH1_HOST_LDBACK`, `KH1_HOST_QWAKE`)

"Traverse Town's waits" left the First District with the GPU thread as the limit (33.9 ms a picture) and the game
thread 1.6 ms behind it (35.2 ms running + 4.5 preempted of each 41.3), so a cut on the GPU thread shows only with one
on the game thread. Stage 9's round 4 said the game's own math is NEON already and spread thin, and that the large
rows of the Vita's profile are port code. This section ranks that port code without the map's grid (ggdrn's), names
what each row is, and removes what could be removed without touching another session's area. **Nothing here was run
on a Vita** (the console drops into power saving during scripted runs for now): the counts are the host's and
0.5.0's log, the milliseconds are estimates with their basis, and the Vita runs that would confirm them are listed at
the end.

**Ranked: the game thread's port rows in the First District** (0.5.0, `build/hw/main-0.5.0-tt/kh1.log`, frames
4,450-5,700: 14 windows of 2,002 ms, 44.2 pictures each; the `split:`, `walk by kind`, `walk senders`, `ldgen`,
`large uploads`, `pppnative` and `vu0r` lines. The senders' addresses are named with that build's ELF, the log's
address less 0x1B000. "Profile" is round 4's function profile, 0.5.52, the share of the samples taken while the game
thread ran over the whole route: a ranking, not ms):

| row | ms a window | a picture | what it is | whose |
| --- | --- | --- | --- | --- |
| the split's "rest": the game's code and the port code it calls | 1,148 | 26.0 | the rows marked (in the rest) below are inside it | |
| the DMA walks | 540 | 12.2 | | |
| waiting for the GS worker | 312 | 7.1 | the lens flares' depth store | gone with `zstore=1` (#76) |
| **walk: the map's grid, P0 + P3** | 129 + 133 | 5.9 | 44 + 44 sends | the map (ggdrn): left alone |
| **walk: renderer B's sends** | 14 + 24 + 132 | 3.8 | header, program and mesh chains, 1,008 each; 99 of the mesh's 132 ms is the VU1 hand-over | #78 (natonekey / natonetpl); the objects' sessions |
| walk: other VIF1, the frame's packet pool (func_00106b98, dmapool.c) | 40 | 0.9 | 207 sends, 4.9 MiB, 3.5 MiB of it DIRECT pixels (by reference: p2ref); 18 ms of it VU1 | renderer A's objects |
| walk: other VIF1, the shadows (func_001274c8 / func_00127500, shadow.c) | 17 | 0.4 | 203 sends, 7 ms of it VU1 (P10) | |
| walk: GIF, renderer B's texture uploads (func_0015ff78, mdlgs) | 23 | 0.5 | 951 sends, 26.0 MiB, by reference (gifref) | the objects' textures session |
| walk: GIF, the GS packets (func_00237018, gspkt) | 9 | 0.2 | 572 sends, 0.6 MiB | |
| walk: GIF, the shadows' | 5.5 | 0.1 | 291 sends | |
| walk: GIF, the rest (pool, model set-up, gauge, fades, texture animation) | 6 | 0.1 | 558 sends | |
| **(in the rest) the small image loads, kept on the game thread (ldgen)** | 61 | 1.4 | 2,151 loads (49 a picture; the effects' textures and CLUTs, pppsys func_00180ab8 / func_00180b40), 10.5 MiB, every one unchanged: 1,793 taken by their sample, 358 compared whole with the copy | **here** |
| **(in the rest) the large uploads** | 28 | 0.6 | 44 (one a picture: 256 KiB, the text's page, fldtext func_0010c4b0), all unchanged: 31.7 by a sample, 12.3 compared whole | **here** |
| **(in the rest) the effects' sends taken into batches (pppnative)** | profile 2.9 % | | 9,959 sends in 100 batches, 6.9 MiB of GIF words: copied chain -> scratch -> batch -> the GS worker's ring (20.1 MiB of copies; 76 % of the 9.0 MiB the game thread copies into the ring). kh1_ppp_batch_chain 1.11 %, kh1_dma_ppp_submit 0.87 %, capture / eligible / owner / the send's entry 0.9 % | **here** |
| (in the rest) the native effect builders | profile 10.1 % | | func_001b3870: 1,456 commands, 29,476 triangles (8.1 % with its clip and write helpers); func_001b8198: 5,153 calls, 5,275 sprites (2.0 %) | below |
| (in the rest) the vblank hook | profile 6.2 % | | everything between the game's vblank handler returning and the hook returning: the frame op's put and its wait for the frame before last, the status strip, the menu's touch poll, the vblank wait's calls | below |
| present | 21 | 0.5 | the worker's side with the GS queue | |
| "the frame's commands" | 861 | | the GPU thread's submit, not the game thread | the submit sessions |

The walk's non-map, non-renderer-B part is 100 ms a window (2.3 ms a picture) over seven senders, the largest 40:
there is no row there worth a mechanism of its own, and the two with weight carry the objects' pixels, which the
objects' textures session is taking out of the sends altogether. Per send the GIF walk costs 20 us (tags 9.6 ms, data
22.7, end 2.6, publish 3.2, the line 3.1 a window for 2,458 sends).

**What the builders' row is, and why it was left.** func_001b3870's 6.4 % under its wrapper's name is the native
function itself: gcc's function instrumentation gives an inlined helper's exit the outer function's return address, so
kh1_vu0rn_func_001b3870's time after each inlined n3_* helper is booked to the wrapper. Its inputs change every picture
while the camera moves (the transform is in them), so a result kept from the frame before would only pay standing
still, and the First District's stretch is walked. A memo by input hash is the candidate for a later round if a
standing scene needs it; `vu0rtime=1` on the Vita gives the ms first (never run in Traverse Town: stage 9's run
stopped at frame 1).

**What the vblank hook's row is.** Not the hook's own work: kh1_counts_sample is off, the IOP frame is two short
loops, the status strip draws only with no GPU picture. It is the wait in put_frame (the frame before last through
the worker; 209 ms asleep a window in the save's room, 1,321 in the pause menu, 80 in the First District with zstore)
seen by a sampler that counts a thread as running whenever it is not asleep: a waiting producer was woken after every
op the consumer ran, polled 4,000 times and slept again. That is the third change below.

**The changes** (each on by default; each switch's 0 is the code before):

1. **`pppref=1`** (host `KH1_HOST_PPPREF`; host/port/ppp.c, ppp_batch.c, dmawalk.c): an effect send's GIF words are
   copied once, not three times. ppp_batch.c's `direct` form walks the chain twice: once only measuring and checking
   (every span readable, the tags' flow, the send's 4,096-qword limit, and the GIF stream ending at a packet's end,
   counted across the DMA pieces as whole_gif counts it in one), then copying straight into the batch after the
   accepted records. The accepts, rejects and flush points are the two-copy form's (tests/host/ppp_batch_test.c runs
   both). The batch then goes to the GS worker as an op naming its words (`w_ppp_ref`: w_ppp's work on them), not
   copied into the ring. For that the batch's memory is seven segments of 8,192 qwords used in turn (1 MiB with the
   eighth below; 320 KiB before): the next batch goes on after the last in the same segment while a whole send still
   fits, and a segment is taken again only once the queue has passed the last op that names it (new
   `kh1_gsq_passed`, kh1_gsq_wait's test with no wait). That is six segments of sends later (a segment is left once less than a whole send fits, so
   384-768 KiB: 2.5-5 pictures of the First District's 155 KiB each), while put_frame keeps the worker at most two
   frames behind the game. When it has not
   passed, nothing waits: the batch is built in the eighth segment and copied into the ring as before (counted:
   `pppref=1: N batches (N KiB) handed over by reference, N copied into the ring`). `pppref=2` is the check mode:
   each batch hashed when put and again by the worker. The switch is read once, when the batch's memory is made.
2. **`ldback=64`** (host `KH1_HOST_LDBACK`; host/null/gsimage.c): the kept loads' whole compare backed off. Every load
   in the table above is unchanged, and one in imgtrust's 8 was still compared whole with its kept copy, both sides
   read cold. A kept load (small or large) whose turn of the whole compare finds it the same doubles its period: 8,
   16, 32, 64 frames, at most `ldback`. A change found by any compare, a new copy or another source address puts it
   back to 8. Everything else is as before: the sample on every load (the dense one for the small loads), every load
   compared whole for 60 frames after a room change or a disc read, the GS stores' ranges, a source that changed in
   place never trusted again, and the check modes (`ldgen=2` / `ldtrust=2` compare every load whole and count the
   ones the sample took that differed). **What it gives up:** a change that the sample misses, in a source that has
   been still for a while, is uploaded up to 64 frames later, not 8. No such miss has been counted in any check-mode
   run so far (below). `ldback=0` (or any value under imgtrust's N) is the 8-frame period.
   With it, two exact changes that have no switch: the small loads' dense sample asks for each stride's cache line
   four strides ahead (the same words; the hash's chain kept the A9 from overlapping the misses), and the small
   loads' timer reads the clock for one load in eight, not twice for every one (the `ldgen` line's ms are x8).
3. **`qwake=1`** (host `KH1_HOST_QWAKE`; host/null/gsqueue.c `q_wake_producer`): a thread asleep in a queue's wait
   for a position was signalled after every op the consumer ran, whatever position it waited for: a kernel signal on
   the consumer's side, and on the waiter's a wake, 4,000 polls and a sleep again, until the op it wanted had run.
   Now the consumer signals only once its tail has reached that position (`want`, which the waiter sets before its
   sleep flag; the waiter still tests the tail after setting the flag and the consumer still reads the flag after
   storing the tail, so the op that reaches the position is either seen by the waiter or sees it asleep). The
   consumers are the GS worker (the game thread waiting in put_frame, a sync or for ring room), **the GPU thread's
   recording** (the GS worker waiting for the frame before to be recorded: 682 ms of each 2 s in the First District
   with zstore, 937 in the pause menu) and the walker. Counted for the log: `qwake=1: a waiting producer signalled N
   times by the GS worker (N ops sent none), N by the GPU thread's recording (N), N by the walker (N)`.
   This one is not the game thread's time: it found its way in from the vblank hook's row, and what it takes off is
   the GPU thread's (the limit) and the worker's.

**Counts of work removed** (a 2 s window of the First District, from 0.5.0's counts above; the host's own counts on
its route are under "Checked"):

| | before | after | removed |
| --- | --- | --- | --- |
| the effect sends' words copied on the game thread | 20.1 MiB (3 x 6.9) | 6.9 MiB | 13.4 MiB in 19,900 memcpy calls |
| the game thread's bytes into the GS worker's ring | 9.0 MiB | 2.1 MiB | 6.9 MiB (76 %) |
| small loads compared whole | 358 (1.75 MiB against 1.75) | ~45 once the periods are at 64 | ~313 compares, 3.1 MiB read |
| large uploads compared whole | 12.3 (3.1 MiB against 3.1) | ~1.5 | ~10.8 compares, 5.4 MiB read |
| clock reads for the small loads' timer | 4,302 | 538 | 3,764 |
| signals to a waiting producer | one for every op run while it waits (bounded by the waiter's wake and 4,000 polls: of the ~15,000 recording ops the GPU thread runs during the worker's 682 ms, and the ~1,300 GS ops during the game's 80 ms) | one a wait: ~45 + ~45 | the Vita's `qwake` line counts them |

**Estimated ms a picture, and the basis** (the game thread, 44-48 pictures a window):

| change | basis | ms a window | ms a picture |
| --- | --- | --- | --- |
| pppref | the profile: kh1_dma_ppp_submit's 0.87 % is the ring's copy and goes; half of kh1_ppp_batch_chain's 1.11 % is the scratch's copy: 1.4 % of the game thread's ~1,300 ms. By bytes: 6.9 MiB at the 206 MB/s the Vita's `vertex copy` line measures for a copy into memory not in the cache (the ring is 8 MiB round) is 33 ms, and the scratch's (L1 to L1) a few more | 18-40 | 0.4-0.9 |
| ldback | the large uploads' own timer: 28 ms for 12.3 whole compares and 31.7 samples of 256 KiB is ~2 ms a whole compare (bytesame's ~125 MB/s of cold memory, as session 147 measured): 10.8 fewer is 22 ms. The small loads at the same rate: 313 x 4.9 KiB is 12 ms. That is with every period at 64; the runs under "Checked" removed 43-62 % of the whole compares, not 87 %, on routes that change rooms, so the lower end is half of it | 17-34 | 0.4-0.8 |
| the timer and the prefetch | not estimated: 3,764 clock reads at a call each; the prefetch only if the A9 overlaps the misses | 0-10 | 0-0.2 |
| **the game thread, together** | | 35-80 | **0.8-1.8** of 35.2 running |
| qwake (the GPU thread and the worker, not the game thread) | not measured anywhere: the cost of a cross-core semaphore signal on the Vita is not in any log. 4,500-15,000 signals a window at 5-10 us would be 20-150 ms of the GPU thread | ? | 0.5-3 of the GPU thread's 33.9, to be measured |

So the First District's game thread goes from 35.2 to ~33.4-34.4 ms of work a picture: about the 1.6 ms it was behind
the GPU thread. On its own that moves no picture (the GPU thread is the limit); with the GPU thread's sessions it is
the game thread's share of the first step, and qwake is on their side of it. The rest of the game thread's 26 ms of
"rest" a picture is the game's code and the builders, and the rest of its walk the map's and renderer B's.

**Checked.**
- Unit tests (the kh1-host-tc container, x86 -m32): ppp_batch_test (both forms), ppp_scope_test, ppp_ref_test (a
  queue that reads late: 162,000 sends, every batch's words as put when read), ppp_render_test (by reference, 3,500
  sends, the same picture), ldback_test (12 checks: the period's doubling, the reset on a change, on another source
  and on a volatile source, the 60 quiet frames), gsqueue_test (4 modes x 3 queues, and `w` = qwake 0), gsimage_test
  (66), gsmem, gsregs, dmawalk, zstore.
- Host, tt2_en.txt with `KH1_HOST_GOTO=3,0,0` (the First District, fought), 5,600 frames, the Vita's queues
  (`GSQ=1 GPUQ=1 RECQ=1 VITALIKE=1`), the defaults against `PPPREF=0 LDBACK=0 QWAKE=0`: the 112 GS digests (state and
  memory, every 50 frames) are the same, and the 53 picture hashes of the GXM mock (display and 3D target, every 100
  frames from 3,000) are the same, all 53 distinct. A third run with `PPPREF=2 LDGEN=2 LDTRUST=2`: the same 112
  digests; 6,305 batches hashed when put and again by the worker, 0 changed; 0 loads taken that differed.
- The host's counts over that run, off -> on: effect batches by reference 0 -> 6,305 (89.0 MiB), 0 copied into the
  ring because every segment was still named; small loads compared whole 26,657 -> 15,182 of 124,173 unchanged
  (-43 %); large uploads compared whole 1,421 -> 651 (-54 %); 12,245 turns backed off; signals to a waiting producer
  10,265 -> 3,808 by the GS worker and 40,611 -> 5,498 by the recording (-86 %; 1,259,279 ops sent none).
- Vita3K (0.6.40, tt2_vita.txt, `frames=5600 renderer=native fps=1 wide=1 goto=3,0,0`), the defaults, `pppref=0
  ldback=0 qwake=0`, and `pppref=2 ldgen=2 ldtrust=2`: each reaches `5600 frames: stop` with 0 bad DMA sends. Check
  mode: 5,397 batches compared, 0 changed; 0 loads taken that differed. Counts over the run, off -> on: 5,386 batches
  (214 MiB) by reference, 0 copied; small loads compared whole 17,361 -> 6,666 of ~104,000 (-62 %); signals by the
  recording 10,180 -> 2,561.
- **Not checked:** the picture in Vita3K. `shot=4400,200,6` wrote no PPMs there (other sessions' notes have them
  blank in Vita3K anyway), and I took no window captures: that the picture is unchanged rests on the host's hashes
  and digests and on the check modes. No speed was read anywhere: nothing ran on a Vita, and the milliseconds above
  are estimates from 0.5.0's log and profile.

**The Vita runs that would confirm it** (0.6.40 in this worktree's build/VPK; `tt_vita.txt`, `frames=7000
renderer=native fps=1 wide=1`, read per stretch as "Traverse Town's waits" does: the First District 4,450-5,700, the
busier view 6,560-6,950):
1. The defaults against `pppref=0 ldback=0 qwake=0`, alternated, two runs each: pictures/s by stretch; the `split:`
   line's rest and walks; `threads:` (game, gs worker, gpu run clocks); the `ldgen` and `large uploads` lines' ms
   (61 and 28 in 0.5.0); the walk split's "KiB into the GS worker's ring" (9.0 MiB -> ~2.1); the `pppref` line (every
   batch by reference, 0 copied) and the `ldback` line.
2. `qwake=0` alone against the defaults, with `waitprof=1`: the `qwake` line's signals and ops that sent none; the GPU
   thread's and the GS worker's run clocks and the worker's "the rest"; the pause menu (5,745-6,095), where the
   worker waits 937 ms a window for the GPU thread, is where it should show most.
3. One run with `pppref=2 ldgen=2 ldtrust=2`: `0 changed before the worker read them`, `check: 0 taken that
   differed` in every window.
4. `pppref=0` alone and `ldback=0` alone, one run each, to split run 1's difference.
5. A route whose large uploads do change (the title's New Game pages, the Dive: `dive_en.txt`, `frames=7600`) with
   the defaults against `ldback=0`: the same pictures/s or better, `0 sources found changed in place` as before; and
   a fight (`tt2_vita.txt`, `goto=3,1,0 frames=6800`) for the `pppref` line under more effect sends (copied batches
   should stay 0; if they do not, more segments).

### The GPU thread's submit, round 2: per pass, `pendlazy`'s finding, block lists kept, depth load / store (2026-11-14, `feat/gpu-submit-2`, VPK 0.6.21-0.6.24, config.txt `pendlazy=`, `pendmemo=`, `dls=`)

Continues the section above. **No run on the Vita in this round** (its power saving stalls scripted runs): the times
below are read from PR #81's Vita logs (0.5.21 / 0.5.22, the gpu-submit-cost worktree's build/gs/hw), the counts and
checks are from Vita3K (whose milliseconds say nothing about the A9), and the Vita A/B this needs is listed at the end.
Scratch: the worktree's build/gs2/ (out of Git): `run.sh` (one Vita3K run), `agg2.py` (per-window averages by frame
range), `cmp.py` (two window captures compared).

**The submit per pass on the Vita** (0.5.21 with `subtime=1` and the old path, `tt_vita.txt`; ms of a 2 s window; the
First District walking is frames 4,450-5,700 at 21.9 pictures/s there, the busier view 6,560-6,950 at 15.1):

| | First District | busier view |
|---|---|---|
| pictures a window | 43.9 | 30.2 |
| the submit / of it waiting for the GPU | 997 / 25 | 1,076 / 2 |
| 3D target: scenes, draws, ms from begin to end | 114, 9,617, 500 | 130, 11,682, 561 |
| slot capture (0x3600): scenes, draws, ms | 100, 100, 105 | 121, 121, 90 |
| off-screen buffer (0x3A00): scenes, draws, ms | 100, 659, 64 | 121, 860, 72 |
| display: scenes, draws, ms | 44, 44, 19 | 30, 30, 12 |
| outside any scene (call list, frame-start uploads, vertex copy, block lists) | 309 | 341 |

A picture is 8 to 13 scenes: one display copy, the 3D target in 2.6 to 4.3 parts, and between those parts a shadow's
two passes (the character into the off-screen buffer, 7 draws; one sprite from it into the slot capture), 2.3 to 4 a
picture. The same windows by step:

| step (ms a window; calls) | First District | busier view |
|---|---|---|
| **uploads into targets**: block lists | 92 (4,289) | 140 (5,900) |
| frame-start flush | 122 | 108 |
| a scene's begin: its targets' pending blocks written | 93 | 75 |
| CLUT readback: the pending list walked (gone since `pendskip`) | 120 | 112 |
| **draws**: matrices 52 / 73, uniforms 32 / 37, checks 20 / 26, pipeline state 20 / 21, attributes 15 / 19, texture bind 11 / 13, program 10 / 13 | 160 | 202 |
| **inside vitaGL**: native draw (8.3 / 8.1 us each) | 71 (8,559) | 90 (11,045) |
| ring draw | 14 (1,503) | 14 (1,246) |
| a scene's first draw (sceGxmBeginScene in it, 88 / 78 us) | 32 (358) | 31 (401) |
| scene end (glFlush: sceGxmEndScene, 130 / 123 us) | 47 (358) | 49 (401) |
| framebuffer and depth binds, begin's state | 3 | 3 |
| the call list (gxmrec.c) | 57 | 65 |
| vertex copy (7.6 MiB a window at ~180 MB/s) | 39 | 42 |
| texture ops 17 / 18, programs op 13 / 14, other ops 18 / 23 | 48 | 55 |
| waiting for the GPU at the frame's start | 25 | 2 |

- **Uploads into targets are 43 % / 40 % of the submit** (427 / 435 ms; 307 / 323 once `pendskip` took the readback
  walk), more than every draw step together. What they are: the game streams each object's texture and CLUT through
  the "slot" at 0x3600 just before the object's draws (98 uploads a picture in the First District, 195 in the busier
  view), and the shadow code renders into the same pages (the slot capture, 256 x 192) and into 0x3A00. The texture
  cache reads those textures from GS memory, not from the target; the port still owes the target's pixels every word
  uploaded into its pages, in case something reads them as a target.
- **vitaGL's own part is 164 / 184 ms (17 %)**: the draws at ~8 us each (already through the fork's packed draw and
  named uniform rows) and ~210 us of scene begin + end a scene. Nothing in a draw stands out; the scenes are the
  lever there, and their number is the game's (the shadows share one capture target, so their passes cannot be
  hoisted out of the 3D target's without giving each shadow its own copy of the slot: a recorder change, not made).
- Each pass's GL work in counts (Vita3K, 0.6.22 defaults, the First District reached by `goto=3,0,0` with the party
  of three; a picture): 3D 3.1 scenes, 163 draws, 42 program switches, 42 pipeline sets, 6 cull sets, 103 texture
  ops (10 set modes), 25 uniforms set against 1,150 kept, 102 matrix sets, 143 draws that make vitaGL upload
  uniforms, 16 CLUT readbacks (1 really read), 59 uploads into targets inside the scenes; off-screen 3.1 scenes,
  45 draws, 2.1 flushes inside a scene (a draw that samples the scene's own target ends it); slot capture 3.1
  scenes of one 6-vertex draw each; display 1 scene, 1 draw. No texture is converted, no buffer is uploaded per
  draw (vertices are one copy a frame, indices and cached runs stay in GPU memory).
- `subtime=1` now also prints those lines itself: a `pass` line per target kind with its counts and its steps'
  time, so the next Vita run gives this table per pass directly.

**`pendlazy`: what the check caught, and the default.** PR #81's check hashed every block held over a frame start
and counted a block whose words changed with no upload in the frame before: 756 blocks near frame 5,700. That
moment is the pause menu opening: the last field frame leaves the slot's stream pending (nothing draws into the
capture any more), and the menu's first frame loads its shrunk field (`target_upload 256 x 192 at (0, 0)` into the
slot capture, `fdump` at 5,707) over the same pages. The frame copy the check hashes is taken at the end of that
frame, so it already holds the menu's words while the upload that brought them is still ahead in the frame's list:
"changed with no new upload" was true at the frame's start and false a few calls later, when that upload pends
every one of those blocks again. The frame-start flush writes them from the same copy, so both paths end with the
same words in the target. **The lazy write was not wrong; the check's condition was.** It now tests what matters:
a held block whose words change is *suspect*; an upload that covers it whole clears that; a suspect block that is
written is compared, pixel by pixel under its mask, with the words it had at the frame start where the frame-start
flush would have written it (kept in check mode only, 4 MiB). Vita3K, `pendlazy=2` over the 7,000 frames (the First
District, the menu at 5,700, twice: 0.6.21 and 0.6.22): 1,272 held blocks compared, 543 changed (all at frame
5,710, the menu), **0 written before an upload covered them again, 0 pixels**. `pendlazy=1` is the default
(`pendlazy=0`: the frame-start flush). What it removes (Vita3K, a picture in the First District): 1,157 -> 897
blocks written (-22 %); on the Vita PR #81 measured it at about -36 ms of the submit a window.

**New: `pendmemo`** (default 1; 0 = as before; 2 = with its check). An upload's block list (which GS blocks its
rectangle touches, which lie in the target, the mask of a partly covered block) is a pure function of the upload's
BITBLTBUF destination, rectangle and target; it was worked out again for every upload, ~21-24 us each on the Vita
(the 92 / 140 ms row above). Now a list is kept per upload (1,024 entries, by hash) and replayed in the order it was
made, so the pending list and masks come out the same. Vita3K, a picture in the First District: 140 lists worked
out -> 2 (98.6 % taken from a kept list). `pendmemo=2` works each list out as well: **326,534 kept lists compared
over the route, 0 differed.**

**New: `dls`** (default 1 once the fork has it; 0 = as before). vitaGL's `STORE_DEPTH_STENCIL` build forces a depth
and stencil load *and* store on every scene; the GXM backend chose both per scene from the recorder (gxm.c), and
that was lost in the move to vitaGL. The fork gets `vglSharedDepthLoadStoreKH1(group, load, store)` (branch
`kh1-depth-loadstore`, one commit; a scene continued after a glFlush always loads), and the backend asks: a scene
on the spare buffer (no depth, or depth it neither loads nor stores) loads and stores nothing; a scene on a GS
depth buffer whose depth the recorder says no later pass reads stores nothing; a scene that stores still loads
(the recorder's DONT_CARE also covers a pass that writes depth without testing it, whose store would then put the
background over the rest of the buffer). A scene that may be ended early and continued (a CLUT readback, its own
target sampled, a target sampled that has uploads from inside the scene, DATE's set-up) keeps its store. Vita3K, a
picture in the First District: **4.1 of 10.3 scenes with no depth load and no store** (the display copy at full
size, and every slot capture); `dls_broken` (a scene begun with no store that was flushed before its end all the
same) 0 over the route. This is GPU time (two passes over the depth buffer's tiles a scene), not GPU-thread time;
it can only show in the stretches the GPU limits (the pause menu, the frame-start waits). **The port compiles
without the function too** (`VGL_KH1_DEPTH_LOADSTORE` in vitaGL.h): with the vitaGL pinned today `dls` does nothing
and says so in its log line, so this PR does not move the submodule.
**2026-11-15: the fork merged it** (ggdrn/vitaGL-KH1 #4), and `third_party/vitaGL` is at that merge (8284ffd, which
also brings the fork's opt-in `drawsplit` timer of the packed draw, off unless set), so `dls=1` is live from VPK
0.6.25: Vita3K, the First District route to frame 5,400, 200 of 500 scenes a window with no depth load and no
store, 0 broken, 0 skipped draws. The Vita runs below still stand, now with 0.6.25 in place of 0.6.24.

**2026-11-15: the Vita runs, 0.6.25** (ten runs, all to their `frames=`; tt_vita.txt to 7,000, Destiny Islands
`distart=1` to 12,000; per 2 s window):

| Traverse Town | pictures/s default (2 runs) | `dls=0` (2 runs) | `pendmemo=0` | GPU thread ms default / `dls=0` / `pendmemo=0` |
|---|---|---|---|---|
| First District, 4,450-5,700 | 25.3, 25.2 | 25.1, 25.2 | 25.1 | 1,439 / 1,432 / 1,469 |
| pause menu, 5,745-6,095 | 24.1, 24.0 | 24.1, 24.0 | 24.0 | 446 / 447 / 470 |
| busier view, 6,560-6,950 | 18.7, 18.9 | 18.7, 18.7 | 18.6 | 1,649 / 1,645 / 1,677 |

- **`dls` does not show on the Vita.** 194 of 516 scenes a window run with no depth load and no store, 0 flushed
  early with no store, and pictures a second, the GPU thread and the wait for the GPU (399 / 397 ms against 404 /
  417 in the First District) are the same within the runs' spread. The GPU's depth load and store of these small
  targets is not what the frame's start waits for. It stays on (exact, nothing broken); it is not a gain.
- **`pendmemo` is worth ~30 ms of GPU thread a window** (the 3D pass 306 -> 318 ms without it) and no picture: the
  First District is not limited by that thread alone.
- **Check modes on the Vita** (`pendlazy=2 pendmemo=2`): 125,071 kept block lists compared, 0 differed; 2,100 held
  blocks compared, 756 changed with no new upload (the pause menu, as in Vita3K), 0 written other than the
  frame-start flush would have.
- **Destiny Islands, the pair #81 never got**: default and `dls=0` both ran to 12,000 with no stall: 28.1 pictures/s
  over 3,000-7,000 and 30.0 (the cap) over 7,000-11,800 in both; GPU thread 1,023 / 1,254 ms in both.
- `subtime=1` costs 0.9 pictures/s in the First District (24.4); its pair shows the same nothing for `dls`.
- Not done: `dls` by eye on the console (the runner fetches no pictures). The Vita answered at 192.168.5.236.

**Looked at and left.**
- *The block writes themselves* (#81's "187 ms": 3.3 us a block into GPU memory). They would be dead if the slot
  capture's draw covered its target, and it does not: `fdump` now prints a capture's draw in full, and it is one
  sprite over 128 x 128 (or 196 x 162) of the 256 x 192 target, scissored to that, with FBMSK 0x00000001 (the
  shader keeps bit 0 of the target's red). So the words under it are formally read (one bit) and those around it
  stay in the target for the 3D pass that samples it. Dropping them would need the sampled rectangle of every draw
  that reads the capture; not proved, not done.
- *Draws that could merge, redundant state.* Uniforms are already 98 % "kept", attributes 88 %; a program switch,
  a pipeline set and 2.5 texture ops per 4 draws is what the recorder hands over (stage 1's and the recording
  session's ground). No step inside a draw is over 7 % of the submit.
- *Buffers kept across frames.* The vertex ring is the only per-frame copy (39-42 ms); cached runs and indices are
  already in GPU memory.

**Evidence, and what it does not cover.**
- Checks inside the backend, run in Vita3K over the route: `pendlazy=2` 0 pixels, `pendmemo=2` 0 of 326,534 lists,
  `dls` 0 scenes broken; `7000 frames: stop`, 0 skipped draws, in every run but one (below).
- Pictures: Vita3K window captures taken inside `hold=4600,5200,5760,6400,6900`, defaults against
  `pendlazy=0 pendmemo=0 dls=0`, compared pixel by pixel (the fps counter left out). The room jump's load ends on
  a different frame from run to run (2,836 to 2,844), and the party then stands elsewhere, so only runs whose jump
  landed on the same frame compare: two default runs and two off runs did (2,836 / 2,837). **First District: 0
  pixels differ at 5,200, 6,400 and 6,900 (the field, with its shadow passes) and at 5,760 (the pause menu)**;
  at 4,600 the runs differ in blinking faces (Donald's eyes, the HUD portraits: 7,512 pixels), as the two off runs
  differ from each other there (1,048). **The save's own room (no `goto`; End of the World, a fight, no shadow
  passes, 30 K upload blocks a window that the defaults never write): 0 pixels differ at all five holds.**
- The host picture checks (`tools/vita/gxmcheck.sh`) compile gxm.c, not this backend, and were not run: none of
  these three changes exists there.
- One of the ten runs with the changes on ended at frame 2,754 (the room jump's loading screen) in a Vita3K trap:
  its console's last lines are its own page-tracking handler (`handle_access_violation: Unhandled write protected
  region was valid`, the class vita-build.md describes). The same configuration ran through in the four runs after
  it, and none of the five off runs trapped; with one event that does not separate the two, so it is recorded, not
  explained.

**The Vita runs this needs** (VPK 0.6.24 is this branch with the fork's commit in; 0.6.23 is the tree as merged,
`dls` inactive; each pair alternating, twice):
1. Traverse Town, `tt_vita.txt`, `frames=7000 renderer=native fps=1 wide=1`: defaults against
   `pendlazy=0 pendmemo=0 dls=0`. Read the GPU thread's ms and pictures/s in the First District (4,450-5,700) and
   the busier view (6,560-6,950), where that thread is the limit.
2. The same route once with `subtime=1` each way, for the `pass` lines (the per-pass table, measured).
3. One switch at a time against the defaults: `pendmemo=0`, `pendlazy=0`, `dls=0` (the last also in the pause
   menu, 5,745-6,095, which the GPU limits).
4. `pendlazy=2 pendmemo=2` once on the Vita's own route (its save's room and walk are not Vita3K's).
5. Destiny Islands, `distart=1 frames=12000`, frames 6,000 on: defaults against `pendskip=0 pendlazy=0 pendmemo=0
   dls=0` (the pair PR #81 still owes; its "on" run froze at 8,305 in what read as the Vita's stall).
6. `dls` by eye where depth and DATE matter most: the Dive (`dive_en.txt` / its Vita twin) and a fight.

### Object textures from the model's file (2026-11-14, `feat/obj-textures`, VPK 0.6.30, config.txt `objtex=`, host `KH1_HOST_OBJTEX`)

**The question.** The GS worker validates, looks up and uploads the textures of everything drawn, every frame. The
split agreed with ggdrn: the map's textures come from the map's files (his side: the native map, natgrid, the map
pages); the objects' (renderer B's models: characters, enemies, props, P10-P20 with P13 the common one) and their
palettes are this section's. It says how a model's file holds them, takes them from there, and measures how the
worker's texture work divides between the two. It cuts GS-worker time, which is not what limits Traverse Town today
("Traverse Town's waits": the GPU thread, then the GPU); what it buys is in "What it unlocks" below.

**How a model holds its textures** (decomp/docs/structs.md "Renderer B model", mdldraw.nostrict.c `func_00161a08`,
mdlgs.nostrict.c `func_0015f488` / `func_0015f8c8` / `func_0015ff78`; tools/host/objtex_scan.py walks every model on
the disc):

- A `.mdls` file's section 1 (and an `.ard` area set's models, and the ELF's three) is a chain of chunks; the `MOBJ`
  chunk has, as offsets from its start: `+0x08 / +0x0C` the **texture records** (16 bytes each) and their bytes,
  `+0x10 / +0x14` the **pictures**, one after another, `+0x18 / +0x1C` the **CLUTs**, 1,024 bytes a record, `+0x20`
  the part table.
- A record: `+0x0` u16 the picture's qwords, `+0x2 / +0x3` TEX0's TW / TH, `+0x4 / +0x6` W / H; `+0x8` and `+0xC`
  are 0 in the file and the load writes the picture's and the CLUT's addresses there (record j's picture after the
  records' before it, `qwords x 16` bytes each; its CLUT at `1024 j`). A picture is W x H bytes, PSMT8, row by row,
  as the IMAGE packet sends them (not in GS memory's block order). A CLUT is 256 CT32 words in the order of the 16 x
  16 upload, so entry i of the CLUT buffer (CSM 1) is word `(i & 0xE7) | (i & 8) << 1 | (i & 0x10) >> 1`.
- A part (16 bytes in the part table): `+0x4` its texture record, `+0x8` **the record whose CLUT it is drawn with**:
  the load turns both indices into pointers, and the draw reads the picture through the first and the CLUT through
  the second. On the disc the two are the same record in every part (below), so a palette swap is the game writing
  the second pointer, or the CLUT's words, at run time.
- **Patches.** A draw entry carries up to four more images (its byte +4's low bits the count, +8 the data pointers,
  +0x18 the headers `{u8 x, u8 y, u16 w, u16 h}` in the model's `TEXA` chunk): a texture animation's frame (eyes, a
  mouth), a w x h rectangle of bytes uploaded over the picture at (x, y).
- **How it reaches the GS.** `func_0015ff78`'s step 2 sends one GIF chain a draw from `D_00573E40`: a CALL into the
  packets `func_0015f488` and `func_0015f8c8` wrote at `D_00573AC0`, each six qwords (an A+D tag, BITBLTBUF, TRXPOS,
  TRXREG, TRXDIR, an IMAGE tag) and a REF straight into the model's data: the CLUT to block `0x3700` (CT32, 16 x 16),
  the picture to block `0x3600` (PSMT8, BW 4, W x H at 0, 0), then each patch at its TRXPOS; a RET; and the END tag's
  ten qwords of draw state (`TEXFLUSH, TEX0_1, TEX1_1, TEST_1, ALPHA_1, ZBUF_1, FOGCOL, FRAME_1, CLAMP_1`), whose
  TEX0_1 (TBP `0x3600`, CBP `0x3700`, CLD 1) loads the CLUT. Every model goes through that one slot, so the texture
  a draw reads is a function of the chain's pointers alone.
- **The disc** (`python3 -I tools/host/objtex_scan.py en.iso`, ~14 minutes): 1,975 `MOBJ` chunks in 732 of the
  3,326 files, 6,330 texture records; in every chunk the pictures' bytes are the records' qwords summed and the
  CLUTs 1,024 bytes a record; every record has W = 1 << TW, H = 1 << TH, both at least 16, and qwords = W x H / 16
  (the shape the path below takes). Sizes: 128 x 128 5,122, 256 x 256 410, 64 x 64 187, 128 x 256 162, 256 x 128
  99, 128 x 64 93, thirteen smaller or narrower sizes 257. Of 7,389 parts none names another record's CLUT.

**What was there.** texsrc and clutsrc already kept such an upload from being stored (the slot's blocks wait in
their source), texkey found the texture cache's entry by the source's key, and cluthash / clutlazy kept the CLUT
load's entries. But every draw still ran the chain through the worker's GIF decode: five register writes and a
transfer start an image, a binding of ~70 blocks, the CLUT load and its palette lookup, then at the draw the pages'
stamp and target, the binding's validity over its blocks and the index.

**The change** (`objtex`, on by default; dmawalk.c `ot_try` / `w_objtex`, pipes.c `ot_bind`, texcache.c
`kh1_texcache_get_key`):

- The walk recognises a GIF send from `D_00573E40` of exactly the shape above (the tags, every header's registers,
  the destinations, the sizes against TEX0's TW / TH, the REFs inside the game's image) and puts it on the GS queue
  as **one op** with the pointers and the 16 state and header qwords, not as its blocks. Anything else sent from
  there goes the old way and is counted.
- The worker writes the draw state's registers and **leaves the texture where the file has it**: no transfer
  register is written, no block bound, no CLUT loaded (TEX0's load is held, `kh1_gsmem_tex0_hold`). The uploads
  wait in a short list.
- A draw whose TEX0 is the waiting texture's (`prim_state`) binds the recorder's entries **from the pointers**: the
  texture cache's entry by a source key (the picture's address, bytes and sample: the same key texsrc gives that
  upload, so both paths share one entry; with patches, each patch's address, rectangle and bytes mixed in), its
  texels the picture's bytes with the patches' rows over them; the palette slot by the CLUT's address and the hash
  of its 256 words, the entries those words in the CLUT buffer's order. The samples and hashes are taken once a
  frame a pointer. No page stamp, target test, block or CLUT buffer is read.
- **Before anything else can see the difference the uploads are done**, oldest first, as the game sent them, then
  the newest's CLUT load: before any GS queue op that is not a pure draw (gsqueue.c's guard: the native payloads,
  renderer B's chains, PATH1 marks and vertex-only XGKICKs go on; a GIF block, PATH2 data, an image load, the frame
  op do not) and before a draw with another texture. An upload a later one covers (every CLUT; a picture by one at
  least as large) is never done: GS memory is byte for byte what it would have been, because the later upload
  would have overwritten it.
- **The fallback** is the old path, taken at once when the slot's pages carry a draw's marks (a target lives there:
  the shadow's blur at `0x360000`, the pause's capture) or FRAME / ZBUF start in or just under the slot, and for
  every chain in check mode.
- `objtex=0` / `KH1_HOST_OBJTEX=0`: every chain the old way. `objtex=2`: the check mode, every chain uploaded the
  GS way and, at each lookup of it, the texels and the palette the file gives compared with GS memory's decode of
  the TEX0 and the CLUT buffer's entries.
- The log: `objtex=...` (chains, left in the file, uploads never done / done later and what ended the waits, the
  binds and what they built, the check's counts), `objtex: the GS ops that ended a wait` (by the op's address), and
  `gs worker's texture work by GS address` (CLUT loads, lookups and uploads at the map's pages, at renderer B's
  slot, elsewhere; the first two with their microseconds).

**Checked on the host** (the ARM build with the GPU stand-in under qemu-arm, `tools/vita/build.py --linux-arm
--gxm`, in the Vita's order: `KH1_HOST_VITALIKE=1 KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1
KH1_HOST_VU1=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_NATVB13=2 KH1_HOST_GSQ_CHECK=250`; without `VITALIKE`
renderer B's meshes are not drawn natively on the host and every wait ends at the mesh's XGKICK, so a run without
it says nothing about this path):

- **Traverse Town** (build/mc0's save, tests/host/pads/tt2_en.txt with `KH1_HOST_GOTO=3,0,0`: the title, the load,
  the First District from frame 2,838, to frame 7,000), `KH1_HOST_OBJTEX=1` against `0`: **28 of 28 digests of GS
  memory identical, and 28 of 28 of the register file** (the digest line's new `registers` hash; its `state` hash
  also covers gsmem's counts of uploads and CLUT loads, which this change moves, and differs in the 18 digests of
  the field). `KH1_HOST_OBJTEX=2`: **156,038 textures compared at their lookup, 2,699,373,568 texels, 0 with other
  texels than GS memory's decode, 0 with another palette than the CLUT buffer's**; its 28 digests are the old
  path's, `state` too.
- **A fight** (tests/host/pads/summon_fight_en.txt: save 06, Agrabah's streets, the Bandits' fight and a summon, to
  frame 12,000; on the shared VM the route sometimes misses its save's load, and such a run is run again),
  `KH1_HOST_OBJTEX=1` against `0` and against `2`: **48 of 48 digests of GS memory and 48 of 48 of the register
  file identical** each way, and the check's **211,189 textures (3,470,802,944 texels), 0 with other texels, 0
  with another palette**. Of the 211,189 chains 206,122 were left in the file (5,067 uploaded at once, none for FRAME / ZBUF)
  and 205,432 bound (the rest were never drawn with a lookup); the slot's uploads 463,336 -> 77,237 (386,099 never
  done, 29,150 done later at 13,923 waits' ends), its CLUT loads 229,783 -> 37,584, its lookups 211,879 -> 6,447;
  uploads bound to their source 467,476 -> 84,335. There the objects were 12 % of the worker's CLUT loads and 16 %
  of its lookups (the map 40 % and 19 %).
- tests/host/texcache_index_test.c `file_keys` (new): 20,000 lookups by key over one layout and 40 keys give the
  fill's texels every time with 40 fills in all; an entry `kh1_texcache_get` decoded from a source is found by the
  same key with no fill, an entry made from a key answers `kh1_texcache_get`'s lookup of that source with no
  decode, and the same bytes under another key take that key without a second entry.
- The self-tests that link the files touched (dmawalk_test, gsregs_test, gsmem_test, gsimage_test, gsqueue_test,
  texcache_test, texcache_index_test, palcache_test) pass, built for ARM and run under qemu-arm in kh1-armx.
  tests/port_selftest.sh as a whole was not run: on main tests/host/vu1_none.c no longer compiles (it uses
  `KH1_RB_T` without `platform/vu1.h`, since the rbtime change), which stops every test that links the walk; the
  runs here included the header from the command line. Not fixed in this change.
- **Pictures** (the stand-in's hashes of the display and 3D targets, `KH1_HOST_GXM=333 KH1_HOST_GXM_START=3000
  KH1_HOST_GXM_HASH=1`, Traverse Town to frame 4,400, `KH1_HOST_OBJTEX=1` against `0`): **all 8 hashes identical**
  at frames 3,329, 3,662, 3,995 and 4,328. Frames 3,662 and 4,328 are pictures (278 draws and 16,404 triangles; 414
  and 28,051); the two odd frames are the 30-a-second field's repeats, with no draw. A picture costs the stand-in
  minutes under qemu, so the route was not hashed every 250 frames as earlier sections did: the digests above cover
  GS memory and the registers at every 250th frame, and the check mode every texture and palette handed to the
  recorder.

**The counts** (the same Traverse Town runs, the whole run; "the slot" is TBP `0x3600` with CBP `0x3700`):

| | `objtex=0` | `objtex=1` |
|---|---|---|
| renderer B's texture chains | 156,038 | 156,038 |
| left in the model's file, and bound from it | - | 153,908 (98.6 %) |
| uploaded at once (the slot's pages drawn into) | all | 2,130 |
| uploads at the slot (CLUT, picture, patch) | 342,797 | 49,919: 292,878 never done, 16,222 done later (at 4,260 waits' ends, each a GIF block's) |
| CLUT loads at the slot | 162,836 | 13,188 |
| texture lookups at the slot | 156,038 | 2,130 |
| uploads bound to their source (texsrc), all | 358,446 | 66,508 |
| IMAGE qwords through the worker, all | 231.3 M | 69.5 M |
| CLUT loads compared with their source (clutsrc) | 178,257 | 31,971 |
| CLUT loads, all | 1,615,642 | 1,465,994 |
| texture lookups, all | 997,731 | 843,823 |

The binds built 382 textures (each once: 6,330 records on the disc, a handful a room) and made a palette's entries
again 24,557 times (16 % of the binds: the CLUT's words had changed since the frame before, or its palette slot had
been taken; the game rewrites some models' CLUTs as it runs, and the old path's CLUT loads meet the same). No wait
was ended by a draw with another texture or by a full list, none of the chains had another shape, and none went
the GS way for want of a cache entry. Under qemu the worker's busy time over the run read 1,212 s against 1,147 s
(5 %) and, in an earlier pair on a quieter machine, 280 s against 241 s (14 %); the VM was shared and qemu's time is
not the A9's, so these say only that the bind is cheaper than what it replaces, not by how much.

**Objects against map: where the worker's texture work is.** The `gs worker's texture work by GS address` line
sorts every CLUT load, lookup and GIF upload by its address: the map's pages (TBP `0x2600`-`0x35FF`, the room's
CLUTs from `0x3E00`), renderer B's slot, and the rest (the HUD's pictures and faces, the fonts, the effects, the
shadow's and the capture's windows).

| | CLUT loads | lookups | GIF uploads |
|---|---|---|---|
| host, the whole Traverse Town run, before: map / slot / rest | 540,741 / 162,836 / 912,065 | 256,781 / 156,038 / 584,912 | 8,069 / 342,797 / 196,597 |
| the same, after | 540,741 / 13,188 / 912,065 | 256,781 / 2,130 / 584,912 | 8,069 / 49,919 / 196,597 |
| Vita3K, the windows of frames 3,000-7,000, `objtex=0` | 362,474 / 101,678 / 374,050 | 116,260 / 95,669 / 397,992 | - / 214,550 / 111,050 |
| the same, `objtex=1` | 479,950 / 11,982 / 748,715 | 220,913 / 1,997 / 448,175 | - / 47,163 / 149,627 |

(The host run's "rest" carries the title and the load menu's glyphs. The two Vita3K runs do not draw the same
number of pictures in the same frames, so their rows compare by share, or a chain: the slot's uploads 2.24 a chain
-> 0.31, its CLUT loads 1.06 -> 0.08, its lookups 1.0 -> 0.013. The map's large pages reach GS memory through the
image loads, which the GIF upload count does not see.)

So in the field the objects are **12 % of the worker's CLUT loads and 16 % of its lookups** (Vita3K; 10 % and 16 %
over the host's whole run), the map 43 % and 19 %, and the largest share of both is neither: the HUD, the fonts and
the effects. The user's 0.5.0 Vita log says the same of the objects: of 12,473 CLUT loads a window 1,373 were
compared with a model's source (11 %), and of 8,139 lookups 879 were of one source binding (11 %). Against the
~163 ms a window of validation and uploads quoted for the map's side, the objects' part of the CLUT loads and
lookups is then about a ninth (of 0.5.0's 99 + 128 ms a window over frames 2,907-7,000, ~25 ms), and what the
objects cost the worker was mostly not in that figure at all: it was their upload chain's GIF blocks, **125 ms a
window** in the same log (`gs senders`: `func_0015ff78`'s send, 4,781 blocks a window, its CLUT loads inside it).
Of those blocks' uploads this change leaves 15 % (the frame's last texture before the HUD's blocks, and the
textures sent while the slot is a target), of the chains' CLUT loads 8 % and of their lookups 1.4 %, and adds the
bind. On 0.5.0's figures that is an estimate of the order of 100 ms a window off the worker's ~1,000; it is **not
measured**: the Vita runs are below.

**Vita3K** (VPK 0.6.30, `renderer=native fps=1 wide=1`; its milliseconds are its JIT's and no speed is read from
them):

- Traverse Town (`pad=ux0:data/kh1/tt2_en.txt frames=7000 goto=3,0,0`), default, `objtex=0` and `objtex=2`: each
  reaches `7000 frames: stop` with 0 bad DMA sends. `objtex=2`: **110,388 textures compared (1,842,268,160 texels), 0
  with other texels, 0 with another palette.** Default, the windows of frames 3,000-7,000: 150,168 chains, 148,171
  left in the file and 148,170 bound from it, 282,172 uploads never done, 15,402 done later, 1,997 chains uploaded
  at once.
- Agrabah's streets (`pad=ux0:data/kh1/summon_fight_en.txt frames=12000`): default, `objtex=0` and `objtex=2`: each reaches
  `12000 frames: stop` with 0 bad DMA sends (the storage room, then the town's streets; the check run also walks
  into the Bandits' fight in room 5). `objtex=2`: **205,657 textures compared (3,379,904,512 texels), 0 with other
  texels, 0 with another palette.** Default against `objtex=0` over the windows from frame 2,600 (the two runs draw
  nearly the same pictures here: the map's CLUT loads 1,470,118 against 1,465,774): 198,087 chains, 192,869 left in
  the file and bound from it; the slot's uploads 437,129 -> 72,449 (365,667 never done), its CLUT loads 211,702 ->
  29,167, its lookups 197,643 -> 5,218. There the objects were 9 % of the CLUT loads and 10 % of the lookups, the
  map 65 % and 31 %.
- Pictures: window captures 3 s into `hold=` frames, default against `objtex=0`, compared byte for byte without
  the window's title bar and the fps counter. Agrabah (`hold=3500,4500,5500,6500,7500,9000,11000`): **6 of the 7
  captures identical**; the one at 3,500 differs in 38,664 of 8.3 M bytes (the storage room; nothing the eye
  finds). Traverse Town: the log's `hold` lines came late in both runs and only two captures a run were taken,
  a few pictures apart from each other (the camera has moved a little), so those are compared by eye: the party,
  the townspeople, the HUD's faces and the keyblade are textured the same in both.

**What stays on the old path, and why.**
1. A chain sent while the slot's pages are a draw's target (the shadow's blur at `0x360000`, the pause menu's
   capture): 1.4 % of Traverse Town's chains. The recorder samples the target there until an upload takes the
   pages back, and the upload is what tells it.
2. The frame's last waiting texture (and one larger picture under it), uploaded when the next GIF block comes: one
   or two a frame, 15 % of the uploads. A block that writes neither the slot, the transfer registers nor the CLUT
   buffer could go on without it; telling such a block needs its registers read before it runs. Not done.
3. A draw whose model has a step-3 callback (the texture crossfade, the eye overlay): the callback's own GIF send
   ends the wait and it reads the slot as before. None on these routes.
4. A mesh the VU1 program draws (no native draw): its XGKICKs go on when they are vertices only.
5. A palette whose words changed since the frame before: its entries made again (the palette cache's hash and
   scan), as a CLUT load does.
6. Renderer A's objects with their pictures inline in the mesh chain (PATH2, p2ref): not this path.
7. The entries are made **at the first draw**, not at the model's load: the key is the file's own address and
   sample, so nothing is decoded twice while the entry is kept, and a model's textures that are never drawn (most
   of a model's six or seven are for parts or faces not on screen) cost nothing; a load-time pass would need the load's and the
   free's hooks and would fill the texture cache's 256 slots with pictures no draw asks for.

**What it unlocks.** Stage 7's list of what keeps the GS worker alive had, as its second item, renderer B's uploads'
bookkeeping: they had to run in the worker's order because a later reader of the same addresses had to see them.
For 98.6 % of the chains nothing of GS memory is touched now and the texture and palette come from the model's
pointers, which the game thread has in hand when it sends the chain; so the bind can move to the game thread's
side of the queue, or onto the GPU thread, without GS memory. With the map's textures from the map's files
(ggdrn's side) the readers of GS memory left are the 2D GIF (the HUD, the fonts), texanim's copies, the targets
read as textures and the frame copy: the list "GS memory, natively" already has.

**Vita runs owed** (no hardware runs in this change: the Vita drops into power saving during scripted runs; each
`hw_run.sh` with `renderer=native fps=1 wide=1`, VPK 0.6.30 from this worktree's build/VPK):
1. tt_vita `frames=7000 waitprof=1`, default and `objtex=0`: over the windows of frames 2,907-7,000 the `threads:`
   line's GS worker, `gs worker ops:` (`w_block`, the new op's address, `w_bdraw`), the `objtex=` line's bind
   milliseconds against the slot's CLUT-load and lookup microseconds in the `objtex=0` run's
   `gs worker's texture work` line, and pictures/s (expected not to move: the GPU thread is the limit there).
2. The same pair with `gsworker=2`: the GS ops on the game thread are where the saving shows as pictures/s.
3. `objtex=2` once on tt_vita (a few pictures/s: every texture is decoded for the compare): the check's two zeros.
4. A fight (fight_en.txt or summon_fight_vita.txt), default and `objtex=0`.

### The GPU thread's recording in Traverse Town (2026-11-14, `feat/gpu-recording`, VPK 0.6.10, config.txt `statememo=`, `keymemo=`, `primfirst=`, `natfold=`, `natrecskip=`, `fillstat=`; host `KH1_HOST_STATEMEMO`, `KH1_HOST_KEYMEMO`, `KH1_HOST_PRIMFIRST`, `KH1_HOST_NATFOLD`, `KH1_HOST_NATRECSKIP`, `KH1_HOST_FILLSTAT`)

The recording is the GPU thread's other half: 29.3 of the busier view's 62 ms a picture and 16.8 of the First
District's 36.9 ("Traverse Town's waits"). No change had aimed at it since the fights' ("The GPU thread's recording,
split"). This section ranks its parts from the Vita's 0.5.0 log, removes five pieces of work that were avoidable, and
says what the rest is. **Nothing here was run on the Vita** (the console's power saving stalls scripted runs): the
evidence is the host's digests and pictures, Vita3K's counts and pictures, and an estimate whose basis is given.

**The ranking** (`build/hw/main-0.5.0-tt/kh1.log`, `tt_vita.txt frames=7000 renderer=native fps=1 wide=1`; means of
the 2 s windows; the `recording ops:` addresses against that build's ELF, load offset 0x1b000; the ops are timed 1 in
8, so a line is good to a few ms):

| the recording's op (ms a window, ops a window) | First District, 4,450-5,700 (44.2 pictures a window) | busier view, 6,560-6,950 (32.0) |
| --- | --- | --- |
| `r_nat_dir`: a native payload taken, and the op it ends drawn | 154 (4,908) | 230 (5,478) |
| `r_strip`: the GS path's strips (HUD, effects, particles) | 179 (3,541) | 190 (3,471) |
| `r_nat_chain`: a renderer B chain drawn from its kept entry | 77 (775) | 163 (1,528) |
| `r_nat_dend`: the open native op ended by the worker (the map's draws) | 114 (2,133) | 126 (1,995) |
| `r_prim`: the GS path's other primitives | 67 (2,575) | 57 (2,120) |
| `r_state`: a state op (draw state and pass from the registers) | 36 (6,699) | 35 (7,152) |
| `r_clut`, `r_upload`, `r_texture`, `r_palette` | 46 (22,767) | 59 (25,182) |
| the frame op less its submit (the passes, the frame's end) | ~67 | ~87 |
| **the recording** (`rec/submit`) | **740** | **947** |

The native ops (the first, third and fourth rows: 345 / 519 ms) by part (`recording's native draws:`) and by kind
(`native ops on the gpu thread`):

| ms a window | First District | busier view |
| --- | --- | --- |
| the batcher and new commands | 126 | 178 |
| the joins (tests, kept lists looked up) | 70 | 108 |
| the matrices' fold (a chain's: its entry's check too) | 50 | 101 |
| the records' assembly | 43 | 60 |
| the matrices into the ring, the triangles' listing, the rest | 33 | 50 |
| by kind: P0 / P4 (the map) / renderer B / other | 107 / 107 / 79 | 130 / 207 / 121 |
| native draws made (`vgldirect`) | 8,624 | 11,190 |

So the recording is three things of about the same size: the native draws' commands (a new command is ~15 us on the
A9: 126-178 ms for 8,600-11,200 draws), the GS path's primitives (246 / 247 ms for ~49,000-63,000 primitives in
~6,100 / ~5,600 ops: ~40-55 us an op, most of it a command opened for a handful of primitives), and everything that
walks the worker's records (assembly, joins, fold: 163 / 269 ms).

**What repeats, and what was removed.** Each on by default with an off switch; three have a check mode.

1. **A state op's derivation, kept** (`statememo=1`, pipes.c `r_state`; 0 off, 2 check). The ~7,000 state ops a
   window are a few hundred different ones, each frame's the frame before's again, and each derived its draw state
   (blend, alpha test, depth, sampler, shader and pipeline keys) and its pass (target, size, scissor) from the
   registers. Both are functions of the op's 24 words, the view's margin and the resolution scale, so they are kept in
   a 512-slot direct-mapped table by those and copied back. Check mode derives anyway and compares the bytes.
2. **The batch key, once a state** (`keymemo=1`, cmdbuf.c `key_of` / `lin_of`; 0 off, 2 check). Every primitive op
   built the 212-byte batch key of its state twice (the first primitive, then the "steady" question), every native
   draw two or three times (the join test, the batcher) after copying the 220-byte state for the textured draws' lin
   bit. The recorder's caller draws everything between two state ops in one state: `r_state` now names it
   (`kh1_cmd_state`) and the key, the lin variant and its key are made once, when first asked for. The batcher takes a
   key (`kh1_batch_prim_key`, `kh1_batch_steady_key`); a caller that names no state gets every key built as before.
3. **A GS path op steady from its first primitive** (`primfirst=1`, pipes.c `prim_first`; 0 off). An op's first
   primitive went to the recorder on its own (signature hashed, the batcher's group tests, an event, its own ring
   copy) before the recorder was asked whether the rest could be joined in bulk (primbulk). The answer does not
   depend on that primitive when the op before left the recorder in the same state (ops are split by a vertex count
   too), so it is asked first.
4. **The matrices' fold in NEON** (`natfold=1`, natdraw.c `kh1_nat_fold`; 0 off, 2 check). ~80 instructions a
   matrix through a 4 x 4 array on the stack became ~33: four loads, a transpose, five multiplies, four stores. The
   same products and sums in the same order, each rounded once (no fused multiply-add on the A9), so the same bits;
   only a denormal would differ (NEON flushes it to zero). Check mode folds both ways and compares.
5. **No column-group record for a native draw** (`natrecskip=1`, cmdbuf.c `on_event`; 0 off). The batcher records a
   group's first primitives so a repeat can be replayed; every native draw went through that: 220 + 56 bytes of state
   and 168 bytes of vertices copied a draw, the vertices read from where the draw's are, which for a cached run is
   natvb's GPU memory. A native draw breaks the batch before and after itself, so its record is never replayed
   (`r->grp` is read only by `prim()` for a repeat).
6. **`fillstat` opt-in** (it was on: a bounding box, four float compares a vertex, for every GS path primitive on the
   GPU thread, 49,000-63,000 a window, to print one line). `fillstat=1` brings the line back.

Nothing moved to another thread. The GS worker has the room (idle or waiting for the GPU thread 14-20 ms a picture),
and the GS path's vertex conversion (`kh1_vertex_of`, in `r_strip` / `r_prim`) could be done there: it reads only
the op's words and the pass. It was left because its share of those ops is not known (below) and it changes the
op's format for both sides; the game thread was not considered (1.6 ms a picture behind the GPU thread).

**Checked on the host** (x86 `-m32` in the kh1fast VM; the binary is this branch's, the switches set by environment;
build/rec/ in the worktree, out of Git):

- Unit tests: `natdraw_test`'s new `foldfast` (2,000 calls of 1-32 made-up matrices, both Z formats, a scale and an X
  shift: scalar, NEON and check mode give the same bytes; also built for ARM and run under qemu-arm, where the NEON form
  really runs), `primbulk_test` with the cuts off and in check mode against the defaults (the five frames' hashes the
  same; 897 keys asked for, 33 built; 0 kept states or keys differ), `batch_test`, `cmdbuf_test` (93 checks),
  `ring_test`. `tests/port_selftest.sh` does not run to its end in the VM on main either (the memory card test, and
  `dmawalk_test` no longer links: `kh1_clocksmp`); the recorder's tests were run from its lines. `tests/host/vu1_none.c`
  lacked `vu1.h` for `KH1_RB_T` (since PR 78) and would not compile: fixed here, as the recorder's tests link it.
- Traverse Town on the host (`shop_en.txt` to 10,100 with the card's save, the route PR 78 used; `KH1_HOST_NATIVE=1
  KH1_HOST_WIDE=1`, GS digests every 250 frames): **the 40 digests (state, memory, commands and passes) are the same**
  with every cut off, with the defaults, with `statememo=2 keymemo=2`, and with only `statememo=0`. Check mode: 0 of
  481,204 kept states and 0 of 4,055,992 kept keys differ from ones made fresh.
- Pictures (the GPU stand-in's hashes of the display and 3D targets, `KH1_HOST_GXM=100 KH1_HOST_GXM_HASH=1` from frame
  7,800, the defaults against every cut off): **the hashes are the same at all 23 checkpoints** (frames 7,899-10,099, both targets, 46 hashes a run; 174-250 draws and 8,800-14,400 triangles a picture).

The host run's totals (the whole route; its native draws are all Traverse Town's, ~2,280 frames):

| over the run | every cut off | the defaults |
| --- | --- | --- |
| state ops derived from their registers | 509,143 | 27,939 (481,204 from kept states: 94.5 %) |
| batch keys built | 3,882,692 | 507,639 (of 4,563,638 asked for) |
| native draws copied into a column group's record | 560,422 | 0 |
| GS path primitives given a bounding box (`fillstat`) | ~1.4 M | 0 |
| matrices folded | 5,314,901 (scalar) | 5,314,901 (the host has no NEON) |
| GS path primitive ops steady from their first primitive | 0 | 25,466 of 756,211 |

That is 9.5 matrices and ~4.2 batch keys a native draw, and 2 keys a primitive op. `primfirst` turned out small:
3.4 % of the ops. Nearly every primitive op follows a state op, a transfer or a native draw, and then its first
primitive has to open a command anyway. It stays (it costs one test an op), but it is not where the GS path's 246 ms go.

**Checked in Vita3K** (VPK 0.6.10, `tt_vita.txt`, `renderer=native fps=1 wide=1`, the defaults against `statememo=0
keymemo=0 primfirst=0 natfold=0 natrecskip=0 fillstat=1`, and `statememo=2 keymemo=2 natfold=2`; build/rec/v3k-*).
**The emulator's card has its newest save in End of the World, not Traverse Town** (the pad script walks whatever room
the save is in: `ew29.ard` here, with enemies), so these are the counts of another busy 3D scene, not of the two
stretches; Traverse Town's own counts are the host's above. Per 2 s window over frames 4,450-5,650 (50-58 pictures a
window in the emulator):

| a window | cuts off (two runs) | the defaults |
| --- | --- | --- |
| state ops / derived | 4,211-4,505 / all | 4,691 / 23 |
| batch keys built | 34,960-37,739 | 4,482 (of 52,279 asked for) |
| native draws / copied into a group's record | 6,543-7,035 / all | 6,213 / 0 |
| matrices folded | 105,822-112,396 (scalar) | 102,255 (NEON) |
| primitive ops / steady from the first | 9,325-9,940 / 0 | 10,904 / 139 |

- Check mode on the ARM code (one run to frame 7,000): **2,857,362 matrices folded both ways, 0 differ**; 191,890
  kept states and 2,212,018 batch keys, 0 differ.
- Pictures: not compared frame for frame. The emulator's runs are not the same game (the enemies that appear differ
  from run to run: `xa_ex_2420`, `2350` or `2290` + `2330` are loaded at the room's entry), and the config's `shot=`
  dumps came out the same picture at every frame in both runs (not usable in this backend). What was looked at: a run with the defaults captured from the emulator's window (build/rec/v3k-on3: the fight at frame 5,280, the pause menu at 5,880) draws the room, the three characters, the enemies, the effects and the HUD whole. Three of the first runs with the cuts on stopped showing pictures after the pad's START at 5,700 and none of four with them off did, which looked like a fault of the cuts; it is the fight (those runs met `xa_ex_2420` and did not come back to the field; the captured run with the cuts on met `2290` + `2330`, as one cuts-off run did, and went on into the menu as that one did).
- Vita3K's milliseconds are its JIT's: none is read here.

**The estimate, and its basis.** No Vita time exists for this build, so each cut is counted in the 0.5.0 log's own
windows and priced from what that log or the code gives:

| cut | what is removed a window (First District / busier view) | price | ms a window (FD / busier) |
| --- | --- | --- | --- |
| statememo | 94.5 % of 6,699 / 7,152 derivations | the Vita's `r_state` is 4.2 us an op after its timer; the kept path costs 45 % of the derived one (the ops run for ARM under qemu-arm: 2.7 against 1.2 us there) | 14 / 15 |
| keymemo | ~42,000 / ~51,000 keys (2 a primitive op, 4.2 a native draw, less one a state op), and a 220-byte state copy a textured native draw | a key is 12 % of a derived state op in the same qemu run: ~0.5 us; the copy ~0.15 us | 22 / 27 |
| natfold | 82,000 / 106,000 matrices (9.5 a native draw) at ~33 instructions for ~80 | 47 instructions at 444 MHz, 1-2 cycles each: 0.11-0.21 us (the log's fold is ~0.95 us a matrix, the rest of it the misses on what another core wrote and a chain's entry check, which stay) | 9-17 / 12-22 |
| natrecskip | 8,624 / 11,190 copies of 444 bytes | ~0.5 us from cached memory (qemu, scaled as above); more where natvb's memory is not cached for the CPU | 4 / 5 |
| fillstat | ~49,000 / ~63,500 boxes | ~45 instructions a triangle: ~0.15 us | 7 / 10 |
| primfirst | 3.4 % of 6,116 / 5,591 ops | ~3.7 us an op | <1 / <1 |
| **together** | | | **~57-65 of 740 / ~70-80 of 947** |

So about 8 % of the recording: **~1.3-1.5 ms a picture in the First District (of the GPU thread's 33.9) and ~2.2-2.5 ms
in the busier view (of 60.5)**. By "Traverse Town's waits" that is 24.2 -> ~25 pictures/s in the First District (the
game thread, 1.6 ms behind, takes over as the limit at about that point) and 16.6 -> ~17.3 in the busier view. The
qemu figures are ratios of integer and memory work measured in one process on a loaded machine (its float is
emulated in software, so nothing with float in it was priced that way); they could be off by half either way.

**What the rest is** (for the next round; the cuts above took the repeated arithmetic, not these):

- **A new command is ~15 us and there are ~17,000 a window** (native draws and the GS path's ops): `new_cmd` clears a
  544-byte command and copies the 212-byte key and the 220-byte state into it, `plain()` copies and compares the key
  twice more, the uniforms are worked out again, `sampled()` walks the targets twice. A command that keeps a pointer to
  its state's key, state and uniforms (one kept record a state, by `kh1_cmd_state`) instead of copies would cut most
  of it, but the submit (vitagl.c) reads `c->k` and `c->d` in place: a change to both sides, the submit session's too.
- **The GS path's 246 ms** is ~6,000 ops of ~10 primitives, ~40-55 us each: the op's first primitive opens a command
  (above), every vertex is converted from the GS's integers (`kh1_vertex_of`), every triangle is copied twice (the
  bulk buffer, then the ring). The conversion and the listing read only the op and the pass, so the GS worker could
  do them and hand over GPU vertices; it waits 14-20 ms a picture for the GPU thread as it is. Not done: the split of
  those 40-55 us is not known without a Vita profile (`fnprof` on the GPU thread).
- **The walk over the worker's records** (assembly, the kept lists' lookups: ~110 / ~170 ms): natjc hashes and
  compares four words of every stub of every map op each frame (~43,000-47,000 stubs a window) to find a list it found
  the frame before. The game thread's natgrid knows when a cell's stubs are unchanged; that is ggdrn's code.

**Vita runs this needs** (none done; each `tt_vita.txt frames=7000 renderer=native fps=1 wide=1 waitprof=1`, read per
stretch with `waitprof.py`, the settings alternated, two runs each):

1. VPK 0.6.10, the defaults against `statememo=0 keymemo=0 primfirst=0 natfold=0 natrecskip=0 fillstat=1`: pictures/s
   and the `rec/submit` line's recording in the First District (4,450-5,700) and the busier view (6,560-6,950);
   expected 740 -> ~680 and 947 -> ~870 ms a window.
2. The same with one switch off at a time (`natfold=0`, `keymemo=0`, `statememo=0`), for each cut's own share: the
   `recording's native draws:` fold and batcher parts, and the `recording ops:` line's `r_state`.
3. One run with `statememo=2 keymemo=2 natfold=2`: the `statememo` line must say 0 differ on the hardware's FPU too.
4. Destiny Islands (`distart=1 frames=12000`) and a fight (`fight_en.txt`), the defaults against the cuts off: no
   regression where the GPU thread is the limit for other reasons.

### 0.6.0 on the Vita: the awake test, the per-stretch baseline, the owed A/B runs (2026-11-14/15, `feat/vita-0-6-0-measure`, VPK 0.6.0)

Main at `57a4a06b` (PRs #82-#86 merged) as VPK 0.6.0, on the hardware through `tools/vita/hw_run.sh`. No code changed
in this section. Logs: `build/hw/0.6.0-*/` in the main checkout (one folder a run: `kh1.log`, `config.txt`,
`hw-run.txt`). Every run's config was the owner's config.txt plus `renderer=native fps=1 wide=1 skipscenes=0` and the
lines named below; Traverse Town is `tt_vita.txt` with `frames=7000`, Destiny Islands `distart=1 frames=12000`.
Figures are means of the watchdog's 2 s windows inside a stretch (the method reproduces 0.5.0's published figures to
0.1 pictures/s from `build/hw/main-0.5.0-tt`).

**Short answers.**

- The keep-awake thread (#82) works on the hardware: 33 minutes untouched, no suspend.
- 0.6.0 against 0.5.0 in Traverse Town: First District 22.1 -> **25.1** pictures/s, pause menu 21.6 -> **24.0**, the
  busier view 16.0 -> **18.7**, the save's room 28.9 -> 29.8 (the 30 cap), frames 3,000-7,000 21.9 -> **24.4**. Destiny
  Islands stays at the cap (30.0 from frame 6,000) with every thread doing less.
- Runs repeat to 0.1 pictures/s (three default runs: 25.1 / 25.0 / 25.1 in the First District), so a difference of
  0.3 that shows in both runs of a pair is real, and smaller ones are noise.
- Of the owed switches, only `pendlazy` (+0.6 First District, **+2.4 pause menu**) and `pendskip` (+0.2 / +0.5 / +0.5)
  move the picture rate. #83's recording cuts, `objtex` and #86's three do what they said to their thread's time and
  **do not change the picture rate** in the First District; #77's GS-ops cuts save the worker 300 ms a window and
  **cost 0.3 pictures/s**. `sndcore=1` is **+0.7 in the First District and +1.0 in the busier view**, both runs.
- `gsworker=2` (the GS ops on the game thread) does not tie: 20.3 against 25.1 in the First District, 14.2 against
  18.7 in the busier view.
- `subtime=1`: the First District's submit is the wait for the GPU (366 ms a window), then **the target uploads at a
  scene's begin (240 ms: slot capture 151, off-screen 85)**, then the draws. The per-pass lines are printed from the
  wrong rows on this build (a declaration mismatch, below); the table here is rebuilt from them.
- The console dropped off the network once, after a run had ended (below); the runs were finished the next morning.

**1. The awake test** (`build/hw/0.6.0-awake`). One run of `tt_vita.txt` with `frames=400000`, launched and then not
touched for 1,980 s (no FTP poll either: the runner's quiet time set to the whole run). The route ends near frame
7,000 and Sora stands in the First District for the other 27 minutes. Result: watchdog lines every 2 s to
1,976,392 ms (frame 75,368; 979 windows, none missing), and the power line every 5 minutes: 303, 603, 904, 1,204,
1,505 and 1,805 power ticks, **0 refused** each time. The Vita answered FTP at the end and the owner's files went
back. **Pass.** The run's first 7,000 frames give the same stretch figures as the default runs below (25.1 / 24.1 /
18.7), so a run that long does not drift either.

**2. The baseline, default switches** (three Traverse Town runs `0.6.0-tt-base-1..3`, three Destiny Islands runs
`0.6.0-di-base-1..3`; a fourth Traverse Town run nine hours later, `0.6.0-tt-base-4`, reads the same 25.1 / 24.0 /
18.7; 0.5.0's figures from `main-0.5.0-tt` / `main-0.5.0-di`; ms of a 2 s window, thread times are
the `threads:` line's run clocks):

| stretch (frames) | pictures/s 0.5.0 -> 0.6.0 | game thread | GS worker | GPU thread |
| --- | --- | --- | --- | --- |
| TT: the save's room (3,030-4,070) | 28.9 -> **29.8** | 1,263 -> 1,173 | 1,119 -> 853 | 1,620 -> 1,450 |
| TT: First District, walking (4,450-5,700) | 22.1 -> **25.1** | 1,569 -> 1,642 | 1,042 -> 869 | 1,565 -> 1,427 |
| TT: the pause menu (5,745-6,095) | 21.6 -> **24.0** | 625 -> 305 | 1,001 -> 1,063 | 650 -> 443 |
| TT: First District, the busier view (6,560-6,950) | 16.0 -> **18.7** | 1,645 -> 1,783 | 1,122 -> 921 | 1,729 -> 1,644 |
| TT: frames 3,000-7,000 | 21.9 -> **24.4** | 1,311 -> 1,278 | 1,015 -> 872 | 1,366 -> 1,218 |
| DI: frames 4,000-12,000 | 29.3 -> 29.3 | 1,291 -> 1,190 | 810 -> 685 | 1,306 -> 1,189 |
| DI: frames 6,000-12,000 | 30.0 -> 30.0 | 1,384 -> 1,275 | 833 -> 707 | 1,372 -> 1,261 |

Destiny Islands' 4,000-6,000 holds the room's load and reads 27.5 (0.5.0: 27.3); from 6,000 it is at the cap.

Where each thread's window goes in 0.6.0 (defaults; the `split:`, `rec/submit`, `gpu:` and `gs worker` lines):

| ms of a 2 s window | save's room | First District | pause menu | busier view | DI 6k-12k |
| --- | --- | --- | --- | --- | --- |
| game: DMA walks | 634 | 559 | 179 | 863 | 590 |
| game: its own code ("the rest") | 656 | 1,246 | 132 | 1,056 | 784 |
| game: waiting for the GS worker | 83 | 192 | 1,686 | 79 | 0 |
| game: vblank wait | 624 | 0 | 0 | 0 | 623 |
| GS worker: busy (its waits in it) | 965 | 1,986 | 2,003 | 1,972 | 465 |
| of that, waiting for the GPU thread | 144 | 1,050 | 916 | 966 | 0 |
| GPU thread: recording / submit | 572 / 853 | 797 / 1,199 | 298 / 1,700 | 964 / 1,035 | 400 / 628 |
| of the submit, waiting for the GPU | 57 | **407** | **1,521** | 140 | 4 |

**What limits each stretch now.**

- **The save's room and Destiny Islands: nothing.** Both sit at the 30 cap with the game waiting 620 ms of each
  2,000 for the vblank (0.5.0: 288 in the room).
- **First District, walking (25.1): the GPU thread together with the GPU.** The GPU thread's window is full
  (recording 797 + submit 1,199 = 1,996), the GS worker spends half its window waiting for it and the game waits 192
  for the worker. But 407 ms of that submit is now the wait at the frame's start for the GPU to finish the picture
  before (0.5.0: 2 ms). A picture's 39.8 ms is 31.7 ms of the thread's CPU work and 8.1 ms of waiting for the GPU.
  The A/B runs show what that means: #83's cuts take 91 ms a window off the recording and the wait for the GPU drops
  by 85 with them off, at the same 25.1 pictures/s. So in this stretch cutting the GPU thread's CPU work alone no
  longer buys pictures; the GPU's own time (gpu-fill's subject) has to come down with it.
- **The pause menu (24.0): the GPU itself**, as in 0.5.0. 1,521 of each 2,000 ms is the wait at the frame's start;
  the three threads' run clocks add up to 1,811 of 6,000. `pendlazy` is what took it from 21.7 to 24.0.
- **The busier view (18.7): the game thread, with the GPU thread right behind it.** The game's own work is 1,919 of
  2,000 (walks 863, code 1,056) and it waits 79; its run clock reads 1,783 because the sound's threads take the rest
  of its core. A picture's 53.5 ms is 51.3 ms of game work. The GPU thread does 1,859 of CPU work and waits 140 for
  the GPU. `sndcore=1` (below) is +1.0 here by giving the game thread its core back.

**3. The A/B runs** (same VPK, one line or group off against the defaults, two runs each; the default's column is
the mean of its three runs; pictures/s for each run):

| off against the defaults | First District | pause menu | busier view | 3,000-7,000 | what it moves (First District unless said) |
| --- | --- | --- | --- | --- | --- |
| *defaults* | 25.1 / 25.0 / 25.1 | 24.0 / 24.0 / 24.1 | 18.7 / 18.6 / 18.7 | 24.4 / 24.4 / 24.3 | |
| #83 `statememo keymemo natfold natrecskip primfirst` =0 | 25.1 / 25.1 | 24.0 / 24.1 | 18.2 / 18.5 | 24.2 / 24.3 | recording 797 -> 888 (busier view 964 -> 1,049); the wait for the GPU 407 -> 322 |
| #84 `pendlazy=0` | 24.5 / 24.6 | **21.7 / 21.6** | 18.6 / 18.6 | 23.6 / 23.6 | menu: 210 ms of CPU-written target uploads come back (0 with it on), GPU thread 443 -> 598 |
| #81 `pendskip=0` | 24.9 / 24.9 | 23.5 / 23.5 | 18.2 / 18.2 | 24.0 / 24.0 | GPU thread 1,427 -> 1,531 (busier view 1,644 -> 1,717) |
| #85 `objtex=0` | 25.1 / 25.2 | 24.1 / 24.1 | 18.5 / 18.2 | 24.2 / 24.2 | GS worker 869 -> 929 (busier view 921 -> 1,087) |
| #86 `pppref ldback qwake` =0 | 25.0 / 25.2 | 24.1 / 24.1 | 18.5 / 18.6 | 24.2 / 24.3 | game thread 1,642 -> 1,688 (menu 305 -> 644); the worker's ring 1.9 -> 10.1 MiB a window; `ldgen` 55 -> 73 ms, large uploads 9 -> 22 |
| #77 `cluthash clutlazy cpblk srchash kbpages` =0 | **25.4 / 25.4** | 24.0 / 24.0 | **19.0 / 19.1** | 24.5 / 24.5 | GS worker 869 -> 1,177; the game's wait for the worker 192 -> 109 |
| `sndcore=1` (not a switch off: the default is 3) | **25.8 / 25.7** | 24.1 / 24.1 | **19.7 / 19.6** | 24.8 / 24.8 | recording 797 -> 726; the worker's wait for the GPU thread 1,050 -> 817 |
| `gsworker=2` (not a switch off: the default is 1) | **20.3 / 20.2** | 24.1 / 24.2 | **14.2 / 14.1** | 21.0 / 21.0 | game thread 1,642 -> 1,939 (walks 572 -> 836); GPU thread 1,426 -> 1,337, no wait for the GPU |

Read plainly, one PR at a time:

- **#83, the recording cuts: real on the thread, within noise as pictures.** The recording is 91 ms a window
  cheaper in the First District and 85 in the busier view (the PR expected 60 and 77). The First District's picture
  rate is the same to 0.1 in both runs, because the saved time went into the wait for the GPU (above). The busier
  view reads +0.3 (18.35 off against 18.67 on) with the two off runs 0.3 apart: within noise.
- **#84, `pendlazy`: real.** +0.55 in the First District, **+2.4 in the pause menu** (both runs to 0.1), nothing in
  the busier view. On Destiny Islands (two runs) the picture rate is at the cap either way; with it off the submit
  is 628 -> 673 ms and the wait for the GPU 4 -> 43 from frame 6,000, and 603 -> 1,020 / 142 -> 516 in the room's
  load (4,000-6,000).
- **#81, `pendskip`: small and real.** +0.2 First District, +0.5 pause menu, +0.5 busier view, the same in both
  runs; the GPU thread does 70-100 ms a window less with it. Destiny Islands (two runs): the cap either way, GPU
  thread 1,261 -> 1,323 with it off, submit 628 -> 761.
- **#85, `objtex`: real on the worker, within noise as pictures.** The GS worker does 60 ms a window less in the
  First District and 166 less in the busier view; the picture rate is the same in the First District and +0.3 in
  the busier view with the off runs 0.3 apart. The worker is not the limit in either stretch (it waits 1,000 ms a
  window for the GPU thread), so that is the expected result. `objtex=0` under `gsworker=2`, where it should show
  as pictures, is not run.
- **#86, `pppref ldback qwake`: real on the game thread, within noise as pictures.** The game thread does 46 ms a
  window less in the First District and 339 less in the pause menu (where the GPU is the limit), and the bytes into
  the worker's ring fall from 10.1 to 1.9 MiB a window (the PR expected 9.0 -> ~2.1). Pictures: 25.1 against
  25.0 / 25.2. The one-at-a-time runs and the `waitprof=1` pair for `qwake` are not run.
- **#77, the GS-ops cuts: they cost pictures.** With the five off the worker's run clock is 308 ms a window higher
  (869 -> 1,177), as the PR measured, but the picture rate is **0.3 higher in the First District and 0.35 higher in
  the busier view**, in both runs and outside the 0.1 spread. With the cuts on, the game waits 192 ms a window for
  the worker; with them off, 109. The cuts defer work (`clutlazy`, `kbpages`: copies that wait for a reader) and the
  log does not say which of the five makes the game wait longer; that needs the five one at a time with
  `waitprof=1`. The worker's time is not the limit here, so nothing is gained for it today.
- **`sndcore=1`: real, the largest of the set outside the pause menu.** By default (`sndcore=3`) the system core is
  not granted on this console and the sound's ticking and mixing threads float over cores 0-2 (`mask 70000` in the
  `threads:` line; ~445 ms a window). `sndcore=1` pins them to the GS worker's core, which has room (869 of 2,000):
  +0.65 in the First District, +1.0 in the busier view, +0.4 over 3,000-7,000, nothing in the pause menu, the two
  runs within 0.1. It is the only switch here that helps the busier view, where the game thread is the limit.

- **`gsworker=2`: does not tie, by a wide margin.** #77 asked whether the inline path now ties the worker in
  Traverse Town. It does not: 20.3 against 25.1 in the First District and 14.2 against 18.7 in the busier view, both
  runs within 0.1. The game thread is full (1,939 and 1,949 of 2,000, the DMA walks 836 and 1,058) while the GPU
  thread never waits for the GPU. Only the pause menu, which the GPU limits, is the same (24.1). The worker stays.

**4. `subtime=1`** (`0.6.0-tt-subtime`, one run). Its cost: 24.3 against 25.1 in the First District and 18.0 against
18.7 in the busier view, nothing in the pause menu. The `submit steps` line (ms of a 2 s window, steps of 5 ms and
more):

| step | First District | busier view | pause menu |
| --- | --- | --- | --- |
| frame-start wait (for the GPU) | 366 | 148 | 1,493 |
| begin: target uploads | **240** | **216** | 2 |
| draw: native GL draw | 73 | 99 | 11 |
| draw: matrices | 57 | 84 | 12 |
| the call list | 61 | 72 | 16 |
| vertex copy | 50 | 55 | 13 |
| end: flush | 48 | 56 | 13 |
| draw: uniforms | 36 | 45 | 9 |
| draw: a scene's first GL draw | 34 | 34 | 10 |
| target upload: block list | 30 | 28 | 37 |
| the other draw steps (checks, pipeline state, attributes, program, texture bind, ring GL draw) | 94 | 116 | 34 |
| programs op, other ops, texture: bind and palette | 48 | 56 | 11 |
| all steps | 1,146 | 1,021 | 1,663 |

**The per-pass lines are wrong in this build, and rebuilt here.** `host/vita/main.c` declares
`kh1_vita_stp_us[9][40]`; `host/vita/vitagl.c` defines it `[9][ST_N]` with `ST_N` = 31. The watchdog therefore reads
row *q*'s step *k* at `q*40+k` of an array laid out `q*31+k`: only the `display` line is right, the others carry
other passes' values under the wrong names, and `pass CLUT pass` / `pass other` print the totals and the counts that
follow the array in memory. The per-pass *counts* (scenes, draws, vertices, uploads) are declared correctly and are
right. Since each printed value is a known cell of the real array, the table can be put back (`q*40+k` -> pass
`(q*40+k)/31`, step `(q*40+k)%31`), less the cells no line prints (9 of every 40):

| pass (ms of a 2 s window) | First District | busier view | what is in it | cells not printed |
| --- | --- | --- | --- | --- |
| display | 21 | 15 | draws 10, end 9 | none |
| 3D | 96 + its draws | 106 + its draws | texture ops 16, other ops 16, target upload 15, end 15, programs 12, begin 7 | **every `draw:` step but ring GL draw** (about 240 ms of the totals line belongs here) |
| slot capture | 177 | 149 | **begin 151** (the target uploads), draws 14, end 11 | ring GL draw, programs, other ops |
| off-screen | 135 | 155 | **begin 85**, draws 32, end 13 | the frame-start steps (not this pass's) |
| outside a scene | 489 | 287 | frame-start wait 366, the call list 61, vertex copy 50, target upload 12 | the draw steps (not this pass's) |
| recovered / the totals line | 919 / 1,146 | 712 / 1,021 | | |

So of the First District's submit (1,199 ms a window), 366 is waiting for the GPU, 240 is writing uploads into the
slot-capture and off-screen targets when their scenes begin (4.9 ms a picture, in 356 begins a window), and about
330 is the 3D pass with its 10,600 draws. The uploads at begin are the largest CPU item left in the submit.

**Two things that went wrong on the console.**

- One start hung (`0.6.0-tt-pendskip0-2-starthang`): the log ends after the `clocks:` line, before vitaGL's context
  line, and stays there for 900 s. The console answered FTP throughout, the runner stopped the app and put the files
  back, and the same run started normally seven minutes later. One start in 30; not a suspend. It is a hang in or
  before vitaGL's start, 2 s after the previous run's app was killed, and nothing more is known about it.
- The console dropped off the network once, **after a run had ended, not during play**. Run 22
  (`0.6.0-di-pendlazy0-2`, launched 00:35 after about three hours of back-to-back runs) gave no FTP answer when the
  runner first asked at 00:41 and no ping afterwards, so the owner's files stayed set aside until the console was
  woken at 08:07 (`hw_run.sh --restore`, config.txt compared byte for byte). The run's log, fetched then, is whole:
  12,000 frames, `frames: stop` at 219 s, the awake line at its start, no crash dump. So the game had stopped (and
  with it the power ticks) about 140 s before the runner's first poll, which waits 360 s whatever the run's length.
  The five Destiny Islands runs before it had the same idle gap and survived, so the log cannot say whether this
  was a suspend with nothing ticking or the battery. Either way it is the runner's quiet time, not `awake=1`: a
  run that ends early leaves the console idle and untouched until the poll.

**What this leaves for the port** (measured basis in brackets):

1. `sndcore=1` as the default when the system core is not granted (+0.7 / +1.0; the worker's core has 1,100 ms a
   window free). It wants one run on a fight and on Destiny Islands first.
2. The First District is now GPU-thread-plus-GPU: the next CPU cut on the GPU thread there has to be paired with
   less GPU work a picture (fill), or it turns into waiting (#83's result).
3. The busier view is the game thread: 51.3 ms of its own work a picture, 863 of each 2,000 in the DMA walks.
4. #77's five cuts one at a time with `waitprof=1`, to find the one that makes the game wait for the worker, and
   then either fix it or turn it off (+0.3).
5. The uploads into targets at a scene's begin: 240 ms a window in the First District's submit, the largest CPU
   step left there (slot capture 151, off-screen 85).
6. The per-pass table's declaration (`kh1_vita_stp_us[9][40]` in main.c against `[9][ST_N]`), so the next
   `subtime=1` log needs no rebuilding.
7. The runner: poll for `frames: stop` from the run's expected end, not after a fixed 360 s, so a short run does not
   leave the console idle with the owner's files set aside.
8. The runs still owed: `objtex=0` under `gsworker=2`, #86's one-at-a-time runs and `qwake`'s `waitprof=1` pair,
   #83's one-at-a-time and check-mode runs, a fight route for any of them.

### The GPU's fill: the pause menu's background kept, the frame copy's shader (2026-11-14, `feat/gpu-fill-2`, VPK 0.6.81, config.txt `bgkeep=`, `fragcut=`; host `KH1_HOST_BGKEEP`, `KH1_HOST_FRAGCUT`)

"Traverse Town's waits" left one stretch whose limit is the GPU itself: the pause menu over the First District, 21.7
pictures/s with the GPU thread asleep 30.9 ms of each 46 waiting for the GPU to finish the picture before. This
section counts what the GPU is given in a picture there and in the busier view, pixel by pixel, removes what can go
without changing the picture, and says what the count rules out. **Nothing here was run on the Vita** (another
session has the console): the pixel counts and the picture checks are the host's GPU stand-in's, Vita3K ran the
build, and the gain is an estimate whose basis is given.

**The count** (step 1). `fillstat=` adds up bounding boxes of the GS path's primitives for the whole frame: no pass,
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

**Vita runs this needs** (none done; `tt_vita.txt frames=7000 renderer=native fps=1 wide=1 waitprof=1`, the settings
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

### What is already native and needs no track

- The main ELF's game code: 6,982 of 6,988 functions matched. The other 6 are checked: the four the port compiles
  from drafts agree with the original in tools/host/draftcheck.py, func_00110618 runs from view.c (viewcheck.py), and
  sceGsDefDispEnv is not run off the PS2 ("The main ELF's last six functions" above).
- The sound driver (translated at build time, stage 8) and the SPU2 mix in C and NEON.
- VU1 programs with no native form yet are covered by stages 2 and 3. P9 and P21, the two the translator left to the
  interpreter, translate since 2026-11-11 and neither runs on VU1 in the port ("VU1: the last programs").

## Where that should end

If the estimates hold: the game thread near 0.8-1.0 s per 2.4 s window (the game's own code and a little 2D
walk), the GS worker gone, the GPU thread near 1.2-1.5 s with static buffers and batching, sound on the freed
core. That is a steady 30 pictures/s in the Dive with roughly a third of each core spare, which is the room
busier scenes (Traverse Town, battles with many skinned enemies) will need. 60 is not the goal: in rooms the
game paces itself to two fields a frame (`D_002BBE0C` = 1, renderer-spec 4.15). Its time step scales with the
fields passed, so a 60 fps mod (that interval 0 in rooms) is possible in principle once there is that much
headroom, but whether the game's logic behaves at half the step is untested; it is not part of this plan.

| Stage | Main thread helped | Expected gain (per 2.4 s) | Size |
|---|---|---|---|
| 0 Baseline | (measurement) | none | small |
| 1 Static buffers, batching | GPU thread | −0.4 to −0.8 s | one thread |
| 2 Renderer B's rest | game (lit rooms) | −0.1 to −0.3 s | one thread |
| 3 Renderer A's rest | game (fogged rooms) | −0.1 to −0.4 s | one thread, parallel with 2 |
| 4 Textures from source | GS worker | −0.3 to −0.6 s | one thread |
| 5 Renderer B as native calls | game, GS worker | −0.4 to −0.7 s | one to two threads |
| 6 Renderer A as native calls, fast 2D walk | game | −0.3 to −0.5 s | one thread |
| 7 GS worker retired | game (no waits), a free core | ~−0.4 s of waiting | one thread |
| 8 Sound native | sound threads | about half their time | one thread |
| 9 NEON game math | game | −0.1 to −0.2 s | one thread |

Stages 2 / 3 and 8 can run alongside the others. Stage 1 waits for stage 0's numbers; 5 and 6 build on 1's
cache; 7 needs 4-6.

## Hard parts (be direct)

- **Draw order**: the draw list's key order is the painter's order (renderer-spec 4.2). Native calls in stages
  5-6 must record into the same place in the frame as the chain would have; batching (stage 1) only joins
  consecutive draws with the same state.
- **Things that read VU memory or GS memory back**: native-renderer.md lists what `nd_*` leaves unwritten; a
  native call skips VU memory entirely, so any later reader of it must be found first (the check modes above are
  for this). The same for GS memory in stage 4.
- **The overlays' programs** (gb.x / wm.x's five Gummi programs) are not in the speed stages: they come with track
  A ("Beyond speed" above) once the Gummi ship runs natively, and follow stage 3's pattern then.
- **Sound exactness**: steps 1-2 of stage 8 keep the output identical or within an LSB; NGS would not.
