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
the local replay. Hardware coverage and FPS results for the user's heavy
view remain to be measured.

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

### Stage 0: the baseline after the three PRs (small, first)

- One Vita run with all three merged: the per-thread table, `gputime=1` once and once without, the `vu1:` and
  `native renderer:` lines, the sound line's short buffers.
- One census of what is left: each VU1 program's runs and time, the walk's split (tags / unpack / DIRECT / ring),
  the GS worker's parts, the GPU thread's split (recording / frame jobs / GPU waits). Also a short run of Destiny
  Islands (dive_en.txt past 77,000), which uses programs the Dive does not (P2 / P3's fog and UV scroll, P12 / P14
  lit models).
- **Gain**: none. **Why first**: picks the order of stages 1-3 from measurements, not these estimates.
- **Tested by**: the log itself; nothing in code changes beyond log lines.

**The log lines for it (2026-10-31, host/vita/main.c's watchdog, every 2 s)**, added to what the log already had:

- `vu1 programs:` now lists every program over 1 ms, not the top four.
- `walk split:` the DMA walks' time by channel (VIF0, VIF1, GIF) and their sends; of VIF1, the time its data words
  take into VU memory (dmawalk.c `vif1_feed`: UNPACK, MPG, STROW..., the programs they start not counted); the ops
  and KiB the game thread copied into the GS worker's ring (gsqueue.c `kh1_gsq_puts`, `kh1_gsq_put_bytes_n`).
  VIF1's time less the feed and the `vu1:` line is the walk itself (tags, VIF codes, DIRECT's skim).
- `threads:` each port thread's CPU time in the window from the kernel's run clock (the game, the GS worker, the
  GPU thread, the three sound threads, the watchdog), the core it last ran on, its affinity mask, its priority and
  how often it was preempted. Unlike the busy counters this does not count time another thread took from it, so the
  GPU thread and the sound threads sharing a core shows as the GPU thread's busy time above its run time and its
  preemptions.

**The host's split (2026-10-31, the stage 5 / 6 thread; callgrind, game thread only, renderer=native, GSQ / GPUQ / RECQ
on, en.iso, dive_en.txt, the host's trace prints and per-send GS syncs removed)**: frames 5000-5060, ~1.0 G
instructions: P12's translated program ~730 M, P2 ~50 M, nd_0 62 M, unpack 55 M, the rest of the walk (vif_word, the
skim, the ring's put, dma_walk) ~25 M. Frames 7000-7060, ~0.33 G: nd_13 113 M (11.5 K instructions a run, ~270 a
vertex, in line with the Vita's ~1.3 us a vertex), unpack and vif1_data ~40 M, the rest of the walk ~15 M. So with the
native programs on, the walk's own tag / VIF / ring work is under 10 % of the game thread; the costs are the unpack
into VU memory, the nd_* parse and P12. On the Vita P12 runs as hand-written NEON (vita-build.md "P12 as
hand-written C"), so the host's translated count overstates it there: the Vita's `vu1 programs:` line decides
whether stage 2 (P12 on the GPU) moves up.

**The run**: the stage 0 VPK, config.txt `pad=ux0:data/kh1/dive_en.txt`, `renderer=native`, `latewait=0`,
`frames=8000`, the rest default (sndprio -4, recframe 1); then the same with `gputime=1`. Frames 5000-8000 of the
first log fill the table at the top of this file.

### Stage 0's result (2026-11-01, Shay's Vita, the stage 0 VPK, renderer=native, dive_en.txt)

15 watchdog windows over Dive frames 5144-7683, scaled to 2.4 s (the windows were ~5.1 s, not 2: the watchdog, on
core 2 at the game's priority, is starved). **17.7 pictures/s** (35.5 frames/s): no better than before the three
steps, because every core is full.

| Thread (run clock) | ms per 2.4 s | Where it goes |
|---|---|---|
| GPU thread | **1,946** | the recording 1,790 (the frame op's passes, now here, 614 of it) |
| GS worker | **1,829** | **w_native 800**, uploads 1,305 in all (w_block 491, w_load 313, w_qwords 274, w_load_big 227), w_gpu_frame 200 (152 of it waiting for the GPU thread), w_kick 70 |
| Game | **1,763** | DMA walks 1,168 (VIF1 1,206 with the ring waits: VU1 programs 368, the feed into VU memory 372, the rest ~470; GIF 112), the game's code ~700, waiting for the worker 295, large uploads 137 |
| Sound (3 threads) | **1,736** | ticks (the IOP interpreter) 918, mix 750, output 68; ~3.5 M IOP instructions a second, 10-13 voices |

The three cores have 7.2 s per 2.4 s; the threads took ~7.3 s (the run clocks are read at slightly different
moments). Worker op addresses were mapped with this build's symbols (the log's addresses are 0x6a001 above
out/vita/kh1.elf's).

What it changes in the order:

1. **Sound is a quarter of all CPU.** With sndprio=-4 its threads run above the game's on any core, so they take
   ~1.7 s per 2.4 s from the other three: about one core. The plan's estimate (the Dive has 3 voices) was wrong:
   with the room's SEs fixed (2026-10-30) the Dive plays 10-13. Stage 8 moves to the front (a thread is already
   on it).
2. **w_native is the worker's biggest op** (800 ms): per native record the GIF tag's PRE, the draw counted in gsmem,
   and the recorder's copy of the payload (pipes.c `nat_hook`). Next after sound: hand native payloads to the GPU
   thread directly, with the worker doing only the register and draw-count bookkeeping in bulk (part of stage 7,
   pulled ahead; it touches stage 5's hand-off, so the same thread or one right after it).
3. **Uploads** (1.3 s on the worker): stage 4.
4. **The GPU thread** (full at 1.9 s, mostly the recording): stage 1.
5. Stages 2 / 3 can wait in the Dive: P12 is 19 ms a window here, P1 / P2 ~55 between them. VU1 time is now
   P0's parse 162 and P13's 153.

### After stage 0: w_native on the worker (2026-11-01, host-measured)

A host profile of the GS worker (callgrind `--separate-threads=yes` on the gxmcheck binary, renderer=native, trace 5,
GSQ / GPUQ / RECQ, en.iso, dive_en.txt) puts w_native at 22 M of the worker's 527 M instructions over frames
5000-5060 and 83 M of 586 M over 7000-7060 (Sora, P13): 4-14 %, where the Vita's log has it at ~44 % of the worker
(800 of 1,829 ms). The uploads (kh1_gsmem_image ~280-380 M) lead on x86. So on the A9 w_native costs ~3x its
instruction share: ~43 us a gsq op, ~3.6 us a record, ~520 x86 instructions a record. The likely reason is the
recording queue: nat_rec put every record as its own kh1_recq_put, and each put does sequentially consistent
atomic loads and stores (a `dmb` each on ARM, which waits for the core's pending stores), where x86's are plain
loads.

**First cut (pipes.c `span_flush`, config.txt `natspan=1`, the default)**: a payload's records are contiguous, so
nat_rec now extends one span and puts it as one r_nat_rec op at the payload's end (or before any other op of the
native path: r_nat_mats, the op's end). r_nat_rec already took several records at once, so the GPU thread's side
is unchanged. `natspan=0` (host `KH1_HOST_NATSPAN=0`) puts each record as before. Host: the Dive to frame 7500 at
trace 5 with renderer=native, all 60 GPU picture hashes (KH1_HOST_GXM=250, KH1_HOST_GXM_HASH=1) identical with
natspan 0 and 1; over 7000-7060 w_native 83 M -> 71 M, the worker's kh1_recq_put 16 M -> 8 M. **Not yet measured on
a Vita**: the `gs worker ops:` line's w_native time (the address of `w_native` in out/vita/kh1.elf + the log's
offset) with natspan=1 against natspan=0. If it barely moves, the cost is elsewhere (the payload's cache misses
crossing cores, or kh1_gs_native's per-record bookkeeping) and the next step is handing payloads by reference.

### Native payloads by reference (2026-11-01, config.txt `natref=1` / `natbulk=1`, host-measured)

Stage 0's Vita log had w_native at 785 ms per 2.4 s with natspan=0 and 734 with natspan=1, so the span cut barely
moved it. Two changes, both on by default, both off with `natref=0` (the A/B switch):

- **The payload by reference** (dmawalk.c `path1_draw` / `w_native_ref`, gsqueue.c `kh1_pool_*`, pipes.c `r_nat_ref`).
  Before, a payload was copied three times: the game thread into the GS worker's ring, the worker its records into
  the recording queue, the GPU thread those into its op (`nat_op`). Now the game thread writes it once into a 4 MiB
  pool (a ring of qwords, the gsq's kind: one writer, freed in order) and puts the worker a one-qword reference
  (address, qwords, the pool position after it). The worker reads only what it needs (the header, the matrices for
  the join checks, each record's first qword) and puts each span of records to the recording queue as another
  one-qword reference; r_nat_ref on the GPU thread reads the records in place (r_nat_rec, as before) and frees the
  pool up to the payload's end. The free rides on the payload's last span; a payload whose records all went earlier
  holds its free until the next span, or until the worker goes idle (gsqueue.c `kh1_gsq_idle_hook`). **The
  deadlock the plan thread warned of**: the game thread waits for pool room only after publishing the gsq, and with
  the pool on the worker publishes the recording queue before it sleeps, so a free never sits unpublished while the
  game waits. tests/host/gsqueue_test.c runs that pipeline through a 64 KiB pool (20,000 payloads up to 1,024
  qwords, ~450 waits for room). r_nat_open / r_nat_mats still copy the header and matrices by value (small, and the
  op can outlive the payload), and the GPU thread still assembles `nat_op` (its own copy, same as before).
- **The GS bookkeeping in bulk** (gsregs.c `kh1_gs_native_run(d, bulk)` / `gs_native_n`): the records of a payload
  up to a PRE that writes another PRIM are counted with one gs_find and one kh1_gsmem_draw_n (kicks and triangles
  summed). A PRE that writes the PRIM in force changes nothing a count reads (set() keeps the draw; the vertex
  queue is emptied either way), and kh1_gsmem_draw_n's repeat calls only count, so the counts and marks are the
  same. The hook (nat_rec) still sees every record with its PRIM. `natbulk=0` (host `KH1_HOST_NATBULK=0`) counts
  each record with natref=1; natref=0 always does.

Records' lengths go through natdraw.h's `KH1_NAT_REC_QW(r)` (the skinning thread's 3-qword vertices change only the
macro's body).

**Checked (host)**: the Dive to frame 7000 on en.iso (dive_en.txt, `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1
KH1_HOST_GSQ_CHECK=50 KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1
KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1`, the gxmcheck binary): all 140 GS digests and 280 GPU target hashes identical
with `KH1_HOST_NATREF=0`, `=1`, and `=1 KH1_HOST_NATBULK=0 KH1_HOST_NATPOOL=262144` (a 256 KiB pool, so it
wraps often). After #207 (natskin) the same with `KH1_HOST_NATSKIN=1`: natref 0 and 1
identical there too. tests/port_selftest.sh passes. **Worker profile** (callgrind as above, trace 5, frames 7000-7060, thread 3):

| | natref=0 | natref=1 |
|---|---|---|
| the worker | 575 M | 549 M |
| w_native (w_native_ref) | 72.0 M | 45.1 M |
| kh1_gs_native (gs_native_n) | 26.8 M | 4.2 M |
| span puts (copies into the recording queue) | 4.1 M | 1.5 M |
| nat_rec | 30.3 M | 30.3 M (24.8 M of it prim_state: the state op and the texture lookup, once an op) |

On the Vita the bigger part should be memory, not instructions: the worker no longer reads every byte of each
payload (written on the game's core) or writes it again into the recording queue (~25 MB a window, the
estimate in vita-build.md). **Vita (Shay, 2026-11-01, PR #208's first VPK, before #207; dive_en.txt, watchdog windows over frames 5000-7700
scaled to 2.4 s)**:

| | natref=0 | natref=1 |
|---|---|---|
| pictures/s | 18.5 | 19.1 |
| w_native / w_native_ref | 754 ms | 568 ms |
| the GS worker thread's run time | 1,804 ms | 1,412 ms |
| the GPU thread's run time / its recording | 1,967 / 2,001 ms | 1,692 / 2,153 ms |
| the worker's frame op waiting for the GPU thread | 167 ms | 292 ms |
| waiting for pool room | - | 0 ms |

(The two logs' op addresses sit 0x1 and 0x39001 above out/vita/kh1.elf's: map each log by its own w_block /
w_gpu_frame.) The worker is no longer the limit: it lost ~0.4 s a window and now waits more for the GPU thread,
whose recording fills its core. So the frame rate moved only ~3 %; the next gain is on the GPU thread (stage 1, and
the 'Cut GPU thread recording cost' thread). **Next on the worker's native path**:
prim_state's texture lookup per op (~25 M here), then stage 4's uploads.

### Native payloads straight to the GPU thread (2026-11-02, config.txt `natdirect=1`, host-measured)

The Vita's fight log of 9a95cf9 (frame 10,444, a 2.12 s window, renderer=native) had the GS worker saturated: 2,094 ms
busy, the game waiting 512 ms for it. Its two biggest ops, mapped with this build's symbols (dmawalk.o compiled with
vitasdk's flags: the log's `81134f79` is `w_native_ref` at dmawalk.o + 0x2d8, so the log's base for that file is
0x81134ca0): **`w_block` 853 ms** (6,357 calls: the GIF channel's and DIRECT's blocks, gif_block on stream 0) and
**`w_native_ref` 565 ms** (15,546 calls, ~36 us a native run). The rest: w_load 188, w_qwords (0x6f0) 152, the frame op
123, w_load_big 95, w_path1 (0x254) 38, w_send (0x30) 12, w_xshift / w_xstretch (0x1c / 0x24) 6 each, w_kick (0xb84) 8.

On x86 (callgrind, the same fight, frames 10,400-10,460 on the host's gxmcheck binary) w_native_ref is only ~6 % of the
worker's instructions, so on the A9 its cost is mostly memory, not instructions: the worker read each payload's header,
matrices (the join checks) and every record's first qword, all written on the game thread's core, then copied the header
and matrices into the recording queue for each op it opened, and put three ops a run.

**What natdirect does** (dmawalk.c `nat_sum` / `w_native_dir`, gsregs.c `kh1_gs_native_sum`, pipes.c `nat_direct` /
`r_nat_dir` / `r_nat_dend`):

- **The game thread sums up each payload as it hands it over** (path1_take, path1_draw): the vertices, the triangles, the
  PRIM the first record's PRE writes, the records and the program, read from the records it has just written (still in
  its cache). The summary rides in the GS queue's op beside the reference (two qwords a payload).
- **The worker reads none of the payload** when its records are all drawn in one PRIM (the first record's PRE, or none,
  and every later PRE the same PRIM): one PRIM write and one gs_native_n from the summary, which are exactly the bulk
  path's writes and counts for such a payload. It keeps only what decides a join without the payload's bytes: the PRIM
  and GS state generation the GPU thread's open op was drawn in. When either changed (or the worker's own op is open) it
  ends the op first (nat_flush, as nat_rec would have); the state op goes as before (prim_state, a no-op on a join); then
  one recording op with the payload's reference.
- **The GPU thread does nat_hook's and nat_rec's work for it** (r_nat_dir): P0's join (same header and matrix), P13's
  (same header, its matrices added), an op opened at the first record that fits, ended where a record would not fit and
  at the payload's end unless it is P0's or P13's; then it frees the pool up to the payload's end. It read every record
  already (r_nat_rec), and now reads the header and matrices from the pool instead of from the recording queue's copy.
- **nat_flush ends an op the GPU thread may hold** (r_nat_dend) before any other recording op, as it ends the worker's own.
- A payload with a PRIM change among its records goes natref's way (w_native_ref's body). In the Dive and its fights
  there are none: 1,325,562 payloads to frame 12,000, all direct.

One case is not op-for-op the same: a P13 run whose header joins the open op but whose PRIM or GS state changed. natref
added its matrices to the old op and then ended it (an op with matrices no vertex uses); natdirect ends it first. The
pictures cannot differ (the unused matrices draw nothing), and the host's hashes did not.

**Checked (host, en.iso, dive_en.txt, gxmcheck binary, `KH1_HOST_TRACE=5 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1
KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_NATCHAIN=1 KH1_HOST_CD=go`, to frame 12,000,
through the fights the Vita log measured)**: all 96 GPU target hashes (KH1_HOST_GXM=250, KH1_HOST_GXM_HASH=1) identical
with main (9a95cf9) and with natdirect, also with `KH1_HOST_NATPOOL=262144` (a 256 KiB pool that wraps often); the 240 GS
digests at trace 2 (`KH1_HOST_GSQ_CHECK=50`) identical; the same native run, triangle and join counts.
`natdirect=0` (host `KH1_HOST_NATDIRECT=0`) is natref's path, unchanged.

**w_block, the 853 ms op.** In the host's fight the blocks carry the 3D target slot's texture streams: 11 T8 uploads of
128 x 128 (16 KiB, BITBLTBUF 0x3600, bw 4) and their 11 CLUTs (16 x 16 CT32 at 0x3700) a picture, one texture after
another through the same slot, so the same-bytes skip (kh1_gsmem_image_same) never matches. On x86 the decode
(kh1_gsmem_image) and the compares are half the worker, but on the Vita band_t8 stores a block with NEON, so ~180 KiB a
picture should cost a few ms, not 850. The VPK's new `gs blocks:` line measures it: the IMAGE pieces' time, KiB and skips
inside the worker's blocks and kicks, against w_block's total. If the images are small there, the rest of w_block is
the GS path's register and vertex packets (gif_qword, gs_kick), and the next step is counting those, not the uploads.

**Vita (Shay, 2026-11-02, the natdirect VPK, defaults, dive_en.txt to frame 29,218; ops mapped at +0x7b001 over
out/vita/kh1.elf)**: no errors; 4,295,310 payloads direct, none read by the worker. This build also has the C sound
driver back (sound ticks ~220-280 ms a window, was ~780), so the frame rates below are both changes together; no
natdirect=0 run was made.

| Stretch (frames) | 9a95cf9 | natdirect VPK |
|---|---|---|
| Fight, 10,092-11,544 (frame 10,444 / 10,460 for the ops) | 17-18 heaviest, 22-29 typical | 27-30 |
| w_native_ref / w_native_dir at that frame | 565 ms, 15,546 runs (36 us a run) | 307 ms, 15,986 runs (19 us a run) |
| Fights 18,000-23,000 (26b3b0b's 13 pictures/s ones) | (not reached) | a steady 22-23 |

In the 18,000-23,000 fights the worker is the limit again: ~2.1 s busy, the game waiting ~770 ms a window, **w_block
~1,000 ms of it, but the `gs blocks:` line puts the IMAGE pieces at only ~180 ms (~11.5 MiB, ~1,400 pieces, ~300
skipped)**. So ~800 ms of w_block is the GS path's register and vertex packets (gif_qword, gs_kick, the A+D writes),
not uploads: the next worker target. w_native_dir's remaining ~19 us a run (prim_state, the recording queue's put,
nat_flush, the op's two clock reads) is the second. In the 10,000-11,500 fight the GPU thread is the limit instead
(1.84 s run clock; the worker's frame op waits ~535 ms for it). Frames 17,300-17,700 run at ~13 with the worker idle
(the game thread at ~1.9-2.0 s): a game-thread stretch, not this path's.

**Measured before that run**: the `gs worker ops:` line's w_native_dir (dmawalk.o's address of it, from this build)
against w_native_ref with `natdirect=0` (in the natdirect VPK's out/vita/kh1.elf: w_native_dir 0x810dd144, w_native_ref
0x810dd0c4, w_block 0x810ddac4; map the log by its w_block, the offset differs per run), the GPU thread's run clock (it does the joins now), and the fight windows'
pictures/s. Expected (estimate): most of w_native_ref's ~0.55 s off the worker, ~0.1 s more on the GPU thread.

### The GS worker's packets by sender, and repeated CLUT loads (2026-11-02, config.txt `clutskip=1`, host-measured)

The natdirect VPK's fights (frames 18,000-23,000) left w_block at ~1,000 ms of the worker's ~2.1 s window with its
IMAGE pieces at only ~180 ms. This change measures the rest by sender and cuts the largest non-image cost the host shows.

**What is counted (dmawalk.c `KH1DmaSender`, `kh1_dma_senders_take`).** PlatDmaSend (plat_null.c) and
kh1_dma_gif_direct store their return address in `kh1_dma_sender` before the walk; gs_block hands it to the worker in
w_block's second argument, and the worker adds each block's time (kh1_vu1_clock, two reads a w_block, ~5,800 a window)
and its qwords by kind to that sender's slot: GIF tags, PACKED register qwords (vertices and the rest but A+D), A+D
writes, REGLIST registers, IMAGE qwords. The Vita prints the eight slowest each window as
`gs senders (w_block by the send's caller): ADDR N ms (blocks, K qw: tags, K packed, K A+D, K reglist, K image), ...`;
the addresses map with out/vita/kh1.elf's symbols at the same offset as the `gs worker ops:` line's (in the VPK built on main 45eecda,
w_block is 0x810ddc60, w_native_dir 0x810dd264; func_0015ff78 0x81065734, func_00237018 0x8102c780, func_00106b18
0x8102a1dc). The host prints the same with `KH1_HOST_SENDERS=FROM:TO KH1_HOST_CLOCK=1` (`addr2line -f -e` the binary).

**Host, frames 18,000-21,000 (en.iso, dive_en.txt, the gxmcheck binary, x86 times):**

| Sender (the send's caller) | worker ms | blocks | what the blocks carry |
|---|---|---|---|
| func_0015ff78 (mdlgs.c: the models' texture streams) | 780 | 137,170 | 35.5 M qwords, 34.9 M of them IMAGE, 466 K A+D (the transfer registers) |
| func_00237018 (gspkt.c: the HUD's and effects' packet sender, 72 callers) | 341 | 19,811 | 604 K PACKED, 462 K A+D (TEX0 / TEX2 with CLUT loads, sprites), 77,840 tags |
| func_00106b18 (dmapool.c's pool send) | 84 | 8,612 | 294 K PACKED, 284 K REGLIST, 34 K A+D |
| func_00242c08 (gauge.c) | 38 | 5,685 | 946 K IMAGE |
| func_001274c8 (shadow.c) | 24 | 9,088 | 125 K A+D |

func_00237018 is a wrapper, so its line is the 72 HUD / effect callers together; the host's call graph splits them.

**Where the non-image part goes (host callgrind, `--separate-threads=yes`, instrumentation on at frame 18,000 for 300
frames; the GS worker 2,657 M instructions):** w_block 925 M, of it the images 720 M (kh1_gsmem_image and the
same-bytes compare) and gif_qword 216 M. Of gif_qword: **TEX0 / TEX2 writes 131 M** (kh1_gsmem_tex0: the CLUT load,
then pipes.c on_clut: the conversion, the palette cache, a recording op, a native op's end, a texture lookup after),
vertex kicks 87 M (gs_kick and the recorder's prim op). w_native_dir 212 M: nat_direct 152 M, **130 M of it prim_state**,
almost all its texture lookups (kh1_texcache_get 163 M in all, 108 M of it decoding the 3,617 textures that changed);
kh1_gs_native_sum 55 M. 935,045 CLUT loads to frame 21,000, about half with the TEX0 and TEXA of the load before.

**clutskip (pipes.c on_clut).** A load is left out when it has the last load's TEX0 and TEXA, its entries are the
same conversion (gsmem.c's id, which changes when the CLUT's words do), the palette cache answers the slot the
recorder still has bound with nothing to fill, the CLUT's corners are not in pages a draw marked (the GPU's pixels,
which the model does not hold), and no palette op, upload or frame op came since. Such a load binds nothing new, so
its clut command (a batch break and a transfer command on the GPU thread), the native op's end before it and the
texture lookup it would set off are not sent. 0 (host `KH1_HOST_CLUTSKIP=0`) sends every load as before.
Also nat_direct calls prim_state only when it has work (a state change, or a texture lookup pending).

**Checked (host, en.iso, dive_en.txt to frame 21,000, the gxmcheck binary, `KH1_HOST_TRACE=5 KH1_HOST_GSQ=1
KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_NATCHAIN=1
KH1_HOST_CD=go KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`)**: all 168 GPU target hashes (84 pictures, display and 3D target)
identical with main (ae76225); 167,282 of the 935,045 CLUT loads left out; GXM draws 2,032,690 -> 1,893,921 (-7 %), GPU
vertices -8 % (the native joins a CLUT command no longer ends); make test passes.

**The Vita's new lines, to read from the next fight log**: `gs senders` (which code the ~800 ms of non-image w_block
belongs to on the A9; the host's x86 split is not the Vita's: images are 78 % of w_block here and ~18 % there), and
`gs worker's CLUT loads (clutskip=1): N, N of them repeats left out, N ms; texture lookups: N, N decoded, N ms` (the
worker's CLUT loads and prim_state's texture lookups, the host's main costs of the non-image packets and of
w_native_dir). If the lookups' decodes are most of w_native_dir's ~19 us a run on the Vita, the next cut is the
texture from its upload's source bytes (stage 4) rather than a second unswizzle out of GS memory.

**Vita A/B (2026-11-02, Shay's Vita, unattended over vitacompanion with tools/vita/hw_run.sh, the merged VPK on main
45eecda, `renderer=native frames=23000 pad=dive_en.txt`, clutskip=1 then 0)**: both runs reached frame 23,000 and
stopped cleanly (each left one psp2core dump at the exit: a data abort in the kh1_gpu thread inside SceGxm during
teardown, the same kind the natvbjoin run left at its frames= exit; not this change's); fixed 2026-11-05 by main.c's kh1_vita_quit: the GS worker, recorder and GPU thread
finish their queues, then sceGxmFinish and sceGxmDisplayQueueFinish, before sceKernelExitProcess). Frames 18,000-23,000: 25.5 / 25.4
pictures/s. The last window (frame ~22,900):

| | clutskip=1 | clutskip=0 |
|---|---|---|
| gs worker busy; the game's wait for it | 2,110 ms; 107 ms (20 waits) | 2,070 ms; 163 ms (27 waits) |
| gs blocks: blocks, qwords; images' pieces, KiB, ms | 4,628, 682 K; 1,197, 10,156, 142 | 4,593, 670 K; 1,175, 9,995, 147 |
| top sender (the texture streams) | 198 ms, 3,032 blocks, 672 K qw (657 K image) | 202 ms, 2,936 blocks, 651 K qw (638 K image) |
| CLUT loads: all, left out, ms | 4,659, 1,189, 59 | 4,575, 0, 57 |
| texture lookups: all, decoded, ms | **2,770, 0, 243** | **3,819, 0, 229** |

So on the hardware clutskip leaves ~25 % of the loads out but saves no measurable time (the loads cost ~13 us each);
it stays on (fewer draws on the host, no cost seen). In these unattended runs the worker's blocks are light (the game
waits ~0.1-0.16 s for the worker, not the hand-played fight's ~0.77 s), so the ~800 ms of non-image w_block that log
showed was not reproduced. The clear finding is **the texture lookups: ~240 ms a window, none of them decoding**, i.e.
~60-90 us a lookup spent on the stamp and target scans (tex_scan over the texture's pages) and the cache's search, set
off by every upload and CLUT load (tex_look). That is the next cut: no lookup after an upload or load whose pages miss
the bound texture's and CLUT's, and a cheaper hit path.

### Texture lookups by page lists (2026-11-02, config.txt `texskip=1`, host `KH1_HOST_TEXSKIP`)

The clutskip A/B above showed ~240 ms a window of texture lookups on the Vita with none decoding (~60-90 us each),
set off by every upload and every CLUT load (pipes.c `tex_look`), most of them finding the texture they found last
time. Two cuts, both on the GS worker (host/null/pipes.c, host/null/gsmem.c):

- **The stamp and target from a page list (gsmem.c `tex_pages`).** `tex_scan` answered a texture smaller than a page,
  or one whose pages name two targets, by a `kh1_gsmem_addr` a block (a 256 x 256 T8 is 256 calls), and its memo
  goes stale on every upload (`marks` moves). Now each TEX0 layout's pages are listed once, in the block walk's order
  (each page where its first block falls), up to 64 pages, 64 layouts kept by a hash of TEX0's layout bits; the stamp
  is the newest of their `page_seq` and the target the first listed page with drawn bits, which is the walk's answer
  (the first block in a drawn page lies in the first drawn page of the list). A list hangs on the layout only, so it
  never goes stale. Over 64 pages the walk runs as before.
- **No lookup that would find the last one's answer (pipes.c `tex_lookup`).** When the TEX0, stamp and target are
  the last lookup's of this frame, `kh1_texcache_get` would hit the same entry (nothing else touches the cache in
  between) and the texture op would bind the slot the recorder already has (cmdbuf.c `kh1_cmd_texture`: no decode, no
  batch break), so neither runs, and no native op is ended for it. The palette half (the draw's CLUT entries against
  the bound slot) runs only after a CLUT load or a state change (`pal_look`): the CLUT buffer and the bound slot
  change nowhere else. A frame op starts both afresh (the first lookup marks its entries the frame's).
  `texskip=0` (host `KH1_HOST_TEXSKIP=0`) looks every time as before; the page lists stay on either way.

The Vita's lookups line now reads `texture lookups (texskip=1): N, N the last one's texture, N decoded, N ms`, and
the host prints `texskip=1: N texture lookups, N of them the last one's texture, N decoded` at the end.

**Expectation on the Vita.** The GS packet thread's hardware fight run (main 3157883b) has the GPU thread (~1.8 s a
window) and the game thread (~1.65 s) busier than the GS worker (~1.4 s), with the game waiting only 0-100 ms for the
worker, and the lookups at ~220 ms a window. So this frees worker time (the lookups line should drop most of its ms)
without necessarily raising pictures/s by itself.

**Checked (host, en.iso, dive_en.txt to frame 21,000, the gxmcheck binary, the clutskip section's environment, on the
Mac in a colima VM with qemu-i386 8.2)**: all 168 GPU target hashes identical with main (3157883b).

**Vita A/B (2026-11-03, Shay's Vita, tools/vita/hw_run.sh, `renderer=native frames=23000 pad=dive_en.txt`, both with
the black-Dive sinf/cosf fix of main 50d21c96; the branch's build also timed each step of a lookup)**: both reached
frame 23,000 and stopped cleanly. Means over the last 42 windows:

| | main | texskip=1 |
|---|---|---|
| texture lookups a window; ms; us each | 4,344; 603; 139 | 4,092 (~37 % the last one's texture); 544; 133 |
| gs worker busy; the game's wait for it | 2,002 ms; 700 ms | 1,968 ms; 849 ms |
| pictures/s, frames 18,000-23,000 | 19.4 | 18.9 (one run each: noise) |

With the fix the Dive draws its real scene and the lookups cost ~600 ms a window (the earlier ~240 ms was the collapsed
picture's). The page lists took the stamp and target to **5 ms** a window and the repeats save ~60 ms, but
**`kh1_texcache_get` is ~508 ms of the 544**: the time is in the cache on a stamp miss (the texture's pages' stamps
moved, so it reads the pages' raw words, `kh1_gsmem_tex_raw`'s 8 KiB a page copied and compared, and on a miss there
hashes the texels), not in the scans; the op is 8 ms and the palette check 18 ms. That is the next cut: keep the
raw words' check from copying (compare in place, or a per-page content id gsmem.c keeps as it stores), or key the
entries by the upload's source as stage 4 plans.
**A scripted fight on the hardware (2026-11-02, Shay's Vita, the merged VPK on main 3157883b, tools/vita/hw_run.sh with
tests/host/pads/fight_en.txt `renderer=native frames=24000`)**: fight_en.txt is dive_en.txt with the Shadows (12,700-17,990)
played like a person fights: the left stick round the four ways every 15 frames, CIRCLE 3 frames in every 5, CROSS once
a cycle. The log's addresses are this ELF's symbols + 0x68000. Per ~2.2 s window in the fight (frame ~15,000):

| | fight (13,000-18,000) | after (18,000-24,000) |
|---|---|---|
| pictures/s | 21.6 | 25.5 |
| threads: gpu / game / gs worker | 1,750-1,840 / 1,630-1,730 / 1,380-1,480 ms | 1,940-2,035 / 1,750-1,830 / 1,610-1,690 ms |
| the game's wait for the worker | 0-100 ms | 80-220 ms |
| worker ops | w_qwords 328-381, w_load 283-415, w_load_big 231-388, w_native_dir 253-308, w_block 194-276, w_kick ~70 | w_qwords 455-497, w_load 350-371, w_block 304-344, w_native_dir ~280 |
| top senders | func_0015ff78 (texture streams) 139-177 ms, ~600 K image qw; func_00237018 (HUD / effects) 18-24 ms | 200-230 ms; 22-29 ms |
| texture lookups | ~2,500, none decoded, ~215-230 ms | ~2,800, none decoded, ~250-260 ms |

So the HUD's and effects' packets (func_00237018) are ~25 ms a window on the A9, not the ~800 ms of non-image w_block the
hand-played log suggested; the stage 6 fast 2D path has little to take from the worker. The worker's ~1.2 s of texture
work (uploads, PATH2 image qwords, the stream's image blocks, the lookups) is stage 4's, but in this fight the worker is
no longer the limit: the GPU thread is the busiest thread and the game waits little for the worker.

### Uploads into targets a whole block at a time (2026-11-03, config.txt `pendfast=1`, host `KH1_HOST_PENDFAST`)

The fight's GPU frame spent ~400 ms a ~2.2 s window outside its timed parts. The new `uploads into targets written by the
CPU` line (gxm.c pend_write, waits left out) found it: ~420-520 ms a window, ~90 % of it the frame start's flush, about
620 blocks a frame into the slot capture and the off-screen buffer, every one with all 64 words written. Each went in
as 64 single-word stores at scattered pixels. `pendfast=1` writes such a block (whole, inside the target) as 8 rows of
8 pixels, each row put together and stored as one 32-byte run; `pendfast=0` keeps the word-by-word writes.

**Checked (host, the gxmcheck binary, dive_en.txt to frame 5,250, one binary with KH1_HOST_PENDFAST 0 and 1)**: all 42
GPU target hashes identical; `KH1_HOST_PENDCHECK=1` compared 1.2 M whole blocks with the word-by-word placement, 0
pixels differ. **Vita A/B (Shay's Vita, fight_en.txt to frame 18,000, the fight's 53 windows, main + the sinf / cosf
fix)**: the writes 422 -> 298 ms a window, pictures/s 20.5 -> 20.8 (within the noise), the GPU thread 1,622 -> 1,598 ms.
A third of the cost, not most of it: the stores into CDRAM were not the whole price (the GS-word reads and pixel
conversions remain). It stays on.

### Joined cached draws need 32-bit index fetching (2026-11-03, fixes natvbjoin on the Vita)

With the sinf / cosf fix the 3D came back and Sora drew triangles across the screen in fights on the Vita
(`natvbjoin=0` and `natvb=0` clean, renderer=gs clean). Every vertex program was made with
`SCE_GXM_INDEX_SOURCE_INDEX_16BIT` ("values must be lower than 64000"), and natvbjoin's joined draws use 32-bit indices
into all of natvb's memory: past 65,535 the GPU kept the low 16 bits and read another entry's vertex, with that entry's
matrix slot (a zeroed gap slot of the join: w 0, a triangle across the screen). The host's GPU stand-in read all 32
bits, so the gxmcheck hashes of natvbjoin's PR never showed it. Now each native variant also gets a program with
32-bit fetching (gxm.c `vp32`), bound for a joined draw **before** its default uniform reserve (the reserve is the
bound program's; binding after it left the joined parts with no matrices: Sora missing pieces, the pedestals' weapons
gone). The stand-in drops the high bits of a 16-bit-fetching program's indices as the Vita does, so a host run catches
this kind of bug. `natvbcheck=1` (host `KH1_HOST_NATVBCHECK=1`) checks each cached run's matrix indices against its home
and each joined draw as it is submitted (index range, matrix range, zeroed matrix).

Checked on the Vita (fight_en.txt to frame 18,000, natvbcheck=1, screenshots at pictures 7,900-8,500): 546 K joins, 81 M
indices checked, 0 bad; Sora and the weapons right in every picture, and by eye through the fight.

### Texture stamp misses by content versions (2026-11-03, config.txt `texver=1`, host `KH1_HOST_TEXVER`)

The section above left `kh1_texcache_get` at ~508 ms a window on the Vita, all of it on a stamp miss: no decodes, and
every miss a raw hit (`kh1_gsmem_tex_raw` copying the texture's pages, 8 KiB each, then compared with the entry's).
**Why the stamps move on unchanged textures**: a page's `page_seq` also moves when `draw_into` marks it as a render
target's (the Dive draws into pages its textures share), and an upload of the same bytes afterwards clears the drawn
bits without changing a byte, so the texture's stamp is newer but its words are the same. Two cuts
(host/null/gsmem.c, host/port/texcache.c):

- **A content version a page (gsmem.c `page_ver`, `kh1_gsmem_tex_ver`).** `STORED` (every store into a page, which
  every path that changes a byte goes through: the pixel stores, the bulk upload loops, the sprites' `st32`) sets the
  page's version to `ver_now`; a draw's mark does not. `kh1_gsmem_tex_ver` gives the newest version of the texture's
  pages (by `tex_pages`' list) and moves `ver_now` on, so any store after a read leaves a version newer than the read
  saw. A reset gives every page a new version. Each cache entry keeps the version it was last seen at; on a stamp miss
  an entry of the layout at the same version is a hit with no word read (`ver_hits`).
- **The raw words compared in place (`kh1_gsmem_tex_raw_same`).** When the version moved (a store reached a page,
  maybe with the same bytes, or another texture in a shared page changed), each entry of the layout's kept words are
  compared with the pages where they lie, a page at a time with `kh1_bytes_same`; the pages are copied only for an
  entry that keeps them (a hash hit or a decode).

`texver=0` (host `KH1_HOST_TEXVER=0`) is the old path. The Vita prints `texture cache (texver=N): lookups, stamp hits,
version hits, raw hits, hashed hits, decodes` a window; the host prints the same at the end (with `KH1_HOST_CLOCK=1`,
beside the texskip line), and with
`KH1_HOST_TEXVERCHECK=1` compares every version hit's pages with the entry's words (`checked wrong`).
tests/host/texcache_test.c runs a third cache with both on beside the others: the same answers on every case.

**Checked (host, en.iso, dive_en.txt to frame 21,000, the gxmcheck binary, the clutskip section's environment, in
the kh1fast colima VM)**: all 178 `kh1-gxm` lines (the GPU target hashes) identical with `KH1_HOST_TEXVER=0` and `=1`.

**Vita A/B (2026-11-03, Shay's Vita, one build, tools/vita/hw_run.sh `renderer=native frames=23000
pad=dive_en.txt texver=0|1`)**: both reached frame 23,000 and stopped cleanly. Means over the last 42 windows:

| | texver=0 | texver=1 |
|---|---|---|
| texture lookups a window; ms | 4,803; 608 | 5,115; 355 |
| cache stamp misses: version hits; raw hits | 0; 1,281 | 376; 975 |
| gs worker busy; game; GPU thread | 1,714; 1,462; 1,770 ms | 1,532; 1,462; 1,843 ms |
| pictures/s, frames 18,000-23,000 | 22.1 | 23.2 (one run each) |

So ~250 ms a window off the worker. About a quarter of the misses are now version hits; the rest still move their
version (a store reached one of the pages), and those are cheaper by the copy. The GPU thread is the limit again.
Next for the lookups: find which stores move the versions of the raw-hit textures (likely same-byte stores through
`wr32`, which calls `st32` whatever the bytes, or a neighbour texture in a shared page), or block-granular versions.

### Texture stamp misses by content hashes (2026-11-03, config.txt `texver=2`, the default)

The section above left ~3/4 of the stamp misses as raw hits. Measured in Vita3K (fight_en.txt, `renderer=native`,
frames to 14,000, means over the last 40 windows), the two guesses above turned out not to be the cause:

| build | version hits | raw hits | signature hits | lookups' µs each (Vita3K) |
|---|---|---|---|---|
| PR #225 (`texver=1`) | 45 | 969 | - | 22.4 |
| + same bytes keep the version | 45 | 968 | - | 21.3 |
| + 256-byte block versions | 54 | 990 | - | 15.8 |
| + block content hashes (`texver=2`) | ~440 | ~120 | ~1,800 | 7.6 |

(The last row's windows are longer, so its counts are higher; the µs column is per texskip lookup.) A raw hit with
block versions means the texture's own blocks held other bytes between two lookups and then its bytes again: the
fight streams textures through the same blocks, one and back again. So no version can catch it, but a content hash
can. Three changes (host/null/gsmem.c, host/port/texcache.c):

- **Stores of the same bits keep the version** (`st32_was`, `put_at`'s 16/8/4-bit forms): they still mark the
  page for the snapshot and `wr_pg` (`TOUCHED`), but not `page_ver`.
- **Block versions** (`blk_ver[16384]`, one per 256 bytes; `STORED(b)` takes the block number): a texture over at
  most `TB_MAX` (128) blocks gets its version, and its raw words (`kh1_gsmem_tex_raw` / `_raw_same`) from its own
  blocks (`tex_blocks`, a list cached per layout like `tex_pages`), so a neighbour's upload into the same page
  neither moves it nor fails its compare, and the compare reads only its blocks. Larger textures keep the page form.
- **Block content hashes** (`blk_h0` / `blk_h1`, valid while `blk_hok[b]`; any store that changes a byte clears
  it): 4 lanes of `h = rotl((h ^ w) * k, 15)` over the block's 64 words in memory order, folded to 64 bits. The
  NEON block uploads (`band_t8`, `band_c32`) hash each vector as they store it, so a streamed texture's blocks are
  hashed for nearly nothing. Other stores leave the hash for `kh1_gsmem_tex_sig`, which hashes such a block when it
  is next asked (`blocks hashed at a lookup`, ~3,100 a window in the fight). The texture's signature is the blocks'
  hashes chained in list order (64 bits). The cache (`KH1TexSig`, `sig_hits`) tries it after the version and before
  the raw compare. An entry of the layout with the same signature is a hit with no word read.

`texver=1` is the previous section's path, now with block versions; `texver=0` is the old one. The Vita and the host
lines print `signature hits` and `blocks hashed at a lookup`. `KH1_HOST_TEXVERCHECK=1` also compares every signature
hit's words with the entry's (`checked wrong`). A hash collision would show a wrong texture, at odds of ~2^-64 a
compare. A hash that differs between the NEON and scalar forms would only cost hits: tests/host/gsfast_test.c (the
`up` runs under qemu-arm too) checks that a 32 x 32 texture's signature is the same with the block uploads on and off.
tests/host/texcache_test.c runs a fourth cache with signatures, and the slot 0x3600's picture coming back after
another is a signature hit.

**Vita A/B (2026-11-03, Shay's Vita, one build, tools/vita/hw_run.sh `renderer=native frames=14000
pad=fight_en.txt texver=1|2`, means over frames 9,000-14,000 with ~/vita-tools/kh1-winavg.py)**: both reached frame
14,000 and stopped cleanly.

| | texver=1 | texver=2 |
|---|---|---|
| cache stamp misses (last window): version; signature; raw hits | 72; -; 892 | 401; 1,337; 98 |
| texture lookups a window: ms; µs each (last 40 windows) | 214; 78 | 117; 40 |
| gs worker thread; busy; GPU thread (ms a window) | 1,483; 1,765; 1,650 | 1,446; 1,742; 1,677 |
| pictures/s | 25.4 | 25.2 |

So the lookups lose ~100 ms a window (45%), well short of the ~0.3 s hoped for. The worker's totals move by only
25-40 ms (one run each, so that's within noise). Pictures/s don't move because the GPU thread is the limit. What's
left in the lookups is ~2,500 blocks hashed at a lookup a window: stores outside the NEON block uploads (the T8 row
runs, T4, the sprites). Hashing those as they're stored, as `band_*` does, is the next cut. Host check (en.iso,
dive_en.txt to 21,000, gxmcheck, `KH1_HOST_TEXVERCHECK=1`): all 168 GPU target hashes are the same as main's.
`0 checked wrong`. 135,523 of main's 156,527 raw hits are signature hits. Only the mock's draw counts differ
(a texture hit on another entry with the same bytes splits or joins a batch differently).

### Stage 1: the GPU thread's per-vertex work (static vertex buffers and batching)

The native renderer's stage 5 and P0's caching note, pulled ahead because the GPU thread becomes the limit.

- **Static vertex buffers**: renderer A's map chains do not change between frames (native-renderer.md stage 3).
  Cache each native batch's triangle list and vertices in GPU memory keyed by the chain's source address and a
  hash of its records; a frame then uploads only matrices. The same for renderer B's rigid models (P11 / P18 /
  P10's records are the model's own data) and P13's skinned meshes (only the bone palette changes).
- **Batching**: native runs with the same pipeline, texture and blend state joined into one draw (the per-vertex
  matrix index already allows it), so the recording makes a few dozen GXM calls a frame, not one a run.
- **Gain**: GPU thread −0.4 to −0.8 s (the native share of recording and payload conversion); fewer draws on the
  SGX. **Risk**: a cache keyed wrong draws a stale mesh: the key includes the record hash, and `natcache=0` turns
  it off.
- **Tested by**: `KH1_HOST_NATCHECK` with the cache on (each cached batch compared with a fresh parse every N
  frames), gxmcheck pictures of the Dive identical with `natcache=0` and `=1`, the GPU thread's line on a Vita.

**First cut (2026-11-01, config.txt `recfast=1`, the default; `recfast=0` / host `KH1_HOST_RECFAST=0` the old code)**.
Before static buffers, the two biggest plain costs the host profile showed on the GPU thread (callgrind
`--separate-threads=yes`, gxmcheck binary without KH1_HOST_GXM so the mock rasteriser stays out, renderer=native,
VU1 / VU1TR / VU1NAT on, trace 5, GSQ / GPUQ / RECQ, en.iso, dive_en.txt; the env must include `KH1_HOST_VU1=1`, or
the Dive has no 3D and the profile is empty):

- **The frame op's passes** (Vita: ~550 ms of the GPU thread's ~2.8 s in a 3.2 s window): over frames 7000-7060
  kh1_cmd_frame and its callees took ~50 M instructions, **38 M of it cmd_swap**: hoist (2026-10-31) moved a pass's
  commands with three reversals of whole KH1Cmds (each with its KH1DrawState) and bubbled each of G's uploads down
  one swap at a time. Now cmdbuf.c `cmd_rot` rotates through a scratch copy (memcpy / memmove, each command moved once
  or twice) and the uploads are partitioned in one pass. Same command order: **50 M -> 12 M**.
- **The native triangles** (natdraw.c, ~half the recording ops' instructions: put / put0 three times a strip vertex,
  once for each triangle it is in): now each vertex is converted once into a scratch array and the triangles are
  32-byte copies of it. On x86 this barely moves (39.9 M -> 39.1 M at 7000, 33.6 M -> 32.2 M at 5000: a struct copy is
  not much cheaper than put there); on the A9 a copy is two ldm / stm pairs against put's float and byte stores, so
  the Vita log decides whether it is worth keeping.

Checked: all 60 GPU picture hashes (KH1_HOST_GXM=250, KH1_HOST_GXM_HASH=1, to frame 7500, KH1_HOST_WIDE=1) identical
with the change and without; make test passes. **Not yet measured on a Vita**: the `gs worker's frame op:` line's "the
passes on the GPU thread" and the `recording:` line, recfast=1 against recfast=0. Expected: the passes ~0.3 s lower per
2.4 s if the A9 spends what x86 does in the swaps.

**The Vita's A/B (2026-11-01, Shay's Vita, the recfast VPK, renderer=native, dive_en.txt, watchdog windows inside
frames 5000-8000, scaled to 2.4 s)**:

| | recfast=0 | recfast=1 |
|---|---|---|
| pictures/s | 20.1 | **21.3** |
| the frame op's passes on the GPU thread | 635 ms | **119 ms** |
| recording on the GPU thread (the passes and the GPU frame in it) | 1,985 | 1,867 |
| GS worker (run clock) | 1,670 | 2,097 |
| game (run clock) | 1,495 | 1,874 |

The passes lost ~0.5 s, more than x86's share predicted. The recording total fell less, because with frames coming
faster the GPU frame's submit (554 -> 849 ms) and the worker and game threads each do more work a second: the GS
worker (~2.1 s) is now the busiest thread again. The watchdog's windows were 5.9 s long with recfast=0 and 3.6 s with
1 (it shares core 2 with the GPU thread). Both runs were played by hand, so ~6 % is about the noise floor; the passes'
drop is far outside it. Next on this thread, by the Vita's `gpu parts:` line: the vertex
copy (~150 ms per 2.4 s: gxm.c memcpys the recorder's whole vertex slot into GPU memory each frame; recording into
GPU-mapped memory needs the empty frames' early return to wait for the GPU before the slot is reused) and the
uploads into targets (pend_flush, outside the parts' timers).

**Batching (2026-11-01, config.txt `natjoin=1`, the default; `natjoin=0` / host `KH1_HOST_NATJOIN=0` a draw a run)**.
The Vita's fight log (build 26b3b0b) had the GPU thread at 65 ms a picture, 57 of it recording, with 492 draws a picture
against the early Dive's 162: each native run was its own draw command (cmdbuf.c `native` broke the batch before and
after it). Now cmdbuf.c `nat_join` appends a run to the native draw before it when that is the list's last command with
the same batch key (pipelines, uniforms, sampler, TEX0, target, scissor), texture entry and palette slot, cull mode and
vertex kind (plain / skinned), the two runs' matrices fit u_m (KH1_NAT_MATS, 32) and both rings' heads are still just
after the command's vertices and matrices. The run's vertices and folded matrices go on the end, its vertices' matrix
indices (pad[0], or a skinned vertex's mi / mi2) moved past the command's earlier matrices: the same triangles in the
same order, in one sceGxmDraw, without new_cmd's uniform block, sampled() lookup or batch bookkeeping for the run. A
transfer, CLUT load or texture upload between two runs is a command of its own, so it ends the join, and a texture bind
without one changes r->tslot, which is checked.

Checked (host, en.iso, dive_en.txt to frame 9000, the gxmcheck binary, `KH1_HOST_TRACE=5 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1
KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`): all 72 GPU
target hashes (36 pictures, display and 3D target) identical with natjoin 0 and 1. GXM draws over the run 612,111 ->
438,963 (-28 %), GXM calls 1,829,870 -> 1,483,574 (-19 %); in the Dive's 3D stretch (frames 4500-8999) the mock's draws a
picture roughly halve (e.g. frame 5999 201 -> 98, 7999 187 -> 95). Of 387,759 native runs, 173,148 joined the draw
before; of the rest 125,925 came after another command (a transfer, CLUT or texture command, or a non-native draw),
88,686 found no room (mostly the 32-matrix limit), none had another state, cull mode or vertex kind. tests/host/cmdbuf_test.c
"natjoin" (5 checks): two runs in one draw with the second's indices moved, a cull change, a transfer and the 32-matrix
limit each ending a join, natjoin=0 a draw a run.

**Not yet measured on a Vita**: the `native renderer:` line's new "N of the draws joined into the one before", and the
`gpu thread` / recording lines with natjoin=1 against natjoin=0, ideally in a fight. Expected (estimate): the GPU thread's
per-draw cost (two default uniform buffer reserves, the uniform copies, the stream and the draw, gxmrec.c's ops) cut by
the ~30-50 % fewer draws, 12-18 ms a picture in fights if the 492 draws cost what the plan assumed.

Next steps the counts suggest: u_m past 32 matrices (u_m[256]: the "no room" runs, if the Vita's shader compiler and
the default uniform buffer take it), and the commands that come between native runs (the 126 K "after another command";
a frame's command list, pipes.c's dump, names them).

**Static vertex buffers: not done, and why.** The plan keyed a cached batch by the record's hash. On the GPU thread a
run's conversion (natdraw.c with recfast: each strip vertex converted once, its triangles 32-byte copies) reads each
record word once, which is what hashing it would cost, and a hit would still copy the cached triangles into the vertex
ring (gxm.c then copies the whole slot into GPU memory). So a CPU-side cache keyed by a hash saves almost nothing. The
cache pays only when it skips both the read and the copy: a key that does not read the records (their address in the
game's memory, which the "Read P18/P0 records straight from the chain" thread is making available; the pool's copies
have no stable address) and a draw that reads persistent GPU memory instead of the ring (gxm.c's stream from a cached
block, which a joined draw cannot mix). That is the follow-up once records come straight from the chain.

### Static vertex buffers by the records' address (2026-11-02, config.txt `natvb=2`, the default)

Built on natchain (records read from the chain's own words, so a run's records have an EE address) and natdirect (a
payload reaches the GPU thread whole). Code: natdraw.h / natdraw.c `kh1_natvb_*` (the cache), vu1_draw.h `nb_hit` and
the natvb branches of `nd_18` / `nd_10` (the game thread), pipes.c `r_native`'s KH1_NAT_VB branch and cmdbuf.c
`kh1_cmd_native_vb` (the GPU thread), gxm.c (the indexed draw, the GPU memory and the fence).

**What is cached.** Renderer B's runs of P18, P11 and P10 whose records natchain reads from one held unpack. Key: the
unpack's words' address and length in qwords, the program, and the run's colour (vf01), F (vi12) and the two flags
(every vertex ADC, the cull bit) since those are baked into the GPU vertices. An entry holds, in GPU memory, each strip
vertex once (natdraw.c's `put`: the same 32-byte KH1GpuVert the uncached path makes, P11's lin bit in mi) and the
triangles kh1_nat_tris would list, as 16-bit indices into them; and on the CPU, the stub records a hit sends and the
matrix plan: each payload matrix either the stream's qword (renderer-spec 2.3: `func_0015fd20` rewrites the op 0
records' matrices in place every frame) or the slot register the run read, plus the slots' last loads.

**A hit** (the entry is there and the stream's words outside the matrix records' bodies hash as they did when it was
made) hands over: the header, one 2-qword `KH1_NAT_VB` record a strip (its first qword as before, so natdirect's
summary, the GS worker's counts and the PRIM are unchanged; then the entry's vertices, the strip's first index, its index
count, a sequence number) and the matrices read from the stream and the registers. The game thread does not parse or
write vertices; the pool gets ~2 qwords a strip instead of 1 + 2 a vertex; the GPU thread folds the matrices and records
one draw command whose vertices and indices are the entry's (`KH1Cmd.xv` / `xi`), with nothing copied into the vertex
ring; gxm.c draws it with `sceGxmDraw(..., U16, xi, n)` from the entry's vertices. The slot registers are left as the
parse would leave them. A miss parses as before; an entry is made the second time the same key and words are seen (a
colour that changes every frame makes none).

**Words changed in place.** `natvb=1` hashes every qword of the stream but the matrix bodies on every hit (4 lanes,
about one multiply a word; on the Vita that costs as much as the parse, see below); `natvb=2`, the default, hashes one
qword in 8 (a rewrite that misses those qwords would go unseen; the Vita logs saw no rewrite at all); a hash that
differs drops the entry. Host `KH1_HOST_NATVB=3` also parses every hit and
compares its matrices, header, slot loads and expanded triangles with the entry's (`hits differed from their parse` in
the host's last lines).

**Memory and reuse.** 16 MiB (config `natvbmb=`) of GPU-mapped uncached memory on the Vita (malloc on the host) and 2 MiB
of CPU memory, both rings in allocation order. The oldest entry goes first, and only once no frame still to be drawn
names it: each hit's sequence number goes into its frame's command list (`KH1CmdRec.xseq`), and gxm.c, after
`sceGxmFinish` at the next frame's start, publishes the previous frame's highest number (`kh1_natvb_done`). An entry
still in flight is taken out of the lookup instead (its number stops growing) and that allocation is skipped. Without a
GPU renderer (the plain host) the frame op publishes at the frame's end.

**Draws.** A cached run is one draw of its own: it does not join the native draw before it (natjoin), because its
vertices carry their matrix indices from the run's own numbering (2026-11-02: cached runs now join each other, see
"Cached runs joined" below). So a frame of cached runs makes more draws than
natjoin's; whether the cheaper runs outweigh that is the Vita A/B's question (the log's `natvb=` line counts the draws
from GPU memory).

**Vita A/B (2026-11-02, three logs of the Dive against the natdirect log of the same morning).** Game-thread time a run
(the `vu1 programs` lines over the whole log): P18 / P11 / P10 43 / 43 / 60 us without the cache, 44 / 45 / 59 with
`natvb=1` (hashing every word reads the whole stream, as the parse does; a guess: both bound by the reads), 20 / 21 /
38 with `natvb=2`. About 1.6 M hits a log, 5-9 % misses, 0 entries whose words changed. Draws a frame 54 -> ~85 (the
cached runs do not join), GPU submit time unchanged (~1.0 s a 2.1 s window). Pictures/s in the same stretches about
equal, +1 at most: the GS worker and the GPU thread are each busy ~1.5-1.7 s a window too, so the game thread's saving
does not show by itself. `natskin=1` on top: P13 55 against 59 us a run, no visible change; it stays off. A freeze at
the Dive's end in one log (game thread stopped after a vblank wait, every queue empty, 88 disc reads, last send
0x814016e0) has the same signature as the 2026-10-30 log's, before natvb: an older hang.

**Host run (2026-11-02, the dive pad, 7000 frames, gxm mock hashing 1 frame in 50):** natvb 0, 1 and 2 draw the same
pictures bit for bit (145 K hits, 12 K misses, 535 entries, none changed); only the draw counts differ. Check mode
(`KH1_HOST_NATVB=3`) first reported 918 hits differing and drew a few triangles differently: kh1_natvb_check called
kh1_nat_tris, whose kh1_nat_once scratch (`sv`) the GPU thread uses at the same time, so the check raced the GPU
thread's own expansion. kh1_natvb_check now expands each triangle itself on the game thread; rerun: 0 hits differed in
145 K, pictures the same as natvb 0-2 (draw counts as natvb 1).

**Not cached** (2026-11-06: P0 / P4 now are, see "Renderer A's map batches cached" below): P0 / P4 (renderer A's map batches: one record a run, joined on the GPU thread into one draw per object
and pass; per-batch cached draws would multiply the draws, so it waits for stage 6's object-level hook), P13 (its parse
reads VU memory), any run natchain does not read from the chain, and runs over 1,024 strip vertices.

**Checked**: tests/host/vu1chain_test.c (in tests/port_selftest.sh, x86 and qemu-arm with NEON): its six random streams run
three times with natvb 1, 2 and 3 against natchain=1 without the cache (2 only before the words change), comparing what is drawn (each B payload as its
header, record headers, matrices and expanded triangles), the registers at each hand-over, the program runs and VU
memory; then 400 data words flipped and the same again (entries whose words changed are dropped); the last two streams
in a 48 KiB arena so room is made and refused. Mutations each fail it: the hash check skipped, a strip's parity swapped
in an entry, a slot's last load dropped. The test publishes after every run, so it does not exercise the in-flight rule
(an entry freed while a frame still to be drawn names it); that rests on gxm.c's fence as described above.

### Cached runs joined (2026-11-02, config.txt `natvbjoin=1` / `natvbhome=1`, the defaults)

The natvb Vita A/B had draws a frame go from 54 to ~85, because a cached run was always a draw of its own: its vertices
in natvb's memory carry matrix indices from the run's own numbering (0 .. nmat - 1), so two runs could not share one
u_m. Now each entry is given a **home** when it is made (natdraw.c `kh1_natvb_learn`): the slot right after the
previous entry's matrices, back to 0 when the run's matrices would pass KH1_NAT_MATS (32). Its vertices are stored
with their matrix index plus the home (P11's lin bit kept), and the home rides in each stub's index-count word
(natdraw.h `KH1_NAT_VB_HOME` / `KH1_NAT_VB_COUNT`). Entries are made in the order their runs are drawn (each at its
second sighting), so a model's runs get consecutive homes.

On the GPU thread (cmdbuf.c `vb_join`) a cached run joins the cached draw before it on natjoin's conditions (the
list's last command, same batch key, texture entry, palette slot and cull mode, both rings' heads right after the
draw's matrices and indices) and one more: its home is at or after the draw's last matrix. Its matrices go into the
uniform ring at their home (the slots between are zeroed and never read; `KH1Cmd.mlo` is the draw's first slot, so a
lone run whose home is 20 uploads only u_m[20 ..]). The vertices stay where they are; the draw's indices become 32-bit
ones into natvb's whole memory, written into the frame's vertex slot (the first run's 16-bit ones converted when the
second joins), and gxm.c draws them with `SCE_GXM_INDEX_FORMAT_U32` from the memory's base. A run whose home is
before the draw's end (the homes wrapped, or the same entry twice) starts a new draw. Cost on the GPU thread: 4 bytes
written per index of a joined draw, against a draw's uniform reserves, uniform copies and gxmrec ops saved.

`natvbjoin=0` (host `KH1_HOST_NATVBJOIN=0`) draws each cached run on its own as before (with its home);
`natvbhome=0` (host `KH1_HOST_NATVBHOME=0`) gives every entry home 0, so nothing joins. The Vita log's new
`natvbjoin=` line counts the joins and why the rest did not join.

**Checked (host, en.iso, dive_en.txt to frame 11,500, gxmcheck binary, `KH1_HOST_TRACE=5 KH1_HOST_GSQ=1
KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_GXM=250
KH1_HOST_GXM_HASH=1`)**: all 92 GPU target hashes (46 pictures, display and 3D target) identical with natvbjoin 1 and
0. GXM draws over the run 764,869 -> 577,024 (-25 %), GXM calls 2,316,129 -> 1,940,439 (-16 %); in the fights (the
pictures at frames 10,000-11,499) the mock's draws a picture average 101 -> 57 (e.g. frame 10,249: 142 -> 80).
tests/host/cmdbuf_test.c "natvbjoin" (6 checks: a lone run reads its entry's indices; runs with following homes in
one draw, an earlier home in its own; the 32-bit indices and each run's matrices at its home with the gap zeroed; a
lone run after a transfer uploading from its home; the 32-matrix limit; natvbjoin=0) and vu1chain_test (natvb 1-3
with homes: what is drawn, the check mode's comparison with the home taken off) pass.

**Vita A/B (2026-11-02, Shay's Vita, run unattended over vitacompanion with tools/vita/hw_run.sh, the PR's VPK,
`renderer=native frames=11600 pad=dive_en.txt`, natvbjoin=1 then =0; averages over the watchdog windows):**

| | natvbjoin=1 | natvbjoin=0 |
|---|---|---|
| Dive 5k-8k: draws a picture | **112** | 167 |
| Dive 5k-8k: pictures/s; GPU submit, recording, gpu thread (ms a ~2.16 s window) | 24.7; 1,113, 2,052, 1,895 | 24.8; 1,163, 2,035, 1,873 |
| fights 10k-11.6k: draws a picture | **68** | 110 |
| fights 10k-11.6k: pictures/s; GPU submit, recording, gpu thread (ms a ~2.14 s window) | 23.8; 857, 1,526, 1,472 | 24.1; 883, 1,478, 1,474 |
| GXM draws over the run | 586,432 | 767,604 |

The joins work on the hardware (the `natvbjoin=` line: 3,000-5,000 cached runs joined a window in the 3D stretches;
the rest after another command or with an earlier home) and both runs reached frame 11,600 with clean logs (skipped
draws 1,567 / 1,524 and 1,331 bad DMA sends in both: not this change's). But the frame rate did not move: draws a
picture fell by a third, the submit by ~3-4 % and recording not at all (within the ~6 % noise of runs). So the
per-draw GXM cost is small next to the rest of the recording; the GPU thread's time is in the commands' own
conversion and the uploads, not the draw count. In these runs no thread was full (gpu thread ~1.47 s of 2.14 in the
fights), unlike the hand-played fight logs (~1.84 s), so the fights here were lighter or differently paced; the
pictures/s are ~24 in both. Kept as the default: fewer draws, no cost seen. An earlier natvbjoin=0 attempt stopped at
frame 3,093 mid disc read with a crash dump (psp2core-1793629546, not analysed); the same build with natvbjoin=1
and a later =0 attempt both ran to the end, so it is not taken as this change's.

### Renderer A's map batches cached (2026-11-06, config.txt `natvbmap=1`, the default; host `KH1_HOST_NATVBMAP`)

The last renderer A piece of stage 1. P0 / P4 were left out of natvb above because a cached batch was one draw of its
own and the map has ~600 batches a picture. Now they go into the same arena with the GPU thread joining them.

**Key and entry** (natdraw.c `kh1_natvb0_*`, vu1_draw.h `nd_0`): a batch whose four unpacks natchain holds (nc_a: the
tag, positions, colours, ST) is keyed by the four unpacks' EE addresses, the vertex count, P0 or P4, vf31's four words
(the colour scale baked into RGBA), F (the I register) and the colour / ST unpacks' USN bits and ST format. An entry
holds put0's GPU vertex for every strip vertex once and both of kh1_nat_tris0's lists as 16-bit indices, the culled
list first. Made at a key's second sighting, as natvb's. A hit hashes the four unpacks (natvb=2: one qword in 8, the
tag whole; natvb 1 / 3 every word; a changed hash drops the entry), folds the run's one matrix from the registers as
before, and hands over 8 qwords: P0's header, one stub record (`KH1_NAT_VB`; its second qword the vertices, the
indices, the culled count | the double-sided count << 12, the sequence number) and the matrix. The idle PC and
qw48.y are left as the parse leaves them. natvb=3 also parses each hit and compares its expanded lists (host:
`natvbmap=` line, "hits differed from their parse").

**Draws** (pipes.c `r_native_op`, cmdbuf.c `vb_join`): pipes.c already joins a map object's runs into one op when they
share the matrix and header. For each of the two lists, the op's stubs go through kh1_cmd_native_vb with home 0, and
from the second on the caller sets `KH1CmdRec.in_same` (the draw the last stub made or joined is still the list's last
command): vb_join then appends the stub's indices as 32-bit ones with no matrices of its own. An op's uncached batches
(the first two sightings) are listed and drawn as before between the stubs, so an object that mixes both kinds makes
a draw or two more.

**Checked**: vu1chain_test (natvb 1, 2, 3 with P0 / P4 canonicalised as both lists' vertices; flipped words drop
entries; a swapped-winding mutation in the entry fails it), cmdbuf_test "natvbmap" (a same-matrix join with no
uniform upload, no join without in_same or after another command). Host gxmcheck, en.iso, dive_en.txt to frame 9,000
(the natvbjoin run's environment): all 72 GPU target hashes identical with natvbmap 0 and 1; 467,211 cached P0 / P4
batches, 9,984 misses, 278 entries, none changed; draws a picture 0-9 higher in the map stretches.

**Vita A/B (2026-11-06, Shay's Vita, hw_run.sh, dive_en.txt, `frames=11600`, natvbmap=0 then =1, one run each;
averages over the watchdog windows, ms a window)**: both runs reached frame 11,600 with 0 bad DMA sends. Over the whole
run 527 K cached P0 / P4 batches, 20 K misses, 272 entries, none changed; P0's time in the `vu1 programs` lines 14.7 s
-> 7.9 s for the same ~499 K runs.

| | natvbmap=0 | natvbmap=1 |
|---|---|---|
| map 4.2k-6.6k: pictures/s; recording; GPU thread; game thread; vu1 | 24.5; 2,188; 1,649; 1,790; 697 | **25.5; 1,624; 1,473; 1,608; 555** |
| map 7.7k-9k: pictures/s; recording; GPU thread; game thread; vu1 | 28.5; 1,897; 1,692; 1,910; 760 | **29.8; 1,530; 1,472; 1,692; 561** |
| fights 10k-11.5k (no P0): pictures/s; recording | 24.2; 1,231 | 24.3; 1,207 |

In the map stretches the recording fell by ~0.4-0.55 s a window and the game thread by ~0.2 s. The frame rate rose only
~1 picture/s, because the GS worker (~1.7 s a window) and sound are still busy. One run each, and hw runs are bimodal
(see "The GPU thread's recording, split"), so the pictures/s are within the noise. The recording and vu1 drops are
well outside it.

### P13's one-bone runs cached (2026-11-06, config.txt `natvb13=1`, off by default; 2026-11-07: see "P13's skinned runs on the GPU" below)

Stage 1's last renderer B part: P13's skinned meshes. A host count (dive_en.txt to frame 8,000, 180 K P13 runs)
first: **every** P13 run reads its records from one held unpack at TOPS (nc_b's shape), the same EE address frame after
frame, and sets its palette base (vi06) inside its own words. By the most bones any of its vertices has: 47 % of the
runs 1 (54 % of the vertices), 14 % 2 (15 %), 27 % 3 (22 %), 10 % 4 (8 %), 2 % 5 (1 %), none more; 6.4 % of all
vertices have 3 or more bones.

**What is cached** (vu1_draw.h nd_13's natvb13 branch, natdraw.c `kh1_natvb_learn13`): runs whose vertices each have
one bone, with natskin off, the index stream (op 2) inside the run and every matrix and palette entry they read inside
their own words. P13 is now an nc_reader so its held unpack's address is the key, but nd_13 writes the unpack into VU
memory first as before (the palette is read through vi06), so a hit saves the parse, not the unpack. Such a run's
payload is P18's format, so it is learned as a P18 entry (program 13, KH1_NAT_LIN in every vertex, the matrix plan from
the stream and the slot registers), with two differences: the hash skips **every** op 0 record's body (P13's palette
entries are matrix records the game rewrites whether this run reads them or not; KH1NatVb's new skip list, P18's being
its msrc), and the entry keeps what the run leaves in the VU (each slot's last load as a stream qword, vi06, vi08, vi09;
`kh1_natvb_x13`), which a hit writes back. A cached P13 payload never joins a P13 op and no P13 run joins it, on the GS
worker (nat_hook) or the GPU thread (r_nat_dir): a join puts the run's matrices after the op's, while a stub's
vertices index from its entry's home.

**Checked (host, en.iso, dive_en.txt to frame 7,500, gxmcheck binary, trace 5, GSQ / GPUQ / RECQ / VU1 / NATIVE /
WIDE / NATCHAIN, KH1_HOST_GXM=250 with hashes)**: `KH1_HOST_NATVB=3` (each cacheable run also checked against its entry:
matrices, header, triangles, the registers it leaves) reported 0 differences over 89,964 cacheable runs, and its 60
target hashes equal main's. With the cache drawing (natvb=2, 81,200 P13 runs from an entry) 58 of the 60 are equal; the
3D target at frame 6,999 drew 15 more pixels of the same 4,969 triangles (and the display at 7,249, a copy of it).
Not yet explained: the payload handed over is checked equal, so the difference is in how the cached draws are drawn
(joins, indices); one reason it stays off.

**Vita A/B (2026-11-06, Shay's Vita, hw_run.sh, dive_en.txt to frame 11,600, renderer=native, natvb13=1 then 0)**: both
runs clean to the end. Over the windows with P13 (Dive 3,200-4,100, 6,700-7,600, the fights 8,900-10,200): 137,524 of
363,152 P13 runs (38 %) from an entry; P13's game-thread time 19.7 s against 21.6 s (54.3 against 59.5 us a run, ~60 ms
a window); pictures/s and the GPU thread unchanged (Dive 5k-8k 61 / 60 pictures a window, GPU thread 1,603 / 1,609 ms);
draws a window ~9,700 against ~5,400, because cached runs no longer join their neighbours. **So off by default**: the
one-bone runs were already P13's cheap ones, and its cost is the 2-5-bone vertices summed on the CPU.

**Next** (GPU-side, so in the vitaGL renderer, host/vita/vitagl.c, since main 295b74f): skinned entries, the vertices' bones' pre-weighted
positions and indices kept in GPU memory and summed in the vertex shader (natskin's KH1GpuVertSk for 2 bones, a 4-bone
form for the 3-4-bone runs, 98 % of the runs with both), so a hit uploads only the bone palette. Their draws should join
the cached draw before (vb_join with the vertex size) or the draw count rises as above.

### P13's skinned runs on the GPU (2026-11-07, config.txt `natvb13=2` / `3`, off by default; host `KH1_HOST_NATVB13`)

The **Next** above. Code: vu1_draw.h `nd13_core`'s skin 4, `nd13_allb`, `nd13_learn`, `nd13_clip_check`; natdraw.c
`kh1_natvb_cand13` / `kh1_natvb_learn13sk` / `kh1_natvb_check13sk`; cmdbuf.c `kh1_cmd_native_vbs` and `vb_join`'s vertex
kind; shadergen.c / vertex.c the four-bone variants (`KH1_VERT_SKIN4`, vertex.h `KH1GpuVertSk4`); pipes.c's cached-stub
branch; gxm.c / vitagl.c / gxm_mock.c the per-variant strides.

**What is cached.** natvb13=2: every P13 run whose vertices have at most 4 bones (98 % of the runs), with the index
stream and every matrix and palette entry it reads inside its own words, as natvb13=1's (same key, hash, skip list,
`x13`). The entry keeps each strip vertex once in GPU memory with **each bone's pre-weighted position (w its weight) and
matrix index** (plus home, KH1_NAT_LIN on the first): runs of at most 2 bones in natskin's 52-byte KH1GpuVertSk (form 1),
runs of 3-4 in a new 88-byte KH1GpuVertSk4 (form 2: KH1GpuVertSk's bytes, mi3 in its pad byte, then pos3, pos4, mi4). An
unused bone has position 0 and the first bone's index; a lone bone of weight w != 1 is divided by w (w 1), exactly as
nd_13 hands it over. natvb13=3 puts every run in form 2 (one vertex size, so all of a model's cached runs can join).
The entry is made at the run's second sighting from a second walk of the run, the **all-bones payload** (nd13_core with
skin 4: 5 qwords a vertex, the bones' indices a byte each, none summed); `kh1_natvb_cand13` decides the second sighting
before that walk, so it runs once per entry. The vertices start at a multiple of their size from the arena's base.

**A hit** is natvb13=1's: the stubs (word 3 also carries the form, natdraw.h `KH1_NAT_VB_SK`) and the run's matrices
from the stream and the slot registers, the registers the run leaves written back. No bone is summed on the CPU: the
vertex shader computes `u_m[mi] x pos + u_m[mi2] x pos2 (+ u_m[mi3] x pos3 + u_m[mi4] x pos4)`, which is P13's sum
before its divide (the CPU path puts the sum in its reference matrix's space divided by the weights' sum, 1: the same
place on the screen, rounded differently).

**Draws.** On the GPU thread a stub's draw has the entry's vertex kind (`KH1Cmd.skin` 1 or 2, so gxmrec.c picks
KH1_VERT_SKIN or KH1_VERT_SKIN4) and joins the cached draw before it on vb_join's rules when that one has the same
vertex size; the joined draw's 32-bit indices count vertices of that size from natvb's memory (gxm.c now makes the 32-bit
index vertex programs for the skinned variants too). A cached P13 run still never joins an uncached P13 op.

**Check mode** (natvb=3 with natvb13=2 / 3; host `kh1-host: natvb13 GPU-skinned:` line): each cacheable run is also
walked for its bones and (a) an entry it has is compared with that walk vertex by vertex and index by index
(`kh1_natvb_check13sk`, counted in natvb's "hits differed from their parse"), and (b) every vertex's clip position from
the walk (each bone's matrix times its position, summed) is compared with the CPU-summed payload's (the vertex through
its one matrix), after the divide, to 2e-5 relative (`clip positions: N of M off`).

**Checked (tests)**: tests/host/vu1p13vb_test.c (new, in port_selftest.sh; x86 and qemu-arm with NEON): 3,000 random P13
runs (vu1p13w_test's shapes with up to 5 bones, palette entries inside and outside the run's words, kept index
streams) read from a held unpack, through nd_13 with natvb13=0 (the reference) and natvb13=2, 3 and 2 in check mode,
three times each: every run leaves the registers as the reference does; exactly the cacheable runs (at most 4 bones,
their own index stream and palette) hit the third time (766 runs, 1,532 hits), in the form natvb13 picks; each hit's
header and matrices are the reference's, and its stubs' triangles, read from the entry's GPU vertices with each bone
summed as the shader does, land where the reference's land; check mode finds nothing (23,569 clip positions); a bit
flipped in an entry's vertices is caught by check mode (192 mutations). cmdbuf_test "natvbsk" (two-bone runs joined
with indices in 52-byte vertices, four-bone ones apart in 88-byte vertices, a KH1GpuVert run joining neither, the
recorder picking the skinned, four-bone and native shaders), shadergen_test (KH1GpuVertSk4's layout and stride, every
variant's attributes, the four-bone shader's sum through the interpreter). vu1p13w_test, vu1chain_test, natdraw_test,
batch_test, vertex_test pass unchanged.

**Vita3K (2026-11-07, the 0.0.24 code, `renderer=native wide=1 pad=dive_en.txt frames=7600`, natvb13 0 / 2 / 3, one
run each; Vita3K's times are not the Vita's)**: all three clean to frame 7,600 with 0 bad DMA sends, the four-bone
shaders compiled by vitaGL.

| | natvb13=0 | natvb13=2 | natvb13=3 |
|---|---|---|---|
| P13 runs from an entry | 0 | 164,491 | 162,553 |
| P13 runs parsed (nd_13) | 197,802 | 33,864 | 33,524 |
| P13 vertices summed on the CPU | 2.77 M | 0.50 M | 0.49 M |
| P13's game-thread time (the `vu1 programs` lines) | 5,988 ms | 2,533 ms | 2,421 ms |
| draws over the run | 538,487 | 679,339 | 669,602 |
| cached runs joined / not: after another command, another state, home before the end | 341 K / 81 K, 0, 40 K | 432 K / 118 K, 5.8 K, 71 K | 430 K / 116 K, 0, 72 K |

So the parse and the CPU's sums mostly go: P13's game-thread time falls by ~58 % (Vita3K's clock). Draws rise ~25 %
(natvb13=1's rose ~80 %): the cached runs join each other, but a model's runs get new draws where their homes wrap past
32 matrices (+31 K) and where a cached run follows an uncached one (+37 K); the two forms cost only 5.8 K joins, and
natvb13=3 gains nothing over 2 for its bigger vertices. Vita3K's screenshots (shot=) read back black in every mode, so
pictures come from the host's mock below.

**Host (gxmcheck, 2026-11-07, `KH1_HOST_GXM=250 GXM_HASH=1`, dive_en.txt to frame 7,500, the 60 targets every 250
frames; base = this branch's parent)**:

| run | targets differing from base | notes |
|---|---|---|
| natvb13=0 | 0 of 60 | the new code off changes nothing |
| natvb13=1, natvb=1 (every word hashed) | 2: frame 6,999 3D (+15 pixels drawn), 7,249 display | same as natvb13=1 with natvb=2 |
| natvb13=2 (and 3: the same 13) | 13 (3D at 3,499-3,999 and 6,749-7,499; display at 3,749-4,249 and 6,999-7,499) | pixels drawn as base except 6,999's +15; 6,749 draws one triangle more (4,754) |
| natvb13=2, natvb=3 (check mode) | 0 of 60 | 0 cached hits differed from their walk; clip positions 0 of 8,424,854 off |

natvb13=2's targets differ from base where the GPU sums the bones (float order: the shader sums `u_m[mi]·pos` per
bone where the CPU summed the positions in the reference matrix's space and drew through one matrix), with the same
pixels drawn everywhere but 6,999, and its draws rise as on Vita3K (e.g. frame 3,249 151 -> 217).

**The 15 pixels at frame 6,999**: not the sampling hash. With natvb=1 (every word of a cached run hashed, so an
in-place rewrite of a P13 run is always seen) natvb13=1 still draws 15 pixels more at 6,999 and differs at 7,249's
display, the same as with natvb=2; natvb13=2 shows the same +15 there. So it comes from drawing a cached P13 run
rather than from a stale entry. At 6,999 the display target (the picture shown) hashes the same as base in the
natvb13=1 run; only the 3D target differs, so the 15 pixels lie in a part of it the display does not show at that
frame (its alpha or the rows outside the copy). 7,249's display differs with its 3D target the same, which fits an
effect reading that earlier target back. Next step if it matters: `KH1_HOST_GXM_PPM` (gxm_mock now dumps the hashed
targets) at frame 6,999 in base and natvb13=1, then diff the two pictures pixel by pixel.

Counters (second runs with `KH1_HOST_CLOCK=1`, same hashes): natvb13=2 takes 169,641 of P13's 207,270 runs from an
entry (103,139 two-bone, 66,502 four-bone; 242 / 143 entries) and leaves 19,418 parsed; natvb13=3 the same hits, all
four-bone (385 entries). Joins: 431 K joined / 112 K after another command, 10 K another state, 67 K a home before the
end (natvb13=3: 438 K / 112 K, 0, 70 K). Check mode: 188,946 cacheable runs walked, 0 differed, 0 clip positions off.

**Vita (2026-11-07, VPK 0.0.27 = this branch merged with main, hw_run.sh `renderer=native pad=dive_en.txt
frames=11600`, natvb13 0 / 2 / 0 / 2 alternating)**: all four runs reach frame 11,600, 0 bad DMA sends, the picture
samples (non-black counts) the same in all four. Per 2-second window (the two runs of each setting averaged):

| frames | natvb13=0 pictures / game thread / P13 / GPU thread | natvb13=2 | draws for the range |
|---|---|---|---|
| Dive 3,200-4,100 | 48.9 / 1,786 ms / 834 ms / 1,349 ms | 55.9 / 1,654 / 516 / 1,522 | 50.3 K -> 75.6 K |
| Dive 6,700-7,600 | 51.0 / 1,796 / 807 / 1,335 | 57.6 / 1,688 / 524 / 1,486 | 44.1 K -> 65.1 K (a2) |
| fights 8,900-10,200 | 50.1 / 1,800 / 798 / 1,355 | 56.9 / 1,666 / 467 / 1,483 | 69.0 K -> 98.3 K |
| whole run (11,600 frames) | 109 windows | 105.5 windows | 537 K -> 614 K |

So natvb13=2 gives ~13 % more pictures a second where P13 draws (the range takes 8 windows instead of 9, 12 instead
of 13.5), P13's game-thread time falls ~40 %, and the GPU thread takes ~10 % more (draws +45-50 % in those ranges;
it stays under the game thread). The two runs of each setting agree within ~2 %. natvb13=3 not run; the picture check
and the fix the default needed are below.

**The picture check (2026-11-08) and the joined draws' fix (VPK 0.0.36, config.txt `natvbrel=1`, the default).**
Vita3K, `vu1=1 renderer=native wide=1 pad=dive_en.txt`, screen captures of the Vita3K window (vitaGL's `shot=` PPMs
still read back black in Vita3K). Before the fix (0.0.27, 0.0.28, 0.0.30), natvb13=2 wrecked the 3D picture wherever P13
draws, from the first P13 scene on (~3,500, Sora's close-up: screen-sized stray triangles in flat colours and long
spikes, Sora gone; the same through 7,500 and the fights), while natvb13=0 drew right. At frame ~3,780, one run each:

| run | picture |
|---|---|
| natvb13=0 (and with natskin=1, the ring's GPU skinning) | right |
| natvb13=1 (one-bone runs as plain 32-byte P18 entries), 2, 3; 0.0.27 with natvb13=2 | wrecked |
| natvb13=2 with natvbjoin=0 | right |
| natvb13=2 with attrcache=0, natvbbulk=0 or matdedup=0 | wrecked |
| natvb13=2 with natvbmb=2 (every index of a joined draw below 65536) | wrecked |
| 0.0.36, natvb13=2 (natvbrel=1) | **right** |
| 0.0.36, natvb13=2 with natvbrel=0 | wrecked |

**Cause.** A joined draw (natvbjoin, "Cached runs joined" above) used to count its 32-bit indices from the start of
natvb's memory, so its vertex stream started at the arena's start and each run's vertices were reached through a large
index; a single cached draw's stream starts at its own entry. P13's entries are made all through the Dive (P18's, the
map's, settle early), so P13 is what joined runs that the GPU read wrong. The size of the indices is not it (natvbmb=2
keeps them all below 65536 and still breaks), nor the matrices: a check of every joined draw as vitagl.c draws it
(`natvbcheck=1`, now in vitagl.c as in gxm.c, for every vertex form) found every vertex's matrix indices inside the
matrices the draw sets and none of those zeroed. What changes the picture is only where the stream starts, so the
GPU read stale vertex data through the arena-start stream: most likely Vita3K uploading or caching a stream's data by
its address, which an arena-start stream shared by every joined draw defeats when entries are written into it later.
The Vita's own GPU never showed it (below): the fault was Vita3K's.

**Fix** (host/port/cmdbuf.c `vb_join`, shared by vitagl.c and gxm.c, which both already take a cached draw's stream
from its `xv`): a joined draw keeps its first run's entry as `xv` and counts every index from it. A run whose entry is
before that one (the arena wrapped) or more than `VB_JOIN_SPAN` (64,512) vertices after it does not join (a draw of
its own; with an entry's at most 1,024 vertices every joined index stays below 65536); the Vita log's `natvbjoin=` line
counts those in its `no room (N of them ...)`. `natvbrel=0` (host `KH1_HOST_NATVBREL=0`) is the old base. Vita3K,
VPK 0.0.36, the Dive to frame 10,300, natvb13=2 against natvb13=0 at 3,750, 4,000, 6,800, 6,999, 7,250, 7,500, 9,000,
9,400, 9,800 and 10,100: the same pictures (Sora, the Keyblade and the weapons' close-ups, Snow White's and the door's
platforms; only the dialogue text's timing differs). The joins stay: 854 K cached runs joined over the run with
natvb13=2 (634 K with 0, P18's and the map's), 0.2 % refused for distance. (Checked first on a build of
main 222ad610, then again as 0.0.36 on main 715f438b, after stage 5 merged: the same.) The 15 pixels at 6,999 (host, above) were
not reproduced in Vita3K: 6,999 looks the same in both. Host tests: tests/host/cmdbuf_test.c `natvbfar` (entries past
65,535 vertices into the arena, an entry before the draw's, one too far after it), and the earlier join tests now
expect indices from the first entry. The host's gxmcheck mock never showed the fault (it does not read vertex data
the way the GPU does), so it cannot catch it; its hashes were not rerun (hours under qemu).

With the fix natvb13=2 is the Vita default (host/vita/main.c, from PR #18). **On the Vita (2026-11-08, VPK 0.0.36)**:
hw_run.sh, `renderer=native natvb13=2 frames=11600 pad=dive_en.txt shot=3750,250,32`, once with natvbrel=1 and once
with natvbrel=0; both ran to frame 11,600. The pictures (the display's PPM at 3,751, 4,001, ... 11,501) are right with
natvbrel=1: Sora's close-up, the Keyblade's, the platforms and the door's choice, no stray triangles. With natvbrel=0
they are **byte for byte the same** at 31 of the 32 pictures (the 32nd, 11,501, is the same scene a frame of camera
motion apart), so the old base was never wrong on the Vita's GPU: the stray triangles were Vita3K's, and natvbrel=1
is kept because it draws right in both (and keeps the indices small). The joins: 927 K joined runs over the run with
natvbrel=1 (2,004 refused for distance), 931 K with natvbrel=0.

**The picture check (2026-11-08): not the default yet.** Vita3K, VPK 0.0.28 (main 62770d1 with the default flipped,
not shipped) and 0.0.27, `vu1=1 renderer=native wide=1 pad=dive_en.txt`, screen captures of the Vita3K window at
frames ~3,500-10,200 (vitaGL's `shot=` PPMs still read back black in Vita3K). With natvb13=0 Sora and the Dive look
right. With natvb13=2 the 3D picture is wrecked wherever P13 draws, from the first P13 scene on (~3,500, Sora's
close-up: screen-sized stray triangles in flat colours, Sora gone; the same at 3,750-3,950, 6,800-7,500 and the
fights); dialogue-only scenes without P13 (9,400) are clean. Five-way bisect at frame ~3,780 (one run each):

| run | picture |
|---|---|
| natvb13=0 (and with natskin=1, the ring's GPU skinning) | right |
| natvb13=1 (one-bone runs as plain 32-byte P18 entries) | wrecked |
| natvb13=2, natvb13=3, 0.0.27 with natvb13=2 | wrecked |
| natvb13=2 with **natvbjoin=0** | **right** |
| natvb13=2 with attrcache=0, or natvbbulk=0 | wrecked |

So the fault is in **joined cached P13 draws** as the vitaGL renderer (host/vita/vitagl.c) draws them, not in the
four-bone shader or the skinned vertex forms (natvb13=1 has neither and breaks the same way), and not new since 0.0.27.
The host's gxmcheck pictures (gxm.c + gxm_mock, above) never showed it: that path draws the same joined commands
correctly, so whatever differs is on the vitaGL side or in timing the host does not have (e.g. a joined draw's 32-bit
indices are made from the entry's 16-bit ones on the GPU thread while P13 entries are still being made and evicted
every window; P18's joins, whose entries settle early, look right). natvbcheck=1 checked 0 indices here (its check
does not reach this path). The 0.0.27 hardware A/B compared only non-black pixel counts, which garbage triangles also
pass, so whether the Vita shows the same is **not known**: two hardware runs with `shot=` were tried (VPK 0.0.28,
natvb13=2 then 0); the app launched both times, then the Vita stopped answering vitacompanion and no log came back
(hw_run put the files back), so the Vita needs a look / restart before the next run.

**Next**: (1) a Vita run with natvb13=2 watched by eye (or `shot=` if it reads back on hardware) to see whether the
hardware shows the stray triangles; (2) find why vitagl.c's joined cached draws go wrong for P13 (dump one joined P13
draw's indices, matrix range and the entry offsets it reads on the GPU thread and compare with what the entries hold
when the GPU draws it; try a joined draw of P13 entries that were made a frame or more earlier only); (3) only then
make natvb13=2 the default. natvb13=2 with natvbjoin=0 draws right but gives up every cached join (P18's too, and
P13's draw count rises as natvb13=1's did, ~1.8x), so it is not a substitute. The 15 pixels at 6,999 (host, above)
were not looked at again: they may be the same join fault in a milder form, and should be rechecked after it is fixed.

**To A/B on the Vita** (hw_run.sh, `renderer=native pad=dive_en.txt frames=11600`, `natvb13=0` then `natvb13=2`; then
`natvb13=3` if 2 gains): the windows with P13, Dive 3,200-4,100 and 6,700-7,600 and the fights 8,900-10,200. Read the
`vu1 programs` P13 time and the game thread's line (expected: P13 ~600 ms a 2 s window -> ~250, the game thread
~1,750 -> ~1,400 if the rest stays), pictures/s, the GPU thread / recording and the GPU's own time (the four-bone
vertices are 88 bytes and four matrix products), draws a window, and the `natvb13=` line (hits by form, entries by
form). natskin should stay 0 (with natvb13=2 a miss hands over natskin's payload if it is 1).

### Stage 2: the rest of renderer B on the GPU (P12, P14, P15-P17, P19, P20)

- **P12 / P14 (lit, rigid / skinned)**: the native vertex shader gains renderer B's lighting: 3 parallel lights +
  ambient with the same clamps (saturate before scaling, renderer-spec 5). P14 reuses P13's bone palette and
  weights. P12's hand-written NEON form stays as the CPU fallback.
  *P12 done (0.0.34, config `natp12=1`, host `KH1_HOST_NATP12`)*: `nd_12` computes each vertex's lit colour on the CPU
  in the program's own order, bit-exact against `tr_12` over 352,976 vertices. It hands the run over as P11's payload,
  with that colour per vertex (`KH1_NAT_VCOL`), and the GPU clips the guard band P12 culls (docs/native-renderer.md
  "P12"). *0.0.42 (`natvb12=1`)*: the lighting is in the vertex shader and P12's runs are natvb entries
  (docs/native-renderer.md "P12's lit entries"); a draw with a negative light colour is still parsed every frame.
  *P14 done (2026-11-10, VPK 0.0.90, config `natp14=1`, host `KH1_HOST_NATP14`)*: P13's walk with P12's colour, handed
  over as P11's payload with each vertex's colour, as P12's 0.0.34 step; no natvb entry yet. Bit-exact against `tr_14`.
  See "Stage 2: P14 natively" below.
- **P15-P17 (full clipping)**: the same records as P11 / P12 / P13 with the VU's clipper; the GPU's clipping
  replaces it, as it did for P0.
  *P15 done (0.0.24, config `natp15=1`, host `KH1_HOST_NATP15`)*: nd_18 hands it over as P11's payload (entered and
  ending at 008, culled as P11). Its unclipped GIF output was checked byte for byte equal to P11's on 1,500 random runs
  of the user's own translated programs (a local test, not committed: it needs out/gen/vu1_tr.c). It was the Darkside
  fight's cost on the Vita (dh03: 1.2-1.6 s of the game thread a 2 s window, 11-20 fps; 257 s over the 0.0.23 log).
- **P19 / P20 (special)**: census first (renderer-spec 2.3); native only if they show up in the logs.
- **Gain**: small in the Dive (most of its B models are P11 / P13 / P18); the main gain is in lit rooms (Destiny
  Islands and later: P12 was 140 M of the game thread's ~800 M instructions under qemu in session 147). Expect
  game thread −0.1 to −0.3 s where they are used.
- **Tested by**: NATCHECK per program (each batch's output compared with the program's GIF output: colours, ST,
  F, triangles drawn by one side only), natdraw_test / shadergen_test cases for the lighting clamps, gxmcheck
  pictures of Destiny Islands against the GS path, `natp12=0` style switches.

### Stage 3: the rest of renderer A on the GPU (P1, P2, P3, P5, P6, P7, P8)

- **P2 / P7** (P0 + per-vertex fog): F = clamp(A + B / w) in the vertex shader (renderer-spec 5, within 2 levels
  of the GS's step; the exact form in 4.13 "Session 122").
- **P3** (env map, UV scroll): the scroll table and env matrix as uniforms.
- **Done for P2 and P3 (0.0.27, `natp23=1`)**: both handed over as P0's payload with each vertex's F computed on the
  game thread (the VU's own w, two steps), F carried in the vertex's q word (`KH1_NAT_FOGV`), P3's UV scroll added to
  ST there; a batch with a vertex outside the VU's z planes or with P3's sphere map (one room) goes to the program.
  docs/native-renderer.md "P2 / P3".
- **P1** (float STQ, no cull; the projected-shadow receivers) and **P6** (point light), **P5** (single-colour
  silhouettes), **P8** (the lens grid, smallest of all).
- **Gain**: like stage 2, mostly outside the Dive; it finishes the list so no 3D draw needs the translated VU1
  programs. Game thread −0.1 to −0.4 s in fogged rooms.
- **Tested by**: as stage 2, with the fog compared value for value against the program's F.
- Stages 2 and 3 are independent and can run as two threads in parallel.

### Stages 2 and 3: the rest of the programs (2026-11-09, natp-rest; config `natp5=` .. `natp16=`)

The programs nobody else owned: P5, P6, P7, P8, P16, P17, P19, P20 (P1, P0-P4, P12 and P14 are ggdrn's; P15 was done as
P11's payload in 0.0.24).

**The census first (renderer-spec 2.3).** host/null/main.c `KH1_HOST_VU1CENSUS=N` prints every program's runs each N
frames (with `KH1_HOST_CLOCK=1 KH1_HOST_TRACE=2 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, every program on the VU);
`tools/host/vu1census.py` sums them by the room loaded before each line. Every program is in the translation's list
(out/gen/vu1_tr.c), so a program missing here did not run.

| Route (host, en.iso, the user's card) | Frames | Rooms reached | P5 | P6 | P7 | P8 | P16 | P17 | P19 | P20 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| dive_en.txt | 91,000 | dh01, dh02, dh03 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| shop_en.txt | 13,200 | al08, then Traverse Town tw01 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| magic_en.txt (Fire cast) | 5,700 | End of the World ew30 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| al_en.txt | 8,500 | Agrabah al03, al06, al08 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| aw_en.txt | 12,800 | Wonderland aw01, aw03 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| dj_en.txt | 15,500 | Deep Jungle tz03, tz13, tz15 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| he_en.txt | 16,800 | Olympus he01, he02, he03 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

None of them ran: 7 routes, ~163,500 frames, 20.5 M program runs (P18 8.8 M, P0 5.7 M, P11 1.6 M, P13 0.55 M; P12
13,530, in the Dive only). Read from the game's C, each is a special case:
- **P6** replaces P0 for the whole map (game/field.c func_00100988) while a light record of kind 3, a point light, is
  active (gfx/light.c func_00122ab0 sets `D_002BC0A8` bit 4). The VM makes those (vm_lib.c func_001ce9b0 / func_001ceac0);
  no route above meets one.
- **P7** draws a map layer while it fades in or out (gfx/grideff.nostrict.c func_00108708), started by the VM's
  library calls func_001d9880 / func_001d98d0.
- **P8** is the lens bulge (gfx/sceneeff.c func_00104268, from the VM, vm_lib.nofill.c), an event effect.
- **P5** is a prop's shadow silhouette (gfx/shadow.c func_00127b98) for actors with `x370` bit 39 (static props).
- **P16 / P17** are lit / skinned actors whose spawn record has bit 4 of `x4` (full clipping, renderer-spec 2.3.1).
  The census's actors are unlit; a point light makes the party lit, and then P16 runs (below).
- **P19 / P20**: three models' object scripts (renderer-spec 2.3.1: xa_tz_3020 in tz12, he03 and he07; xa_ex_2430 in
  pc05 / pc15). dj_en.txt does not reach tz12, and he_en.txt's he03 never set the part bit. **Not made native**: the
  rule was to do them only if they show up.

So the order by frequency is moot. All of them are rare, and the work is done for completeness: no 3D draw of these
programs still needs the translated VU1 code, P17 and P19 / P20 aside.

**What is native** (host/port/vu1_draw_rest.h; the listings, read with `find_vu1.py --disasm N`, are in its header
comment). Each one is handed over in a payload natdraw.c already draws, so natdraw.c and shadergen.c are unchanged.
vu1.c gets one include and two dispatch lines.
- **P5**: P0's payload, one matrix (vf01-04, the EE's full transform), every triangle drawn double-sided (P5 has no
  flag, cull, clip or ADC), each colour FTOI0(qw6), F 255. Tags that are not a TRISTRIP with PRE go to the program.
- **P6**: P0's payload with each vertex's colour: `c = ITOF0(rgba) x qw6`, then `c.xyz += qw33.xyz x |d|` when
  `d = |p - qw32.xyz| - qw32.w` is negative, then xyz clamped to 0 .. 255 (alpha not), then FTOI0.
  - A quirk of the microcode: the light colour is loaded into vf20, which holds the next vertex's position, and the
    position is reloaded with LQ.xyz. So the vertex after a lit one is transformed with w = qw33.w.
  - The game's lights have colour w 1.0 (vm_lib.c func_001ce9b0), where that changes nothing.
  - A batch whose qw33.w is not 1.0 goes to the program.
- **P7**: nd_23's P2 payload with the tag's PRIM word replaced by 0x313E4000 (TRISTRIP|IIP|TME|FGE|ABE|CTXT2). qw48 is
  left alone.
- **P8**: P0's payload with the three blocks (positions, float colours, STQ) read as one vertex each, STQ as sent
  (natdraw.c put0 takes q from the vertex). These go to the program:
  - a position whose w is not 1;
  - a tag that is not a strip;
  - a tag with FGE. F is FTOI4 of w x Q, which is 1 or 0 by the VU's own rounding; the grid's tag has no FGE.
- **P16**: P12's stream, set-up and lighting with P15's polygon clipper (the listings differ only there). nd_12_build's
  payload (P11's with KH1_NAT_VCOL), the GPU clipping. Entered and idle at 00a.
- **Not native: P17.** It ran nowhere. Its stream is P13's, but it keeps the index pointer, the lane's return address
  and the palette base in vi06 / vi07 / vi08 (P13: vi08 / vi09 / vi06). Reusing nd_13 means remapping a ~700-line parse
  that feat-DI-improvements also changes, which is left for later.

**Switches.** config.txt `natp5=0`, `natp6=0`, `natp7=0`, `natp8=0`, `natp16=0` (host `KH1_HOST_NATP5` ..) put a program
back on the VU. All are on by default. The Vita log's `natp-rest=` line counts runs drawn / given back a window, when
any ran.

**Checks.**
- **NATCHECK (`KH1_HOST_NATPCHECK=1`, host, with or without the native renderer).** Each batch's payload is built, the
  program runs as usual, and its kicks are compared vertex by vertex with the payload:
  - the screen position (the payload's matrix) within 1/8 pixel;
  - colour, ST / Q and F (where FGE sees it), on vertices of triangles the program draws;
  - the triangles each side draws.
- **No route reaches these programs, so `fx` pad steps (host/null/pad.c) start the effects the way the VM's library
  calls do:**
  - `fx pointlight R`: a kind-3 light at the player;
  - `fx grid I N`: map layer I faded in over N frames;
  - `fx lens A B`.
- **tests/host/pads/natp_fx_en.txt** loads save 05 (End of the World) and runs all three.
  - Host (`TRACE=2 VU1=1 VU1TR=1 NATPCHECK=1`, to frame 5,200). In all four, no position, colour, ST or F differs, and
    no triangle is drawn by the program only:
    - **P6**: 84,051 runs (3.2 M vertices).
    - **P7**: 900 runs. The 1,200 "native only" triangles are the guard-box clips the GPU does itself, as for P2.
    - **P8**: 9,600 runs (480,000 vertices).
    - **P16**: 56,034 runs (3.75 M vertices). The point light lit the party, which carries the full-clipping bit.
  - This run found P6's quirk: the first `fx pointlight` gave its light colour w 0.
- **Against the translated programs on random batches.** A local test, not committed: it runs the user's tr_5, tr_6,
  tr_7, tr_8 and tr_16 through the same check. 8,000 batches each, scalar and NEON builds alike:
  - P5, P6, P7 and P8 are exact.
  - P16 has one colour off by one level in 241,762 vertices. That is nd12_colour's float rounding, shared with P12.
  - Hand-backs: P6's light w (1 in 8 by design), and P8's FGE tags.
- **tests/host/vu1rest_test.c** (port_selftest.sh) checks the payloads against the programs as their listings read:
  - P5's colour and flags, P6's light and clamps, P7's patched PRIM against nd_23's payload, P8's blocks, P16 against
    nd_12's payload and slots;
  - the idle PCs and the hand-backs.
  It ran 689,924 checks, all passing.
- **Vita3K (0.0.701, natp_fx_en.txt, renderer=native).** Window pictures at frames 3450 (before the effects), 3800
  (the point light), 4150 (the layers fading) and 4560 (the lens). They were taken with all five on (the default) and
  with `natp5=0 .. natp16=0`. The pictures are kept in the side-session notes, not in the repository.
  - Native, a 2 s window drew P6 ~3,300 batches, P16 ~2,200 and, after the lens step, P8 ~800, none given back.
  - **P7 drew ~90 a window and gave ~7,500 back.** That is nd_23's own rule, shared with P2 / P3: a batch with a
    vertex outside the VU's z planes goes to the program, and the faded layers here are full of them.
  - The pictures match, with one difference: the floor right of the cake under the point light is darker with the
    programs. **It is the GS path, not P6.** A third run with `natp0=0 natgrid=0` and no light draws the same darker
    band. Native P6 looks like native P0 plus the light. The GS path's map drawing is ggdrn's area.
  - The lens pictures, native and on its program, are the same.
  - Pace is the same in Vita3K: ~120 frames and 1.4-1.5 s of submit a 2 s window both ways, mostly GPU waits.
- **Vita (2026-11-10, Shay's Vita, VPK 0.0.702 = this branch merged with main 0.0.67+, tools/vita/hw_run.sh
  `renderer=native fps=1 frames=5600`, tests/host/pads/natp_fx_vita.txt).** natp_fx_vita.txt is natp_fx_en.txt for the
  Vita's own card: summon_vita.txt's way to save 05, then the `fx` steps from frame 3,900. There were four runs,
  alternated: the default twice and `natp5=0 .. natp16=0` twice. Pictures a second come from the watchdog's `shown`
  over the same frame ranges:

  | Frames | natp on (two runs) | natp off (two runs) |
  | --- | --- | --- |
  | 3,300-3,900, before the effects | 8.6, 8.7 | 8.7, 8.7 |
  | 3,920-4,300, the point light (P6) | **8.2, 8.1** | 7.2, 7.2 |
  | 4,310-4,400, light and fading layers (P6, P7) | 7.5, 7.5 | 7.0, 7.2 |
  | 4,810-5,550, after the lens step (P8) | 8.0, 7.9 | 7.7, 7.7 |

  - What ran natively, by the `natp-rest=` line, over a whole run:
    - **P6**: ~63,700 batches drawn, none given back.
    - **P7**: 18,000 drawn, 14,100 given back. That is far fewer given back than Vita3K's 0.0.701 (~99%), because main's
      near-plane clip (natp23clip, 0.0.39) now takes many of the batches nd_23 used to give back.
    - **P8**: ~9,300 drawn, none given back.
  - The programs' VU time from frame 3,920 to 5,550 (`vu1 programs`, summed): P6 2.8 s on against 9.9 s off; P7 3.0 s
    against 4.1 s; P8 0.35 s against 0.48 s. What P6 still shows with natp on is its runs that do not start at a batch
    entry; P7's is the batches it gave back.
  - The game thread is full (~1.85-1.89 s of each 2 s window) both ways, so the gain in the light (+1 picture a second)
    is the VU time taken off it.
  - **P16 did not run on the Vita** in either setting: the Vita card's save 05 draws the party with P12 under the light,
    where the host's card (and Vita3K's) gave P16. So P16 is checked on the host and in Vita3K only.
  - Every run ended at `frames=`, and hw_run put the Vita's own files back each time.

VPKs: 0.0.70 was built before P6's light-colour hand-back and the pad step's fix. 0.0.701 is this branch before the
merge with main. **0.0.702** is the merge, with P7's PRIM on z23_clip's records (below), and is the one run on the Vita.

**Merging main (2026-11-10).** main's near-plane clip (natp23clip, `z23_clip` in vu1_draw.h) adds triangles after
nd_23's strip as records of their own, each carrying the batch's own tag. P7 forced its PRIM on the first record only,
so its clipped triangles would have drawn with P2's PRIM. It now sets the PRIM on every record. vu1rest_test gives P7
batches that cross the near plane (~2,950 a run with clipped records). It fails with the old code and passes now, with
759,029 checks. The in-game host check repeated on the merge gives the same numbers as above, with 0 differences.

### Stage 2: P14 natively (2026-11-10, natp14; config `natp14=`, host `KH1_HOST_NATP14`)

P14 was ggdrn's; it was finished while ggdrn was away. It is renderer B's lit, skinned program: renderer-spec 2.3's
table gives it to a skinned part (`g & 1`) of a lit draw (`x48 & 1`), with or without full clipping.

**The census, more routes** (as "Stages 2 and 3: the rest" above: host, en.iso, the user's card, every program on the
VU, `KH1_HOST_VU1CENSUS=100`, tools/host/vu1census.py). These are the tests/host/pads routes the first census did not
run:

| Route | Frames | Rooms reached | P14 | P17 | P19 | P20 |
| --- | --- | --- | --- | --- | --- | --- |
| di_start.txt | 26,100 | dh01-03, the Destiny Islands room dh00 | 0 | 0 | 0 | 0 |
| fight_en.txt (the Dive with the Shadows fought) | 18,000 | dh01-03 | 0 | 0 | 0 | 0 |
| summon_en.txt | 13,800 | End of the World ew30 | 0 | 0 | 0 | 0 |
| gbx_en.txt | 13,800 | Agrabah al08, Traverse Town tw01 | 0 | 0 | 0 | 0 |
| gummi_en.txt | 15,900 | al08, the world map, the flight | 0 | 0 | 0 | 0 |
| wm_en.txt (`KH1_HOST_OVL=stub`) | 12,000 | al08, the world map | 0 | 0 | 0 | 0 |
| natp_fx_en.txt (point light, layers, lens) | 5,100 | ew30 | 0 | 0 | 0 | 0 |
| load_en.txt | 4,800 | ew30 | 0 | 0 | 0 | 0 |
| title.txt | 3,000 | (the title) | 0 | 0 | 0 | 0 |

With the first census, that is 16 routes and ~276,000 frames, and none of P14, P17, P19 or P20 ran. Left out:
di_jump.txt (di_start's opening and a jump, both counted above), garage_en.txt (the world map's Gummi menu: wm.x as in
wm_en.txt), dive.txt (the Japanese disc's older route) and the `_vita` routes (the Vita's card). **So P17, P19 and P20
stay on their programs** (the rule: native only if they run). P14 does not run either without a light; it was made
native as stage 2 planned, and the lit Dive reaches it. natp_fx_en.txt's point light gave P12 and P16 (the
party, not skinned), not P14. In the lit Dive below, the full-clipping skinned case still goes to P14 (renderer-spec's
`+8` row), so P17 did not run there either.

**When it runs.** The lit bit comes with a point light: `fx pointlight` (natp-rest's pad step, a kind-3 light record
as the field VM's library calls make) turns renderer B's unlit draws into lit ones (P11 / P18 -> P12) and P13's into
P14. No census route has P14 (above). With a light made in the Dive, P14 runs wherever P13 drew:

| Host run (en.iso, all programs on the VU) | P13 | P14 |
| --- | --- | --- |
| dive_en.txt to 18,000, no light | dh01 3,200-10,200 and dh02 / dh03 16,500-18,000: 549,045 | none |
| the same with `fx pointlight 800` at 5,000, 9,000, 16,600, 17,300 | dh01 3,200-4,100 only (before the first light) | dh01 6,700-10,200, dh02 16,700-17,100, dh03 17,200-18,000: 402,535 |

In dh01 the skinned model is Sora during the events (the pedestals, "You've chosen the power of the warrior"), as
docs/native-renderer.md's natskin pictures found; in dh02 / dh03 it is whatever P13 drew there.
**tests/host/pads/natp14_lit.txt** is di_start.txt's Dive with the light made at 5,000 and 8,950; it is the route the
checks below use.

**The listing** (`find_vu1.py --disasm 14`, 209 words) is P13's with P12's lighting:
- the same records: op 0 matrix records of 1 + 7 qwords (the palette base, `w` 1, and its entries), op 2 the index
  stream, op 1 the vertices (a qword whose `w` is the bone count, then the bones' pre-weighted positions, then STQ);
- a slot's load (vf05-11 / vf12-18 / vf19-25) and a palette entry's take the record's 3 light rows with the matrix
  (P13 reads 4 of the 7 qwords, P14 all 7);
- the bone count's qword is the vertex's normal (xyz). It is lit by the **first** bone's light rows as that bone's
  load leaves them (0075-0077); the later bones' light rows are loaded but not read. The colour is then P12's:
  `n' = max(L x n, 0)`, `c = C x n' + A` (MULAX / MADDAY / MADDAZ / MADDW from qw2-5), `min 255`, FTOI0, alpha
  `max(A.w, 0)`;
- the lane routines are at 025 / 029 / 02d / 031 (P13: 021 ..), the set-up 000-009 (vf01-04 from qw2-5, vi12, vi13),
  the idle PC 00a (P13: 006).

**What is native** (vu1_draw.h `nd_14`; `nd13_core` gains `lit`): the run is walked by nd13_core with P14's lane
base, the light rows kept with each slot and palette entry, and each vertex's colour from `nd12_colour` (P12's, which
was bit-exact against tr_12) on its first bone's light rows. natskin is off for it, so the colour takes the STQ qword's
word 3 (`KH1_NAT_VCOL`). The run goes over as **P11's payload**, as P12's: the GPU clips the guard band P14 culls, z
is not clamped (`KH1_NAT_LIN`), and back faces are culled (vi13 is 0x8000 in P14's set-up). What the run leaves is
written back: the slots' matrices and light rows, vi06, vi08, vi09, and I (2046), as nd_13 does. It is parsed every
frame (the colour changes with the lights). nd13_core's other callers (nd_13, the worker's build, the all-bones walk)
leave `lit` 0 and are unchanged.

**Not done: a natvb entry with the lighting on the GPU.** That would combine natvb13=2's GPU-skinned vertices with
natvb12's lit shader: a fifth vertex form (KH1GpuVertSk4 plus the normal and the colour block's index), a skinned lit
shader variant, its strides in gxm.c / vitagl.c / gxm_mock.c, cmdbuf's join kind, and natdraw.c's learn / payload /
check for P14, with a light-row matrix beside each bone's in u_m (at most 15 bones a run). It was left out because P14
runs on no route without a forced light; the CPU colour is the same work P12 did per vertex before 0.0.42.

**Checks.**
- **Against tr_14 on random runs** (a local harness, not committed: it compiles the user's out/gen/vu1_tr.c). Random
  P14 runs: slot loads, the palette's base and entries, index streams of the run's own and kept from before, 1-4 bones
  a vertex with weights, normals, light colours past 255 and ambient alphas below 0. nd_14 builds, tr_14 runs, and
  `nd_14_check` compares them (as KH1_HOST_NATCHECK does). tr_14 itself was first compared with the interpreter on
  the same runs: no difference.
  - 8,000 runs, all handed over; 168,389 vertices (112,138 summed from 2-4 bones): **0 colours differ** (the four
    RGBAQ bytes the GS reads), no drawn vertex more than 1/8 pixel off (worst 1/16);
  - the state each leaves (vf05-25, vi06, vi08, vi09, I, the idle PC) identical in all 8,000;
  - triangles drawn by both 61,010, by neither 68,229, native only 7,011 (the guard band the GPU clips), the program
    only 11: slivers whose sign the 12.4 rounding decides (|cross| at most 1,210 against ~2,500 that rounding can
    move for those edges), as P13's check has.
- **In the game (host, `KH1_HOST_NATCHECK=1`, all programs on the VU, natp14_lit.txt to frame 10,200).** P14 ran
  256,025 times (dh01, 6,700-10,200); the check's last count, at 236,000 runs and 10,455,122 vertices: **0 colours
  differ**, no drawn vertex more than 1/8 pixel off (worst 1.01 sixteenths); triangles by both 3,435,011, by neither
  2,278,893, native only 7,750, the program only 6,480 (0.19 %; the ones printed are slivers of |cross| 2-73). P13's
  check on the same model unlit had 5,314 by the program only of 2,541,733 (docs/native-renderer.md), the same rate.
  The dive_en.txt variant with four lights (to 9,800) gave the same: 8,791,524 vertices, 0 colours, 0 far.
- **tests/host/vu1p14_test.c** (port_selftest.sh): 4,000 random runs through nd_14 and, on the same stream, nd_13.
  - The records and matrices must be nd_13's, with KH1_NAT_VCOL and the colour added.
  - The slots' matrices, vi06, vi08 and I must be nd_13's, and vi09 4 on.
  - Each colour and the light rows each slot is left with are checked against the listing walked on its own in the
    test.
  - The hand-backs (9 bones, a lone bone of weight 0) must be taken both ways.
  - 133,562 checks, 0 failed. vu1p13w, vu1p13vb, vu1p12vb, vu1rest, vu1feed, vu1chain, vu1one, vu1owe and vu1p23vb
    still pass.
- **Vita3K (0.0.90, renderer=native, natp14_lit.txt to frame 10,000).** With natp14=1 the log's `natp14=` line
  counts 5,000-7,800 P14 runs drawn a 2 s window (220,000-350,000 vertices), none given back. Window pictures at
  ~7,000, ~8,000 and ~9,500 against natp14=0 show the same scene with Sora lit the same way. The captures are of a live
  window and land a few frames apart, so they were compared by eye, not pixel for pixel.
- **Vita3K, the rooms without P14.** Traverse Town (shop_en.txt to 13,200), Deep Jungle (dj_en.txt to 15,800) and the
  Destiny Islands room (di_start.txt to 28,950) were run both ways too. P14 ran in none of them (no `natp14=` line in
  either log). The switch only acts when P14 runs, so these runs check that nothing else moved. Traverse Town's pictures
  (the Accessory Shop) and Destiny Islands' (the islanders' event) are the same scene both ways. The Deep Jungle runs
  had drifted apart by frame 11,000: Sora was in a different place in tz03. That is Vita3K's timing over the fight, not
  P14. The pictures are in the side-session notes, not in the repository.
- **Vita: not run yet.** VPK 0.0.90 is this branch.

### VU1: the last programs, and the Gummi programs' coverage (2026-11-11, vu1-rest)

The goal was that no VU1 program runs on the interpreter and that the Gummi programs draw natively. Where things stand:

**P9 and P21 now translate.** tools/vu/vu1_translate.py left them to the interpreter with "pc ... outside the program".
They do not jump anywhere. `find_entries()` guesses an entry two pairs after every `[E]`, because an MSCNT may go on
there. In these two programs the pairs after the last `[E]` run off the program's end:
- P9 is 10 pairs (`LQ`, `RINIT`, `[E]` at 7): VU1's random seed, sent once at boot. No rendering program reads R.
- P21 is 113 pairs, `[E]` at 0x6d. It is the VU0 Euler-to-matrix program. Its VCALLMS 0 is already C (PlatVu0RotRows,
  stage 9), and VU1 never runs it.

The fix (`translate()` in vu1_translate.py) applies only when a program fails:
- Each guessed entry is built on its own, and the ones that fail alone are dropped. Entry 0 never is.
- A run from a dropped entry finds no case in `tr_N`'s switch (`default: return 0`), so it runs on the interpreter as
  before.
- The 25 programs that translated before (20 of the ELF's, P100-P104) come out byte-identical.
- out/gen/vu1_tr.c now holds 27 programs: all 22 of the ELF's and the overlays' five.

**What runs on the interpreter, counted.** `KH1Vu1Stats` gains `in_*`: the interpreter's runs and pairs, by why:
- no translated program matched micro memory;
- a translated program's entry with no C;
- the rest of a run that lost its way (a JR the translation did not know).

It also records the first such run's micro words and pc. The host's `vu1 frame` line prints them, and the Vita has a new
watchdog line, `vu1 runs: N, M as C, K interpreted (...)`. Neither P9 nor P21 ran on VU1 on any route measured: the
host's VU1 counts nothing before the first 3D frame (frame 2,700 on gummi_en), so P9's boot send never reaches the port's
VU1. They do not appear either in
any of the 138 Vita and Vita3K logs kept in the worktrees (no `vu1 programs` entry of 1 ms or more), so they have no hot
path to make native.

**The Gummi programs (P100-P104, wm.x / gb.x's C0-C4).**
- C0, C1 and C3 have been native draws since 2026-11-04 / -09 (`natgummi=`, `natgummi3=`; native-renderer.md "The
  Gummi engine" and "C3 as native draws"). Their parse hands each batch run over as P0's payload, so no VU1 program
  runs for them after Depart.
- C2 and C4 are dead code on the disc. No caller passes their index, and nothing refers to C4's upload (renderer-spec
  2.5). They stay translated, and none of the runs below reached them.

Coverage along gummi_en.txt (title, Agrabah, the world map, Warp Hole, Depart, the flight; 0.2.50 = main + this branch):

| Run | VU1 runs | As C (translated or native) | Interpreted | Gummi native draws (handed back) |
| --- | --- | --- | --- | --- |
| host, TRACE=2 (programs only, `KH1_HOST_VU1TR=1`), to 9,900 | 2,311,543 | all | **0** | (native renderer off at TRACE 2) |
| host, `KH1_HOST_VU1TR=2`, to 9,000: every run translated and interpreted from the same state, compared | 1,927,321 | 1,927,321 checked | - | **0 differ** |
| host, TRACE=5 (native renderer on), to 9,600 | 2,311,543 | all | **0** | C0 / C1 426,570 (0), C3 630,242 (0) |
| Vita3K 0.2.50, defaults, to 9,300 | ~2.2 M | all | **0** | C0 / C1 415,086 (0), C3 558,607 (0) |

**Vita3K, `natgummi=0 natgummi3=0` against the defaults** (0.2.50, gummi_en.txt, `hold=` captures at 7,400-9,000).
Vita3K is not a hardware proxy:
- Over the run, P100 took 2.2 s native and 7.4 s as translated C, P101 3.3 s and 13.4 s, P103 8.8 s and 30.2 s.
- The flight's counter read 24-27 fps native and 10-15 with the programs.
- The captures show the same scenes, Vita3K's timing apart. Most of the differing pixels are the side bars: with the
  programs the flight fills only the 4:3 middle of the wide view (their guard box). This was so before this branch.
- Pairs are in the side-session notes (vu1-rest-shots).
- The `shot=` PPMs are black on Vita3K (it reads the target's CPU copy), so window captures (`hold=`) were used.

**The step after: the Gummi batches on the GPU's lighting, cached.** The parse still runs every frame on the game
thread: it reads the batch from VU memory after the walk unpacked it there, lights each normal on the CPU and writes
a payload. Removing that is stage 6's pattern:
- an entry per batch, keyed by its chain's EE address (the models' prebuilt `CALL`ed batch chains, renderer-spec
  2.5.1);
- the positions, ST and index lists kept on the GPU;
- the lighting in the vertex shader.

Run dumps from the flight (`KH1_HOST_VU1DUMP`, 1,320 C0 / C1 / C3 batch runs) show the lighting fits P12's existing
lit form (vertex.h `KH1_VERT_LIT`, natdraw.h "P12's lit entries"), so no new shader is needed:
- vf05-08's w column is 0 and vf08.xyz is 0, so the 4th lit lane is the constant max(vf08.w, 0) = 1.
- In the dumps looked at by hand, only vf05-07's x lane is non-zero (one light direction), and vf09-12 is the colour
  matrix, with vf12 the ambient (0.7) and its w 1.

So `n' = max(L x n, 0)` with L = vf05-07, then `c = C x (n', 1)`. A per-vertex multiplier (C0, C3) or the
material's (C1) becomes one colour block per multiplier (ci). The order of the rounding moves: (M x mul) x n' against
the program's (M x n') x mul, so expect up to one level of difference. An entry would check these conditions at a
hit and fall back to nd_gum otherwise.

What blocks it is the walk, not the shader:
- A batch arrives as many small unpacks: a V4-8 header, V4-32 leading qwords, one masked V3-32 run for the positions
  and normals, and V4-32 / V4-8 command lists.
- The Gummi programs are no natchain readers. So a hit must skip those unpacks at the `CALL` (natcall's pattern for
  renderer B), which is dmawalk.c work in the area the DMA walk's own retirement is reworking.

It is left for after that lands. Measure it on the Vita first: the last hardware profile of the flight (0.0.49, before
the lighter parse and upkmask were all in) had the parse at ~0.6 s of a 2 s window.

**ggdrn's branch** (`origin/feat/NEON_WORKER_GS`, read 2026-11-11) has nothing VU1-specific to take. Its plan's "upkmask=1
and the additional native Gummi path" are main's `upkmask` and `natgummi3`, both already on main. Its other changes (cmdbuf, batch, texcache, vu0r) are not VU1.

**Vita: not measured.** The 0.2.50 baseline flight (gummi_vita.txt) stopped at frame 3-4 on the Vita's first disc
reads twice, as another session's 0.2.20 run did on the same evening. The Vita needs a restart; nothing in this branch
touches the disc or the sound. The flight on the Vita, with the new `vu1 runs:` line, is still to do.

### Stage 4: textures from the source, not from GS memory

The upload half of retiring the GS memory model (the third current step starts this; this stage finishes it).

- At the walk, an IMAGE transfer whose source is in EE memory is recognised (BITBLTBUF / TRXPOS / TRXREG and the
  data's address) and the texture cache keyed by **source pointer + CLUT** (renderer-spec 5) decodes from there
  when a draw first reads it. gsmem stores the pixels only when something reads GS memory back: a target read as
  a texture ("target N"), a local-to-local copy, the font in the Z buffer's top byte, a CLUT load from a region an
  upload just wrote.
- The CLUT cross-fades (renderer-spec 4.13) stay as palette textures with a per-frame palette upload.
- **Gain**: GS worker −0.3 to −0.6 s beyond what step 3 takes (GIF image blocks, big and small uploads, image
  qwords: ~1.1 s today).
- **Tested by**: gxmcheck pictures with `gsstore=lazy` and `gsstore=all` identical over the Dive and the menus;
  a debug mode that does both and compares every texture the GPU reads against gsmem's decode.

### Stage 4, first part: renderer B's uploads bound to their source (2026-11-10, config.txt `texsrc=`, host `KH1_HOST_TEXSRC`)

Built on ggdrn's feat/NEON_WORKER_GS (0.0.68) and aimed at item 2 of its hardware-level plan: renderer B's
per-frame texture uploads (func_0015ff78, ~2.6 M image qwords a 2 s window on the Vita, ~463 ms of w_block, ~240 ms
of it comparing bytes that did not change). **On by default from 0.0.922** (`texsrc=1`; `texsrc=0` gives the old path back). 0.0.921 had it off by default and is the one
measured below (0.0.92: the same without the block lists and the store timer).

**What the uploads are.** func_0015ff78's GIF sends reach the GS worker by reference (gifref, 0.0.46: w_block_ref
hands the worker the address of the game's own texture data); each is a whole IMAGE packet, almost always a
rectangle of whole blocks (CT32, T8, T4) streamed through a few slots (A, B, A ...). Before, every one went through
kh1_gsmem_image_same (imgtrust's sample, else the whole hash or compare), then kept blocks (kb_try / kb_apply, the
bytes waiting under kblazy), and every texture lookup after it missed its stamp and was found again by the blocks'
hashes. On the host's Dive (title to 11,600) imgtrust took 120,623 uploads by sample and checked 457,336 whole.

**texsrc=1** (gsmem.c `kh1_gsmem_image_src`, dmawalk.c img_piece for w_block_ref's blocks only):
- **The upload is bound, not stored or compared.** Its blocks take the stamps, versions and drawn bits a store that
  changed them would leave; their bytes wait in the source (`sb_of[b]`, in kblazy's `lz_list`). Every lz_* hook
  (whatever reads or stores those bytes: CLUT loads, pixel / block / rectangle reads, raw words, signatures, local
  copies, sprites, the frame copy for the GPU thread) stores the block from the source first (`sb_put`, through
  band_*'s block stores, so the block's content hash comes for free). The same source over the same rectangle
  again, every block still waiting or stored from it and untouched since (its version still the binding's), and the
  source's sample the same, changes nothing at all (`the same binding again`).
- **The texture cache keys such a texture by its source** (texcache.c, `KH1TexSrc` / `KH1TexSrcRead`): on a stamp
  miss for a TEX0 that is exactly a binding's rectangle (at 0, 0, TW x TH, its DBW the TBW), the entry decoded from
  that source (address, size, sample) is the answer, without the versions, signatures or GS memory; else the
  texture is decoded from the source (only while every block still waits there: the frame it was bound in, gifref's
  rule) and kept as any decode. Indexed textures stay indices with their palette from the CLUT as before, so the
  CLUT cross-fades are still palette textures with a palette per frame.
- **GS memory gets the bytes only when something reads it**: what reads GS memory back (a target read as a texture,
  a local copy, the font in Z's top byte, a CLUT load from an uploaded region, the store path menu-bg-fix made read
  GPU targets) goes through the same hooks. The frame copy for the GPU thread still takes every block (the GPU
  thread's target uploads and loose textures read it), so a slot's last texture of the frame is stored once.
- **Safety**: a source is the game's own data (gifref's rule: a model's texture bytes change only when a load
  replaces them). A binding's source sampled again when its first block is stored, and before any decode from it,
  counts `sources changed by then` (0 everywhere below); a decode from a changed source falls back to GS memory.

**texsrc=2 is the check mode**: every upload stored as before, then noted as a binding whose blocks stop counting
when anything would have stored them; each texture lookup that a binding answers decodes it from the source and
compares it with gsmem's decode (pipes.c src_check; host `texsrc check:`, Vita `texsrc=` line's `check:`).

**Checked on the host** (x86 `-m32` under qemu, `KH1_HOST_TRACE=2 GSQ=1 GPUQ=1 RECQ=1 VU1=1 NATIVE=1 WIDE=1 NATVB13=2
CLOCK=1 GSQ_CHECK=250`):
- **Check mode, 0 differences**: dive_en.txt (title, menus, the Dive to 11,600): 127,093 uploads bindable (5.0 M blocks),
  54,864 textures (1.05 G texels) read from a binding, 0 differ; shop_en.txt (Traverse Town to 14,000): 24,399 uploads,
  12,198 textures (799 M texels), 0 differ; di_start.txt (to the Dive's Destiny Islands room, 26,000 frames): 391,249 uploads, 180,974
  textures (3.45 G texels), 0 differ. (At ~26,200 the host run stops in vu0r's vr_sd64 at eventse/dh_003, a store to a
  pointer with the EE's uncached-mirror bit: the host side of 0.0.68's Vita fix; main's di_start run does the same.)
- **GS digests the same**: texsrc=0 and 1 over dive_en.txt give the same state and memory digests at every 250th frame
  (KH1_HOST_GSQ_CHECK), so GS memory ends up byte for byte the same once the waiting blocks are stored.
- **tests/host/gsfast_test.c `src_test`**: texsrc 0, 1 and 2 over random streams through slots that share pages, with
  draws, pixel writes and reads, block reads, CLUT loads, raw words, signatures, frame copies and rectangle decodes
  between: the same answer at every read (texsrc=1: the stamps' moves left out), and every texture a binding answers
  decodes from its source as GS memory reads it. Mutations caught: a wrong block offset, a wrong T4 decode, a missing
  frame-copy page mark. Passes on arm64 NEON (macOS) and in the small-pool `lz` build.
- **Vita3K** (0.0.92, dive_en.txt, `vu1=1 renderer=native wide=1`): texsrc=0 and 1 both reach 11,588; window captures
  at ten frames from the title to the Dive's end show the same pictures (renderer B's characters at the weapon
  choice, the Dive's rooms); texsrc=1's log: 127,511 uploads bound, 18,116 of them the same binding again, 0 sources
  changed. (Vita3K's captures land a few frames apart, so they are compared by eye; picture hashes are the host's.)
  0.0.921 with texsrc=1 to 6,000: the same, its uploads now mostly `the same binding again` (240 of 240 a window).

**Host GS worker time** (the Dive, title to 11,600, same load, ms; qemu's times, not the A9's):

| the Dive, title to 11,600 | texsrc=0 | texsrc=1 |
|---|---|---|
| GS worker busy (three pairs, each pair run side by side) | 587,554 / 512,333 / 186,375 | 592,754 / 518,875 / 186,167 |
| image pieces (130 M qwords), last pair | 14,219 | **11,046** (-22 %) |
| of them: bound / kept blocks / other same bytes | 0 / 3,506 / 10,433 | 1,779 / 3,158 / 5,889 |
| texture lookups / CLUT loads | 6,981 / 5,361 | 6,094 / 5,115 |
| blocks stored from a source when read (1.05 M blocks, sampled 1 in 16) | - | ~7,895 |
| imgtrust: by sample / checked whole | 125,590 / 452,369 | 16,029 / 418,788 |
| texture cache: signature hits / a source's entry / decodes | 67,281 / 0 / 260 | 19,955 / 47,767 / 260 (50 from a source) |

So on the host the worker's time does not move: what binding takes off the uploads and the lookups (~4.3 s here)
comes back in storing the waiting blocks (1.05 M of the 4.3 M bound, nearly all at the frame copy: each slot's last
texture of the frame), which on x86 go through band_*'s plain C loops where kblazy copied kept blocks with memcpy
(5.33 M copies before, 4.58 M after). The Vita's block stores are NEON (the hash in the same registers), and its
cost was the other way round: the same-bytes checks are memory bound there (~33 MB a window, ~240-374 ms), which is
what binding removes; so the host says the path is right and cheap per upload, not what the Vita gains.
Remaining "other same bytes" with texsrc=1 are PATH2's streams (see below). The picture hashes
(`KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`, the display and 3D targets) are identical for texsrc=0 and 1 through frame
5,749 (23 frames; the stand-in rasterises slowly; the runs go on).

**Vita (2026-11-10, Shay's Vita, VPK 0.0.921, tools/vita/hw_run.sh `renderer=native fps=1`, dive_en.txt to
`frames=11600`).** Four runs, alternated: texsrc 0 / 1 / 0 / 1 (a0, a1, b0, b1). Every run reached `frames: stop`
and hw_run put the Vita's files back. Sums over the run's 2 s windows (106-107 of them), ms:

| the Dive on the Vita, title to 11,600 | texsrc=0 (a0 / b0) | texsrc=1 (a1 / b1) |
|---|---|---|
| pictures a second (`shown`) | 33.69 / 33.75 | 33.75 / 33.75 |
| GS worker busy | 154,099 / 153,280 | 152,947 / 152,907 (-0.5 %) |
| GS worker thread time (`threads:`) | 94,873 / 94,539 | 94,197 / 94,214 |
| the game waiting for the GS worker | 38,787 / 39,299 | 39,408 / 39,371 |
| image pieces (`gs blocks:`) | 13,883 / 13,776 | **11,875 / 11,858** (-14 %) |
| of them: kept blocks / other same bytes | 4,108 / 9,534 (812 MiB); 4,091 / 9,444 | 2,806 / 6,569 (428 MiB); 2,831 / 6,541 |
| uploads bound (count / ms) | - | 127,809 / 2,266; 127,765 / 2,276 |
| blocks stored from a source when read (sampled 1 in 16) | - | ~6,234 / ~6,203 |
| sources changed before their blocks were stored | - | 0 / 0 |
| texture lookups / CLUT loads | 5,862 / 4,771; 5,913 / 4,710 | 5,015 / 4,810; 5,031 / 4,770 |
| the GS worker waiting for the GPU thread (frame op) | 60,907 / 60,355 | 60,381 / 60,454 |
| the game's own code (`split:`) | 101,492 / 99,081 | 98,991 / 99,329 |

- **What binding was meant to take off, it does**: image pieces -2.0 s a run (-14 %): the same-bytes compare
  -2.9 s (812 → 428 MiB compared) and kept blocks -1.3 s, less the 2.3 s the bindings take; texture lookups -0.85 s (-15 %). The two pairs agree to
  within ~30 ms on each of these.
- **The worker's total moves ~0.8 s of ~153 s (-0.5 %)**, and pictures a second and the game's wait for the worker
  do not move. Part of the saving comes back as the waiting blocks' stores (the ~6.2 s figure is sampled 1 in 16 and
  overlaps the ops it runs in, the frame copy and the lookups, so it overstates). And on this route the worker is not
  what holds the frame: ~60 s of its 153 s "busy" is the frame op waiting for the GPU thread.
- So on the Vita texsrc=1 is correct and a little cheaper, not a gain in pictures. It is the default from 0.0.922
  (Shay's call, 2026-11-10): the next parts build on it, and being on gets it run on every route. The gain has to
  come from those parts (the stores at the frame copy, PATH2's streams), or from a route where the GS worker is what
  the game waits on. Routes not yet checked with texsrc=2: the worlds after Traverse Town, the Gummi flights and the
  cutscenes; a source rewritten before its blocks were stored would most likely show as `N sources changed` (a sample, not every byte) on the watchdog's `texsrc=` line, and
  `texsrc=0` is the way back.
- Pictures: hw_run takes no captures, so the textures are checked by check mode instead: a fifth run with
  `texsrc=2` (c2, the same route) compared **62,152 textures decoded from their source with GS memory's decode,
  0 differ**, and reached `frames: stop`.

**What is left of stage 4**: PATH2's texture streams (w_qwords, p2join: the Dive's map at 0x3600, ~18.8 s of the host
run's remaining "other same bytes") come copied into the GS queue's ring, so they cannot be bound yet: the walker
would hand them by reference as gifref does. (Done for the objects' inline textures by stage 6's p2ref, 0.0.941: their
pixels go to the worker by reference and are bound to their source; PATH2 data under CNT / NEXT tags, or outside the game image, is still copied.) gsimage.c's load paths (w_load, w_load_big) likewise. And the frame copy
still stores a slot's last texture each frame: the GPU thread's target uploads could decode from the source too.
(Done in the second part below, except the small loads.)

### Stage 4, second part: the frame copy, the large loads, and what stored the bound blocks (2026-11-11, config.txt `snapsrc=`, `ldsrc=`)

Built on the first part and on stage 6's p2ref (feat/stage6-objects, merged here unchanged: its worker op sets
blk_by_ref, so a whole PATH2 IMAGE packet given by reference is bound like gifref's). **The defaults after 0.0.984
are `snapsrc=1 ldsrc=0`** (0.0.98-0.0.984 had `ldsrc=1`; the Vita runs below found it slower); `snapsrc=0 ldsrc=0`
is the first part's behaviour, `texsrc=0` the path before stage 4. VPKs 0.0.98-0.0.984; the next VPK built from this branch has the new defaults.

**The frame copy (snapsrc=1, gsmem.c kh1_gsmem_snap_take).** The take stored every block still waiting in its
source into GS memory and copied its page, though the copy's readers (the GPU thread's uploads into targets and
loose textures) rarely read renderer B's slots. Now a waiting block bound this frame or the one before stays
waiting: the copy notes where its bytes are (`snp_src`: the block's top left pixel's byte in the source, its row
stride and PSM), and a reader that reaches it (kh1_gsmem_snap_block / _read_block / _read_rect) decodes it into the
copy then (`snp_decode`, NEON for CT32), on its own thread: the copy is the reader's between takes. Older bindings
are stored at the take as before (a source is kept to the frame it was sent in or the next: gifref's rule with a
frame to spare; `blocks stored at a take for their age`). A block noted with another source, or whose page's stamp
moved, moves its page's snap_ver, so loose textures keyed on it are read again.

**The large loads (ldsrc=1, gsimage.c load_big).** A large upload's kept copy (`big[k].copy`, the bytes the game
thread compared and kept, session 147d) is the upload's source as gifref's blocks are the game's own: with texsrc=1
the worker binds the upload to it, tagged with the copy's generation (part of the binding's identity and of the
texture cache's key), so the same bytes again change nothing. A copy is never overwritten while a binding may wait
in it: new bytes go into a new buffer and the old one goes to the worker (`w_big_drop`: its bindings given up, their
waiting blocks stored, the buffer freed after the next frame copy, when no note can point into it). Each op carries
its copy's address, so a queued op reads the buffer it was put for (by slot index, a replaced copy's op read the
new, smaller buffer with the old size: a host run faulted past an mmap'd chunk). With texsrc=2 the large uploads are
stored and checked as bindings. **Not done: the small loads** (`w_load`, PlatGsExecLoadImage under 64 KiB): their
bytes are copied into the GS queue's ring, which the walker reuses, and the game's buffer may change after the call;
binding them would need the kept-copy scheme for every small load.

**What stored the bound blocks before the frame copy.** On Vita3K (0.0.98) the notes were only the large uploads'
(~1,024 blocks a frame): renderer B's bindings were all stored on the worker before the take, so making the take
lazy saved little. A host diagnostic found the callers: `KH1_HOST_SBWHY=N` prints the first N textures whose
signature stores waiting blocks, with their binding; on the x86 host it also keeps a caller histogram of the
stores from a source (1 in 64 sampled with backtrace(), printed at exit for addr2line). Over the Dive to 6,000,
in the order they were found and fixed (all behind snapsrc=1; snapsrc=0 restores each):

| what stored them | share then | change |
|---|---|---|
| every sprite (kh1_gsmem_sprite / _flat_sprite: lz_all) | ~50 % | the sprite's frame and Z rectangles' blocks, once the model has taken it (a sprite it refuses stores nothing); a flat sprite's texture too (it reads texels in place); kh1_gsmem_read_tex its own rectangle |
| texture signatures | ~38 % | **views**: the Dive map's slot at 0x3600 is uploaded as CT32 (128x64, bw 2) and read as T8 (256x128, tbw 4) or T4, so the source key (exact rectangle and PSM only) never answered and the signature stored and hashed every block each frame. A texture all of whose blocks wait in one binding is now answered by it in any PSM (`sb_tex_view`, CT32 / T8 / T4 over CT32 / T8 / T4, blocks walked cell by cell past tex_blocks' 128): keyed by the source and the binding's rectangle; on a key miss the cache asks versions and signatures first and the entry that answers takes the key (kh1_gsmem_tex_src returns 2); a full miss stores the blocks and reads GS memory (a texel at a time through the binding's layout cost ~75 s of host lookups) |
| the slot capture's large upload, bound again every frame (draws mark its pages) | | the same binding again over pages a draw marked clears the marks as a same-bytes store does (no stamp, version or hash change) and keeps the binding |
| uploads that are not bound (kh1_gsmem_image), read_rect | ~60 % / ~25 % after the above | the blocks under the rectangle (`lz_cells`), not every block of its pages (a 16x16 CLUT beside a T8 slot stored the slot); a whole upload in one piece **drops** the source-waiting blocks it covers whole (they count as stored: stamp, version, page mark; a kept block is copied in) |
| lz_list overflow | | compacted (stale and repeated entries out) before anything is stored |

**Check modes.** `snapsrc=2`: the take stores as before, each waiting block first decoded as a reader would and
compared with what the store left. texsrc=2 now covers the large loads (bound to their copy) too.

**Checked.**
- **Host, check modes, 0 differences**: texsrc=2 over dive_en.txt to 11,600 (56,254 textures, 1.14 G texels),
  shop_en.txt (Traverse Town) to 14,000 (185,702 textures, 3.26 G texels), di_start.txt (the Dive's Destiny Islands
  room) to 26,000 (182,395 textures, 3.54 G texels).
- **Host GS digests** (KH1_HOST_GSQ_CHECK=250, the Dive to 11,500): defaults, `snapsrc=0 ldsrc=0` and `texsrc=0`
  give the same state and memory digests at all 46.
- **Host GPU pictures** (`KH1_HOST_GXM=500 KH1_HOST_GXM_HASH=1`, the Dive to 6,000): the display and 3D targets'
  hashes are identical for the defaults and `snapsrc=0 ldsrc=0` (24 of 24). Only with the GPU stand-in does the
  host take frame copies (3,573 here: 1.64 M notes, 1.2 M decoded by the GPU thread's readers), so these hashes are
  the host's check of the notes.
- **Vita3K** (0.0.982, dive_en.txt, `vu1=1 renderer=native wide=1 frames=11600`): defaults, `snapsrc=0 ldsrc=0`,
  `snapsrc=2` and `texsrc=2` all reach 11,580 and `frames: stop`; snapsrc=2 compared 2.14 M blocks, 0 differ;
  texsrc=2 63,942 textures, 0 differ; window captures at eight frames show the same scenes both ways (compared by
  eye: Vita3K's captures land a few frames apart). With the defaults the takes left 4.8 M notes over the run and the
  GPU thread decoded 3.6 M of them (the slot capture's and off-screen target uploads: pend_write reads those blocks).
- **tests/host/gsfast_test.c src_test** runs under snapsrc 0, 1 and 2 (frame copies read back by block and by
  rectangle), with other PSMs' views of the slots and textured sprites drawn into a slot's waiting blocks from
  another slot's texture; texsrc 0 / 1 / 2 must give the same answers. Mutations caught: no frame-rectangle flush for
  a sprite, no flush for an upload, dropping a block an upload covers only in part. It also caught a dropped kept
  block (kblazy's exact stamps), a check-mode block that is both, and an argument-order bug that only x86 gcc showed.
  **tests/host/gsimage_test.c** loads its large uploads under ldsrc 1 / 0 with texsrc 1, 2 and 0 and reads them back
  from GS memory and from the frame copy (802 bound, 430 copies replaced and freed). Both pass on x86 and arm64 NEON.

**Host GS worker time** (the Dive, title to 11,600, the three runs side by side in the kh1fast VM, ms; qemu's times):

| the Dive, title to 11,600 | texsrc=0 | texsrc=1 (part 1) | defaults (part 2) |
|---|---|---|---|
| GS worker busy | 117,739 | 119,241 | **111,605** (-6.4 % / -5.2 %) |
| image pieces (130 M qwords) | 7,300 | 1,263 | 1,178 |
| texture lookups / CLUT loads | 3,799 / 3,035 | 8,339 / 2,813 | 5,553 / 2,891 |
| blocks stored from a source (time sampled 1 in 16) | - | 2.99 M (~8,189) | 1.06 M (~3,015) |
| kept blocks copied when read | 5.35 M | 3.57 M | 86 |
| waiting blocks stored for a texture's signature | - | 2.03 M | 0.65 M |
| waiting blocks dropped under a whole upload | - | - | 2.99 M |
| texture cache: signature hits / a source's entry | 67,274 / 0 | 21,400 / 47,767 | 9,444 / 59,733 |

The host takes no frame copy in these runs (no GPU stand-in), so the table has no notes: what it shows is the
other changes. The texture lookups are still above texsrc=0's: the textures that are neither a binding nor a view
(a texture over two bindings, a T4 512x512 over a 512x384 binding) still store and hash their blocks for the
signature. On the Vita the stores are NEON and the frame copy's notes count too.

**On the Vita** (2026-11-11, `tools/vita/hw_run.sh`, dive_en.txt, `renderer=native fps=1 frames=11600`, two runs
of each setting; the two agree within ~1 %, the table gives their mean; s = seconds over the run):

| | off (`snapsrc=0 ldsrc=0`) | 0.0.984 defaults (`snapsrc=1 ldsrc=1`) | **`snapsrc=1 ldsrc=0`** (the new defaults) |
|---|---|---|---|
| GS worker thread (`threads:`) | 93.0 s | 97.6 s | **80.7 s (−13 %)** |
| GS worker busy | 155.5 s | 155.2 s | **146.3 s (−6 %)** |
| frame op: the copies | 5.4 s | 20.3 s | 7.9 s |
| frame op: waiting for the GPU thread | 58.2 s | 55.8 s | 65.8 s |
| texture lookups | 24.1 s | 9.5 s | 9.0 s |
| blocks stored from a source when read | 3.90 M, 18.8 s | 5.64 M, 24.6 s | 0.97 M, 4.5 s |
| GPU thread (`threads:`) | 93.1 s | 95.0 s | 94.4 s |
| uploads into targets written by the CPU | 12.6 s | 12.8 s | 12.5 s |
| game thread / the game waited for the worker | 112.2 / 51.6 s | 113.4 / 53.3 s | 110.7 / 52.3 s |
| watchdog windows / frames shown | 105 / 7,249 | 106 / 7,298 | 105 / 7,250 |

- **ldsrc=1 costs what it saves.** The GPU thread's uploads into targets read the large uploads' blocks every
  frame, so their bindings are stored at each frame copy anyway (0.0.984), and the fresh buffer per upload
  defeats the kept blocks (kept blocks copied: 3.5 M with ldsrc=0, 92 with 1). 0.0.983 (`snapsrc=3`'s behaviour:
  those blocks noted, decoded by the GPU thread) was worse: GPU thread 101.7 s vs 94.7 s, its target uploads
  21.2 s vs 12.8 s, the game waiting 63.7 s vs 51.7 s. So `ldsrc=0` is the default; `ldsrc=1` and `snapsrc=3`
  remain for comparisons.
- **snapsrc=1 with ldsrc=0** takes 12 s off the worker's thread. The worker is now ahead of the GPU thread (its
  frame op waits 7.6 s longer for it), so the game's waits for the worker do not drop: the GPU thread (stage 7's
  target uploads, the native renderer's submission) is what the game is waiting behind.
- **Check modes on the Vita** (0.0.983): `snapsrc=2` 2,138,649 noted blocks decoded and compared, 0 differ;
  `texsrc=2` 63,562 textures, 0 differ. Vita3K pictures were compared on 0.0.982 (above).
- hw_run.sh uploads the build's eboot.bin for each run; these runs were made at the user's request.

**What is left of the GS worker** (stage 7). By op on Vita3K over the Dive (0.0.982 defaults; Vita3K's times, not the
A9's, only for the share): the frame op `w_gpu_frame` ~68 % (on the Vita mostly waiting for the GPU thread, then the
frame copy), `w_block` (GIF packets: the GS path's register writes and vertex kicks, the image pieces not given by
reference) ~11 %, PATH2's `w_qwords` ~7 %, the small loads `w_load` ~8 % (ring copies, compared and stored),
`w_ppp` ~3 %, `w_load_big` ~1.5 %, `w_block_ref` ~1 %, and the queue's bookkeeping ops (`w_send`, `w_path1`,
`w_xstretch`, `w_xshift`) ~1.5 %. GS memory itself is still needed for what reads it back: render targets read as
textures, CLUT loads, the font in Z's top byte, local copies, the GPU thread's uploads into targets, and textures over
more than one binding. Retiring the worker means moving the GS path's draws (w_block's packets) to the native
renderer and the remaining readers to the sources, as stages 5-7 plan.

### Stage 4, finished: the loads, CLUT loads, textures over several bindings, the target uploads (2026-11-11, config.txt `ldtrust=`, `ldsmall=`, `clutsrc=`, `texmulti=`, `pendsrc=`)

Built on part two (main 8adefaf8). Every switch is on by default, 0 gives the path before, 2 is a check mode. VPKs
0.1.30 (the first Vita run below) and 0.1.31 (with clutsrc reworked).

**Where the loads' cost was.** Part two measured ldsrc on the GS worker, but its own Vita logs (0.0.984, `ldsrc=0`) put
the large uploads' cost on the game thread: gsimage.c's load_big compared every upload in full with its kept copy before
finding it unchanged, 23.4 s of the Dive's run (the title's New Game pages ~575 uploads of 288 KiB a 2 s window, ~0.8 s
of it; the Dive's slot capture restore ~0.1 s a window), and every one of those uploads was unchanged. On the worker,
the remaining whole compares (imgtrust: ~4,600 a window in the Dive's map, 15 by sample) were the small loads': their
bytes come copied into the GS queue's ring, at a new address each time, and imgtrust only trusts a source it has seen at
the same address. PATH2's DIRECT pixels, the first item left, are already all by reference since stage 6's p2ref:
0.1.30's census (dmawalk.h KH1_P2_*, the watchdog's `path2 pixels` line) counts 0 KiB still copied over the whole Dive
run of 776 MB (host: 0 of 783 MB), so nothing was left to do there.

- **ldtrust (large loads, game thread).** imgtrust's rule in load_big: a source found the same as the kept copy is taken
  as the same again by its sample (a word in 64) while it is the same address, no GS store into main memory wrote it
  since, no room change or disc read came for 60 frames, and it is not its frame of imgtrust's N (8) to be compared
  whole; a source the whole compare finds changed in place is never trusted again. `ldtrust=2` compares every upload
  and counts what the sample missed.
- **ldsmall (small loads, worker).** The small load's op carries the game's buffer address, the source's identity for
  imgtrust (gsmem.c kh1_gsmem_trust_id) while the ring's copy is sampled and compared. A word in 64 would leave a
  128-byte glyph two words, so these are sampled densely (every word of the first and last 64 bytes, then a word in
  256 bytes or 64 samples, whichever is denser). `ldsmall=2` compares the trusted ones too.
- **clutsrc (CLUT loads from a region an upload just wrote).** A CLUT load stored its blocks from the source they waited
  in before comparing them with the one kept entry of its address. Renderer B sends a different palette through the
  same CLUT blocks each draw, so (0.1.30's first cut, which compared the source's decode) none ever matched. A load
  whose blocks all wait in a source is now kept by that source: each block's binding (source, sample, generation, PSM,
  row length) and place in it, with the CLUT's address and format, key its own slot; nothing is stored when one is
  found. `clutsrc=2` stores and reads the blocks on a hit and compares the entries.
- **texmulti (textures over more than one binding).** A view (part two) needed one binding. A texture whose blocks all
  wait in sources over several bindings is keyed by each block's binding and its place there, block by block in the
  texture's order (the bindings' order is part of it), and answered and read as a view.
- **pendsrc (target uploads from the source).** The GPU thread's uploads into CPU-written targets (vitagl.c / gxm.c
  pend_write) take a whole CT32 block the frame copy only noted straight from its source's rows (NEON), not decoded
  into the copy and read back; with it the take notes the large uploads' blocks (ldsrc) instead of storing them, which
  is what made `ldsrc=1` cost what it saved (part two). `ldsrc` stays 0 by default: not measured on the Vita yet.
- Census counters: the blocks stored from a source by the reader that wanted them (gsmem.h KH1_SBW_*, the watchdog's
  `by reader` line), the small loads by size, PATH2's copied pixels by block kind.

**Checked.**
- **Host GS digests** (`KH1_HOST_GSQ_CHECK=250`, the Dive to 11,600, binary with 0.1.30's code): the defaults and all
  five switches 0 give the same state and memory digests at all 46; check modes in the defaults' run: ldtrust 14,272 of
  17,237 large uploads by sample, ldsmall 164,066 of 202,623 small ones, 0 misses counted.
- **tests/host/gsimage_test.c**: ldtrust (repeats by sample, a sampled change seen at once, an unsampled one within 8
  frames and the source never trusted again, a GS store stopping the trust, check mode), ldsmall (the same over the
  ring), the frame copy's notes read from their source as loaded (pendsrc). Mutations caught: no store check, no
  whole-compare frame. **tests/host/gsfast_test.c**: clutsrc under texsrc 0 / 1 / 2 and in check mode (a key without
  the sources caught: 17 differ); texmulti on a 64 x 64 texture over two 64 x 32 uploads, and every source key in the
  random streams naming the same texels each time.
- **Vita** (0.1.30, dive_en.txt to 11,600, `renderer=native fps=1`, one run with the defaults): reaches `frames: stop`;
  the game thread's large uploads 7.1 s over the run (part two's 0.0.984 with `ldsrc=0`: 23.4 s), 13,390 of 16,954 by
  sample; small loads 200,282, 163,800 by sample, ~21.7 s of the worker (1 in 8 timed); threads: game 92.6 s, GS worker
  80.7 s, GPU 95.1 s (0.0.984: 110.7 / 80.7 / 94.4 s, an older main: not an A/B). The off and `ldsrc=1` comparison
  runs stopped when the Vita's FTP server wedged (a restart brought it back).
- **Not done**: the Vita before/after table (alternated runs off / on) and a Vita run of 0.1.31 (the reworked clutsrc);
  Vita3K pictures; texsrc=2 and the other check modes over Traverse Town, the Gummi flight and a world past Traverse
  Town (host scripts for gummi_en / aw_en / dj_en are ready).

**What of GS memory is still needed, and why.** On 0.1.30's Dive run the blocks still stored from a source were the
texture signatures' (636 K: textures not all of whose blocks wait in a source, e.g. a T4 512 x 512 over a 512 x 384
binding, so neither a view nor texmulti answers), the CLUT loads' (273 K before clutsrc's rework) and uploads over part
of a waiting block (56 K). GS memory itself is still the store for what reads pixels the sources do not have: render
targets read as textures (the GPU's targets, loaded back through the stored frame), local-to-local copies, the font in
the Z buffer's top byte, the GPU thread's uploads into targets for blocks no source holds, partial and unaligned
uploads (not whole blocks), and the frame copy the GPU thread reads. Moving those means the GS path's draws to the
native renderer (stage 7) rather than more bindings.

### Stage 5: renderer B's draws as native calls (no chain, no walk)

The biggest structural step: the game's draw list hands its renderer B nodes to the native renderer directly.

- Today the game's C (func_00160370 and func_0015fc00, renderer-spec 4.1) builds each object's VIF1 chain;
  dmawalk.c walks it, unpacks the records into VU memory, and `nd_*` parses VU memory back out. In the port, a
  platform hook at the chain's send (the `sceDmaSend` wrapper on channel 1) recognises renderer B's chain shape
  (MPG, then REF to the model's packet, the matrix and palette uploads) and passes the model's EE pointer, its
  matrices and its bone palette to the native renderer, with stage 1's vertex buffer cache keyed by that pointer.
  Chains it does not recognise go to the walk as now.
- No game function changes; the hook is in the platform layer (portability.md's wrappers), so the same shape can
  later become a direct call in phase 4's shiftable code.
- **Gain**: the walk's share for these chains (tags, unpacks into VU memory, the parse) and their GS worker
  kicks: game thread −0.3 to −0.5 s, GS worker −0.1 to −0.2 s.
- **Tested by**: a check mode that both walks and calls natively and compares the payloads (same matrices, same
  vertices, same order in the draw list); the worker-order digests (`KH1_HOST_GSQ_CHECK`) unchanged for the
  draws that stay on the GS path; gxmcheck pictures.

### Stage 5, first cut: records straight from the chain (2026-11-01, config.txt `natchain=1`)

The fights log (Shay's Vita, build 26b3b0b, renderer=native, dive_en.txt into the Dive's enemies; watchdog windows
of ~5-9 s) put VIF1's walk at ~4.2 s of a 5.6 s window: the native programs' parse and hand-off ~1.2 s (P18 ~386 ms,
P0 ~473, P11 ~315, P10 ~167; ~20 us a run), the feed into VU memory ~1.4 s (43 M words), the rest of the walk ~0.8 s.
The clock on the Vita is a system call, `683 ns a read`, and that feed line alone read it twice per feed (a few
hundred thousand feeds a window), the VU1 runs and hand-offs twice each more.

What this cut does (host/port/vu1.c `nc_*`, vu1_draw.h; `natchain=0` / host `KH1_HOST_NATCHAIN=0` is the old path):

- **Unpacks held, not written.** With the native renderer on, a TOPS-relative UNPACK whose data came in one piece (the
  walk's own words; they stay put until the send ends) in a form the native parses read in place (mode 0, no mask,
  CL >= WL; V4-32, V4-16, V4-8, V2-16) is recorded (its words, address, CL / WL) instead of written. Up to 8 are held.
- **The parses read the held words.** Renderer B's packets (renderer-spec 2.3: `STCYCL 1,1; UNPACK V4-32 n -> 0 +TOPS;
  MSCNT`) are one held V4-32 at top: nd_18 (P18, P11) and nd_10 read their records from it, bounds-checked against
  its length. Renderer A's batches (renderer-spec 2.2.2: the tag `V4-32 1 -> @0`, then `STCYCL 3,1` and `V4-32 -> @1`,
  `V4-8 -> @2`, `V2-16` or `V4-16 -> @3`) are exactly four held unpacks: nd_0 (P0, P4) reads the position, the
  colour bytes and the ST halves where they are, sign-extended or not as the unpack would (USN). A handed-over run
  drops what it read: those VU addresses keep what they had.
- **Everything else first writes what is held, in order, as before** (`nc_flush`): any unpack not held, a run of any
  other program (or the interpreter, or a check mode), a parse that cannot read them (a stream longer than the
  unpack, two unpacks where one is expected, a role missing, a vertex w not 1...), and every VIF1 send's end
  (dmawalk.c calls `kh1_vif1_end`). Held unpacks are never kept past their send.
- **The payload written into the pool** (gsqueue.c `kh1_pool_room` / `kh1_pool_take`, dmawalk.c `path1_room_at` /
  `path1_take`): with natref's pool the parse writes the payload where the GS worker reads it, then puts the same
  one-qword reference op path1_draw put, so nd_buf and its copy into the pool are gone (P13 still builds in nd_buf).
- **1 in 8 of the game thread's hot timers** (platform/vu1.h `KH1_TIME_THIS`): a VU1 run, an XGKICK, a feed and a
  hand-off read the clock on 1 call in 8, chosen at random (a fixed 1-in-8 would always time the same call of a
  repeating pattern: P0's five feeds a batch), and count it 8 times. Run counts stay exact; the times are estimates.

**What is not exact, and how it is checked.** The only change to VU1's state is that a dropped unpack's addresses are
not written: the TOPS buffer keeps an older run's input. Nothing reads its TOPS buffer before an unpack fills it, but
that is a claim about the game's chains, so `KH1_HOST_NATCHAIN=2` writes a poison pattern there instead (any reader
would change a picture or a digest), and `=3` parses every held run both ways and compares the payloads
(`natchain=... payloads differed` in the host's last lines). tests/host/vu1chain_test.c feeds 6 random streams of B
packets and A batches with every fallback case through the real VIF1 code path (stand-in programs,
tests/host/vu1chain/vu1_tr.c) with natchain 0-3: the payloads, what each program run reads, the slot registers and
tpc are the same every way, VU memory too except the poisoned words; it runs on x86 and under qemu-arm with NEON
(tests/port_selftest.sh). Mutations (sign of a USN element, a length off by one, the mode test dropped, the flush's CL not
restored, the flush before another unpack dropped) each fail it.

**Checked on the host** (en.iso c8ee8c77..., dive_en.txt to frame 7000, the gxmcheck binary, `KH1_HOST_TRACE=5
KH1_HOST_QUIET=1 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50 KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1
KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_CLOCK=1`): all 280 GPU target hashes identical for main
(26b3b0b) and natchain 0, 1, 2 (poisoned) and 3. **The host turns the native renderer on only at trace 5**
(main.c: `kh1_host_trace >= 5 && KH1_HOST_NATIVE`); at trace 2 the same env runs the GS path, where natchain holds
nothing: those runs gave the same 140 GS digests and 280 hashes for all five as well. With natchain=1, 465,834 of the
496,718 native runs (P0 286 K, P18 82 K, P11 65 K, P4 35 K, P10 29 K) read their records from the chain, 77 M qwords
were never unpacked into VU memory, 197 K held unpacks were written late (the rest of the runs: a parse that gave them
back, or another program); natchain=3 found 0 payloads that differ. Host times (x86, not the Vita's): the hand-offs
343 -> 119 ms, P18's runs 116 -> 86 ms. make test passes.

**Expected (estimate, not measured)**: per 5.6 s fight window, the feed's copies for these runs and the payload's
second copy (~0.3-0.5 s together, if the copies are the feed's cost) and ~0.2-0.4 s of clock reads, so the game
thread -0.5 to -0.9 s a fight window, a few ms a picture; less than the ~34 ms a picture the walk's lines add up to,
because the parse itself (the records read and the payload written, now cold pool memory) and the rest of the walk
(VIF codes, the w_path1 op per run, the tags) stay. The Vita's `natchain=` line counts the runs read from the chain,
the qwords never unpacked and the unpacks written late; compare `walk split:`, `vu1 programs:` and `native renderer:`
with natchain=0. If the parse's per-run time does not fall, the cost is cache misses on the model data, which only
stage 1's cache (records not re-read every frame) removes.

**First Vita run (Shay, 2026-11-01, the natchain VPK, natchain=1 only, no natchain=0 run alongside; dive_en.txt to
frame ~12,800)**: Shay found it ran well. The feed into VU memory fell to ~8 % of VIF1's time (e.g. 553 of 6,660 ms
in a 9.8 s window around frame 11,000), where 26b3b0b's fights log had it at about a third (1,383 of 4,224 ms per
5.6 s). The windows from frame 9,100 to 12,500 (enemies) ran at 21-28 pictures/s. 26b3b0b's fight windows ran at
~13, and nothing else was merged in between, but those were frames 20,000-21,700 of a different play-through, so
that comparison is not a clean A/B. The `natchain=` line
counted 36-114 K runs read from the chain per window. Still to do: the same route with `natchain=0` for a clean A/B.

**Not changed**: P13 (its parse reads VU memory: held unpacks are written before it runs), the GS path, any check or
trace mode (nothing is held in them). The GS worker's per-op profile (gsqueue.c `prof`, two clock reads an op, ~270 K
ops a fight window) still reads the clock every op: on the worker, ~0.35 s a window at 683 ns a read, a cheap
follow-up for the worker's thread.

### Stage 5: renderer B's mesh chains as native calls (2026-11-07, config.txt `natcall=1`, the default; host `KH1_HOST_NATCALL`)

Built on natchain (above) and natvb / natvb13 (stage 1). Code: host/null/dmawalk.c (`bc_shape`, `bc_send`, the check
mode `bc_check_pre` / `bc_check_post`, the profile in `kh1_dma_walk`), host/port/vu1.c (`nc_owe`, `nc_flush`'s owed
unpacks, `kh1_vif1_keep` / `back` / `differs`), vu1_draw.h (nd_13's hit, `nb_once`), natdraw.c (`kh1_natvb_payload`
with no staging matrices, `kh1_natvb_dry`).

**The chains as they really are.** The plan above pictured one chain a draw (MPG, a REF to the model's packet, the
matrix and palette uploads). The game sends three VIF1 chains for each renderer B draw (renderer-spec 4.3,
mdlgs.nostrict.c): the header (func_0015f798: `UNPACK V4-32 9 -> @0` of the colour, light block and fog word), the program
(func_0015fc00: `MPG; MSCAL 0; BASE; OFFSET`), and the part's mesh chain (func_0015ff78's step 4), with the GIF sends
for the GS state in between. The mesh chain is the model's packet itself: DMA CNT packets with TTE, the last one END,
each with `STCYCL 1,1; UNPACK V4-32 n -> 0 +TOPS` in its tag's upper words, n qwords of records, then NOPs and one
MSCNT (structs.md "Mesh chain"). The matrices and the bone palette are not separate uploads: func_0015fd20 writes them
into the packet's own op 0 records every frame, so the records' address is already the model's EE pointer, and
natvb / natvb13 already key on it.

**Profile first (Vita3K, 0.0.290, Dive to frame 7,600, natcall=0, natvb13=2; the new `renderer B's VIF1 sends` line).**
Over the run: 35,513 draws. Header sends 177 ms, program sends 233 ms (69 of it the MSCAL 0 set-up runs), mesh sends
3,590 ms, of which 3,485 ms is inside the VU1 runs (the native parses, natvb hits and hand-offs). VIF1's walks took
9,019 ms in all. So renderer B's chains are ~45 % of VIF1's walk, and **the walk itself (tags, VIF codes, the feed)
is ~3 % of their time**: what costs is the per-run work inside the programs' line, mostly P13. On the Vita (0.0.27's
natvb13=2 logs) a P13 run that hits its entry still took ~34 us: the held unpack written into VU memory (~240 qwords,
which the hit never reads), the payload built in nd_buf and copied into the pool, each matrix copied twice.

**What natcall=1 does.**
- **No walk for a mesh chain.** From the tag list the walk has read, a chain whose every tag has the shape above (CNT
  and END, those upper words, the records inside the packet, then only NOPs and one MSCNT) goes to VIF1 / VU1 packet
  by packet: the STCYCL and UNPACK codes, the records' words in one piece (held by natchain), the MSCNT with its PATH1
  op, in the chain's order. It is the walk's own sequence of calls without its VIF code reader, so draw order, every
  VU1 run and every hand-off are what the walk gives. Anything else is walked as before, and the log counts chains that
  start like a mesh chain but are walked, by reason (none in the runs below).
- **A cached P13 run's unpack is owed, not written.** nd_13 now looks up its natvb13 entry before writing the held
  unpack. On a hit the unpack is moved to an owed list (`nc_owe`). The owed unpacks are written, in order and before
  anything newer, by whatever reads or writes VU memory next: any other unpack, any run that is not a hit (start_run,
  a parse that falls back to VU memory, nd_13's miss), and the send's end. An owed unpack that a later one of the same
  start and at least its length covers, with nothing reading VU memory in between, is never written. So **VU memory
  after every send is exactly what it was**, and a P13 chain's packets write only their last two buffers.
- **Hits write straight into the pool.** P13's hits use natref's pool room (nd_out / nd_give) like P18's, and P18 /
  P11 / P10 / P13 hits copy each matrix once, straight into the payload (`kh1_natvb_payload` with no staging array),
  setting the slots from there.

**Later readers of VU memory and registers (the plan's "hard part").** Nothing is left unwritten at a send's end, so
no later send can tell. Inside a send the only readers of an owed buffer are later P13 parses through vi06 (palette) and
vi08 (index stream) and the programs themselves; each flushes first. A hit restores vi06 / vi08 / vi09, the slots and
I as before (`kh1_natvb_x13`). The check mode below compares the whole VIF1 / VU1 state after each chain, so a reader
missed here would show as a difference.

**Check mode (`natcall=2`, config and host).** Each recognised chain first runs natively as a dry pass: its payloads
and kicks kept, nothing put on the GS queue, natvb's cache left untouched (`kh1_natvb_dry`: no entry made, dropped or
marked, the sequence numbers given back). VIF1 / VU1's whole state is then put back, the chain is walked for real with
natcall's other changes off (the reference), and the two passes' payloads, kicks and the VIF1 / VU1 state after
them (VU memory, VF / VI, ACC, ROW / COL, every VIF register, the held and owed unpacks) must be equal.
P13's parse stays on the game thread in this mode (natp13w's worker payloads cannot be kept).

**Checked.**
- Host (gxmcheck binary, en.iso, dive_en.txt to frame 11,600, trace 5 with GSQ / GPUQ / RECQ / VU1 / NATIVE / WIDE,
  `KH1_HOST_NATVB13=2` so the owed path runs): `KH1_HOST_NATCALL=2` compared **65,822 chains, 0 differed**. In those
  runs 272,916 P13 unpacks were owed and 96,856 of them (22 M qwords) never written.
- Host picture hashes (`KH1_HOST_GXM=250 GXM_HASH=1`, the same route and natvb13=2), natcall=0 against natcall=1: **all 92
  GPU target hashes identical** (to frame 11,499). natcall=1 handed 65,822 mesh chains (691,330 packets) over without the
  walk. (These host runs and the check mode used the build before the last fix, which only moves P18 / P10 hits'
  slot writes after the hand-over again; nothing reads the VU registers at a hand-over.)
- Vita3K, VPK 0.0.29 with the defaults (natcall=1, natvb13=0) to frame 7,600: 35,497 chains (379,753 packets) handed over,
  none refused, 0 bad DMA sends.
- Vita3K (0.0.291 / 0.0.292, `renderer=native wide=1 pad=dive_en.txt frames=7600 natvb13=2`): natcall=1 handed
  **35,097 mesh chains (375,489 packets)** to VU1 without the walk, **none refused**. 161,425 P13 unpacks were owed and
  61,660 never written. Clean to frame 7,600 with 0 bad DMA sends. natcall=2 compared 35,274 chains, 0 differed.
- tests/host/vu1owe_test.c (in port_selftest.sh): 20,000 random sequences of owed, written and paired unpacks (starts
  that wrap, lengths 1-256) with reads and send ends. At every read and end VU memory is what writing each unpack at
  once gives. A wrong cover rule and a flush that writes the owed ones after the held ones each fail it.

**Expected on the Vita (estimate, not measured).** Not the plan's -0.3 to -0.5 s from the walk: the walk is too small a
part (above). The gain is in P13's hits where P13 draws (natvb13=2). About 38 % of the hits' unpacks are never written
(the rest are written at the send's end or before a miss), and every hit saves one payload copy: maybe ~3-6 us of the
~34 us a hit, ~30-50 ms of game thread a 2 s window at ~9,000 hits a window. With
natvb13=0 (this branch's default) only the walk's share and P18's single matrix copy remain: a few ms a window.

**Vita A/B (2026-11-08, Shay's Vita, hw_run.sh, VPK 0.0.35 = this branch merged with main (natvb13=2 the Vita default,
natgrid, natp12), `renderer=native pad=dive_en.txt frames=11600`, natcall=0, 1, 0, 1).** All four runs reached frame
11,600 with 0 bad DMA sends. natcall=1 handed **66,186 / 66,151 mesh chains (~694,000 packets)** to VU1 without the walk,
**none refused**; 331,780 P13 unpacks were owed and 192,548 (58 %) never written. Game thread, ms a 2 s window, the two
runs of each averaged (the runs of the same setting differ by up to ~40 ms with natcall=0, ~20 ms with natcall=1):

| window | natcall=0 | natcall=1 | change | P13 runs' ms (0 -> 1) | mesh sends' ms (0 -> 1) |
|---|---|---|---|---|---|
| Dive 3,200-4,100 (P13) | 1,564 | 1,483 | **-81 (-5.2 %)** | 477 -> 354 | 514 -> 438 |
| map 4,400-6,600 | 1,396 | 1,377 | -20 (-1.4 %) | - | 264 -> 245 |
| Dive 6,700-7,600 (P13) | 1,575 | 1,493 | **-81 (-5.2 %)** | 459 -> 318 | 548 -> 458 |
| fights 8,900-10,200 (P13) | 1,573 | 1,512 | **-61 (-3.9 %)** | 445 -> 352 | 527 -> 454 |
| fights 10,200-11,600 | 1,190 | 1,173 | -18 (-1.5 %) | - | 143 -> 132 |

So the gain is where P13 draws, and it is bigger than the estimate above: nd_13's time drops ~120 ms a window (~425 ->
~290), the owed unpacks that are never written and the hits' single copy straight into the pool. Where P13 does not draw
(the map, the late fights) only the walk's share is left: ~20 ms a window, as estimated.

**Next** (what would cut renderer B's game-thread time further): one payload a draw instead of one a packet (a mesh
chain's packets as one natvb entry keyed by the chain's address: one lookup, one hash, one hand-off and one GS queue op
a draw); the program send's MPG compared once per program, not once per draw.
Done: natone (next section).

### Stage 5, one hand-off a draw (2026-11-08, config.txt `natone=1`, the default; host `KH1_HOST_NATONE`)

The **Next** above. Code: host/port/vu1.c (`kh1_vu1_bdraw`, `kh1_vu1_bdraw_rec_*`, the MPG slots `mpg_*`), vu1_draw.h
(`bd_note` in the hit paths), natdraw.c (`kh1_natvb_still`, `kh1_natvb_qw`), host/null/dmawalk.c (`bd_room`, `bd_hand`,
the op `w_bdraw`, the check mode `bd_check_pre`), tests/host/vu1one_test.c.

**What a packet still cost with natcall=1.** Each packet of a cached part is an STCYCL, a held UNPACK, an MSCNT and one
VU1 run: the TOPS swap and settle, the program found, the dispatch, the natvb key computed and looked up, the sampled hash,
the payload written into its own pool room (`kh1_pool_room` of 4,096 qwords, which may wait), `nat_sum` over its records
and its own GS queue op, plus a `w_path1` op for the MSCNT. A renderer B draw is ~10 packets (66,151 chains, ~694,000
packets on the Dive to 11,600), so a P13 window of ~15,000 runs made ~30,000 queue ops and ~15,000 lookups for ~1,500 draws.

**What natone=1 does.**
- **A chain is kept** when it was sent packet by packet (natcall=1) and every run was a natvb hit (P18, P11, P15, P10,
  P13 with natvb13): its packets' entries, by the chain's address and packet count (1,024 slots, chains of up to 64
  packets). Kept only from a state where every packet takes natcall=1's hit path: natchain 1, natvb 1 / 2, no check, trace
  or interpreter mode, STMOD 0, nothing held or owed, and tpc at the program's entry.
- **Next time** the same chain comes (the walk's tag list, `bc_shape` as before), it is handed over as one when the
  program in micro memory is the kept one at its entry and each packet's entry is still the one `kh1_natvb_find` would
  return for that packet's key (address, length, program, colour, F, flags) with its words hashing as `kh1_natvb_same`
  needs (`kh1_natvb_still`: no side effect, so a stale entry is left for the per-packet path to drop as before). One
  lookup a draw instead of one a packet; the hashes are still each packet's (the same words, one pass).
- **The payloads** are written exactly as the hits write them (the stubs, the same sequence numbers, the matrices copied
  once), one after another into **one pool room**, and put on the GS queue as **one op** (`w_bdraw`): for each packet the
  worker does what the per-packet ops did, the PATH1 mark (`kh1_gs_path1`) and then the payload (`nat_one`, with the
  summary `nat_sum` made on the game thread as before). Without a pool (natref or natdirect off, or a room too big) each
  payload goes through `kh1_vu1_draw` after its PATH1 mark, as the per-packet path's.
- **VIF1 / VU1 are left as the packets leave them** (vu1owe_test's rules): CYCLE from each STCYCL; per packet the TOPS
  swap, TOP / ITOP; P18 / P11 / P10 hits' held unpack dropped (`nc_drop`) and their slots set from the payload; P13 hits'
  unpack owed (`nc_owe`, the same cover rule, written at the send's end as before), the slots, vi06 / vi08 / vi09 and I as
  `nd13_hit` sets them; tpc; the code registers as the packet's last word leaves them (MSCNT or NOP).
- **The program send's MPG compared once.** Every draw's program send carries its program's MPG words, nearly always what
  micro memory holds. An MPG's words compared equal or written at a place are remembered (a slot a 256-instruction part of
  micro memory) until anything writes micro memory over that range (another MPG that changes it, the word path, a reset);
  the same words at the same place again skip the compare (a hash of one word in 64 and the last guards against an
  overlay loaded over them). Consecutive draws of one program (most of a model's parts) compare once.

**Check mode (`natone=2`, config and host).** Each chain that has a kept entry is first handed over as one in a dry pass
(payloads kept, nothing on the GS queue, natvb untouched, `kh1_vif1_keep` / `back` around it), then sent packet by packet
for real (natcall=1's path, the reference), and the two passes' payloads and the VIF1 / VU1 state after them (as natcall=2
compares them) must be equal. tests/host/vu1one_test.c (in port_selftest.sh): 6 passes of 120 random P18 / P11 / P10
draws of 1-12 packets over 4-6 frames, matrices rewritten every frame and vertex words changed from the fourth, pooled and
not, two in a small arena (entries evicted): the payload bytes and the state after every chain the same as packet by
packet; leaving out a packet's slots, the TOPS swap, the staleness test or the code registers each fails it.

**Checked.**
- Host picture hashes (gxmcheck binary, en.iso, dive_en.txt to frame 11,600, trace 5 with GSQ / GPUQ / RECQ / VU1 / NATIVE
  / WIDE, `KH1_HOST_GXM=250 GXM_HASH=1`, `KH1_HOST_NATVB13=2`): **all 92 GPU target hashes identical** for natone=0, 1
  and 2 (to frame 11,499).
- Host counts over the same run (`KH1_HOST_CLOCK=1`): natone=1 handed **54,070 of 65,822 mesh chains** (519,339
  packets) over as one (82 %), 4,937 chains kept; sent per packet: 10,009 with no run kept, 354 with an entry gone or
  changed, 1,389 for the VU's state, none for want of pool room. MPG compares: 63,161 skipped, 39,996 made. natone=2
  compared **54,070 chains, 0 differed**, none too big.
- Vita3K (VPK 0.0.390, this code, `renderer=native wide=1 pad=dive_en.txt frames=7600`, natvb13=2 the default):
  natone=1 handed **30,024 of 34,716 mesh chains** over as one (86 %); the rest have a run that is not a hit (~100-120
  chains a window, never kept). 0 bad DMA sends, clean to frame 7,600. natone=2 compared **30,483 chains, 0 differed**.
  VPK 0.0.39 to frame 4,000: clean.
- tests/port_selftest.sh passes (with vu1one_test; ps2mc_test run on the Mac, the rest in the x86 container). It no longer
  linked on main: vu1feed_test lacked natvbmap's names, batch_test / present_test clashed with vu1_none.c's stubs, the
  gsimage tests lacked `kh1_walk_sync`, pad_test the game symbols pad.c's script steps read; test-only stubs fix them.

**Vita A/B.**
tools/vita/hw_run.sh, VPK 0.0.39, `renderer=native pad=dive_en.txt frames=11600`, natone 0 / 1 / 0 / 1 (runs a0, a1,
b0, b1; 2026-11-08). All four ran to frame 11,600 with 0 bad DMA sends. Sums over each window, from the 2 s watchdog
lines (game thread; P13's time in the vu1 programs line; renderer B's mesh sends; pictures shown):

| window (frames) | natone | game thread ms | P13 ms | mesh sends ms | chains as one | pictures |
|---|---|---|---|---|---|---|
| Dive 3,200-4,100 | 0 (a0 / b0) | 10,284 / 10,218 | 2,424 / 2,467 | 3,015 / 3,053 | 0 | 419 / 419 |
| | 1 (a1 / b1) | 9,831 / 9,778 | 1,896 / 1,904 | 2,637 / 2,635 | 6,651 of 7,483 / 6,608 of 7,434 | 420 / 418 |
| map 4,400-6,600 | 0 | 23,617 / 23,579 | - | 4,199 / 4,206 | 0 | 1,024 / 1,024 |
| | 1 | 23,132 / 23,114 | - | 3,775 / 3,743 | 12,619 of 15,229 / 12,624 of 15,226 | 1,024 / 1,025 |
| Dive 6,700-7,600 | 0 | 10,550 / 10,526 | 2,522 / 2,409 | 3,334 / 3,323 | 0 | 424 / 422 |
| | 1 | 10,105 / 10,082 | 1,967 / 2,041 | 2,905 / 2,958 | 8,346 of 9,195 / 8,344 of 9,192 | 422 / 424 |
| fights 8,900-11,600 | 0 | 29,119 / 29,101 | 3,438 / 3,390 | 6,050 / 6,059 | 0 | 1,255 / 1,254 |
| | 1 | 28,278 / 28,235 | 2,767 / 2,786 | 5,153 / 5,213 | 17,398 of 18,762 / 17,398 of 18,762 | 1,260 / 1,258 |

natone=1 takes 2-4 % off the game thread in every window (Dive 4.4 %, map 2.0 %, Dive 4.2 %, fights 2.9 %), about a fifth
off P13 (19-22 %) and 11-14 % off the mesh sends; the pairs agree to within 1 %. Pictures are the same: the game is held
near 30 fps there, so the time saved is headroom. (The fights are one window: the two 10,200 halves split at different
watchdog lines between runs.)

### Traverse Town on the Vita: the profile, gifref, natvbpld (2026-11-09, 0.0.46)

The hardware table below ("Playthrough status") had Traverse Town at 12 pictures/s (9-16) with ~1.8 s of each 2 s
window in the DMA walks. This section splits that time, cuts the walk's renderer B share that was ours, and says where
the rest is.

**Counters added (no behaviour change).**
- `walk by kind`: the walk's ms, the VU1 programs' ms inside it, the sends, KiB and DIRECT KiB, by kind: renderer B's
  header, program and mesh sends; the grid's P0 / P2 / P3 chains; other VIF1; GIF; VIF0. Code: dmawalk.h `KH1_WK_*`,
  `kh1_dma_wk`.
- `walk senders`: the other VIF1 and the GIF sends by the code that called PlatDmaSend (out/vita/kh1.elf names it).
- `walk phases`: one send in 8 timed by phase: set-up and tags, data, VIF1's end, the publish, the line and hook.
- `natone's time`: kh1_vu1_bdraw split into its staleness tests, the runs and the hand-off.
- `native ops on the gpu thread`: the recording's native ops by program kind (P0 / P4, renderer B's P10 / P11 / P15 / P18,
  P13, other), counted and timed one recording op in 8 (pipes.c `kh1_pipes_op_*`).
- The host's clock report (`KH1_HOST_CLOCK=1`) prints `walk by kind` and `gifref=` too.

**The profile (Shay's Vita, VPK 0.0.460, `renderer=native fps=1 pad=shop_vita.txt frames=10100`).** These are averages
over the walk through the First District, frames 8,100-10,100: 39 windows, 12.7 pictures/s. All figures are ms a 2 s
window.

| thread | ms a window |
|---|---|
| game | 1,379 busy, plus 438 waiting for the GS worker |
| GS worker | 1,208 |
| GPU thread | 1,743 |

The slow stretch (8,550-8,930, 9.4 pictures/s) and the fast one (9,160-9,900, 14.6) differ in the game thread's wait,
not in the GPU thread:

| stretch | pictures/s | game busy | game's wait for the worker | GPU thread | GPU thread a picture |
|---|---|---|---|---|---|
| slow (8,550-8,930) | 9.4 | 1,246 | 637 | 1,783 | ~95 ms |
| fast (9,160-9,900) | 14.6 | 1,439 | 344 | 1,751 | ~60 ms |

**So the GPU thread sets Traverse Town's frame rate, not the game thread.** It is 87-89 % busy in every window. The GS
worker waits for its recording, and the game thread waits for the worker. The `split:` line's "DMA walks" is ~0.85 s,
not 1.8: the rest of the earlier reading was the wait for the GS worker.

The walk by kind (0.0.460, the same 39 windows; ms, VU1 ms in it, sends, KiB, DIRECT KiB):

| kind | ms | VU1 ms | sends | KiB | DIRECT KiB | whose |
|---|---|---|---|---|---|---|
| renderer B header | 32 | 0 | 1,651 | 464 | 0 | ours |
| renderer B program | 33 | 12 | 1,651 | 1,482 | 0 | ours |
| renderer B mesh | 329 | 297 | 1,651 | 43,903 | 0 | ours |
| grid P0 (natgrid=2 replays) | 176 | 6 | 25 | 6,092 | 5 | ggdrn |
| grid P3 | 35 | 21 | 25 | 337 | 61 | ggdrn (P3) |
| other VIF1 | 93 | 31 | 327 | 6,671 | 5,485 | see below |
| GIF | 171 | 0 | 4,029 | 23,809 | 0 | ours (walk side) |

- **GIF (171 ms) is renderer B's texture uploads.** func_0015ff78 (mdlgs, the mesh part's draw) sends 1,167 a window,
  20 MB, 129 ms of it. The walk copied every qword into the GS worker's ring. This is `gifref` below.
- **Other VIF1 (93 ms).** The largest senders:
  - func_00106b98 (dmapool.c, the draw list's node send): 41 ms, 77 sends, 3.4 MB of DIRECT (PATH2 images);
  - func_00127500 / func_001274c8 (shadow.c): 17 + 14 ms, 19 of it in VU1;
  - the HUD (gauge.c, dmgnum.c): a few ms.
- **Renderer B mesh (329 ms)** is natcall / natone's hand-overs. natcall took all 1,515 chains (none walked). natone took
  ~1,080 a window as one; sent per packet: 82 with no run kept, 400 with an entry gone or changed (a chain whose colour
  key alternates finds the other entry), 0 for the VU's state.
  - In 0.0.461, natone's own time was 104 ms in the staleness tests (~11 us a packet), 63 ms in the runs and 15 ms in
    the hand-off. The staleness tests hash one qword in 8, 128 bytes apart, each a cache miss.
  - This is `natvbpld` below.
- **The walk's fixed cost a send is small:** 52 ms set-up and tags, 10 VIF1's end, 13 the publish and 10 the line over
  ~8,000 sends a window. There is no gain in a cheaper send.

On the GPU thread (0.0.462, the same stretch, gifref 0 and 1 alike):
- **Native ops:** renderer B 12,700-13,100 ops (~300-315 ms), P0 / P4 (the map) 8,750-9,000 ops (~235 ms).
- **Recording ops:**
  - r_frame (the frame's vitaGL calls): ~1,250-1,500 ms of wall time;
  - r_nat_dir (renderer B's payloads, one op a packet): ~430 ms;
  - r_nat_dend (the map's P0 ops ended): ~270 ms.
- **vitaGL:** ~17,500 draws a window (~670 a picture), 10,800 texture binds, 8,100 program changes. `draw` is 365 ms,
  `texture` 42 and `target upload` 73.

**gifref (config.txt `gifref=`, host `KH1_HOST_GIFREF`; default 1).**
- **What it hands over.** A GIF channel block that is only an IMAGE packet's pixels, from a REF / REFE tag into the
  game's image, goes to the GS worker by where it is and how long. It is no longer copied into the ring. This covers
  renderer B's texture uploads.
- **Code:** dmawalk.c `gs_block_ref`, `w_block_ref`. The worker's op runs gif_block on the same words, as w_block does on
  the copy, so the worker's work and the GS model are the same. No GS worker code changed.
- **What it needs.** The words must not change before the worker reads them. The vblank keeps at most the frame before
  in flight (vita/main.c put_frame), and a model's texture pixels change only when a load replaces the model.
- **What it leaves out.** Blocks under 16 qwords, the scratchpad and stacks, and anything but IMAGE pixels (so GIF tags
  and register data a frame builds are still copied).
- `gifref=0`: the old copy. `gifref=2`: check mode. Each block is hashed when put and again by the worker before it reads
  it, and the watchdog's `gifref=` line counts the differences.

**natvbpld (config.txt `natvbpld=`, host `KH1_HOST_NATVBPLD`; default 1).** A prefetch hint only:
- natvb's sampled hash fetches its words four samples ahead (natdraw.c vb_hash);
- natone fetches every packet's entry and first words before its tests (vu1.c kh1_vu1_bdraw).
The words read and the hashes are unchanged. `natvbpld=0` turns it off.

**Checked.**
- **Host check mode** (gxmcheck binary, en.iso, dive_en.txt to frame 7,600; GSQ / GPUQ / RECQ / VU1 / NATIVE / WIDE,
  natvb13=2): `KH1_HOST_GIFREF=2` handed **69,567 GIF blocks (691 MB) by reference, 0 changed** before the worker read
  them.
- **Host picture hashes** (`KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`, the same route), gifref 0 against 1: **all 28 GPU target hashes identical** (to frame 3499; the TRACE=5 runs reach ~1,100 frames an hour under qemu, so the rest of the route was not compared). The check mode above covers the whole route.
- **Vita, every run:** 0 bad DMA sends. The pictures are right in the runs' shot-free logs (no glitch reported). The
  route reached frame 10,100 each time.

**Vita A/B, gifref** (VPK 0.0.462, hw_run.sh, `renderer=native fps=1 pad=shop_vita.txt frames=10100`, gifref 0 / 1 / 0 /
1, runs a0 a1 b0 b1). Averages a window over frames 8,100-10,100:

| gifref | pictures/s | game busy | game's wait for the worker | walk | GIF walk | GPU thread |
|---|---|---|---|---|---|---|
| 0 (a0 / b0) | 12.76 / 12.74 | 1,394 / 1,395 | 430 / 422 | 877 / 884 | 175 / 176 | 1,740 / 1,744 |
| 1 (a1 / b1) | 13.17 / 13.10 | 1,338 / 1,340 | 493 / 508 | 782 / 774 | 52 / 51 | 1,760 / 1,752 |

- gifref=1 hands ~2,730 blocks (22.9 MB) a window over by reference.
- **The game thread drops 55 ms a window (-4 %)** and the walk ~100 ms. Pictures/s rise ~3 % (12.75 -> 13.1), and the two
  pairs agree.
- Most of the time saved becomes the game thread's wait for the GS worker (+70 ms), since the GPU thread did not change.
  By stretch, slow 9.3 / 9.5 -> 9.75 / 9.75 and fast 14.7 / 14.6 -> 15.2 / 14.9.

**Vita A/B, natvbpld** (VPK 0.0.463 with gifref=1, the same route, natvbpld 0 / 1 / 0 / 1, runs c0 c1 d0 d1):

| natvbpld | pictures/s | game busy | walk | renderer B mesh walk | natone's staleness tests | GPU thread |
|---|---|---|---|---|---|---|
| 0 (c0 / d0) | 13.17 / 13.14 | 1,350 / 1,349 | 780 / 779 | 340 / 338 | 106 / 105 | 1,764 / 1,765 |
| 1 (c1 / d1) | 13.20 / 13.32 | 1,314 / 1,330 | 726 / 733 | 283 / 284 | 58 / 55 | 1,771 / 1,785 |

The prefetches halve natone's staleness tests and take ~55 ms off renderer B's mesh walk (the per-packet path's hash is
the same vb_hash) and ~28 ms (-2 %) off the game thread. Pictures/s are within the runs' spread.

**Both together** (0.0.462 gifref=0 against 0.0.463's defaults, the same route and stretch):
- game thread busy 1,395 -> ~1,322 ms a window (**-5 %**);
- the walk 880 -> ~730 ms (**-17 %**);
- pictures/s 12.75 -> ~13.26 (**+4 %**).
The GPU thread (~1.75-1.78 s) is unchanged and still the limit. Every run reached frame 10,100 with 0 bad DMA sends.

**Where the rest of Traverse Town's time is, and whose it is.**
- **The GPU thread is the limit** (~1.75 s a window). Its work is the frame's vitaGL calls (~670 draws and ~420 texture
  binds a picture) plus the recording.
  - **The map's share (ggdrn, stage 6 natgrid phases 2 and 4).** The map's P0 ops are ~8,900 a window, and natvbjoin
    leaves ~12,600 runs a window unjoined "after another command": the cells' texture packets between batches.
    - Phase 2 (one op a cell, a draw per texture run) and phase 4 (opaque cells sorted by texture) are what would take
      the draw and texture-bind counts down.
    - Recording: P0 ops ~235 ms, r_nat_dend ~270 ms.
    - On the game thread, the grid's P0 chains (natgrid=2's replays) are ~176 ms a window and its P3 chains ~35.
  - **Renderer B's share (ours, the next step).** Renderer B's ops are ~13,000 a window, one a packet, ~300 ms of
    recording and r_nat_dir's ~430 ms of wall time.
    - natone hands a chain over as one op on the GS queue, but the GPU thread still folds and joins each packet's
      payload on its own: a fold, vb_join's state key and tests, and the 16-to-32-bit index copy, a packet each.
    - Doing that a chain at a time would take most of this off the GPU thread. The design would be one natvb-style entry
      for a kept chain, with its indices already joined, drawn as one vb_join.
    - It needs its own check mode and host hashes.
    - **Done in 0.0.48: `natbjoin` ("Renderer B's chains joined on the GPU thread" below).** r_nat_dir 435 -> ~310 ms
      a window, GPU thread ms a picture -4.5 %, pictures/s +3.6 %.
- **Game thread, ours, left:**
  - renderer B's mesh hand-overs (~330 ms; P18's per-packet payloads and the staleness tests);
  - chains whose colour key alternates (400 a window sent per packet);
  - the draw list's PATH2 images (func_00106b98, 3.4 MB of DIRECT a window, 41 ms), which a DIRECT form of gifref could
    take.

### The Gummi flight on the Vita: C3 native, masked unpacks (2026-11-09, 0.0.49)

After PR #28 the flight ran to its end on the Vita at a median 6.5 pictures/s (Vita3K ~20). This section is the
profile, the two changes on our side and the A/B. Route: tests/host/pads/gummi_vita.txt (save 06, Agrabah, the Gummi
Ship, Warp Hole, Normal Drive, Depart), `renderer=native fps=1`, through tools/vita/hw_run.sh. Figures are medians of
the 2 s windows over the flight, frames 7,150-10,000.

**The limit is the game thread, and in it the Gummi program C3 (P103).** The 0.0.45 run (natgummi3 did not exist) and
the same windows on 0.0.49 with `natgummi3=0`:

| ms a 2 s window | 0.0.49, natgummi3=0 |
| --- | --- |
| game thread | 1,793 (of it the DMA walks 1,865: VU1 programs 1,163, the walk's feed 557) |
| P103 (C3, translated) | 1,007: ~10,300 runs, ~24.6 M pairs, ~40 ns a pair |
| P100 / P101 (C0 / C1, natgummi since 0.0.2x) | ~50 / ~90 (their parse) |
| GPU thread | 1,369 |
| GS worker | 1,122 (none of it waiting on the game) |

C3 is the flight's unclipped program: natgummi (native-renderer.md "The Gummi engine") had made C0 / C1 native draws,
and vita-build.md noted C3 as "rare on this route" (the world map's); in the Warp Hole it is most of the 3D. Not
ggdrn's (no GS worker or P0 / P2 / P3 / P4 / P12 / P14 time in it).

**Change 1: C3 as native draws (`natgummi3=1`, the default; host `KH1_HOST_NATGUMMI3`).** C3's microcode (wm.x's
program 3, 278 pairs) is C0 without the clipper: the same batch (header, groups, the UV slot, a texture's two qwords
inline, runs with their GIF tag, index qwords for position / normal / ST / multiplier), the same lighting and the
same facing test on each fan's first triangle; it projects every position on the CPU with no guard box and kicks the
batch once. vu1_draw.h `nd_gum(pc, 3)` hands it over as P0 payloads exactly as C0's: routines a2 / 105 (untextured,
tags with regs NOP, RGBAQ, XYZF2) and b8 / 10d (textured; q is the ST's z, which the program multiplies by Q too); the
run's tag gives the primitive (fans on this route; strips and lists are handled, anything else is given back). The
set-up run from 000 stays translated. Watchdog line `natgummi3=`: runs drawn, given back by reason. On the Vita every
batch run was drawn natively (0 given back).

**Check (host).** `KH1_HOST_NATCHECK=1` now covers C3 (vu1_draw.h `nd_gum3_check`): nd_gum's payloads and texture
kicks are caught, the program runs from the same state with its kick caught (and passed on: the picture is the
program's), and each run's triangles are compared: the program's fans from its GIF packets, the payload's by
natdraw.c's rule through its matrix; matched in any order within the run (the same corners within 1/8 pixel and the
same attributes first), then colour and, with TME, S / Q and T / Q within 1 in 10^4. gummi_en.txt to frame 8,400
(`KH1_HOST_TRACE=2 KH1_HOST_VU1=1`): 360,000 C3 runs (76,884 of them the set-up runs from 000), **texture kicks
134,172, 0 differ; triangles drawn by both 4,638,422**; the program only 37,545 (one of them a pixel or more) and another colour / ST 1,285 (none a pixel or
more): slivers whose facing or corner pairing comes down to rounding; native only 151,568 (118,747 with no area; the rest the second triangles of fans the program
drops on the first one's facing, which the GPU culls per triangle).

**Change 2: masked 32-bit unpacks a qword at a time (`upkmask=1`, the default; host `KH1_HOST_UPKMASK`).** With C3
native the game thread was still full (1,752 ms). A new watchdog line, `VIF1 data by code`, splits VIF1's data words by
the VIF code they belong to and the way they went in (held for a native parse, unpacked at once, gathered in pieces,
word by word; 1 in 8 timed), and the held unpacks written late. In the flight (0.0.491):

| VIF1 data | ms a window |
| --- | --- |
| code 0x78 (UNPACK V3-32 with the mask bit: the positions, w from STROW), ~3 M words at once | **~580** |
| held unpacks written late (V4-32 / V4-8 for the Gummi programs, which are no natchain readers) | ~190 |
| 0x6c / 0x6e / MPG / STROW | ~150 |

A masked unpack skipped unpack_fast and went element by element through elem(): ~600 ns a qword. vu1.c
`unpack_mfast` takes V1-V4-32 with the mask bit, MODE 0 and no filling (CL >= WL), all its words there, and writes a
qword at a time with each field's mask picked once per cycle row (the element, STROW, STCOL or left); a V3's last w,
the stream's next word, reads 0 past its end as elem() does. `upkmask=2` runs both from the same VU memory and compares
all of it: gummi_en.txt to frame 8,400, **520,000 masked unpacks, 0 differ**. So the VU memory, the runs and the
pictures are those of the old path.

**The A/B on the Vita** (one VPK, config.txt only; gummi_vita.txt to frame 11,200; the flight and back in Agrabah, P18
and the field again from frame ~10,860, in every run):

All on the final 0.0.49, config.txt only, one run each but the defaults (three runs, the same medians):

| ms a 2 s window (medians) | natgummi3=0 upkmask=0 (as 0.0.47) | natgummi3=1 upkmask=0 | **natgummi3=1 upkmask=1 (the defaults)** |
| --- | --- | --- | --- |
| **pictures/s** | **6.5** (mean 7.2) | **9.0** (mean 9.9) | **11.0** (mean 12.1; 11.0 / 11.0 / 11.0) |
| game thread | 1,785 | 1,770 | 1,806-1,822 |
| DMA walks (VU1 in them) | 1,865 | 1,796 | 1,737-1,749 |
| VU1 programs | 1,125 | 725 | 869-897 |
| P103 | 994 (10,000 runs, 24.3 M pairs) | 505 (14,050 runs drawn natively: the parse) | 595-624 (17,000-17,400 runs) |
| VIF1 code 0x78 (masked V3-32) | 423 | 625 | 325 |
| held unpacks written late | 125 | 187 | 216-221 |
| GPU thread | 1,388 | 1,255 | 1,450-1,458 |
| GS worker | 1,106 | 702 | 804-810 |

The game thread stays full because each faster frame asks for its batches again: C3 runs went from 10,000 to ~17,200
a window, the time per picture from ~275 ms to ~165 ms of the game thread. The flight reaches its end and returns to
Agrabah (P18 and the field from frame ~10,860) in every run; no "ran past the end of its stack" or stack-pool line.

**Left, for later (ours):** the game thread is still the limit (~1.8 s), the GPU thread next (~1.45 s, ~1.85 s of
recording wall time). On the game thread: the C3 / C0 / C1 parse (~35 us a run, ~0.6 s a window at ~17,000 C3 runs);
code 0x78 still ~325 ms (the fast path is scalar C: a NEON form, or the parse reading the positions from the chain);
the held unpacks written late (~220 ms; nd_gum as a natchain reader would drop them, but it reads VU memory at random,
so it needs a map from a VU address to its held unpack). On the GPU thread: C3's fans as one draw a batch (their
records joined). **Nothing here is ggdrn's**: the GS worker is ~0.8 s a window in the flight and the game never waits
for it there.

### Renderer B's chains joined on the GPU thread: natbjoin (2026-11-09, 0.0.48)

"Renderer B's share" above: natone hands a kept mesh chain over as one GS queue op, but the GPU thread still took its
packets one recording op each (r_nat_dir). For every packet it ran a fold, a draw-state copy, vb_join's batch key and
tests, and the 16-to-32-bit copy of the packet's indices out of natvb's (uncached) memory. In Traverse Town that is ~13,600
renderer B ops a 2 s window and r_nat_dir's ~435 ms.

**What it does (config.txt `natbjoin=`, host `KH1_HOST_NATBJOIN`; default 1).**
- **The worker (dmawalk.c w_bdraw).** natone's hand-off now carries the chain's slot in natone's table and an id
  (vu1.c `BdChain.id`). The id is a new number each time a chain is kept with other entries; kept again with the same
  entries, it keeps its id. When every packet is drawn in the same one PRIM (nat_sum's), the worker does each packet's
  PATH1 mark and GS bookkeeping as before. It then puts the chain on the recording queue as **one op**
  (pipes.c `nat_chain` / `r_nat_chain`): the state op as nat_direct's for the first packet, then the packets'
  references. Otherwise each packet goes on as before.
- **The GPU thread (pipes.c `bj_*`).** It keeps one entry per natone slot. The first time a chain comes with a given id,
  `bj_make` checks every packet: all stubs of one entry, indices one after another, one vertex form. It then joins the
  packets' indices once, as 32-bit ones counted from the first entry's vertices (natvbrel=1's rule), into a 4 MiB CPU
  arena. It splits into parts where vb_join would not join: another vertex form, a home before the last packet's
  matrices' end, an entry before the first or too far after it.
- **A repeat hit** checks the id and each packet's header and first stub against the entry (with prefetches; another
  core wrote them). It folds each packet's matrices into the part's u_m at the packet's home (the gaps zero, as
  vb_join's), and draws each part with one `kh1_cmd_native_bj`. That is one batch key, one state copy, and one memcpy of
  the indices into the ring as a joined draw's (`KH1Cmd.xi32`). No per-packet fold set-up, vb_join or index conversion.
- **The same triangles, in the same order, with the same matrices**, so the same picture. The draws are ordinary joined
  cached draws to gxm.c and vitagl.c: neither renderer changed.
- `natbjoin=0`: the old path (the worker puts each packet on its own). `natbjoin=2`: check mode. Each chain the entry
  would draw is expanded both ways and compared: every index's vertex address in order, each packet's folded matrices
  where the joined draw reads them, the cull mode. The chain is then drawn the old way. The watchdog's `natbjoin=` line
  counts the chains compared and those that differed (the first few are printed).

**Shared code touched (for ggdrn's review).**
- cmdbuf.h / cmdbuf.c: `KH1CmdRec.in_xj` and `kh1_cmd_native_bj`.
- native(): a chain's draw never joins the draw before it.
- prim(): a new command from `in_xj` copies the given 32-bit indices into the ring, as vb_join's first conversion does.

vb_join, nat_join, natvb's entries, renderer A, P0 / natgrid and the GS worker files are unchanged.

**Checked.**
- **Vita check mode** (0.0.48, `natbjoin=2`, the same route as the A/B below): **93,007 chains compared, 0 differed**;
  0 bad DMA sends, frame 10,100 reached.
- **Host check mode** (gxmcheck binary, en.iso, trace 5 with GSQ / GPUQ / RECQ / VU1 / NATIVE / WIDE, natvb13=2;
  `KH1_HOST_NATBJOIN=2`), dive_en.txt to 11,600 and shop_en.txt (Traverse Town from ~7,820) to 14,000: **54,070 and 156,517 chains compared, 0
  differed** (the counts print only with `KH1_HOST_CLOCK=1`).
- **Host picture hashes** (`KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`, the same set-up), natbjoin 0 against 1: dive_en.txt
  to 4,000 and shop_en.txt to 9,600: **identical**, 16 and 38 frames (display and 3D target each). With natbjoin=1
  the TT run drew 80,257 chains (658,804 packets) in 194,997 draws, 13,527 entries made. A first natbjoin=1 TT run went
  off the route in the menus at frame ~2,249 (before any natone chain; the check run with natbjoin=2 kept to it) and was
  run again: the host is not always the same from run to run there.
- **port_selftest.sh:** passes (dmawalk_test, vu1one_test, cmdbuf_test). Its memory-card step (ps2mc_test / mc_test)
  fails on main as well and was left out of that run.

**Vita A/B** (hw_run.sh, `renderer=native fps=1 pad=shop_vita.txt frames=10100`, natbjoin 0 / 1 / 0 / 1). Averages a
2 s window over frames 8,100-10,100 (36-37 windows); GPU thread ms a picture = GPU thread ms a window / pictures a
window:

| build, run | natbjoin | pictures/s | GPU thread ms a window | GPU thread ms a picture | r_nat_dir | r_nat_chain | renderer B native ops (ms) |
|---|---|---|---|---|---|---|---|
| 0.0.481 d0 | 0 | 13.61 | 1,850 | 136.0 | 439 | - | 13,580 (312) |
| 0.0.481 d1 | 1 | 14.06 | 1,825 | 129.8 | 158 | 156 | 4,624 (241) |
| 0.0.481 e0 | 0 | 13.57 | 1,843 | 135.8 | 430 | - | 13,532 (302) |
| 0.0.481 e1 | 1 | 14.12 | 1,832 | 129.7 | 155 | 149 | 4,640 (233) |
| 0.0.480 a0 / b0 | 0 | 13.67 / 13.74 | 1,848 / 1,838 | 135.2 / 133.8 | 435 / 425 | - | 13,663 (307) / 13,669 (299) |
| 0.0.480 a1 / b1 | 1 | 14.11 / 14.12 | 1,840 / 1,832 | 130.4 / 129.7 | 182 / 153 | 164 / 177 | 5,107 (268) / 4,635 (259) |

- **The cut, on the GPU thread:**
  - r_nat_dir (+ r_nat_chain) 435 -> ~310 ms a window (-29 %);
  - the recording's native draws 650 -> 530 ms. By part (d0 -> d1): the joins 197 -> 87, the records' assembly
    149 -> 77, the fold 55 -> 88 (the payloads' cache misses now land there), the batcher and new commands 167 -> 203
    (the indices' memcpy into the ring);
  - **GPU thread ms a picture -4.5 %** (135.9 -> 129.8).
- **Pictures/s +3.6 %** (13.59 -> 14.09; both pairs agree, and 0.0.480's pair the same).
- **The GPU thread stays ~92 % busy** (1,825-1,850 ms a window either way): it is still the limit. The time saved
  becomes more pictures, not idle time.
- With natbjoin=1, ~1,220 chains (10,600 packets) a window are drawn joined, in ~3,220 draws. ~170 entries are made a
  window (chains kept anew after natone refused them); none was refused for room or form.
- Every run reached frame 10,100 with 0 bad DMA sends.
- 0.0.480 is the first build. 0.0.481 adds the id kept across same-entry keeps and the prefetches: r_nat_chain
  164-177 -> 149-156 ms. 0.0.48 is 0.0.481's code; one run of it with no config.txt (natbjoin=1 by default): 14.11
  pictures/s, GPU thread 1,830 ms a window (129.7 a picture), r_nat_dir 162 + r_nat_chain 156 ms, 0 bad DMA sends.

**Left (renderer B on the GPU thread).**
- r_nat_chain's ~150 ms a window: the fold (each packet's matrices read where another core wrote them) and the indices'
  memcpy into the ring. Drawing the indices straight from GPU memory would take the memcpy away, but it needs a
  32-bit-index form in gxm.c / vitagl.c and a fence for the arena.
- The packets natone still sends one by one (~470 a window: an entry gone or changed, the VU's state) still go through
  r_nat_dir.
- The rest of the GPU thread is the frame's vitaGL calls (r_frame) and the map's P0 ops (r_nat_dend ~270 ms, ggdrn's).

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
needed.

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

**On the Vita.** Not measured yet. VPK 0.1.71 has the defaults above. The A/B, still to be run:
- Traverse Town and the Dive with `sndneonab=1 sndneonb=7 iopmemab=1`, so the windows alternate between 0.0.47's
  sound and this one;
- `python3 tools/vita/sndab.py kh1.log EDGES --neon` (and `--mem`) for the tick and mix ms per 2 s.

A `sndrec=1` run of the Dive gives the recording for the test's Dive stretch.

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
