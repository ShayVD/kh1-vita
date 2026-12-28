# Past 30 fps: stages 0 to 5 (moved from native-plan.md)

The stage 0 to stage 5 sections of [native-plan.md](native-plan.md), moved here unchanged on 2026-11-13 to keep
that file under the repository's 512 KiB file limit (tools/check_no_assets.sh). Stage 6 onward, and the plan
itself, stay in native-plan.md.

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
The names are the last `PlatDmaSend` callers. A chain started by a CHCR write (the overlays' node sends, the VU0
builders) was counted under one of them until #472 and #495, so a row here can hold another function's blocks.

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
  Before #472 a chain started by a CHCR write was counted under the last PlatDmaSend caller.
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
- **Other VIF1 (93 ms).** The largest senders (names corrected by #472; the log's in brackets):
  - func_00108d90 (mdlpkt.c, the draw list's node send; func_00106b98): 41 ms, 77 sends, 3.4 MB of DIRECT (PATH2 images);
  - func_00127500 (shadow.c, the shadows' END blocks) and their set-ups, func_00108d90's too (func_001274c8): 17 + 14 ms,
    19 of it in VU1;
  - a few ms logged as the HUD's (gauge.c, dmgnum.c), which sends on channel 2 only: other functions' chains.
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
  - the draw list's PATH2 images (func_00108d90, 3.4 MB of DIRECT a window, 41 ms), which a DIRECT form of gifref could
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

### The Gummi batches on the GPU (2026-11-12, 0.4.50-0.4.52, `natgummivb`)

The step after "The Gummi flight on the Vita" (above) and vu1-rest's "The step after: the Gummi batches on the GPU's
lighting, cached". The flight drew through native P0 payloads, but `nd_gum` still parsed every batch run on the game
thread and lit it on the CPU. Now a batch seen twice is an entry in natvb's arena, as the rooms' batches are. A hit
hands over the stubs and the matrices, and the lit vertex shader colours it. How it works:
native-renderer.md "The Gummi batches on the GPU". Switch: config.txt `natgummivb=` (1 by default, 0 the old parse; host
`KH1_HOST_NATGUMMIVB`, 2 the check mode).

**Coverage** (gummi_en.txt to frame 9,600: Agrabah's save, the world map, Warp Hole, Depart, the flight; the ARM build
under qemu-arm, `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1`):

| | batch runs |
| --- | --- |
| drawn from their GPU entries | **897,419** (85 %) |
| entries made | 1,164 |
| parsed: a group with a UV scroll slot | 109,560 |
| parsed: more than 30 multipliers (u_m's 32 matrices) | 47,505 |
| parsed for this frame's lights, stale entries, keys missing | 0 |

**Exactness** (check mode, `KH1_HOST_NATGUMMIVB=2`, the same route). Each hit is parsed and drawn as before, and each
payload the parse hands over is compared with the entry's: records, GIF tags, triangles and their order, each vertex's
position, S, T and Q bit for bit, and the colour from the lit shader's arithmetic on the hit's matrices.

| build | payloads compared | differ | colour channels one level off |
| --- | --- | --- | --- |
| x86 (`-m32`, the scalar parse), 24 colour blocks | 1,038,623 | **0** | 118 |
| ARM (arm-linux-gnueabihf, Cortex-A9 NEON: the Vita's parse), 24 colour blocks | 1,038,623 | **0** | 118 |
| ARM, the final 30 blocks | 1,053,138 | **0** | 118 |
| x86, the final 30 blocks | 1,053,138 | **0** | 118 |

A one-level channel is the multiplier moved into the colour block: (M x mul) x n' rounds apart from the program's
(M x n') x mul.

**Not checked on the host: the pictures.** gxmcheck's GPU renderer (host/vita/gxm.c) loads no lit variants, so its
draws of natvb12's and these entries are skipped there ("no pipeline"). With the cache on, the ship and its enemies
are missing from its 3D target at frame 8,699, and the rest is the same. The Vita's renderer (vitagl.c) has the lit
variants.

**Vita: not measured.** The A/B (VPK 0.4.51, gummi_vita.txt to frame 11,200, `natgummivb=1` then `=0`, `shot=`
pictures from frame 8,000) stopped at frame 3, the first disc read, and ran out its 30 minutes. stage7-retire's run
just before it (0.4.31) stopped the same way. This is the condition vu1-rest saw ("The Vita needs a restart"), not this
branch: nothing here runs before the first 3D frame. The run's files were restored. Still to do, after a Vita
restart: 0.4.52 with `natgummivb=1` and `natgummivb=0`. Record the flight's pictures/s (frames 7,150-10,000, medians of
the 2 s windows as above), the threads line (game, GS worker, GPU), `VU1 programs`, and the new `natgummivb=` line.
Then compare the shots.

**What is left (ours):**
- The scroll groups. The lit variant adds no UV scroll; the map variant (P2 / P3's) adds one but does no lighting. A
  lit variant with the map form's scroll row would cache the other ~10 % of runs.
- Batches with more than 30 multipliers: a colour block set per payload (between texture kicks) instead of per batch,
  or the multiplier in the vertex.
- The walk still unpacks every batch into VU memory, which a hit no longer reads: code 0x78 ~325 ms and the held
  unpacks written late ~220 ms a window in 0.0.49's flight. Skipping them at the batch chain's `CALL` (natcall's
  pattern) is dmawalk.c work, left for after the walk's retirement (stage 7) lands.

**ggdrn's code:** none changed.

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

