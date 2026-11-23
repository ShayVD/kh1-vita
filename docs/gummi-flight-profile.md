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
15 qwords for each batch.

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
   DOCKER_HOST=unix://$HOME/.colima/kh1fast/docker.sock docker run --rm --platform linux/arm64 -v $PWD:/w -w /w \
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

*Work in progress.* Vita3K window captures of the `gummi` route (frames 7,400 and 7,650) over the kept autopilot VPKs,
`runtime/autopilot/runs/auto-287-1/<run>/win-<frame>.png` (`run.sh NAME SHA [key=val...]`, #205's `watch.sh` grabber).

So far: batches 10, 23 (twice), 24, 25 draw both frames right; batch 26 (`d23d9533`, #214, `natvbreb=1`) is the first
bad one at 7,650, and `natvbreb=0` on batch 26's VPK draws it right again. On batch 54, `natvbreb=0` alone does not
fix 7,650, so a later change breaks it too (being bisected with `natvbreb=0`). 7,400 broke with `gummore=0` (the default
since `f9718585`, #254); `gummore=3` draws 7,400 right on batches 40 and 54.
With `natvbreb=0`, 7,650 is still wrong on batches 37, 45 (`gummore=3`) and 54: a second change between batches 27 and
37 breaks it too; bisecting it with `natvbreb=0`.
