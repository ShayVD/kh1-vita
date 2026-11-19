# Native PPP: ordered submission and packed vertex decoding

The first stage groups PPP effect submissions and decodes packed vertices in
bulk. Version 0.0.71 introduced the implementation with the option off.
**The default is enabled from 0.0.72**, following the user's testing
preference. **Use 0.0.73 for the hardware test**: it also preserves the normal
Vita renderer's non-state-reading send counter, which the initial eligibility
rule rejected. No Vita performance gain has yet been established for the enabled
path. Subsequent console measurements are user-guided.

## Implementation

The port wraps `func_00181b30`, which traverses the game's depth-ordered PPP
objects. A per-file compiler define preserves its original body as
`kh1c_func_00181b30`, without editing the decompilation. Both the host compiler
and the Vita build apply the same rename.

During that traversal, eligible GIF DMA sends become owned, ordered records.
The game thread snapshots their payload before the builders reuse scratchpad
memory or return from a function with stack buffers. Each record contains a
header `[payload_qw, sender, original_tadr, 0]` and a complete flattened GIF
stream. No texture/material sorting changes transparency order.

The GS queue copies the batch before returning. Its consumer interprets the
records directly instead of rewalking each original DMA chain and enqueuing
each block separately. PACKED `[ST, RGBAQ, XYZ2]` vertices use a bulk decoder;
the existing `[ST, RGBAQ, XYZF2]` bulk decoder is also available. Full 32-bit Z,
FOG, Q, ADC, contexts and primitive assembly follow the previous decoder.

Memory is allocated on first use: 64 KiB of per-send snapshot scratch space
and a 256 KiB batch. The chain is validated completely before publication.
It supports all eight standard DMA tag kinds, two CALL levels and a 4,096-tag
bound. Invalid, incomplete or oversized sends fall back after publishing
previously accepted records. Capacity publication can split a PPP traversal
into multiple batches; this is not a promise of exactly one op per frame.

## Ordering and fallback boundaries

- Entering the outer PPP traversal drains earlier walker work.
- A different channel, incompatible send or direct GIF submission publishes
  the pending batch before continuing on the previous path.
- GS readback, frame, disc and overlay synchronization publishes the batch.
- PATH waits inside the traversal drain earlier walker work but do not
  publish owned PPP data by themselves; that data no longer depends on the
  original scratchpad's lifetime.
- Leaving the traversal publishes every remaining record.
- Explicit producer-thread identity prevents a foreign disc/worker thread
  from publishing the batch, including when `dmaasync=0`.

HUD/fullscreen anchors, detailed tracing, texture dumps and state-reading
per-send callbacks retain the previous path. A callback explicitly marked as
not reading GS state is invoked once per accepted send on the producer; this
preserves Vita's send count and frame-copy tracking. Diagnostic tools keep
their per-send observation points. The default GS queue is large enough for a batch; if an op exceeds a
configured queue's capacity, the existing queue drains its consumer and runs
that op synchronously.

## Configuration and evidence

No additional plugin or profiling provider is required. From 0.0.72 onward,
omitting the key enables the optimization. Both shipped configuration profiles
also explicitly enable it:

```ini
pppnative=1
```

To compare the previous path using the same VPK, set `pppnative=0` in
`ux0:data/kh1/config.txt` and restart the application. An existing explicit zero
continues to override the new default. The initialization log prints the
effective setting. With the option on, each watchdog window reports:

```text
kh1-vita: pppnative=1: N sends in B batches, K KiB owned, F fallbacks
```

Counts are deltas since the previous window. They demonstrate batching, not
time saved. An enabled startup setting with zero accepted sends is also not
proof that the optimized path handled the scene: inspect the counters.

On the host, use `KH1_HOST_PPPNATIVE=0` or `1` explicitly, together with
`KH1_HOST_QUIET=1`, trace below 4 and no per-send callback. The final summary
reports accepted sends, batches, qwords and rejected-send fallbacks.

## Verification

The following tests are part of `tests/port_selftest.sh` and need no game data:

| Test | What it checks |
|---|---|
| `ppp_batch_test` | Ownership after source mutation, ordering, capacity flush, CALL/RET, NEXT, REF/REFS/REFE and atomic rejection of malformed chains |
| `ppp_scope_test` | Production wrapper; channel, readback, anchor, fallback and scope-exit barriers; foreign-thread exclusion and one notification per accepted send |
| `ppp_render_test` | Previous decoder versus batches: every emitted vertex and its order, final GS state and draw state, across 2,100 sends; immediate execution, real GS worker and oversized synchronous ops |

The rendering test varies primitive type, contexts, PRMODECONT, ADC, packed
XYZ2/XYZF2, full Z, FOG, ST and Q. Buffers are overwritten immediately after
each submission to expose lifetime errors. The new producer sources also
compile with the VitaSDK and strict warning checks. Eligibility assertions
check that non-state-reading callbacks are accepted and state-reading ones
are rejected.

The first 0.0.71 ARM build compiled all 517 selected game files and linked the
complete Vita application. The two uploaded hardware logs are reviewed in
[Log review](log-review-0.0.70-0.0.71.md); their 0.0.71 run did not enable PPP.
On the PT-BR host replay to frame 5,800 (`di_jump.txt` and the saved-door
image), all **232 checkpoints** matched with PPP explicitly off and on:
GS state, all 4 MiB of GS memory, and command/pass counts. With PPP on,
**25,259 sends became 4,411 batches**, containing 753,360 payload qwords, with
zero rejected-send fallbacks. This is about 5.7 sends per batch, not a measured
Vita frame-rate improvement. The GS worker, GPU queue and recording queue were
enabled; the replay used trace 2, not the host's trace-5 native VU1 renderer.
Raw logs and the machine-readable comparison are in
`build/reports/ppp-native/`.

The final full `tests/port_selftest.sh` run passed, including all three PPP
tests; its log is `build/logs/ppp-selftest-final.log`. The callback regression
checks were then rerun successfully after the final fix. The Linux asset
check passed, and staged source files were separately checked for size and
binary/game-data signatures. The first suite attempt was invalidated by an
edit to its running shell script and is not counted as a pass.

The complete 0.0.72 build compiled all 517 selected game files and linked
1,984 objects. During final review its callback eligibility was found to
exclude the normal Vita renderer's send counter. That intermediate VPK is
preserved, but is superseded by **`build/VPK/KH-Vita-0.0.73.vpk`**.
The final package recompiles `main.c` for its version, `ppp.c` and `dmawalk.c`
with the canonical flags, then links the same verified object set and uses
the canonical process-parameter, weak-symbol and packaging checks. The
incremental-build provenance is recorded in `build/reports/0.0.73.json`;
matching unstripped ELFs are retained in `build/symbols/0.0.72/` and
`build/symbols/0.0.73/`.

The first subsequent [user-guided 0.0.73 hardware session](log-review-0.0.73.md)
confirmed 409,918 accepted sends in 13,024 batches, zero fallbacks and zero
logged bad DMA sends. The user reported no noticeable performance gain.
The sustained late section was about 24.46 pictures/s with more CPU work on
the game thread than on the GS/GPU threads. This confirms activation, not a
causal speedup: the earlier sessions do not match the same scene and inputs.

## Remaining native work

This implements the ordered submission part of the PPP roadmap and starts
bulk vertex decoding. Builders still run the original translated VU0 math.
A GPU-ready native vertex arena, NEON builder implementations and removal of
the remaining copies are subsequent stages. The old roadmap's estimated
milliseconds are not measurements of this implementation.

**0.0.93 (`ppp-native`, details in [native-plan.md](native-plan.md), "Plan item 1 continued"):**
the XYZ2 bulk decoder above never matched the particles' packets, which are
`[ST, RGBAQ, XYZF2]` three or four a GIF loop (often after A+D or TEX0);
`gifbulk=1` decodes those in bulk, so TRISTRIPs reach the GPU thread as strip
ops. `vu0rfast=1` runs the builders with their VU0 ops inline and in NEON
(bit-exact under the Vita's flush-to-zero). `pppstrip=1` sends XYZ2 strips
through the strip path too (no route seen uses XYZ2). The host's stop at
~26,200 on di_start was the uncached-mirror pointers, now handled by the
translator on every platform. Still open: the native vertex arena (vertices
converted on the game thread) and the scratchpad copies by reference.

For hardware validation the user should exercise overlapping transparent
particles, trails, menus and transitions with matching camera/effect density.
Keep the executable, settings and logs from each run. Do not start an automatic
Vita gameplay route without the user's guidance.

## Where w_ppp's time goes (issue 215, `pppprof`)

In the owner's Traverse Town fight (`runtime/hw-manual-20261119-tt/kh1.log`, world 3 room 24) the GS worker's
`w_ppp_ref` took 400-850 ms of each 2 s window (about 1 ms a call), its largest op, with core 1 full. `w_ppp_ref`
is `w_ppp` (host/null/dmawalk.c) on the records `pppref` hands over: each record's GIF stream is read register by
register into the GS model (host/null/gsregs.c), whose primitive and strip hooks hand the primitives to the recorder
(host/null/pipes.c), which converts them on the worker (`gsconv`) and puts them for the GPU thread.

`pppprof=1` (config.txt; host `KH1_HOST_PPPPROF=1` with `KH1_HOST_CLOCK=1`; default 0, opt-in) times `w_ppp` by
part, reading the clock only where the part changes:

| part | what it holds |
| --- | --- |
| records | each record's start (`w_send`, the sender's slot) and the loop |
| registers | the GIF stream read qword by qword: tags, A+D writes (TEX0's CLUT loads among them), PRE PRIM |
| bulk vertices | the bulk decoders (`kh1_gs_packed_stq_*`): the GS model's primitive assembly and the recorder's hooks |
| uploads | IMAGE pieces |
| draw state (in the hooks) | `prim_state`: the state op and the texture lookup |
| conversion and put (in the hooks) | gsconv's GPU vertices and the recording op's put |
| texture lookups, CLUT loads, gsconv | pipes.c's own totals taken over `w_ppp` |

It also counts the records whose state writes (tags' form and PRE PRIM, A+D values) are the record before's. The
watchdog prints a `pppprof=1:` line a window; the host prints it once at the end. `KH1_HOST_PPPDUMP=N[:FRAME]`
prints the first N records' qwords from FRAME on (host only).

### What the `tt` route's arrival event spends it on (host)

ARM build under qemu (`kh1-armx`, `KH1_HOST_VITALIKE=1`, the `tt` route: `tt_vita.txt`, `KH1_HOST_GOTO=3,0,0`, the
`mc-autopilot` card, `KH1_HOST_SKIPSCENES=1`, to frame 5,800; GS worker, recording and GPU queues on;
`KH1_HOST_CLOCK=2`, each thread's own CPU time). The whole run, `pppgpu=0`:

| part | ms | share |
| --- | --- | --- |
| `w_ppp` in all (4,811 calls, 257,921 records, 575,532 bulk vertices) | 8,321 | 100 % |
| registers (the GIF stream qword by qword) | 6,268 | 75 % |
| bulk vertices | 1,193 | 14 % |
| records | 860 | 10 % |
| in the hooks: draw state / conversion and put | 1,154 / 1,522 | 14 % / 18 % |
| of all: CLUT loads / texture lookups / gsconv | 991 / 500 / 1,222 | |

`KH1_HOST_PPPDUMP` shows why the registers dominate: the scene's effects are mostly **sprites** (PRIM 0x56,
SPRITE with TME and ABE), each a loop of `[TEX0_1, A+D (ALPHA_1), ST, RGBAQ, XYZF2, ST, XYZF2]` after a CLAMP_1 and a
ZBUF_1 write, one to three sprites a record. The bulk decoders take only loops that end in `[ST, RGBAQ, XYZF2]`
triples, so every sprite goes register by register through the GS model (`kh1_gs_write`, a CLUT load for its
TEX0's CLD 2, `gs_kick`, `gs_sprite`) and then the primitive hook. 91,311 of the 257,921 records (35 %) write the
same state as the record before.

## Native draws (issue 215, `pppgpu`)

`pppgpu=1` (config.txt; host `KH1_HOST_PPPGPU`; **the default**) puts the effects' primitives as GPU vertex arrays a
run: while `w_ppp` runs, the GS model's primitive and strip hooks are pipes.c's `pg_prim_hook` / `pg_strip_hook`.
A primitive whose PRIM, GS state generation (`kh1_gs_gen`), texture need and object texture are the open run's,
and for which `prim_state` therefore would do nothing, joins the run without `prim_state`, its GPU vertices made by
gsconv's own chunk builders (`gc_prim_chunk` / `gc_strip_chunk`) with the run's one vertex context. Anything else
puts the run first: one `r_prim_c` / `r_strip_c` op holding the chunks exactly as the per-primitive ops joined in
the ring would have, then the next run opens with `prim_state` as before. `nat_flush` (which every other op of
pipes.c follows) puts an open run first, and `w_ppp`'s end puts the last, so the recorder sees the same ops in the
same order. Blending and draw order are the GS model's and nothing is sorted. Primitives a chunk cannot hold
(more than six vertices, a strip past `KH1_GS_STRIP_MAX`), a profiling wrapper or trace hook in place of pipes.c's
own hooks, or gsconv off keep the old path. dmawalk.c reaches pipes.c through `kh1_dma_pppgpu_begin` / `_end`,
which main.c sets.

`pppgpu=0` is the off switch (the old per-primitive ops). `pppgpu=2` is the check mode: each primitive that joins
a run also goes through `prim_state` (which must put nothing and look nothing up) and has its chunk made again
with a vertex context of its own (which must be the same bytes). The watchdog's and the host's `pppgpu=` line
gives the runs, their primitives and the check counts.

### Checked (host, the `tt` route)

| run | result |
| --- | --- |
| `pppgpu=2`, to frame 5,800 | 35,928 runs, 208,932 primitives; **173,004 joins checked, 0 with a state op or lookup, 0 chunks not the same bytes** |
| `pppgpu=0` against `=1`, picture hashes every 301 frames from 3,611 to 5,718 (`kh1-arm-gxm`, `KH1_HOST_GXM=301 KH1_HOST_GXM_START=3601 KH1_HOST_GXM_HASH=1`) | **all 24 hash lines (display, 3D and slot targets of 8 frames) identical** |
| the same runs' GS digests every 250 frames (`KH1_HOST_GSQ_CHECK=250`) | **23 / 23 identical**; batches, draw calls, primitives, GPU vertices and commands identical |

The pictures span the `tt-first-district-event` scene (frames 3,600-5,700), whose effects are the sprites above.

### Measured (host, thread CPU time, the whole run)

| | `pppgpu=0` | `pppgpu=1` |
| --- | --- | --- |
| `w_ppp` | 8,321 ms | **8,035 ms (-3.4 %)** |
| hooks: draw state + conversion and put | 1,154 + 1,522 | 936 + 1,057 (-683 ms, -25 %) |
| bulk vertices (the hooks of the strips in them) | 1,193 | 926 |
| registers | 6,268 | 6,205 |

qemu's times are not the Vita's; the proportions are what this measures. The run hooks remove most of the
recorder's per-primitive work, but the register-by-register sprite path stays, so `w_ppp` falls by a few
per cent, not by its quarter. The Vita3K and hardware figures come from the next batch build (`pppprof=1` on the
`tt` route, against `pppgpu=0`).

### What is left

The largest part, the registers (three quarters of `w_ppp`), is in the GS model (host/null/gsregs.c, gsmem.c). Issue
223 (below) takes the sprite loop in bulk and leaves out the repeated CLUT loads.

## The sprite loop and repeated state (issue 223)

### The sprite loop (`pppsprite`)

`pppsprite=1` (config.txt; host `KH1_HOST_PPPSPRITE`; **the default**) reads a PACKED tag of
`[TEX0_1 or TEX0_2, A+D, ST, RGBAQ, XYZF2, ST, XYZF2]` loops in PPP's batches a loop at a time
(dmawalk.c `spr_loops`, gsregs.c `kh1_gs_packed_sprite`): the TEX0 and A+D writes go through `kh1_gs_write` as they
are, then the two vertices are built with the draw state found once (the second kick's lookup finds the state the
first left) and the sprite is drawn as `gs_kick` draws one (the primitive hook, `gs_sprite`, `kh1_gsmem_draw`). The
stream's and the sender's counts and pppprof's state hash move as `gif_qword` moves them. A loop whose A+D writes a
register `kh1_gs_write` does more than keep (TRXDIR, PRIM, TEX0 by A+D, ...) or whose XYZF has ADC is read qword by
qword; when the PRIM in force is no SPRITE or a vertex is queued, the loop's vertices go through `kh1_gs_packed`.
`pppsprite=0` is the off switch.

`pppsprite=2` is the check mode: each loop is decoded in bulk with every call out of the GS model logged (CLUT loads,
texture target lookups, sprite and draw calls into GS memory, the recorder's primitive hook with its vertices), then
the GS model's state is put back and the same seven qwords are read through `gif_qword` with those calls compared with
the log and answered from it (not made again). The model's whole state (registers, vertex queue, draw records and
their hash table), the GIF stream, the sender's counts and the hash must come out the same.

### Repeated CLUT loads (`pppskip`)

`pppskip=1` (config.txt; host `KH1_HOST_PPPSKIP`; **the default**; only while `w_ppp` runs):

- gsmem.c `kh1_gsmem_tex0`: a load that found its entries already in the buffer (the kept entries the last load
  stored, loaded the same way) is remembered. The same TEX0 again, with no block of GS memory stored or bound since
  (`wst_now`, moved by every store that changes a byte and every binding), no waiting block copied in (`lz_n`) and no
  other load since (the buffer's version; any other load clears the memo), would find the same entries in the same
  slot and store nothing: it is counted (`clut_loads`, the digest's) and its hooks called, with no lookup.
- pipes.c `on_clut`: a load the recorder left out (clutskip) is remembered with what that answer read: TEX0, TEXA,
  the bound palette slot, the palette cache's use count and frame (every get, hit or use moves the count), and
  gsmem.c's stamps (stores, waiting blocks, the CLUT buffer's version, `kh1_gsmem_clut`'s converted answers, the
  pages' draw marks: `kh1_gsmem_rep_key`). The same load with all of them unchanged is left out again with no
  conversion or palette lookup (the slot is already the cache's newest, so its order stays). These are not timed.

`pppskip=0` is the off switch; `pppskip=2` the check mode: each such load is done in full anyway and must go the
same way (gsmem: nothing stored; pipes: left out). The counts that only describe the lookups' own caches
(`cluthash`, `clutsrc`, palette hits) count fewer lookups with it on.

Also: each record's start (`w_send`) cleared the GS model's 512-slot draw hash table; it now empties only the slots
its draw records took (the same table).

The watchdog's and the host's `pppsprite=` / `pppskip=` lines give the loops, the repeats and the check counts.

### Checked (host, the `tt` route to frame 5,800)

| run | result |
| --- | --- |
| `pppsprite=2 pppskip=2` | **144,557 sprite loops compared, 0 with differences**; **158,667 CLUT loads and 155,829 palette answers repeated, all done in full: 0 not the same** |
| the same with `pppgpu=2` too (an earlier build of this change, before the draw hash table change and the profiling attribution) | the same counts, 0 differences, and 173,004 pppgpu joins checked, 0 differences |
| GS digests every 250 frames, defaults, each switch alone off, and both check modes, against the old build | **23 / 23 identical** in every run |
| picture hashes every 301 frames from 3,611 to 5,718 (`kh1-arm-gxm`), old build against new | **all 24 hash lines (display, 3D and slot targets of 8 frames) identical** (and the same as issue 215's); the runs' 23 GS digests identical |

The counts: 144,557 of the route's sprite loops are taken in bulk (none with their vertices one by one); 158,667 of
its CLUT loads in `w_ppp` repeat the one before with nothing changed, 155,829 of them left out by the recorder too.

### Measured (host, thread CPU time, the whole run, `pppgpu=1`)

ARM build under qemu, as above (`KH1_HOST_CLOCK=2`, `KH1_HOST_PPPPROF=1`). The old and new builds ran side by side
in the shared VM, twice; the absolute times move with the VM's load (other sessions' tests), so each pair is
compared with itself.

| part | pair 1 old | pair 1 new | pair 2 old | pair 2 new |
| --- | --- | --- | --- | --- |
| `w_ppp` | 5,415 | **4,095 (-24 %)** | 7,411 | **6,208 (-16 %)** |
| registers | 4,120 (76.1 %) | **2,957 (72.2 %)** | 5,525 (74.6 %) | **4,582 (73.8 %)** |
| records | 668 | 493 | 915 | 658 |
| bulk vertices | 626 | 644 | 970 | 967 |
| CLUT loads (pipes' own) | 666 | 222 | 908 | 333 |

The sprite loops' time stays in "registers" (no clock read more a record), so the registers fall by 17-28 % in
milliseconds and their share only by one to four points: the records and CLUT loads shrink with them. With one
switch at a time (four runs side by side, noisier): `pppskip` alone 5,434 ms against the old 5,943; `pppsprite`
alone 6,098, no gain measured. A sampling profile of the whole process under qemu (no clock reads) shows the
decoder's own functions small and no difference in the total past the noise: under qemu the sprite path's cost is
mostly in the hooks and GS memory's calls it still makes, which the decoder does not remove. qemu's times are not
the Vita's; the Vita3K and hardware figures come from the next batch build (`pppprof=1` on the `tt` route, with
`pppsprite=0 pppskip=0` against the defaults).
