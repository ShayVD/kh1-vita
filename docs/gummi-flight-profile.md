# The Gummi Warp Hole flight: where the game thread's time goes (#277)

2026-11-23, branch `auto/277-1`. This is profiling only: no source file changed. Build switches and environment
variables only.

## The problem

The console runs of 0.8.261 fly the `gummi` route's Warp Hole at **20.2 pictures/s** over frames 6,500-9,000. The
results are in `runtime/hw-0.8.261/RESULTS.md` in the main checkout, with logs `runtime/hw-0.8.261/gummi/kh1.log` and
`gummi-hand0/kh1.log`. The worst window is 13/s. `hw_log.py windows` puts the game thread at 93-97 % of core 0 from
the flight's start (frame ~7,300) to the end of the range. The GPU thread is at 62-72 % and the GS worker at 44-52 %,
so the game thread is the limit.

The recent Gummi changes did not move the console:

- #249 `gumhand`: `gumhand=0` gives 20.2 either way.
- #198 `gummore`: `gummore=3` and `0` give 19.1 each (0.8.248, `runtime/hw-pr255/gummi-g3` and `gummi-g0`).
- #207 and #241 did not move it either.

**What 30/s needs.** In the flight windows the game thread spends ~1,900 ms of each 2 s window on ~40 pictures, about
47 ms a picture. 30/s allows 33.3 ms, so the game thread must lose **~30 %, about 570 ms a window**. If the flight
stays game-bound, a saving of S ms a window gives about 20.2 × 1,909 / (1,909 − S) pictures/s:

| saving a window | 200 ms | 400 ms | 570 ms | 720 ms |
| --- | --- | --- | --- | --- |
| pictures/s | 22.6 | 25.5 | 28.8 | 32 |

The GPU thread sets a ceiling. It takes 1,219 ms a window at 20/s, which would be ~1,800 ms at 30/s, so near 30/s it
becomes the limit too (see "After these" below).

## The console's own split (0.8.261 and 0.8.248 logs)

The watchdog's lines already split the game thread on the console. The medians below are over the flight windows
(frames 7,200-9,000, game thread over 1,500 ms; 23-24 windows a log). They were taken with scratch parsers of the
`split:`, `walk split`, `vu1:`, `VIF1 data by code` and `gumparts=1` lines. 0.8.248's `gummi-g0` / `g3` runs had
`gumparts=1` on, which costs ~10-20 ms a window in clock reads. 0.8.261 had it off.

| a 2 s window, ms | 0.8.261 `gummi` | 0.8.248 `gummi-g0` (gummore=0) | 0.8.248 `gummi-g3` (gummore=3) |
| --- | --- | --- | --- |
| pictures in the window (median) | 30 | 29.5 | 32 |
| `threads: game` | **1,909** | 1,872 | 1,876 |
| DMA walks (`split:`) | 1,597 | 1,669 | 1,658 |
| of them VIF1 | 1,577 | 1,633 | 1,611 |
| of VIF1: the Gummi programs' runs (`vu1:`, nd_gum's native side) | **918** | 917 | 902 |
| of VIF1: feeding words into VU memory | **403** | 397 | 403 |
| of VIF1: the walk itself (the remainder) | **~256** | ~319 | ~306 |
| the game's code (`split:` "the rest") | **405** | 332 | 342 |

The Gummi runs (`gumparts=1`, 0.8.248):

| ms a window | gummore=0 | gummore=3 |
| --- | --- | --- |
| hits without their fills | **566** (23,153 hits, 24 µs a hit) | 848 (27,875, 30 µs) |
| of a hit: the raw hash (`ndg_rawhash`) | **245** (1,600 K qwords, 66 a lookup) | 249 |
| of a hit: gumknown's lookup / natgummivb's lookup | 90 / 54 | 94 / 66 |
| of a hit: matrices / home / payloads | 141 / 77 / 110 | **287** / 78 / 136 |
| parses (batches not cacheable: scroll slot 2,629, more than 30 colour blocks 1,351) | **300** (3,888, 77 µs each) | 1 (17) |
| set-up runs (no batch, the translated C) | 56 | 55 |

The VU memory feeds (0.8.261, `VIF1 data by code`, 1 in 8 timed):

| code | ms | words |
| --- | --- | --- |
| 6c (V4-32) | 153 | 1,511 K held, **1,497 K at once** (absolute unpacks, never held: `nc_can_hold` takes only TOPS-relative ones) |
| 6e (V4-8, the command lists) | 70 | 1,778 K held |
| 78 (masked V3-32: positions, normals, ST) | 37 | 4,614 K held |
| 4a (MPG, compared) / 30 (STROW) | 28 / 10 | |
| held unpacks written late (the parses' and other non-hits') | 66 | 1,876 K |

A held unpack only records a pointer, so the 6e / 78 time is mostly the call and the timing itself. A timed call reads
the clock (~0.7 µs) and is scaled ×8, so these rows overstate the work. The 6c "at once" words are real unpacks, about
15 qwords for each batch. With #402 on (`gumfast=56`, the default from #402 to #431) these words are owed instead and
count as `held`, so the 6c "at once" column reads 0 K: see "Reading the Vita's lines with owed unpacks" under #402.
Since #431 the default is `gumfast=24` again (see "#431" at the end), and the words are written at once as before.

**Two things stand out on the console.**

1. **The hash is 43 % of a hit and 13 % of the whole game thread.** A hit's hash costs the console 10.6 µs against
   the host's 2.4 µs (4.4×), while a whole hit costs 24.4 µs against 13.6 µs (1.8×). The hash is the first read of
   the batch's DMA source words, and a hit never reads them again (only the multipliers and routine slots, through
   `ndg_vq`). So it is most likely the A9's cache misses on ~1 KiB of cold EE memory a batch. #196 measured the hash
   at ~7 % on the host and left F2 (a sampled hash) undone; on the console it is the largest single part of a hit.
2. **gummore=3 only moves the parses' cost into the hits.** The ~4,700 batches it turns from parses (300 ms) into hits
   add 282 ms to the hits, ~60 µs each. Most of that is the `matrices` part (+146 ms), because a wide entry builds a
   4×4 matrix on the CPU for each of its up to 64 colour blocks. A hit of a narrow entry costs 24 µs.

## The host profile (ARM build under qemu-arm)

### Method

This is `docs/di-room3-cutscene.md`'s method (stage 2) on the Gummi route:

1. Build the ARM Linux binary of this branch (`00ae9a8d`, the `autopilot` head) in the `kh1-armx` image, in the
   kh1fast VM. **wm.x and gb.x are required at build time:** without them `out/gen/vu1_tr.c` lacks the Gummi programs
   and every P100-P103 run goes to the interpreter (`vu1 frame N: ... interpreted (... no translated program)`). The
   build does not warn about this. `build_vpk.py` extracts the two files itself; for the ARM build, point
   `KH1_OVERLAYS` at a folder holding them:

   ```
   cp -c $BATCH/decomp/SLPS_251.98 $BATCH/decomp/LIBSSL.IRX decomp/
   python3 scripts/import_decomp.py --source decomp && make -C decomp port-inputs   # out/gen, out/data
   ln $BATCH/out/en.iso out/en.iso
   mkdir -p build/overlays-en && cp <a folder with wm.x and gb.x>/{wm,gb}.x build/overlays-en/
   DOCKER_HOST=unix://$HOME/.colima/kh1fast/docker.sock python3 -I third_party/encore-docker/tools/docker/queue.py \
     docker run --rm --platform linux/arm64 -v $PWD:/w -w /w \
     -e KH1_OVERLAYS=/w/build/overlays-en kh1-armx python3 -I tools/vita/build.py --linux-arm
   ```

2. Run the console's route on the host. The pad is `tests/host/pads/gummi_vita.txt`, with a copy of the Vita's card
   `runtime/vita-mc0` (saves 01 and 04-07). The host reaches the Agrabah save's room at frame 2,530, as the Vita
   does, and enters wm.x at 6,327. The flags are #217's stage-3 set, so the walk, VU1 and GS queue run on their own
   threads as on the Vita. `KH1_HOST_VITALIKE=1` turns on `KH1_HOST_B3870GPU` by default (#226), so the model
   builder's GPU calls are left out of the game thread's profile as on the Vita:

   ```
   KH1_HOST_ISO=out/en.iso KH1_HOST_MC=<copy of vita-mc0> KH1_HOST_VITALIKE=1 KH1_HOST_PAD=tests/host/pads/gummi_vita.txt
   KH1_HOST_FRAMES=8550 KH1_HOST_SCENELOG=1 KH1_HOST_TRACE=2 KH1_HOST_QUIET=1 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1
   KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1
   KH1_HOST_PCPROF=7250:1250:pcprof.txt          (run "prof")
   KH1_HOST_GUMPARTS=1 KH1_HOST_CLOCK=1          (run "parts", no PCPROF: the clock reads would distort the profile)
   QEMU_LD_PREFIX=/usr/arm-linux-gnueabihf qemu-arm-static kh1-arm
   ```

   Without `TRACE=2 VU1=1 NATIVE=1` the host draws no Gummi batch at all (`natgummivb=1: 0 Gummi batches`), and a
   profile of that run is meaningless.

3. Rank the samples with `tools/host/pcprof_ra.py`, which counts a return address's samples as the callee's. A
   scratch script (`build/r277/groups.py`) also counts libc, PLT and division helpers as their caller's, then groups
   by subsystem. `build/r277/inl.py` maps samples to source lines through `addr2line -i` (inlined statics apart), and
   `build/r277/callers.py` lists a helper's callers.

The logs and scripts are in this worktree's `build/r277/`, not kept in Git: `prof.log`, `parts.log`, `pcprof.txt`,
`pcprof_ra.txt`, `groups.txt`, `inl.txt`, `callers.txt`, `hostrun.sh` and the binary `kh1-arm-277`. The host's flight
at frames 7,250-8,500 has 79,000-140,000 natgummivb hits a 300-frame period and the same mix as the console: 16 % of
the Gummi batch runs parsed (scroll 63,360, blocks 25,440 over the run), against the console's 14 %.

### The game thread's top 30 (24,045 samples, frames 7,250-8,500)

The samples are ms of the game thread's CPU under qemu. Each NEON and VFP instruction runs through a qemu helper,
and host memory is fast, so float-heavy code weighs more here than on the A9 and cache misses weigh less. The shares
show where the work is. They are not the Vita's milliseconds. The console's own split above is the ground truth for
those.

| # | % | samples | function | file | group |
| --- | --- | --- | --- | --- | --- |
| 1 | 15.18 | 3,651 | `nd_gum` | vu1_draw.h | Gummi (mostly the parse: lines 2830 lighting, 2970 vertex output, ~2,800 samples) |
| 2 | 8.23 | 1,980 | `sceVu0MulMatrix` | libvu0.c | game: matrices (wm.x callers, below) |
| 3 | 6.67 | 1,605 | `vif_word` | dmawalk.c | VIF1 walk |
| 4 | 5.04 | 1,212 | `dma_walk` | dmawalk.c | VIF1 walk |
| 5 | 4.82 | 1,158 | `kh1_vif1_code` | vu1.c | VIF1 walk |
| 6 | 3.21 | 773 | `ndg_mats` | vu1_draw.h | Gummi hit: matrices |
| 7 | 2.90 | 697 | `unpack_mfast` | vu1.c | VU memory feeds (masked unpacks written) |
| 8 | 2.45 | 589 | `start_run` | vu1.c | Gummi runs (set-up and dispatch) |
| 9 | 2.31 | 555 | `kh1_vif1_data_n` | vu1.c | VU memory feeds (holds) |
| 10 | 2.28 | 549 | `sceVu0RotMatrixX` | libvu0.c | game: matrices |
| 11 | 2.21 | 532 | `sceVu0RotMatrixY` | libvu0.c | game: matrices |
| 12 | 2.20 | 530 | `sceVu0RotMatrixZ` | libvu0.c | game: matrices |
| 13 | 2.06 | 496 | `ndg_rawhash` | vu1_draw.h | Gummi hit: hash |
| 14 | 1.92 | 461 | `unpack` | vu1.c | VU memory feeds |
| 15 | 1.82 | 438 | `q_put` | gsqueue.c | GS queue |
| 16 | 1.69 | 407 | `vif_block` | dmawalk.c | VIF1 walk |
| 17 | 1.26 | 304 | `kh1_vu0rn_func_001b3870` | vu0r_native.c | model builder |
| 18 | 1.26 | 302 | `ndg_vq` | vu1_draw.h | Gummi hit: held-word decode |
| 19 | 1.20 | 289 | libc, caller not known | | other |
| 20 | 1.18 | 283 | `tr_103` | vu1_tr.c | Gummi set-up runs (translated C) |
| 21 | 1.17 | 281 | `tr_101` | vu1_tr.c | Gummi set-up runs |
| 22 | 1.05 | 252 | `sceVu0ApplyMatrix` | libvu0.c | game: matrices |
| 23 | 0.96 | 231 | `vif1_feed` | dmawalk.c | VIF1 walk |
| 24 | 0.94 | 225 | `kh1_vu0rn_func_001b8198` | vu0r_native.c | model builder (sprites) |
| 25 | 0.89 | 214 | `null_dma_where` | plat_null.c | VIF1 walk (address lookups) |
| 26 | 0.87 | 209 | `kh1_natvbgum_find` | natdraw.c | Gummi hit: lookup |
| 27 | 0.87 | 208 | `kh1_natvbgum_at` | natdraw.c | Gummi hit: home |
| 28 | 0.84 | 202 | `kh1_natvbgum_payload` | natdraw.c | Gummi hit: payloads |
| 29 | 0.69 | 166 | `vu0_cossin` | libvu0.c | game: matrices |
| 30 | 0.52 | 126 | `kh1_gsq_put` | gsqueue.c | GS queue |

### By subsystem

| group | host % | console ms a window (0.8.261 / 0.8.248 g0) | what is in it |
| --- | --- | --- | --- |
| **Gummi programs**: nd_gum's hits and parses, the set-up runs, natgummivb's lookups and hand-over | **33.2** | **918 / 917** (48 %) | the parses (~12 % host, 300 ms console), the hits' hash, matrices, home and payloads, the set-up runs' translated C |
| **VIF1 walk and VU memory feeds**: dmawalk.c, vu1.c's codes, holds and unpacks | **31.4** | **~660 / ~716** (35-38 %) | the walk ~256-319, the feeds ~400 (the absolute 6c unpacks the largest real part) |
| **game logic: matrix calls** (libvu0) | **18.3** | in "the rest", 332-405 ms (~20 %) together with the next two rows | `sceVu0MulMatrix` from `wm_00f5dd78` 488, `wm_00f3be50` 321, `wm_00f65480` 310, `wm_00f29dc0` 212, `wm_00f3b118` 205; the rotations from `wm_00f65480`, `wm_00f3be50`, `wm_00f5dd78`, `wm_00f37028` |
| game logic: wm.x's own code | 4.5 | | `wm_00f3be50` (the flight's object loop), `wm_00f62ea0`, `wm_00f3f260` and more, each under 0.4 % |
| game logic: the main ELF | 3.0 | | `func_0011f090` (proc) 0.4 %, the rest small |
| model builder (b3870 / b8198, vu0r) | 2.8 | b3870gpu=1: 212 calls on the GPU, 720 another form a window | already left out where the Vita's GPU takes it (#226: 3,113 ms of projection, 834 samples, taken out over the run) |
| GS queue | 2.8 | (the hand-over: `handing them to the GS worker` 75 ms) | `q_put`, `kh1_gsq_put`, the pool |
| effects (PPP) | 1.2 | | small in the flight |
| sound | ~0 | on its own threads (sound mix on core 0: 333-381 ms) | not on the game thread |
| other / not known | 2.4 | | |

The two profiles agree on the order. The Gummi runs come first and the walk second, together over 80 % of the game
thread on the console and ~65 % here. The game's code is a fifth on the console. Under qemu the game's code reads
larger (~26 % with PPP and the builder) because its matrix calls are NEON. The host underweights the hash for the
reason above.

**What #198 / #249 / #196 / #211 already cut, and what they left.** #196 (`gumskip`) removed the hits' VU memory
fills, and #211 (`gumknown`) removed the command list's walk for a kept batch: `set-up`, `walk` and `cover` are now
6 / 7 / 4 ms a window. #249 (`gumhand`) keeps a hit's matrices and colour blocks when nothing changed, but on the
console the `matrices` part stays ~140 ms with it on or off (the `gumhand=1` line: about a third of hits all kept).
That fits the 20.2 either way: the arithmetic it saves is small next to the reads. #198 (`gummore=3`) turns the parses
into hits, but each new hit costs ~60 µs against the parse's 77, so the total does not move. None of them touches the
hash (245 ms), the walk's own work, the unpacks that are never held, or the game's matrix code.

The Vita3K `fnprof` run (`KH1_FNPROF=1`) was not made. The console's `gumparts=1` and `walk split` lines give the
Gummi side's split in real console time, which an instrumented Vita3K run cannot, and the host profile settles the
ranking of the rest.

## Candidates (each ready to file as a phase-8 issue)

The savings are console ms a window against the ~570 ms that 30/s needs. They come from the console lines above. They
are estimates, not measurements.

### 1. Gummi hits: hash a known batch's held words 1 frame in N (`gumhash`)

- **Why.** The raw hash is 245 ms a window on the console (13 % of the game thread, 43 % of a hit). It is almost
  certainly cache misses on the batch's cold DMA source words, ~1 KiB a batch, which a hit never reads again.
  natgridhash already samples its hash this way for map cells. Key a known batch on what gumknown keys it on (the
  masked unpack's EE words and length, the kind, the number held) plus the held unpacks' EE addresses and lengths.
  Hash it fully on its first sightings and 1 frame in N after that (and every frame for some frames after a load, as
  natgridhash does). The frames in between take the kept hash, so no cold words are read.
- **Files.** host/port/vu1_draw.h (`ndg_skip` / `nd_gum` around the `ndg_rawhash` calls, the gumknown set `gk_*`),
  host/vita/main.c and host/null/main.c (config `gumhash=N`, host `KH1_HOST_GUMHASH`, the watchdog / end-of-run line),
  a section in docs/tt-room10-walks.md.
- **Estimated saving.** At N = 8, ~7/8 of 245 ms, so **~200 ms a window** (~10 %). That alone gives ~22.6/s.
- **Done when.**
  - `gumhash=8` is on by default, with `0` the A/B switch (hash every frame).
  - A check mode `2` hashes every frame anyway and counts the kept hashes that would have differed. It reads 0 on the
    host's gummi route (gummi_vita.txt to 9,000) and in Vita3K.
  - The host's GS digests match the base build's.
  - The Vita3K `gummi` route reaches its stop line with the ship drawn (window captures).
  - The owner's console run shows `gumparts=1`'s `hash` part down from ~245 ms.

### 2. Gummi scroll and wide batches as cheap hits: colour blocks built in the shader

- **Why.** 14 % of the flight's batches are parsed: 2,629 with a UV scroll slot and 1,351 with more than 30 colour
  blocks a window, 300 ms at 77 µs each (16 % of the game thread). `gummore=3` caches them, but each such hit costs
  ~60 µs, mostly `ndg_mats_full` building a 4×4 matrix on the CPU for every colour block (up to 64), so the console
  gains nothing. Hand the lit shader what a block needs instead: the two light matrices once a hit, plus each block's
  multiplier (one vec4, 16 bytes), and the scroll row as a uniform. The shader then computes `lights × multiplier` per
  vertex. A wide hit would then cost what a narrow one does (~24 µs).
- **Files.** host/port/vu1_draw.h (`ndg_mats_full`, `ndg_mats`, `ndg_hit`), host/port/natdraw.c (natgummivb's entry
  shape, `kh1_natvbgum_at` / `_payload`, the matrices' home), host/port/shadergen.c (the lit Gummi form), and
  host/vita/main.c / host/null/main.c (the switch, for example `gummore=3` with a new `gumcb=1`, and the lines).
- **Estimated saving.** The ~4,700 batches at ~24 µs instead of 77 µs parsed: **~190-250 ms a window** (10-13 %),
  more if gumhash makes the hits cheaper too. The `check` part also falls (158 to 42 ms with gummore=3).
- **Done when.**
  - The default caches the scroll and wide batches.
  - `natgummivb=2`'s payload compare finds 0 differences on the host. The compare must check colours within one
    level, and the scroll ST.
  - The GS digests match the base build's.
  - The Vita3K `gummi` route's captures show the ship and the Warp Hole's blocks as before.
  - The console's `gumparts=1` reads hits ≈ 24 µs each with parses ≈ 0.
  - `gummore=0` remains as the A/B switch.

### 3. Gummi batches taken at their `CALL`: no VIF1 walk for a known batch

- **Why.** The VIF1 walk and the VU memory feeds take ~660 ms of the flight's window, more than a third of the game
  thread. On the host, `vif_word`, `dma_walk`, `kh1_vif1_code`, `vif_block`, the holds and the unpacks are ~31 % of
  the samples. For every batch the walk reads the batch's tags and VIF codes, holds its unpacks, writes its absolute
  6c unpacks (1.5 M words a window), and only then reaches nd_gum, which finds the batch known (gumknown) and draws it
  from its entry. The batch is a prebuilt chain in EE memory that the game `CALL`s, which is F1's original form
  (docs/tt-room10-walks.md, "Follow-ups") and natcall's pattern for renderer B. Take a known Gummi batch at its
  `CALL`: key it on the chain's address and its words' identity (the same key as candidate 1), apply only the
  registers the set-up runs need, and go straight to the hit. Walk it as now on a miss, a parse or a changed routine
  slot.
- **Files.** host/null/dmawalk.c (the `CALL` hook, as natcall's), host/port/vu1.c (the held state, `nc_*`, the set-up
  runs' registers), host/port/vu1_draw.h (`ndg_skip` from a kept verdict without the held unpacks),
  host/include/platform/vu1.h, and host/vita/main.c / host/null/main.c (switch `gumcall=1`, check mode `2` that walks
  as well and compares the hand-over digests, `KH1_HOST_HANDDIG`).
- **Estimated saving.** Most of the walk's own ~260-320 ms, the holds' share of the feeds (~100 ms), and gumknown's
  lookup (~90 ms): **~250-400 ms a window** (13-20 %). This is the largest and hardest candidate. Its check mode
  must also cover what later runs read (as `gumskip=2` does).
- **Done when.**
  - On by default, with `0` off and `2` the check mode (0 hand-over digest differences, 0 later-run differences on the
    host's gummi route to 9,000).
  - The GS digests match the base build's.
  - The Vita3K `gummi` route's captures look as before.
  - The console's `walk split` VIF1 falls by at least the walk's share.

### 4. wm.x's Gummi poses in one piece: fused rotation, translation and parent products

- **Why.** Under qemu the game's libvu0 matrix calls are 18 % of the flight's game thread. Almost all of them come
  from wm.x:
  - `func_00f65480` (ovl/wm/hand/func_00f65480.c, the Gummi model's bone pass): for each bone RotX, RotY and RotZ
    applied to a unit matrix, a TransMatrix, a MulMatrix and a CopyMatrix, then two 4×4 products by the parent. About
    1,000 samples.
  - `func_00f5dd78`: a RotX by a constant π (a sign flip of two rows) and four MulMatrix calls. About 610 samples.
  - `func_00f3be50`, the flight's object loop, with its callees `func_00f3b118` / `func_00f29dc0`. About 900
    samples.

  The Euler rotations can be built directly from three sin / cos pairs (Rz·Ry·Rx in ~27 multiplies), with the
  translation as row 3. The rotation-only `m2` products are 3×3, and RotX(π) is a sign flip. #217's "ik" plain bones
  did the same for the main ELF's skeleton (`neon=` bit 10).
- **Files.** host/ovr/ (a new form for `func_00f65480`, and `func_00f5dd78`'s constant rotation), host/ovr/overrides.tsv
  and the `neon=` mask (a new bit). Either the overlay functions get weakened as the main ELF's are, or the change is a
  PlatVu0 fused helper used from ovl/wm/hand/. Also host/vita/main.c (the `neonprof=1` coverage line) and the
  `KH1_HOST_..CHECK` check mode, as `ik`'s.
- **Estimated saving.** About 10 % of the host samples. The A9 runs NEON relatively faster than qemu does, so on the
  console perhaps half of the game code's ~200 ms of matrix work: **~60-100 ms a window** (3-5 %).
- **Done when.**
  - On by default, with its `neon=` bit as the off switch.
  - The check mode compares every pass's output bytes with the game's code: 0 differences, or only the documented
    denormal tolerance.
  - The submission hash and GS digests match the base build's on the host's gummi route.
  - The host profile's libvu0 share falls.

### Together

1 + 2 + 3 + 4 come to about 700-950 ms a window if their estimates hold and do not overlap. 1 and 3 overlap: a batch
taken at its `CALL` also skips its hash if keyed the same way. The conservative sum is ~600-700 ms, enough for ~29-31
pictures/s while the game thread stays the limit. 1 and 2 are the cheapest, together ~400 ms (~25/s). Do them first.

**After these.** At 30/s the GPU thread's 1,219 ms a window at 20/s would become ~1,800 ms, so it becomes the limit
near 30/s. The Gummi draws' joins (natvbjoin refusals: "another state" 6,282, "a home before the draw's matrices'
end" 1,200 a window in 0.8.261) are then the next lever (F3 in docs/tt-room10-walks.md).

## Notes for whoever runs this next

- The ARM build needs wm.x and gb.x (`KH1_OVERLAYS`, or `out/overlays/`). Without them the Gummi programs run on the
  interpreter without a warning. It is worth a check in `tools/vita/build.py --linux-arm`, like `build_vpk.py`'s
  `KH1_ALLOW_NO_GUMMI`.
- The flight's host profile needs `KH1_HOST_TRACE=2 KH1_HOST_VU1=1 KH1_HOST_NATIVE=1` (and the threads' `GSQ` / `GPUQ`
  / `RECQ`). `KH1_HOST_VITALIKE=1` alone draws no Gummi batch.
- On a quiet kh1fast VM, the route to frame 8,550 took ~5 minutes for each of the two runs side by side.

## Vita3K: the flight's broken frames 7,400 / 7,650, bisected (#287)

On batch 54's VPK (`autopilot-5d391d1d`), Vita3K draws the Warp Hole flight wrong at frames 7,400 and 7,650. The ship
is missing, large stretched triangles in flat colours cover the screen, and the HUD is half misplaced (#278's
`runs/auto-278-1/gummi-capbase/`). Batch 10's VPK (`autopilot-3192103d`, #205's `runs/auto-205-1/g-cap2/`) draws the
same frames right.

**Two changes cause it. Both let a joined draw's vertex stream reach natvb data that was written after the stream's
start. Vita3K reads that data wrong. On the console, the same kind of stream was already shown to be right.**

1. **Batch 26** (`d23d9533`), commit **`41f6f45f`** "natvb: join a cached run whose entry is before the draw's
   (`natvbreb=1`, #214)". It is the batch's only code commit. It breaks 7,650 from batch 26 on, and `natvbreb=0` on
   batch 26's VPK draws 7,650 right again.
2. **Batch 37** (`c9ea5ca0`), #207's `gumhome` commits **`910d99da` / `6540383e` / `12e32f4c`** "gumhome: keep a Gummi
   draw's copies in natvb's ring order". A Gummi hit's entry copy is made again at the ring head when it is out of
   order. With `natvbreb=0`, 7,650 is right on batches 28, 30, 33, 34, 35 and 36, and wrong on 37, 45 and 54. Batch
   37's other code commit is a watchdog print (#252). `gumhome=-8` (#207's off switch, which keeps #197's
   placement) together with `natvbreb=0` draws both frames right on batch 54.

Each switch alone is not enough on batch 54. `natvbreb=0` leaves both frames wrong, and `gumhome=-8` fixes 7,400
but leaves 7,650 wrong. Only the pair draws both frames right.

7,400 was right on every default build up to batch 37. It broke at `f9718585` (`gummore` default 0, #254, between
batches 37 and 38). That is not a third cause. With `gummore=0`, Gummi batches that have a UV scroll slot are parsed
every frame and drawn through the same joins, so the two changes above reach more draws. `gummore=3` draws 7,400 right
on batches 40 and 54, and on batch 54 `natvbreb=0 gumhome=-8` draws 7,400 right with the default `gummore=0`.

### The runs

Vita3K window captures, `runs/auto-287-1/<run>/win-7400.png` and `win-7650.png` (`runtime/autopilot/`). Each run is
`run.sh NAME SHA [key=val...]`: the `gummi` route's pad and config with `frames=7700 hold=7400,7650`, and #205's
`watch.sh` grabber. Batch N is `autopilot-<sha>.vpk`. In the table, "bad" means stretched triangles or flat fills over
the scene. Batch 37's default 7,650 has one white wedge; the others are much worse.

| run | VPK (batch) | settings | 7,400 | 7,650 |
| --- | --- | --- | --- | --- |
| `auto-205-1/g-cap2` | `3192103d` (10) | default | good | good |
| `b23`, `b23r` | `fc7b21d7` (23) | default | good | good (twice) |
| `b24` | `55ac2d9b` (24) | default | good | good |
| `b25` | `de4f1e6d` (25) | default | good | good |
| **`b26`** | **`d23d9533` (26)** | default | good | **bad** |
| `b26-reb0` | `d23d9533` (26) | `natvbreb=0` | good | good |
| `b27` | `0b3c9dd3` (27) | default | good | bad |
| `b28-reb0` | `bdfe6463` (28) | `natvbreb=0` | good | good |
| `b30` | `79d5aaba` (30) | default | good | bad |
| `b30-gk0` | `79d5aaba` (30) | `gumknown=0` | good | bad |
| `b30-reb0r` | `79d5aaba` (30) | `natvbreb=0` | good | good |
| `b33-reb0` | `fc937ac6` (33) | `natvbreb=0` | good | good |
| `b34-reb0` | `0ca9891f` (34) | `natvbreb=0` | good | good |
| `b35-reb0` | `e6da8c36` (35) | `natvbreb=0` | good | good |
| `b36-reb0` | `a92011f3` (36) | `natvbreb=0` | good | good |
| `b37` | `c9ea5ca0` (37) | default (`gummore=3`) | good | bad (one wedge) |
| **`b37-reb0`** | **`c9ea5ca0` (37)** | `natvbreb=0` | good | **bad** |
| `b37-gm0` | `c9ea5ca0` (37) | `gummore=0` | bad | bad |
| `b40` | `0ac02364` (40) | default (`gummore=0`) | bad | bad |
| `b40-gm3` | `0ac02364` (40) | `gummore=3` | good | bad (one wedge) |
| `b45` | `6d8432d8` (45) | default | bad | bad |
| `b45-reb0-gm3` | `6d8432d8` (45) | `natvbreb=0 gummore=3` | good | bad |
| `auto-278-1/gummi-capbase` | `5d391d1d` (54) | default | bad | bad |
| `b54-gm3` | `5d391d1d` (54) | `gummore=3` | good | bad |
| `b54-gk0` | `5d391d1d` (54) | `gumknown=0` | bad | bad (the same as the default) |
| `b54-gpu0` | `5d391d1d` (54) | `b3870gpu=0` | bad | bad |
| `b54-reb0` | `5d391d1d` (54) | `natvbreb=0` | bad | bad |
| `b54-reb0-gm3` | `5d391d1d` (54) | `natvbreb=0 gummore=3` | good | bad |
| **`b54-reb0-gh8n`** | **`5d391d1d` (54)** | **`natvbreb=0 gumhome=-8`** | **good** | **good** |
| `b54-reb0-gh8n-gm3` | `5d391d1d` (54) | `natvbreb=0 gumhome=-8 gummore=3` | good | good |
| `b54-gh8n` | `5d391d1d` (54) | `gumhome=-8` | good | bad |

**Captures to ignore.** Three runs captured a window that had stopped updating: `b30-reb0`, `b54-join0` (`natvbjoin=0`)
and `b37-reb0-lockfail.out` (it lost the Vita3K lock and captured nothing). In the first two, `win-7650.png` shows the
7,400 picture with a score of 0. `b30-reb0r` repeats `b30-reb0` and shows the real 7,650. Most likely the Vita3K window
was covered by another run's window, and macOS stopped drawing it. A 7,650 capture that shows a score of 0 is stale.
`b54-join0` is therefore inconclusive.

### Not related to #286 (`KH1_VERT_PPP`)

`b3870gpu=0` leaves batch 54's pictures as broken as the default. #286's fault removes draws: the b3870 effects are
missing. This fault adds wrong geometry, in Gummi draws that went through natvbjoin.

### Vita3K-only? Very likely, but not yet checked on the console

This is the same class of fault as the one documented in `docs/native-plan-stages-0-5.md`, "The picture check
(2026-11-08) and the joined draws' fix". Before `natvbrel=1`, joined draws whose stream started at natvb's arena start
drew screen-sized stray triangles in Vita3K. On the Vita, the same runs with `natvbrel=0` were byte for byte the same
as with `natvbrel=1` at 31 of 32 pictures. The cause was Vita3K reading stale vertex data through a stream whose start
lies before data written into the ring later, most likely because Vita3K uploads or caches a stream by its address.

- `natvbreb` moves a joined draw's base back to an earlier entry.
- `gumhome`'s reorder makes copies at the ring head, after the draw's first entry was written.

Either way, the stream starts before data written later, as in the old `natvbrel=0` case. Neither change shows a fault
on the host: #214 kept its GS digests and picture hashes, and #207 had `natvbcheck` 0 bad with its digests unchanged.
The console's flight captures were never looked at after batch 26. **So the console check is still owed.**

### Console check (the owner, at the next hardware session)

The `gummi` route on the Vita with the current VPK, three runs, each with `shot=7400,7650`. `shot=` stalls ~5 s a
picture, which is fine here.

1. Default settings.
2. `natvbreb=0 gumhome=-8`.
3. `gummore=3`.

If run 1's pictures show the ship and no stray triangles, and match run 2's, the fault is Vita3K's: keep both
defaults, and pass `natvbreb=0 gumhome=-8` in the autopilot's Vita3K `gummi` route so its picture checks stay
meaningful. If run 1 is wrong on the console, both are real port bugs: the follow-up below then becomes a p0 fix of
vb_join.

### Follow-up (an issue's text)

> **Vita3K: joined draws whose stream starts before later-written natvb data draw stray triangles (`natvbreb`,
> `gumhome`)**
>
> #287 bisected the Gummi flight's broken Vita3K frames (7,400 / 7,650) to `41f6f45f` (`natvbreb=1`, #214, batch 26)
> and #207's `gumhome` reorder (batch 37). On batch 54, `natvbreb=0 gumhome=-8` draws both frames right
> (`docs/gummi-flight-profile.md`, "Vita3K: the flight's broken frames"). The fault looks like the one fixed by
> `natvbrel=1` (0.0.36, `docs/native-plan-stages-0-5.md`): Vita3K reads a joined stream's vertex data stale when the
> stream starts before data written into natvb's ring later.
>
> **Ask:**
> - Record the console check from #287's doc (default against `natvbreb=0 gumhome=-8` at 7,400 / 7,650).
> - If the console is right: add `natvbreb=0 gumhome=-8` to the autopilot's Vita3K routes that check pictures
>   (`gummi`, then the others, each checked), and write down that Vita3K captures need them. Optionally, find the
>   Vita3K behaviour (its vertex-stream cache by address), using a small vitaGL draw that rewrites a buffer region
>   past a stream's start.
> - If the console is wrong: fix vb_join so that a joined draw never spans data written after its stream started.
>   `natvbcheck=1` on the device is the check.
>
> Files: `autopilot/config.json` (coordinator), `host/port/cmdbuf.c` (only if the console is wrong),
> `docs/gummi-flight-profile.md`.

## Vita3K captures of the flight need `natvbreb=0 gumhome=-8` (#293)

**The console draws the flight right with the defaults; only Vita3K draws it wrong.** The autopilot's Vita3K `gummi`
route therefore runs with `natvbreb=0 gumhome=-8` (`autopilot/config.json`). The console's defaults are unchanged:
`natvbreb=1` and #207's `gumhome` reorder stay on. The two keys appear only in that one route's config lines.

**Why.** Both defaults let a joined draw's vertex stream start before natvb data that is written into the ring later.
`natvbreb=1` moves a joined draw's base back to an earlier cached entry. `gumhome`'s reorder copies a Gummi hit's entry
again at the ring head. Vita3K reads such a stream's later data stale, most likely because it caches a vertex stream by
its address. This is the same fault `natvbrel=1` worked around (`docs/native-plan-stages-0-5.md`). The section above
bisected it to these two switches. `natvbreb=0 gumhome=-8` keeps every joined stream ahead of later writes, so
Vita3K draws the flight right. Without the keys, a Vita3K picture of the flight shows the emulator's fault, not the
port's. The route's picture checks then mean nothing, and a real Gummi regression would be hidden behind the stray
triangles.

**Console check (0.8.287, 2026-11-25).** The owner ran the `gummi` route on the Vita twice with `shot=` at
7,400 / 7,520 / 7,640. One run used the defaults and the other used `natvbreb=0 gumhome=-8` (`runtime/hw-0.8.287/`,
`gummi-shot` and `gummi-shot-natvb`, `RESULTS.md`). The 12 pictures were fetched into `runtime/hw-0.8.287/shots/`.
In each pair, the display picture and the 3D picture are byte for byte the same between the two runs. All of them show
the ship, the crystals and the HUD with no stray triangles. So `vb_join` stays as it is (`host/port/cmdbuf.c` is not
changed), and the "console is wrong" branch of the follow-up does not apply.

**Vita3K, the current build (#293).** The VPK is batch 81's `39b6af67`
(`runtime/autopilot/artifacts/vita/39b6af67.vpk`). Each route ran through the autopilot's runner (`ap_gate run`)
with that route's own pad and config, plus `hold=`. A window capture was taken 2 s into each hold, as `win-F.png`.
Run folders are under `runtime/autopilot/runs/vita/issue-293-1/` (`cap.sh` there, `<route>-def` and `<route>-keys`).
All 20 runs exited 0 at their stop line, with 0 invalid accesses.

| route | holds | default | `natvbreb=0 gumhome=-8` | `shots_cmp --tol 16 --edge 8` |
| --- | --- | --- | --- | --- |
| **`gummi`** | 7,400 / 7,520 / 7,650 | **7,400 and 7,650 bad**: no ship, large flat or stretched triangles (white wedges at 7,650), HUD digits clipped; 7,520 right | all three right: ship, crystals, blocks, HUD as on the console | 7,520 same; 7,400 / 7,650 over (63 % / 62 % of pixels) |
| `tt` | 4,500 / 6,500 | right | right | 2 same |
| `tt2` | 4,300 | as before (see below) | the same | 1 same |
| `dj` | 3,500 / 3,800 | right | right | 2 same |
| `di3scene` | 4,000 / 6,500 | right | right | 2 same |
| `po7` | 5,000 / 6,500 | right | right | 1 same, 1 within (0 px) |
| `dcscene` | 3,700 / 11,000 | right | right | 2 same |
| `di3skip` | 4,000 | right | right | 1 same |
| `dc2skip` | 4,000 | right | right | 1 within (0 px) |
| `di` | 8,000 / 16,000 | right | right | 8,000 within (0 px); 16,000 over: a different moment of the fight, both right (`di` has no `cdasync=0 snd=0`, so its timing moves between runs) |

The keys change only the `gummi` route's pictures, so only `gummi` gets them. In every other route the two settings
draw the same picture. `tt2` is the same either way, and Vita3K's own fault on that scene ("folded triangles",
`docs/autopilot-routes.md`) is not this one. No other autopilot route has a Gummi flight, and the stray triangles need
the Gummi joins (`gummore=0`'s UV-scroll batches through `natvbreb` / `gumhome`). The gate does not compare pictures yet
(`shots.enabled: false`, and Vita3K's `shot=` pictures are black). The keys are there so that the route's pictures,
and any window capture of the route, are right when it starts comparing them.

**The `gummi` route's baseline moves on purpose.** With the keys, its natvb joins and Gummi copies follow the old
placement, so its `vpk-perfcount` counters move too: frames 7,501-7,800 have draws 84,163 -> 85,563 and `vtx.kib`
11,379 -> 11,361 in `gummi-def` against `gummi-keys`. Its pictures also differ from a default run. The first batch with
this config takes the new numbers as `gummi`'s baseline. The console's flight is measured on the Vita with the
defaults, as before. To look at the flight in Vita3K with the console's settings, drop the two keys and expect the
broken frames.

## #319: Gummi batches drawn at the call (`gumcall=3`)

Candidate 3 above, on top of #280 (`gumcall=1`, a CALLed chain replayed from its record) and #295 (`gumfast`, the
replay in one call). Two parts, one switch (`host/null/dmawalk.c` `kh1_dma_gumcall`, config.txt `gumcall=`, host
`KH1_HOST_GUMCALL`):

- **No walk to make a record.** With `gumcall=1` a chain with no record, or one whose code words changed, was walked
  and recorded on the way (`gum.walked`). `gumcall=3` reads it at its CALL instead (`gc_read`): its tags and VIF
  codes by the walk's own rules (`vif_word` / `vif_block`: each code with its PATH1 mark, each code's data as a word
  by itself or a run, the tags' upper words with TTE, the counts, STCYCL and the place in the qword after it),
  without handing anything on. The record so made is the one the walk would have made, and it is replayed at once. A
  chain it cannot read (a DIRECT, a word that is not a VIF code, more than `GC_OPS` calls, data still owed at the RET)
  is walked and recorded as before.
- **Each batch drawn at the call.** A replay is `vu1_draw.h` `kh1_vif1_gc_draw`: `kh1_vif1_gc_play`'s calls (the
  codes, the held unpacks, which are never written into VU memory for a hit), except that each MSCNT that starts a
  Gummi batch (C0, C1 or C3 in micro memory) goes straight to `nd_gum`, which draws the batch from its natgummivb
  entry (`ndg_skip`: the GPU mesh with this call's matrices). No VIF1 code dispatch, no `start` / `start_run`
  dispatch over every program, no VU1 run. The state left is `start_run`'s (TOPS / TOP / ITOP swapped, the pipeline
  settled, the run counted for its program). A batch `nd_gum` does not take still runs its program (`tr_go`).

`gumcall=1` is the old path (the A/B switch, one config line); `0` walks every chain; `2` is #280's check mode;
**`4` is #319's check mode**: a chain `gc_read` reads is walked and recorded as with `1` as well, and the two records
compared (calls, tag words, counts, STCYCL); and each replay is made dry twice from the same state, with
`kh1_vif1_gc_draw` and with `kh1_vif1_gc_play` (natvb's cache and gumhome's homes left alone by both), the two passes'
hand-overs and the whole VIF1 / VU1 state after them (VU memory, the registers, the held unpacks) compared, and then
made for real by `kh1_vif1_gc_play`. The host prints a `gumcall=N (#319):` line at exit (`kh1_dma_gd_n`,
`kh1_vu1_gd_n`).

A first form of the check made the dry pass with the new path and then the real pass with the old one (as
`gumcall=2` does). Their hand-overs differ on every replay (2,546 / 51 qwords): under `kh1_natvb_dry` gumhome hands
each hit over whole, the real pass after it hands over the copy in its home. Turning gumhome off for both passes did
not help (934 / 51). Two dry passes from the same state are the fair comparison.

### Host evidence

ARM build (`tools/vita/build.py --linux-arm`, wm.x and gb.x in `KH1_OVERLAYS`) of this branch, qemu-arm in the
kh1fast VM, `gummi_vita.txt` to frame 9,000 with a copy of `runtime/vita-mc0`, `KH1_HOST_VITALIKE=1 TRACE=2 VU1=1
VU1TR=1 NATIVE=1 WIDE=1 GSQ=1 GPUQ=1 RECQ=1 QUIET=1 SCENELOG=1 CLOCK=1 HANDDIG=1` and **`GSQ_CHECK=1`** (a GS digest
every frame: state, memory, registers, command count). One binary, `KH1_HOST_GUMCALL` set per run.

| route to 9,000 | `gumcall=1` (old path) | `gumcall=3` (new default) |
| --- | --- | --- |
| CALLed chains walked (`gum.walked`: recorded + not recordable) | 109 + 0 | **0 + 0** |
| records read at the call | | 109 (0 not readable) |
| replays | 235,592 | 235,701 (the 109 first sightings too) |
| Gummi batches started at the call (no VIF1 code switch, no `start_run`) | 0 | **753,034**, 0 handed to their program |
| MSCNTs of a replay through `kh1_vif1_code` | all | **0** |
| natgummivb hits | 751,054 | 751,054 |
| gumknown kept verdicts / walked | 712,210 / 40,824 | 712,210 / 40,824 |
| GS digests, frames 1-9,000 | | **9,000 of 9,000 the same as `gumcall=1`** |
| hand-over digest at 9,000 (1,718 hand-overs) | 77af2751 | 77af2751 |

The check mode, `gumcall=4`, on the same route: 109 records read at the call and walked, **0 differ**; 235,592
replays made both ways, **0 hand-overs differ, 0 VIF1 / VU1 states differ**; its GS digests are the same as
`gumcall=1`'s on all 9,000 frames, hand-over digest 77af2751.

**Mutant.** `gd_run` left ITOP one past ITOPS (a snapshot build, never committed), route to 7,200: `gumcall=4` found
the state after **8,638 of 8,638** replays different (`itop`), from the first flight frame (7,111). The GS digests of
`gumcall=3` with that mutant were the same as `gumcall=1`'s on all 7,200 frames: the Gummi programs no longer run, so
nothing reads ITOP, and only the check mode sees it. The check is stricter than the pictures.

**Not measured.** Time: counters measure work, not time, and the host runs shared the VM with other builds. The
console's `walk split` and `gumparts=1` lines on the flight (route fixed by #293) are the speed check. Vita3K was not
run (batched by the coordinator).

**On the Vita.** The default needs no config line: `kh1_dma_gumcall = 3` in dmawalk.c. `gumcall=1` (the old path)
and `gumcall=0` work as before. The config reader still maps any other non-zero value to 1 (`host/vita/main.c` on this branch,
`host/vita/keys/keys_dma.c` on develop since #342), so `gumcall=3` written out and `gumcall=4` (the check mode) need that reader widened to
0-4; the Vita's `gumcall=` watchdog line counts replays as before, and `gum.walked` (perfcount) should read 0 in the
flight.

## #341: owing the absolute `6c` unpacks saves nothing (out of scope)

The issue's premise was that each Gummi batch's absolute `6c` unpack (V4-32 without FLG, ~15 qwords) overwrites the
one before it unread, so owing them as natcall owes renderer B's (`nc_lz`, `nc_cover`) would let only the final write
land. The host route says otherwise: every one of them is read before the next one comes.

**Where they come from.** None are inside the CALLed batch chains that #319 replays at the call. A counter build on
the gummi route to frame 7,600 (gumcall=3, the default) found 298,691 absolute `6c` unpacks with a Gummi program in
micro memory (10.2 M words), all from the walk between the game's CALLs, 0 from `kh1_vif1_gc_play` /
`kh1_vif1_gc_draw`. So owing them inside the replays (the first form tried) owed nothing.

**Who reads them.** Owed from the walk instead (`kh1_vif1_data_n` with a Gummi program live, CL == WL, writing no
held unpack's qwords; gumfast bit 32, check mode bit 128), the counts to 7,600 were:

| | count |
| --- | --- |
| absolute `6c` unpacks owed | 298,691 |
| of them covered by a later one before a read (never written) | **0** |
| owed lists written by a Gummi program's set-up run (`MSCAL 000`) | 63,473 (one for each of the 63,473 replays) |
| owed lists written at the send's end (`kh1_vif1_end`) | 28,730 |
| Gummi hits that found owed unpacks | 0 |

Each object's chain unpacks its matrices and lights to fixed absolute addresses (about three unpacks at different
starts), then `MSCAL 000`. The set-up run (P100 / P101 / P103 at 000, `tr_100` in out/gen/vu1_tr.c) loads them into
VF registers (`lq` from vi01 = 8 onward: vf05-vf12, the light and colour rows, then the products into vf01-vf04), so
every unpack is read once before the next object's unpack at the same start. Nothing is overwritten unread, and the
owed list only moved the same writes later (natchain's "written late" count went from 14,441 to 1,133,157 on the route
to 9,000, with the same pictures).

**The route to 9,000.** ARM build of the attempt, qemu-arm in the kh1fast VM, the #319 environment plus
`KH1_HOST_TRICTX=0` (see below): gumfast=24 / 56 / 184 gave 9,000 of 9,000 GS digests the same and the same hand-over
digest at 9,000 (c385e0fc, 1,718 hand-overs); 1,118,716 owed, 0 never written; check mode 349,794 flushes compared, 0
differ. The change was not kept (a cost with no saving). Its patch is in the run folder
(`runtime/autopilot/runs/issue-341-1/owe-attempt.patch`).

**What would save the cost.** The words are needed, but not necessarily in VU memory: a native set-up run that reads
vf05-vf12 straight from the unpack's EE words (as `nd_gum`'s hits read the batch's held words) would let the absolute
unpack stay owed until something else reads VU memory there, which on this route is nothing but the next set-up run.
That is a new candidate (the set-up run native, then the owed unpack dropped), not this issue.

**Out of date since #403: do not set `KH1_HOST_TRICTX=0`.** At #341's time, after `trictx` (5d5702da, the command
menu's triangle context actions), the route's save-point triangle no longer opened the Save Menu on the host, so the run
stayed in Traverse Town and never loaded wm.x (0 replays to 9,000), and `KH1_HOST_TRICTX=0` restored the original menu
(Run WorldMap at ~6,330). #403 changed the route's pads for `trictx`: the host gummi route now reaches the flight with
the default, and `KH1_HOST_TRICTX=0` stops it in Agrabah (no Run WorldMap to 9,000; #402's run below).

## #402: the set-up run native, so the absolute `6c` unpacks stay owed and go unwritten

#341's last paragraph, made: the Gummi programs' set-up run (`MSCAL 000`) now runs as C from the owed unpacks' EE
words, and the owed list lives on past it, so the next object's unpacks at the same starts drop the last object's
unwritten.

**What changed.** gumfast bit 32 (`gumfast=56`, on by default until #431 turned it off; `gumfast=24` is the path
before it):

- `host/port/vu1.c` `nc_go` (#341's, kept): while a Gummi program (P100 / P101 / P103) is in micro memory, the walk's
  absolute V4-32 unpacks (`0x6C` without FLG, CL == WL, all their words at once) are owed (`nc_lz`) instead of written.
  A later owed unpack that covers an earlier one (`nc_cover`) drops it or cuts it.
- `host/port/vu1_draw.h` `ndg_setup` (new): `nd_gum` at PC 000 makes the set-up run natively when nothing is held.
  P100, P101 and P103 have the same 44 instructions at 000-02b (`tr_100` / `tr_101` / `tr_103` in out/gen/vu1_tr.c,
  checked by diffing the three translations). `ndg_setup_c` does their loads and their MUL / MADD chains in the same
  order with the translation's helpers (`vu_opbl`, `vu_opbel` and its scalar form). Each of its 21 qwords (VU qw 0-0x14:
  vf05-08 from 8-11, vf09-12 from 0xd-0x10 and again from 0-3, vf13-16 from 4-7, vf17-20 from 0x11-0x14, vf30 from 0xc)
  is read through `ndg_vq`, which returns the owed unpacks' words where they cover a qword and VU memory's elsewhere.
  It leaves vf01-08 (the products), vi01 = 0x0d, MAC from the last MADD and the end PC 02c, as the translation does,
  and writes no VU memory. So the owed list is not flushed at the set-up, and the walk's next object covers it.
- The owed ones are still written in order before anything else reads or writes VU memory: any unheld unpack, any
  run that is not a hit or this set-up, a parse, and the send's end (`kh1_vif1_end`, which also guards the EE words'
  lifetime). Gummi hits read them through `ndg_vq` and `gm_routine` (#341's changes).
- Check mode, gumfast bit 128 (`gumfast=184`): #341's flush and hit compares, plus each native set-up compared with
  the translation from the same state (`kh1_vif1_keep` slot 2, the owed unpacks written on that copy and `tr_100` run).
  Every VF / VI register, ACC, Q / P / I / R, MAC / clip / status flags, the end PC and the pair and cycle counts are
  compared. The translation's registers are kept, and VU memory and the owed list are put back. Bit 256 with 128
  (`gumfast=440`) is the check's mutant: the native vf30.x is changed by one bit before the compare (kb
  `mutant-on-state-a-later-write-resets`: the compare happens straight after the set-up, before anything rewrites it).
- `host/null/dmawalk.c`: the default (`kh1_dma_gumfast = 56`, back to 24 since #431) and the host's exit line
  `kh1-host: gumfast=N (#402): ...` with the counts below.

**The host gummi route to 9,000.** The ARM build (`build.py --linux-arm`) under qemu-arm in the kh1fast VM, `gummi_vita.txt`
on a copy of `runtime/vita-mc0`, the #319 environment (`KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1 KH1_HOST_VU1TR=1
KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=1 KH1_HOST_HANDDIG=1 ...`, `runtime/autopilot/runs/issue-402-1/hostrun.sh`). The
route reaches the flight with the default `trictx` since #403's pads: **`KH1_HOST_TRICTX=0` (#341's note above) now
stops it in Agrabah** (no Run WorldMap to 9,000), so it is no longer needed.

| | gumfast=24 (off) | gumfast=56 (default) | gumfast=184 (check) |
| --- | --- | --- | --- |
| GS digests against gumfast=24 | - | 9,000 / 9,000 the same | 9,000 / 9,000 the same |
| hand-over digest at 9,000 | c385e0fc (1,718) | c385e0fc (1,718) | c385e0fc (1,718) |
| absolute `6c` unpacks owed | 0 | 1,118,716 | 1,116,992 (1,724 refused: the check's whole list full) |
| of them never written | - | **684,564 (61 %)** | 675,944 |
| qwords not written | - | **6,503,358 (26.0 M words)** | 6,434,398 |
| set-up runs made natively (with owed unpacks) | 0 | 235,062 (235,062) | 235,062 (235,062) |
| natchain "unpacks written late" | 14,441 | 448,593 | 1,141,635 |
| check: flushes / hits / set-ups compared, differ | - | - | 180,377 / 65,403 / 235,062, **0 / 0 / 0** |

The mutant (`gumfast=440`, route to 8,000): 127,029 set-ups compared, **127,029 differ** (every one, as it should), and
0 flushes or hits differ. Before this change (#341) every one of the 1,118,716 owed unpacks was written at the next
set-up run. Now 61 % are never written. The rest are written late: the last object's unpacks before the send's end,
before a run that is not a hit, or before an unheld unpack. The host's walk and feed times in the exit lines come
from four routes run at once in a loaded VM and are no evidence either way. The console cost these words had (the
`6c` row above, ~153 ms of a 2 s flight window at 0.8.261) needs a console pair (`gumfast=24` against the default)
on the flight.

**Vita3K pictures.** `make vpk` of the branch (a relink against `build/work` was refused: the shared vitaGL had been
rebuilt since that build), the `gummi` route's Vita3K config (`mc=ux0:data/kh1/mc-autopilot cdasync=0 snd=0
natvbreb=0 gumhome=-8`, pad `gummi_vita.txt`) with `CAPTURE=1 hold=7301,7601,7901 frames=8000`, once with `gumfast=24`
and once with the default (`runtime/autopilot/runs/issue-402-1/v3k-g24`, `v3k-g56`). Both reach the flight (Run
WorldMap, the `gumfast=` watchdog lines at 240 replays a window). All three grabs (`win-7301.png`, `win-7601.png`,
`win-7901.png`: the Warp Hole with the ship, the HUD and the radar) are byte-identical between the two runs. Vita3K's
times are no evidence (Encore targets/vita/docs/gotchas.md 24), so the console pair is still needed.

### Reading the Vita's lines with owed unpacks (#418)

**`gumgo`.** The watchdog prints `kh1_vu1_go_n` every 2 s window in which it moved (`host/vita/keys/keys_dma.c`, beside
the `gumcall=3 (#319)` line), with the same counts as the host's exit line:

    kh1-vita: gumgo (gumfast=56, #402): A absolute Gummi unpacks owed, B of them never written, C K qwords not written,
    D refused; E set-up runs made natively (F of them read owed unpacks); check mode: ...

A is the absolute `6c` unpacks owed in the window, B those a later object's unpack covered before anything wrote them
(dropped, never written), C the qwords so left out (dropped ones and the cut parts of others), D those refused (they
would write a held unpack's qwords, or the owed list was full) and so written at once; E and F the native set-up runs.
The check-mode counts move only with `gumfast=184` / `440`. With `gumfast=24` the line does not print (nothing is
owed). A console pair reads B and C against the `6c` row's milliseconds.

**The `6c` column.** In `VIF1 data by code` an owed unpack counts as `held` when it is owed (as natchain's held unpacks
do; vu1.c nc_go adds its words to `kh1_vu1_upk_words[0x6c][0]`), so with the default the `6c` "at once" column reads
0 K and its "held" column carries the owed words: on the batch-95 Vita3K flight (`gumfast=56`) `6c ... (held 715 K, at
once 0 K, ...)`, where 0.8.261 had 1,497 K "at once". The `6c` milliseconds are now the owing (a list append) rather
than the copy. The owed words that are still written are in the line's `held unpacks written late` (`nc_flush`, with
natchain's), not in the `6c` row, and the ones never written are nowhere but `gumgo`'s B and C. So to compare a
`gumfast=24` run with the default, add the `6c` row and the late writes on each side, and read `gumgo` for what the
default left out.

## #431: the default back to `gumfast=24` (#402's owed set-up off)

**The console pair.** Vita session 0.8.301 (`runtime/hw-0.8.301/RESULTS.md` in the main checkout, 2026-12-16) ran the
`gummi` route twice with the default `gumfast=56` and twice with `gumfast=24`, all four in one timing:

| | gumfast=56 (#402 on) | gumfast=24 (#402 off) |
| --- | --- | --- |
| pictures/s, two runs | 37.31 / 36.96 (**37.14**) | 37.90 / 38.26 (**38.08**) |
| game thread, ms a 2 s window | 823 | **793** |

The A runs' spread is 0.35 pictures/s, so the +0.94 is real. On the console, bit 32's owing, the cover tests and the
native set-up cost more than the `6c` copies they save. The default is now `gumfast=24` (`host/null/dmawalk.c`
`kh1_dma_gumfast = 24`). `gumfast=56` is the off switch for the comparison: it turns #402 back on. Its check mode
(`gumfast=184`) and mutant (`gumfast=440`) are unchanged. Of `tools/vita/keydump.py`'s output, only the line
`default kh1_dma_gumfast` changed (56 -> 24).

**Vita3K.** The issue's build (`make vpk` with a local vitaGL at the pinned 0d5dd9e: the relink was refused because the
batch's vitaGL had been rebuilt since) ran the `gummi` route's Vita3K config (`mc=ux0:data/kh1/mc-autopilot cdasync=0
snd=0 natvbreb=0 gumhome=-8`, pad `gummi_vita.txt`) with `CAPTURE=1 hold=7301,7601,7901 frames=9000`. It ran once with
the new default and once with `gumfast=56` (`runtime/autopilot/runs/issue-431-1/v3k-g24`, `v3k-g56`). Both reach
`9000 frames: stop` (exit 0). The default run prints no `gumgo` line, because nothing is owed; the `gumfast=56` run
prints 29. All three window grabs (the Warp Hole with the ship, the HUD and the radar) are byte-identical between the
two runs. Vita3K's times are no evidence.

## #421: the overlays' chains taken at their send (`gumsend=3`)

**Whose sends they are.** #320's census named `func_0015f388` and `func_00106b98` as the senders of the last walked
VIF1 chains. Neither sends them. The overlays start VIF1 by writing the channel's registers (`PlatDmaPutVif1Chcr`), and
that call does not set `kh1_dma_sender`, so the log named whoever had called `PlatDmaSend` last. The return address of
`PlatDmaPutVif1Chcr` (a diagnostic build) is **wm.x `func_00f67170`**, the draw list's node send; the immediate list's
twin is `func_00f671d8`, and gb.x has its own copies (`func_00f40078`, `func_00f400e0`). The same applies to the
`walk senders` rows of those two functions in every flight log before #472, which fixed the name in
`host/null/plat_null.c`.

**The census with the right names (#472).** ARM host, `gummi_vita.txt` to frame 7,600, `gumsend=0`, one build with the
fix and one without (`KH1_HOST_WALKSND=1`; logs in `runtime/autopilot/runs/issue-472-1/`). VIF1 sends other than
renderer B's and the map grid's, whole run:

| sender | logged before | logged now | walked tag by tag, now |
| --- | --- | --- | --- |
| wm.x `func_00f67170` (the Gummi chains) | - | **46,029** | 46,029 |
| mdlpkt.c `func_00108d90` (renderer A, the shadows' set-ups) | - | **7,735** | 2 |
| mdlgs `func_0015f388` | 43,821 | 0 | - |
| dmapool.c `func_00106b98` | 6,628 | 0 | - |
| shadow.c `func_001274c8` | 3,315 | 0 | - |
| shadow.c `func_00127500` (the shadows' END blocks) | 3,315 | 3,315 | 0 |

`func_00106b98` and `func_001274c8` send on channel 2 only. `func_00f671d8` and the gb.x copies sent nothing on
channel 1 in this run. The GS worker's `gs senders` line was wrong the same way: over frames 7,201-7,500 wm.x
`func_00f67040` (the overlay's GIF node send) puts 15,900 blocks, 2.88 M qwords, 2.75 M of them image data, which was
logged under `func_00106b98`, `func_0015f388` and pppsys.c `func_00181b30`.

**The chains.** All have one shape (`func_00f667b8` builds the head, `func_00f66640` each object):

| part | tags | VIF words |
| --- | --- | --- |
| head | REF 4 qw, REF 6 or 8 qw | FLUSHA, STCYCL 4,4, UNPACK of 3 qwords to 0x3FA (the view); one DIRECT of 4 or 7 qwords of GS registers |
| an object | CALL -> RET 143 / 374 / 380 qw | the program: BASE, OFFSET, an UNPACK, its MPGs |
| | CALL -> RET 12, 8 and 16 qw | the colours and matrices: STCYCL and one UNPACK each, in the tag's upper words |
| | CALL (MSCAL 0 in its upper word) -> CNT ... RET | the model's prebuilt chain (gumcall's) |
| end | END | |

Two thirds of the sends are heads with no object. The largest chain at frame 7,203 has 157 objects (1,733 tags).

**What changed.** `host/null/dmawalk.c` `gw_send`, before any other shape test. It knows the head by its words, then reads
one step at a time (the head, or a CALL and its target, `gw_unit`) into the few calls into VIF1 it makes, and makes them.
There is no tag list and no pass through the walk's word reader. A model whose tag words are its record's is replayed
from it (`gc_play`); any other goes through `gc_call` as from the walk. The NOPs and FLUSHes are not handed on: VIF1's
model does nothing with them. The program's MPGs, the matrices and every other unpack still are, so this removes the
walk's own cost, not the feeds'. A chain taken is not counted in `kh1_dma_ch_sends[1]` (as `gspktrec`'s are not for
channel 2), so `dma.v1.walked` falls and `dma.v1.native` does not rise. The time still goes to the walk's "other VIF1"
row, but its KiB and DIRECT KiB columns no longer count these chains.

**Switch**: `gumsend=` (`host/vita/keys/keys_dma.c`, host `KH1_HOST_GUMSEND`). The two senders the issue named are one, so
the bits go by shape: 1 the heads alone, 2 the chains with objects, **3 the default**, 0 the walk. `gumcall=0` turns it
off too. +4 is the check mode: one such chain in two is walked code by code with gumcall off, and each call the walk makes
into VIF1 (codes with their PATH1 marks, data runs by address and length, NOPs and FLUSHes aside) is compared on the way
with the one the taking would make. The other half is taken, which keeps the models' records made. +8 with 4 is its mutant.

**Host** (ARM build, qemu-arm, `gummi_vita.txt` to frame 9,000, a GS digest every frame, one binary;
`runtime/autopilot/runs/issue-421-1/`):

| `gumsend=` | 0 | 3 | 7 (check) | 15 (mutant) |
| --- | --- | --- | --- | --- |
| VIF1 sends counted | 401,367 | 222,897 | 312,507 | 312,507 |
| heads alone / chains with objects taken | 0 | 114,732 / 63,738 | 57,210 / 31,650 | 57,210 / 31,650 |
| models from their record / through gumcall | - | 234,953 / 109 | 114,522 / 109 | 114,522 / 109 |
| chains compared (calls into VIF1) / differ | - | - | 89,577 (10,556,876) / **0** | 89,610 / **89,610** |
| GS digests and hand-over digests unlike `gumsend=0`'s | - | **0 of 9,000** | 0 of 9,000 | 0 of 9,000 |

33 chains could not be compared: a model with no record yet. The host's count includes the sends other native paths take.

**1,228 chains are left to the walk, which drops them.** Two a frame on the world map (frames 6,391-7,010) have a second
REF whose data range the host does not own, so the walk calls them bad and hands nothing on, with `gumsend` on or off.
This is on the host only: Vita3K left none to the walk.

**Vita3K** (`gummi_vita.txt`, the relinked package, frames to 9,000). `dma.v1.walked` a 300-frame window:

| window from | 6,301 | 6,601 | 6,901 | 7,201 | 7,501 | 7,801 | 8,101 | 8,401 | 8,701 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `gumsend=0` | 421 | 600 | 1,417 | 27,312 | 45,468 | 46,914 | 23,316 | 3,543 | 30,708 |
| `gumsend=3` | 1 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

Window pictures of the held frames 7,301, 7,601 and 7,901 (all in the flight) are the same files with `gumsend=0` and 3.
`gumsend=7`: 84,843 chains compared (10,004,319 calls into VIF1), **0 differ**, 32 not comparable.

**Not measured**: the time saved. Neither qemu nor Vita3K is evidence for it; it needs a console pair, `gumsend=3`
against `gumsend=0`, on the flight.

## #473: the program each object sends again, left out (`gumfeed=1`)

**What each object re-sends.** A count over the host route to frame 9,000 (235,062 objects in 63,738 chains, 114,732
heads with no object), each feed compared with what VIF1's model held just before it. Diagnostic build,
`runtime/autopilot/runs/issue-473-1/run-census.log`:

| feed | fed | already there | who reads it afterwards |
| --- | --- | --- | --- |
| the program's MPGs (278, 739 or 752 instructions) | 993,016 KiB | **977,158 KiB** (98 %) | micro memory: `tr_find` (which program is live), and any run on the translation or the interpreter |
| its routine table (2 qwords at 0x3FD) | 7,345 KiB | at least 5,444 KiB | every batch (`ndg_skip`, `nd_gum`) |
| block `a`, 12 qwords at 0 (colours, light matrix, scale) | 44,074 KiB | 4,310 KiB | the set-up run (`MSCAL 0`), once an object |
| block `b`, 8 qwords at 0xD (matrices) | 29,382 KiB | 24,537 KiB | the set-up run |
| block `c`, 16 qwords at 0x3E0 (UV scroll or material colours) | 58,765 KiB | 47,312 KiB | batches with a scroll slot (C0) or a material (C1) |
| the head: the view (3 qwords at 0x3FA) and the GS registers | 8,365 KiB | not counted | the view: a Gummi program run on the translation or the interpreter (none on this route); the registers: the GS |
| the models (held unpacks) | 841,878 KiB | - | the batches; a hit takes them by where they are, nothing is copied |

230,963 of the 235,062 objects (98.3 %) CALL the same program block as the object before them, and micro memory had not
changed in between in any of those cases, across sends too (59,639 of the 63,738 first objects of a chain).

**What is left out.** Only the MPGs of such a block. That feed is not one that nothing reads: it is one that changes
nothing, so every later reader finds the words it would have found. The readers the issue names:

- **an interpreted (or translated) VU1 program, a batch handed back in the middle of an object**: micro memory holds the
  program, as after the feed;
- **a later chain that relies on microcode or matrices already in VU memory, the world map after the flight**: the same;
  the matrices, the colours, the routine table and the view are still written for every object;
- **a step of another shape in the middle of a chain** (`gw_rest`, the walk): the same state to go on from.

So nothing has to be made up later, and there is no fallback path to get wrong. The conditions (`dmawalk.c` `gp_have`):
the block is the last program block fed whole; `kh1_vu1_micro_gen` (vu1.c) has not moved since, which every write that
changes a word of micro memory moves, whoever makes it (a reset too, since this change); and the block's own words are
the same, by a hash of its tag, codes and one MPG word in 64 with each MPG's last. Those are the words natone's test
(`mpg_same`) reads at every feed; here they are read once a frame, and again after a room change or a disc read.

**What is kept.** The matrices (`a`, `b`) have a reader, the set-up run. Running it from the EE words instead is #402,
which lost 0.94 pictures/s on the console (#431). `c` is mostly the same words again, but finding that out reads both
copies of its 16 qwords, about what writing them costs. The view has no reader on this route, but it is 3 qwords a
chain and an interpreted run would need it made up.

**Switch**: `gumfeed=` (`host/vita/keys/keys_dma.c`, host `KH1_HOST_GUMFEED`): **1 the default**, 0 every block fed whole,
2 the check mode (each block to be left out is made both ways from the same VIF1 / VU1 state, the two states compared:
VU memory, micro memory, every register; the whole way's is kept), 6 its mutant (one micro word changed after the
shorter way). It acts on the chains `gumsend` takes, so `gumsend=0` or `gumcall=0` turns it off too.

**Vita3K** (`gummi_vita.txt`, frames to 9,000, one relinked package, `runtime/autopilot/runs/issue-473-1/p-f0`, `p-f1`,
`c-f2`), summed over the watchdog's `gumfeed=` lines (the runs' last windows end at different frames):

| `gumfeed=` | 0 | 1 | 2 (check) |
| --- | --- | --- | --- |
| program blocks / with their MPGs left out | 229,193 / 0 | 224,993 / **221,117** | 233,175 / 0 |
| MPGs fed | 970,574 KiB | **15,618 KiB** (937,190 left out) | 987,196 KiB |
| the chains' other data fed | 144,194 KiB | 141,523 KiB | 146,730 KiB |
| fed in all, without the models | 1,114,768 KiB | **157,141 KiB (-86 %)** | |
| models handed on, held by where they are | 860,316 KiB | 838,394 KiB | 879,255 KiB |
| blocks made both ways / differ | - | - | 229,140 / **0** |

Counting the models' words too (handed on, but not copied for a batch that hits) the fall is 50 %. Window pictures of
the held frames 7,301, 7,601 and 7,901 are the same files with `gumfeed=0` and 1.

**Host** (ARM build, qemu-arm, `gummi_vita.txt` to frame 9,000, a GS digest every frame, one binary, `run-f*.log`):

| `gumfeed=` | 0 | 1 | 2 (check) | 6 (mutant) |
| --- | --- | --- | --- | --- |
| program blocks / with their MPGs left out | 235,062 / 0 | 235,062 / **230,963** | 235,062 / 0 | 235,062 / 0 |
| MPGs fed | 993,016 KiB | **16,517 KiB** | 993,016 KiB | 993,016 KiB |
| the chains' other data fed | 147,933 KiB | 147,933 KiB | 147,933 KiB | 147,933 KiB |
| blocks made both ways / differ | - | - | 230,963 / **0** | 230,963 / **230,963** |
| GS digests and hand-over digests unlike `gumfeed=0`'s | - | **0 of 9,000** | 0 of 9,000 | 0 of 9,000 |

No Gummi batch was handed back to its program in these runs, so a run of the interpreter on a block whose MPGs were left
out was not exercised; the check mode's compare of micro memory is what covers it.

**Not measured**: the time saved. natone already read only one MPG word in 64 at each feed, so the KiB left out are not
KiB of copying: what goes is that hash, the reading of the block's codes and their dispatch. It needs a console pair on
the flight, `gumfeed=1` against `gumfeed=0`.

## #307: the object loop, its draw and the block products (`neon=` bit 14, `wmobj`)

The rest of candidate 4. `host/ovr/wmobj.c` overrides wm.x's `func_00f3be50` (the object loop, with `func_00f3b118`
inline) and `func_00f29dc0` (an object's draw); `host/ovr/wmpose.c` `wb_form2` makes `func_00f5dd78`'s four products
as two and a half. On by default; `neon=0x3fff` (host `KH1_HOST_NEON=0x3fff`) turns it off.

**What it still cost.** Counts of a picture, from the host route to frame 8,550 (631 passes of the loop):

| | a picture |
| --- | --- |
| objects walked | 936 |
| placed (a rotation, five products or more each) | 169 |
| of them unseen, their rotation made for nothing | 92 |
| entries made (`func_00f3b118`) | 86 |
| last-frame entries read to find them (`func_00f3b0b0`'s scan, 272 bytes apart) | 4,435 |
| object draws / culled | 83 / 9 |
| block matrices (`func_00f5dd78`) | 164 |

**What changed.** The rotation is built from its three cos / sin pairs (as bit 13's). Row 3 of an object's camera
matrix is made first, and an unseen object stops there. The scan is replaced by one pass over the last frame's list.
The draw's cull reads row 3 only, so a culled object's other rows are not made. A block's first product depends only on
the piece's turn and is kept; its translation's product is an addition.

**Host evidence** (ARM build, qemu-arm, `gummi_vita.txt`, one binary; `runtime/autopilot/runs/issue-307-1/`):

| | bit 14 off | on |
| --- | --- | --- |
| the loop, the draw and the blocks, samples of frames 7,250-8,500 (two runs) | 1,610 / 1,462 | **877 / 870** |
| share of the game thread | 11.7 / 12.6 % | 7.1 / 7.2 % |
| all of libvu0, samples | 2,246 / 2,089 | 1,246 / 1,251 |
| GS digests unlike the build without the change, frames 1-9,000 | 0 | 0 |

**Check mode** (`KH1_HOST_WMCHECK=1`, route to 9,000): 602 passes of the loop (41,693 entries) run with the game's code
and this one from the same state, 63,344 draws and 129,750 block calls compared: 0 differ. 205 passes were not run
twice, because the game started an effect task in them; the digests cover those. The mutant (`KH1_HOST_WMCHECK=2`, to
frame 7,400) changes one lane's last bit: all 92 passes, 4,683 draws and 21,450 block calls differ.

**Not measured**: the time on the console. qemu overstates NEON code and understates cache misses. It needs a pair on
the flight, the default against `neon=0x3fff`, reading `split:`'s game code and pictures/s.

## #512: `wm_00f37028`'s matrix and one course-curve evaluation (`neon=` bit 15, `wmcurve`)

What #307 left of wm.x's matrix work. `host/ovr/wmobj.c` overrides `func_00f37028` (an effect's matrix on the course,
called by `func_00f3a640`), and the object loop takes the curve's point and unit tangent from one search. On by
default; `neon=0x7fff` (host `KH1_HOST_NEON=0x7fff`) turns it off, and `neon=0x3fff` turns it off with bit 14.

**What it still cost** (develop 18bcb1f1, ARM host, frames 7,250-8,500, two runs): `func_00f37028` 2.1 / 2.2 % of the
game thread's samples; `func_00f62ea0` and `func_00f62c98` 1.6 / 1.7 % together.

Calls over the route to frame 8,550, a wrapper around each function:

| caller | point (`func_00f62ea0`) | tangent (`func_00f62c98`) |
| --- | --- | --- |
| the object loop | 106,541 | 106,541 |
| `func_00f37028` | 39,542 | |
| `func_00f630c0` (the course's arc length) | 163,185 | |
| `func_00f405d8` | 635 | 635 |

A search reads two keys on average, of at most 8 in a curve, so the search was never the cost. The point and the
tangent build the same 4x4 matrix from the segment and differ only in their four Hermite weights: what is shared is
that matrix and the calls. `func_00f630c0`, about 256 points a picture, is the larger caller and is unchanged.

**What changed in `func_00f37028`.** The curve's point is a translation, so only row 3 of its product by the camera's
matrix is made. The rotation comes from its three cos / sin pairs (#281's derivation), RotY(pi) on the unit matrix is
a constant, and the last product is the game's own.

**Bit exactness.** The rotation is VFP where the game's is NEON, so a denormal there could differ (`forms.h`'s
tolerance). A denormal key tangent that its scale makes normal could differ too, as the scaling is NEON here. The
game's curve matrix has an unset lane 3; here it holds the key's fourth float, and both are replaced before use.

**Host evidence** (one binary, `gummi_vita.txt`; `runtime/autopilot/runs/issue-512-1/`):

| | bit 15 off | on |
| --- | --- | --- |
| the loop's own code, its curve calls and `func_00f37028`, share of the game thread (two runs) | 5.9 / 5.8 % | **4.1 / 4.2 %** |
| all of libvu0, samples | 1,457 / 1,279 | 980 / 1,076 |
| GS digests and hand-over digests unlike the build without the change, frames 1-9,000 | 0 | 0 |

The runs' sample totals range from 12,154 to 14,683 on the shared Mac, so compare the shares, not the counts.

**Check mode** (`KH1_HOST_WMCHECK=1`, to 9,000): 90,875 curve points with their tangents and 54,714 effect matrices
against the game's functions, 0 differ; the loop's 602 passes and the draws, 0 differ. The mutant
(`KH1_HOST_WMCHECK=2`, to 7,400) changes one bit: all 11,434 curve results and 9,846 matrices differ. The route never
asks for a point exactly at a key, so a separate test fed 400,000 random inputs to both (49,578 at a key, 99,694
outside the curve): 0 differ.

**Not measured**: the time on the console. It needs a pair on the flight, the default against `neon=0x7fff`.
