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

## The effects' quads in the Destiny Islands bursts (issue 244, `pppconv`)

### What sends the bursts

In the owner's manual Destiny Islands run on 0.8.241 (`runtime/hw-manual-20261120-di/kh1.log`) the three bursts
(frames 57,230-57,808, 58,423-58,786 and 60,462-60,933) all come after the room change to **world 1 room 3,
entrance 10** (the islet at sunset, the first day's end event `di04_n041.evm`; the room change is at 56,862). The
autopilot routes `di3skip` and `di3scene` (`goto=1,3,10`) reach the same burst at the event's start: in Vita3K
23 MB of PPP records a window at frames 2,850-3,100 of `di3skip` (batch 32's run), on the host 61.8 MB of records
from frame 2,850 to 3,300 against a few hundred KiB a window elsewhere.

`KH1_HOST_PPPDUMP=300:2950` on the host's `di3skip` run (records of three frames, 25,435 qwords) gives the forms:

| first GIF tag of the record | records | qwords | share |
| --- | --- | --- | --- |
| PACKED, PRE PRIM 0x5C (TRISTRIP, Gouraud, textured, blended), 12 registers `[ST, RGBAQ, XYZF2]` x 4, NLOOP 8 (97 qwords) | 192 | 18,624 | 73 % |
| A+D x 5, then sprite and `[ST, RGBAQ, XYZF2]` tags (1,684-1,760 qwords) | 4 | 3,456 | 14 % |
| A+D x 1 (`e8`), small | 66 | 1,923 | 8 % |
| PACKED, PRE PRIM 0x5B (TRIANGLE), 9 registers, NLOOP 8 | 15 | 1,095 | 4 % |

The 97-qword records are the PPP models' quads: `vu0r_native.c`'s `func_001b3870` (the effects' model draw, the game
thread's largest function in the burst) builds them for its type 6 / 7 commands, eight quads a packet, four vertices
a quad with the first two XYZF3 (ADC), so the GS model sees one 32-vertex strip a record that draws 16 triangles.
Each quad's first and third vertices repeat the quad before's second and fourth (a ribbon of quads sharing an
edge). The game thread's samples in the burst name `pppKeShpDttDraw` / `pppKeZCrctShpFrame` (`src/ppp/keshpdtt*.c`)
among the effect programs that draw them; no record carries its effect's id, so the dump cannot name a single
effect file. No record repeats an earlier one's bytes (280 of 300 dumped records are distinct, the rest small), so
keeping a decoded run for a repeated packet would not apply here.

### Where w_ppp's time goes in the burst

`pppprof=1` (host, `di3skip` to frame 3,300, `KH1_HOST_CLOCK=2`): w_ppp 2,326 ms (3,393 calls, 54,665 records,
61,793 KiB): records 255, registers 519, **bulk vertices 1,552** (1,242,288 vertices); in the hooks draw state 155,
conversion and put 613 (gsconv 533). In Vita3K (batch 32's VPK, the same route, `pppprof=1`) the burst's windows
read w_ppp 252 / 191 / 118 ms with bulk vertices 203 / 141 / 78 and conversion and put 70 / 60 / 36: in both, three
quarters of the time is in the bulk decoder and the hooks it calls, the strips above.

pppprof=1 reads the clock several times a record; on qemu (a system call) and in Vita3K (an HLE call) those reads
cost more than much of what they time: the same host run with only w_ppp's whole time (`pppprof=2`, below) reads
1,170-1,335 ms where the parts' run read 1,759-2,326. A sampling profile of the GS worker in the burst (host, no
clock reads in w_ppp) puts gsconv's strip maker (`gc_strip_chunk`, `kh1_vertex_of`, `kh1_depth_f32`) first among
w_ppp's functions, then `gs_strip`, `gif_qword` and the draw state lookups.

`pppprof=2` (new; config.txt, host `KH1_HOST_PPPPROF=2`; opt-in like `pppprof=1`) times w_ppp whole, two clock
reads a call, and keeps the counts: the line's parts read 0. Use it for an A / B of w_ppp's ms per KiB.

### The change: pppgpu's strips made with less work a vertex (`pppconv`)

`pppconv=1` (config.txt; host `KH1_HOST_PPPCONV`; **the default**) makes the chunk of each strip that joins a pppgpu
run (pipes.c `pc_strip_chunk`, in `pg_strip_hook`) with the same bytes as gsconv's `gc_strip_chunk`, with less work:

- the pass's offsets and scale, Z's clamp and scale (`kh1_depth_f32`'s) and the lift's constants are taken once a
  strip, and each vertex is converted inline (no `kh1_vertex_of` / `kh1_depth_f32` calls);
- a vertex whose eight words are those of the vertex three before it takes that vertex's GPU vertex without
  being converted again (the quads' shared edge: 401,186 of the route's 1,190,064 strip vertices);
- a lifted draw's triangles (`kh1_vertex_lift`, GEQUAL without Z write) are lifted inline with the same arithmetic.

`pppconv=0` is the off switch (gc_strip_chunk). `pppconv=2` is the check mode: each strip is also made by
`gc_strip_chunk`, the two chunks must be the same bytes, and both makers are timed on the same strips. The
watchdog's and the host's `pppconv=` line gives the strips, the vertices converted and reused, and the check counts.
The rest of the path (the GS model's `gs_strip`, the triangles' signatures and copies, the run's put) is unchanged.

### Checked (host, `di3skip` to frame 3,300)

| run | result |
| --- | --- |
| `pppconv=2 pppgpu=2` | **45,046 strips compared, 0 not the same bytes**; 78,591 pppgpu joins checked, 0 with a state op or lookup, 0 chunks not the same bytes |
| GS digests every 50 frames (`KH1_HOST_GSQ_CHECK=50`): the old build, `pppconv=0`, `=1`, `=2` | **66 / 66 identical** in every run |
| picture hashes every 101 frames from 2,851 (`kh1-arm-gxm`, `KH1_HOST_GXM=101 KH1_HOST_GXM_START=2851 KH1_HOST_GXM_HASH=1`), `pppconv=0` against `=1` | **all 12 hash lines (display, 3D and slot targets of frames 2,928-3,231) identical** |

### Measured (host)

The check mode times both makers on the same 45,046 strips in one run (thread CPU time, qemu): **379 ms here
against 495 ms in gc_strip_chunk (-23 %, -116 ms)**, which is 1.9 us of w_ppp's 19-31 us per KiB on this route
(-7 to -9 % of w_ppp's whole time). w_ppp's whole time (`pppprof=2`) in three `pppconv=0` / `=1` pairs run side by
side in the shared VM: 1,335 / 1,318, 1,170 / 1,252 and 1,686 / 1,914 ms: the VM's load moves a run by more than
the change, so the same-strip timing above is the measurement; qemu's times are not the Vita's.

### Vita3K

The VPK of this change (`build/VPK/KH-Vita-0.0.68.vpk` in the worktree), `di3skip` to frame 3,400 with `pppprof=2`
(runs in `runtime/autopilot/runs/auto-244-1/`). Work counters, not times, are the evidence there:

| run | result |
| --- | --- |
| `pppconv=2` | **34,626 strips compared, 0 not the same bytes**; the two makers on the same strips 120 / 136 ms (Vita3K's clock) |
| `pppconv=1` | the burst's windows: 539,200 strip vertices converted, **317,164 given the vertex three before's (37 %)** |
| `pppconv=1` against `=0`, the burst's windows (over 3,000 KiB) | w_ppp 389 ms for 43,142 KiB (9.0 us per KiB) against 415 ms for 44,761 KiB (9.3) |

The `di` route (frames=17000) ran clean with `pppconv=1` and `=0` (stop line reached, 0 bad DMA sends, 483,556
strip vertices reused with it on). The Vita3K run before the change (batch 32's VPK, `pppprof=1`) is the split in
"Where w_ppp's time goes" above.

### The console run that would confirm it

The owner's Destiny Islands burst: from a save before the islet at sunset (or `goto=1,3,10`, `di3skip`'s start),
two launches of this VPK, one with `pppconv=0` and one with the default, `pppprof=2` in both, each held through the
event's first ~1,000 frames. Compare per burst window (`pppnative=1: ... KiB owned` above ~20,000) `w_ppp_ref`'s ms
per KiB in the `gs worker ops` line (or the `pppprof=1: w_ppp` line), the GS worker's busy ms and the pictures a
window; the `pppconv=` line must show reused vertices in those windows. Expected (not measured): w_ppp_ref a few
per cent lower; the game thread (about 90 % busy in these windows) stays the limit, so the picture rate may not move.

### What is left

The rest of the strips' cost is the GS model's `gs_strip`, each triangle's 24-word signature (`prim_sig`) and its
three GPU vertices' copies, and the run's put into the recording ring; the records' per-send start (`w_send`, the
draw record found again each record) and the 14 % of A+D-led records with sprites. A form-specific path for the quad
packets (the GS model's counts and the GPU vertices made in one pass from the packed qwords) is the next candidate.

## The quad packets in one pass (issue 251, `pppquad`)

### What it does

After issue 244 the quad packets' strips (above: 73 % of the burst's records) still took two passes on the GS
worker. `gs_strip` (gsregs.c) read the packed qwords, wrote each vertex's eight GS model words and its draw bit into
`strip_buf` and kept the draw record's extent; then pppgpu's strip hook (`pg_strip_hook`, pipes.c) read them back,
counted the draw bits, converted each vertex (`pc_strip_chunk`) and copied the triangles out. And each record's
first vertex (XYZF3, right after the tag's PRE PRIM, which empties the draw record found) went alone through
`gs_kick` to find the draw record, so each record took two trips through the bulk decoder's loop.

`pppquad=1` (config.txt; host `KH1_HOST_PPPQUAD`; **the default**, taken with `pppconv=1`) gives such a strip one
pass. While pppgpu's run hooks are pipes.c's, `gs_strip` hands a strip that is XYZF2 (not pppstrip's XYZ2), has no
full-screen X stretch and ends with a drawing vertex (so it draws at least one triangle) to pipes.c's `pq_hook`:

- step 0 opens or joins the pppgpu run as `pg_strip_hook` did (the same `pg_joins` / `pg_open`, and pppgpu=2's look);
- step 1, `pq_strip`, goes once over the packed qwords: each vertex's GS model words into `strip_buf` (as `gs_strip`
  makes them), the extent of XY (XYOFFSET taken off once at the end), the draw bit, and the GPU vertex (pc_strip_chunk's
  arithmetic, now the shared `pc_vert`; a vertex whose words repeat the one three before takes its GPU vertex); then
  the triangles from the draw bits (`pc_tri` and `prim_sig`, written straight into the run's buffer);
- `gs_strip1` (gsregs.c) then sets what `gs_strip`'s loop set after it (kicks, the strip's first four for `gs_quad`,
  ST / RGBAQ / Q, the vertex queue) and draws as before (`gs_strip_draws`: the draw count, `gs_quad`, GS memory's
  marks).

With it on, the bulk decoder (`kh1_gs_packed_stq_xyzf`) finds the draw record itself (`gs_kick`'s `gs_find`) when a
strip starts with an empty queue after its PRIM, so the record's 32 vertices go to `gs_strip` in one piece; that
vertex is XYZF3 and never draws, so the model and the chunk are the same. The chunk's bytes, the GS model's state and
the order of every call into GS memory and the recorder are the old path's.

`pppquad=0` is the off switch (`gs_strip` and `pg_strip_hook` as before). `pppquad=2` is the check mode: each strip
taken also goes through `gs_strip`'s loop from the GS model's state before (`ck_save` / `ck_load`, the sprite check's
snapshot of the whole model) and through `pc_strip_chunk`; the GS model's state, `strip_buf`, the triangle count and
`gs_quad`'s vertex must be the same, and the chunk must be `pc_strip_chunk`'s and `gc_strip_chunk`'s bytes. Both ways
are timed on the same strips, taking turns at going first. `pppconv=0` or `=2` keep their own maker (no one pass). The
watchdog's and the host's `pppquad=` line gives the strips, the vertices converted and reused, the triangles and the
check counts; with it on the `pppconv=` line counts only the strips left to `pc_strip_chunk`.

What one pass removes, per strip: the second walk over the vertices (eight words read back a vertex), the draw-bit
count and the queued vertices' copy, and per record the first vertex's separate `gs_kick` and the second trip
through the decoder's loop with its strip hook call. What stays is the same in both: each vertex's words and
conversion, each triangle's 24-word signature (`prim_sig`, which the GPU thread's batcher reads until a draw is
steady) and its three GPU vertices.

### Checked

Host: ARM build under qemu (`kh1-armx`), `di3skip` to frame 3,300 (`KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1
KH1_HOST_TRACE=2 KH1_HOST_VU1=1 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1 KH1_HOST_QUIET=1`, the `mc-autopilot` card,
`KH1_HOST_GOTO=1,3,10 KH1_HOST_SKIPSCENES=1`, `di3_skip_vita.txt`):

| run | result |
| --- | --- |
| `pppquad=2 pppgpu=2` | **45,046 strips compared, 0 with differences** (GS model state, `strip_buf`, triangles, chunk against `pc_strip_chunk` and `gc_strip_chunk`); 78,590 pppgpu joins checked, 0 with a state op or lookup, 0 chunks not the same bytes |
| `pppquad=1` | all 45,046 strips of the route's pppgpu runs taken in one pass (788,878 vertices converted, 401,186 reused, 585,984 triangles); the `pppconv=` line counts 0 left to `pc_strip_chunk` |
| GS digests every 50 frames (`KH1_HOST_GSQ_CHECK=50`), `pppquad=0`, `=1`, `=2` | **66 / 66 identical** in every run, and the same as the first build of this change |
| picture hashes every 101 frames from 2,851 (`kh1-arm-gxm`, `KH1_HOST_GXM=101 KH1_HOST_GXM_START=2851 KH1_HOST_GXM_HASH=1`), `pppquad=0` against `=1` | **all 12 hash lines (display, 3D and slot targets of frames 2,928-3,231) identical** |

Vita3K (`build/VPK/KH-Vita-0.0.69.vpk` in the worktree, `di3skip` to frame 3,400 with `pppprof=2`, runs in
`runtime/autopilot/runs/auto-251-1/di3skip-quad{0,1,2}`): all three reached the stop line with 0 bad DMA sends; with
`pppquad=2`, **34,121 strips compared in the burst's windows, 0 with differences**.

### Measured

The check mode times both ways on the same strips in one run, each going first in turn. Host (thread CPU time
under qemu, the shared VM; each run alone in the VM unless noted):

| build | one pass | `gs_strip` + `pc_strip_chunk` | |
| --- | --- | --- | --- |
| second build, four runs | 277 / 312 / 312 / 296 ms | 303 / 340 / 395 / 337 ms | -8 to -21 % |
| the same build, five runs side by side in the VM | 585 ms | 453 ms | +29 % (the VM's load) |
| the final build, three runs (another session's run beside them) | 739 / 481 / 335 ms | 827 / 567 / 355 ms | -6 to -15 % |

Vita3K (its clock, the burst's three windows):

| build | one pass | `gs_strip` + `pc_strip_chunk` |
| --- | --- | --- |
| second build (`KH-Vita-0.0.68-pq1.vpk`) | 145 ms | 135 ms (+7 %) |
| the final build (`KH-Vita-0.0.69.vpk`), after taking the extent out of the vertex loop | 121.2 ms | 121.0 ms (the same) |

The check mode sees only the strip itself. What it leaves out is per record: the first vertex's own `gs_kick`, the
second trip through the decoder's loop and its strip hook call. w_ppp's whole time a KiB in the burst's windows
(`pppprof=2`, over 8,000 KiB a window), Vita3K:

| build | `pppquad=1` | `pppquad=0` |
| --- | --- | --- |
| second build | 357 ms for 44,766 KiB (7.97 us a KiB) | 364 ms for 44,763 KiB (8.13) |
| final build | 345 ms for 44,764 KiB (7.71 us a KiB) | 373 ms for 44,758 KiB (8.33) |

Host, final build, the same route (`pppprof=2`, three runs side by side): w_ppp 1,359 ms with it on, 1,254 off. Two
runs that share the VM differ by more than the change, as in issue 244.

Read together: the one pass is not slower than the two passes it replaces on the same strips, and it is up to a few
tens of per cent faster under qemu. In Vita3K w_ppp a KiB is 2 to 8 % lower with it on, but the same-strip timing
there shows no gain. Neither qemu nor Vita3K is an A9. On the console the change saves loads, the draw-bit count
and a call a record and adds no work. Expected (not measured): w_ppp_ref a few per cent lower in the burst. The
game thread stays the limit there, so the picture rate may not move.

The last version moved the extent out of the vertex loop. In the first combined loop the A9 build kept the extent,
UV and the X shift on the stack, and their loads and stores ate up the loads saved: Vita3K timed that version 7 %
slower. Vita compiler output (`arm-vita-eabi-objdump` of `pq_strip`) is how to check a new version of the loop.

### The console run that would confirm it

As for issue 244, with `pppquad=0` against the default: from `goto=1,3,10` (or a save before the islet at sunset),
`pppprof=2` in both, each held through the event's first ~1,000 frames. Compare `w_ppp_ref`'s ms a KiB in the burst
windows (`pppnative=1: ... KiB owned` over ~20,000), the GS worker's busy ms and the pictures a window. In those
windows the `pppquad=` line must show strips made in one pass. `pppquad=2` once gives the same-strip timing on the
A9.

### What is left

The strips' remaining cost is the same in both ways: each triangle's signature (24 words hashed; the GPU thread's
batcher reads it until a draw is steady, so it cannot be left out without changing what the batcher sees), the
triangles' GPU vertex copies (96 bytes each), the conversion of the vertices that do not repeat, and per record
`w_send` (the GS model's draw records cleared) and `gs_find` (the draw record and its texture target found again for
each record, though the 192 quad records of a frame mostly share a state). Keeping the draw record across records
that share a state would change what `kh1_gs_draws` returns for a send, so it needs its own check. The 14 % of
A+D-led records with sprites are untouched.

## The watchdog's window lines (issue 252)

In the owner's Vita log of 2026-11-20 (`hw-manual-20261120-di`, the Destiny Islands bursts at frames 57,230-57,808,
58,423-58,786 and 60,462-60,933) the `pppnative=`, `gifbulk=` and `pppgpu=` counts seemed to lead the
`gs worker ops` timings by one window: a burst's KiB and its `w_ppp_ref` ms fell under different
`watchdog N ms: frame F` headers, which made a burst's first and last ms-per-KiB figures wrong.

Neither side was late. The watchdog (`host/vita/main.c`) takes both in the same pass of its loop, every 2 s, as deltas
since the pass before: the counters are read at the top of the pass, the GS worker's op timings a few hundred lines
further down, microseconds apart. The game thread counts a PPP send when it submits it and the GS worker times it when
it runs it, but the queue between them holds at most a frame or two, not a 2 s window. What was off was the header:
the pass printed the counter lines (`pppnative=`, `gametime=`, `scenetime=`, `qwake=`, `pppref=`, `pppffwd=`,
`pppgpu=`, `pppconv=`, `pppquad=`, `pppsprite=`, `pppprof=`) first, then `watchdog N ms: frame F`, then the rest
(`gs worker:`, `gs worker ops:` and so on). The repo's log tools (`tools/vita/gsops_ab.py`, `runstat.py`,
`progwin.py`) take a window's lines as the ones after its header, so a window's counters landed under the header of
the window before it, next to that window's timings. In the log the burst's first counted window (17,273 sends,
21,896 KiB, printed before the header at frame 57,230) sits after the frame-57,110 header, whose `gs worker ops`
show the window before the burst; and the empty window after the burst (the second header at frame 57,808, at
1,038,258 ms, with no vblank: `0 sends` and `gs worker: 0 ms busy`, both printed in the same pass) is split across
two headers.

The header now comes first in each pass, before the counter lines, so every line the watchdog prints for a window
follows that window's header. Only the order of the log lines changed: what each line counts, and what runs, did
not. The opt-in `kh1-profile:` lines stay before the header, because `tools/vita/analyze_deep_profile.py` reads them
that way. When reading logs from before this change (0.7.x and the 2026-11-20 run), pair a header's `gs worker ops`
with the counter lines printed just before the next header.

## The sprite path measured in Vita3K, and its hooks cut (issue 229)

Issue 223 (above) took the `tt` event's sprite loops in bulk (`pppsprite`) and left out repeated CLUT loads
(`pppskip`). On the host its gain was almost all `pppskip`'s, and the host's `pppprof` shares were partly the cost of
reading the clock under qemu. This section measures the same scene in Vita3K, splits the sprite loop, and cuts its
largest part.

**Vita3K is not the console.** Its times only rank the parts of `w_ppp` against each other. All milliseconds below
are Vita3K's, and each time claim has a work count next to it that falls with it. The console run that would confirm
the change is at the end of the section.

### How it was measured

The `tt` route in Vita3K (`tt_vita.txt`, `goto=3,0,0`, `mc=ux0:data/kh1/mc-autopilot`, `skipscenes=1`, `cdasync=0`,
`snd=0`), stopped at frame 5,800. The figures add up the watchdog windows whose header frame falls in
`tt-first-district-event` (frames 3,600-5,700): 17 windows, 18 in some runs. Since issue 252 each window's lines
follow its header. Runs are in `runtime/autopilot/runs/auto-229-1/`. VPKs: the base is
`build/VPK/kh1-229-base.vpk` (this branch's starting commit, SHA-1 bfc9d4e0) and the change is
`build/VPK/kh1-229-new3.vpk` (= `KH-Vita-0.0.71.vpk`, SHA-1 3b39e17f).

### Step 1: issue 223's switches in Vita3K (base VPK, `pppprof=1`)

| run | w_ppp | KiB | us a KiB | registers | CLUT loads (pipes' own) |
| --- | --- | --- | --- | --- | --- |
| defaults, run 1 / 2 | 1,132 / 1,217 ms | 35,483 / 35,536 | 31.9 / 34.2 | 936 / 1,004 | 70 / 74 |
| `pppsprite=0 pppskip=0`, run 1 / 2 | 1,473 / 1,549 ms | 35,558 / 36,372 | 41.4 / 42.6 | 1,275 / 1,332 | 214 / 225 |

In Vita3K issue 223 cuts `w_ppp` by about 20 % a KiB, as it did on the host. The registers part, where the sprite
loops are timed, is still 83 % of `w_ppp`. The hooks' parts change little (draw state 125-147 ms, conversion and put
206-230 ms).

### Step 2: the sprite loop split (`pppprof=1`)

`pppprof=1` now also times the sprite loops (`dmawalk.c` `spr_loops`, two clock reads a block of loops) and splits
each loop in `gsregs.c` `kh1_gs_packed_sprite`. The split reads the clock four times a loop. The watchdog prints a
second `pppprof=1:` line:

```text
kh1-vita: pppprof=1: sprite loops M ms (B blocks, inside the registers): writes W, state and vertices S, primitive hook H, GS memory G
```

| part (a loop) | what it holds | Vita3K, 3 runs |
| --- | --- | --- |
| writes | the TEX0 and A+D writes: the CLUT load and its hooks, `kh1_gsmem_tex0`'s repeat memo, `on_clut` | 151-161 ms |
| state and vertices | `gs_find` (the draw record, the texture target's memo), the two vertices | 132-138 ms |
| primitive hook | pppgpu's `pg_prim_hook`: the run check and `gc_prim_chunk` (the sprite's six GPU vertices) | 362-383 ms |
| GS memory | `gs_sprite` twice (both of GS memory's sprite models refuse these sprites) and `kh1_gsmem_draw` | 50-72 ms |
| sprite loops in all | about 134,000 loops | 778-831 of w_ppp's 1,316-1,396 ms |

Clock reads inflate every part in Vita3K, and the hook more than the others because pipes.c's own `pp_mark` reads
the clock inside it. Even so, the ranking is clear: the primitive hook is about half of the sprite loop. Issue 223's
two follow-ups are much smaller. GS memory (the sprite descriptions built for nothing, item 1 of the issue) is under
a tenth of the loop. The first repeat of a CLUT load (item 2) shows up as about 4,800 loads per scene, against about
150,000 already left out. Most of the hook's time is `gc_prim_chunk`. For a sprite, that function clears a
`KH1PrimAsm`, kicks both vertices through `primasm.c`'s assembler to get six corners, then converts all six
(`kh1_vertex_of`: float position, depth, S/T/Q, colour each).

### The changes

All three are on by default, each with an off switch and a check mode. They apply only where noted.

- **`pppsprconv=1`** (`config.txt`; host `KH1_HOST_PPPSPRCONV`; pipes.c `ps_chunk`, in `pg_prim_hook`). A SPRITE that
  joins a pppgpu run has its chunk made from its two diagonal corners. A GPU vertex's x and s come only from the
  corner's X and U or S. Its y and t come only from its Y and V or T. Everything else comes from the second vertex.
  So one `kh1_vertex_of` call converts two corners, (x0 y0) and (x1 y1), and the other four corners are built from
  those two's fields in the assembler's order. `kh1_vertex_lift`, the signature (`prim_sig`) and the chunk's header
  are as before, and the bytes are `gc_prim_chunk`'s. `pppsprconv=0` is the off switch. `pppsprconv=2` is the check
  mode: `gc_prim_chunk` makes every such chunk again, the two must be the same bytes, and both makers are timed on the
  same sprites.
- **`pppsprfast=1`** (`config.txt`; host `KH1_HOST_PPPSPRFAST`, read at the first sprite; gsregs.c `gs_sprite`). Some
  sprites are refused by both of gsmem.c's models on their PRIM alone: no SPRITE, FGE (`gs_sprite` gives no fog), or
  TME without FST, which covers the effects' PRIM 0x56. These get the models' wrapper steps
  (`kh1_gsmem_sprite_none`: `sb_why` and the waiting blocks) without the sprite description being built. Before, it
  was built twice per sprite. `pppsprfast=0` is the off switch. `pppsprfast=2` is the check mode: the description is
  built, both models are called, and both must refuse.
- **`pppskip1=1`** (`config.txt`; host `KH1_HOST_PPPSKIP1`; only with `pppskip` on and only inside `w_ppp`). gsmem.c
  `kh1_gsmem_tex0` now also memoises a load that stored its entries. The next identical load would find those entries
  by the same keys (`clut_done`, `clut_done_how`) and go the `same` way. pipes.c `on_clut` also memoises a load that
  was put, when the identical load next would be left out by clutskip: same id and TEX0 / TEXA, `pal_known`'s answer
  is the slot just bound and is the newest, and the source is in no drawn page. A run of identical loads is then
  answered from its second load, not its third. `pppskip1=0` is the off switch. `pppskip=2` checks these repeats along
  with issue 223's.

The watchdog's new line (the host prints the same at the end):

```text
kh1-vita: pppsprfast=1: N sprite models refused by PRIM, check C / B bad; pppskip1=1: L CLUT loads and P palette answers repeated from a first load, C1 / C2 checked; pppsprconv=1: S sprites from two corners, check C / B bad (U us here, V us in gc_prim_chunk)
```

### Checked

Host: ARM build under qemu (`kh1-armx`), the `tt` route to frame 5,800 (`KH1_HOST_VITALIKE=1 KH1_HOST_TRACE=2
KH1_HOST_GSQ=1 KH1_HOST_RECQ=1 KH1_HOST_GPUQ=1 KH1_HOST_GSQ_CHECK=250 KH1_HOST_PPPPROF=1 KH1_HOST_CLOCK=2`). Logs are
in the worktree's `build/runs/` (not kept in Git).

| run | result |
| --- | --- |
| `PPPSPRCONV=2 PPPSPRFAST=2 PPPSPRITE=2 PPPSKIP=2 PPPGPU=2` (`c10`) | **144,557 sprite chunks compared, 0 not the same bytes**; **289,114 sprite-model calls looked at, 0 not refused**; 144,557 sprite loops compared, 0 with differences; 164,523 / 156,038 repeats done in full (5,856 / 209 of them from a first load), 0 / 0 not the same; 173,004 pppgpu joins, 0 with a state op or lookup, 0 chunks different |
| picture hashes every 301 frames from 3,611 (`kh1-arm-gxm`, `KH1_HOST_GXM=301 KH1_HOST_GXM_START=3601 KH1_HOST_GXM_HASH=1`), base (`g0`) against this branch (`g1`) | **all 24 hash lines (display, 3D and slot targets of 8 frames) identical** |
| GS digests every 250 frames (`tools/host/hashsum.sh`), every run of both builds | memory and registers (`memreg` `b0495463`) **identical, 23 / 23** |

The digest's `state` part, which also hashes gsmem's counts, is the same in every run of one build: `49415d56` in
three base runs and `659cc9af` in nine runs of this branch. The two builds differ from frame 3,500 on. The change
that causes it is not one of the three switches: it shows with all three off from the first frame (`t70`), and with
only the restructured `gs_sprite` built in. At that frame only one count differs, `clut_loads` (891 fewer). A trace
of every `kh1_gsmem_tex0` call from frame 3,250 on (`KH1_HOST_GSQ=0`) shows the same number of TEX0 writes in both
builds. In one PACKED tag (dmawalk.c `gif_qword`, register 6, 27 times a frame), though, the value differs: the base
writes `00008078_00007915`, which looks like a 12.4 XY pair, and this branch writes `45050aa0_c3ef8000`, two floats.
Both builds run the same game code and only the stack layout differs. The most likely cause is a send that carries
an uninitialised word from the stack, and that word sometimes has a CLD that loads. Pixels and registers are
unaffected. This is open work, separate from this change (below).

Vita3K (`kh1-229-new3.vpk`), the whole route, every check mode on (`chk`, `chk2`, `chk4`): **147,670-147,678 sprite
chunks compared, 0 not the same bytes**; 295,340-295,356 sprite-model calls looked at, 0 not refused; 167,604 CLUT
and 158,806 palette repeats done in full, 0 / 0 not the same. `pppsprite=2` counted 1, 1 and 3 loops "with
differences" out of about 147,670. With this change's three switches off (`chk3`) it counted 1 as well, so the count
does not come from these switches. It was 0 in a run of an earlier build without `pppgpu=2` (`new-chk`), 0 in one run
of the base VPK with `pppsprite=2 pppskip=2 pppgpu=2` (`base-chk`), and 0 on the host with every check on. Identical
runs give 1, 1 or 3, so these few runs cannot separate the builds. One explanation would fit both this and the stack
word below: the check reads the same record qwords twice (decoder, then register by register), so a word that changes
between the two reads shows up as a difference.

### Measured (Vita3K)

`pppprof=2` (w_ppp's whole time, two clock reads a call) on the event's windows. Runs alternated, on then off:

| run | on (defaults) | off (`pppsprconv=0 pppsprfast=0 pppskip1=0`) |
| --- | --- | --- |
| 1 | 955 ms for 35,444 KiB, **26.9 us a KiB** | 980 ms for 35,529 KiB, 27.6 |
| 2 | 853 ms for 36,508 KiB, **23.4** | 945 ms for 35,532 KiB, 26.6 |
| 3 | 922 ms for 36,172 KiB, **25.5** | 983 ms for 35,606 KiB, 27.6 |
| mean | **25.3 us a KiB** | 27.3 us a KiB (**-7 %**) |

`pppsprconv=0` alone (the other two on) gave 32.4 and 26.9. Issue 223's switches and these three all off gave 36.0.
The spread between runs is 2-4 us a KiB, about as large as the change. The three on runs are all lower than the mean
of the off runs, but one of them (26.9) is above the lowest off run (26.6).

Same sprites, in one run (the check mode times both makers on each sprite): **Vita3K 74-79 ms here against 218-228
ms in `gc_prim_chunk` for about 147,670 sprites (-66 %, about 0.98 us a sprite)**. On the host under qemu it is 279
ms against 509 ms for 144,557 sprites (-45 %).

The split, `pppprof=1`, one run each:

| part | on (`p-on`) | off (`p-off`) |
| --- | --- | --- |
| w_ppp, us a KiB | 36.8 | 40.0 |
| sprite loops: primitive hook | 306 ms | 404 ms |
| sprite loops: GS memory | 58 ms | 82 ms |
| sprite loops: writes / state and vertices | 163 / 138 ms | 163 / 148 ms |
| hooks' conversion and put (all of w_ppp) | 134 ms | 223 ms |
| gsconv (all of w_ppp) | 122 ms | 225 ms |

Work counts per event scene (17 windows): about 134,000 sprite chunks made from two corners, each converting 2
vertices instead of 6, with no assembler run; about 268,000 sprite-model calls answered by PRIM (two a sprite); about
4,800 CLUT loads and 1-2 palette answers repeated from a first load.

Read together, the sprite chunk (`pppsprconv`) is what moves `w_ppp`. Its same-sprite saving, about 130 ms per scene
in Vita3K, is the fall of the hooks' and gsconv's parts, and it is about the size of the fall in w_ppp's whole time
(about 2 us a KiB of 35,500 KiB, ~70 ms in `pppprof=2`'s runs). `pppsprfast` takes a quarter to a third off the GS
memory part, about 20 ms per scene. `pppskip1` does not move anything measurable: about 4,800 loads per scene, against
about 150,000 repeats issue 223 already leaves out. These are Vita3K's times and are not evidence for the console.

### The console run that would confirm it

The owner's Traverse Town event (`goto=3,0,0` or a save before the First District's arrival event): two launches of
this VPK, one with `pppsprconv=0 pppsprfast=0 pppskip1=0` and one with the defaults, `pppprof=2` in both, each held
through the event (frames 3,600-5,700 of the `tt` route). Compare `w_ppp_ref`'s ms per KiB in the event's windows
(`gs worker ops` line, or the `pppprof=1: w_ppp` line), the GS worker's busy ms and the pictures per window. The
`pppsprfast=` line must show sprites made from two corners in those windows. Expected (not measured): `w_ppp_ref` a
few per cent lower. In the owner's November 19 Traverse Town fight (issue 215 above) the GS worker's core was full;
the picture rate moves only where that thread is the limit. `pppsprconv=2` once gives the same-sprite timing on the A9.

### What is left

- The sprite loop's other parts: the writes (TEX0 and A+D per sprite: the CLUT memo and `on_clut`'s stamps, about
  a fifth of the loop) and the run check and copy in the hook. A run of sprites whose TEX0, A+D and PRIM are all the
  record before's could skip the writes' memo checks as a block, but each record still writes them into the GS
  model, so this needs its own check.
- The PACKED TEX0 word that followed the build (above): found and fixed in issue 263 (below, "The model builders'
  TEX0 slot"). It was not the stack: it was a scratchpad slot the model builders read before writing it.
- `pppsprite=2` together with `pppgpu=2` counts 1-3 loops "with differences" a run in Vita3K (0 on the host, 0 in
  one base VPK run). It is not caused by this change's switches (it shows with them off). Whether it is a word that
  changes between the check's two reads or a real difference is not known yet. Issue 263's fix (below) leaves it
  unchanged (2 in one run), and it is a different cause: the check never sees the builders' set-up packets.

## The model builders' TEX0 slot (issue 263)

Issue 229 (above) found that the GS digests' `state` part on the host's `tt` route followed the build: `49415d56` for
one build, `659cc9af` for another that differed only in unrelated code, from frame 3,500 on. Memory and registers
(`memreg` `b0495463`) were the same. The only count that differed was `clut_loads`, and the cause was one PACKED word.

### The word and its sender

The word is an A+D write of TEX0_1, the first of a 4-register A+D set-up (TEX0_1, ALPHA_1, ZBUF_1, CLAMP_1; tag
`00000000eeeeeeee_4000000000008001`). It sits in a PPP batch chain at tadr 0x02642870 and is sent 27 times a frame from
frame 3,240. Its sender is `func_001aaf88` (`opdma.c`, the model draw dispatch). The packet is the per-call GS set-up
that the VU0 model builders write. On this route that is `func_001b3870`, run as `kh1_vu0rn_func_001b3870` in
`host/port/vu0r_native.c`.

Host diagnostics, all opt-in, found it: `KH1_HOST_TEX0LOG=FRAME[:N]` (`dmawalk.c`: a line per PACKED TEX0 qword with
its sender, chain address and tag), `KH1_HOST_B8198LOG=FRAME[:N]` (`vu0r.c`: a line per `func_001b8198` call),
`KH1_HOST_VU0RPOISON=B` (`vu0r.c`: the builders' TEX0 slot filled with the byte B before each call) and
`KH1_HOST_STACKPOISON=B` (`ppp.c`: 16 KiB of stack below each draw filled with B).

### The cause

Each builder builds its GS set-up in the scratchpad block it takes (`D_00372EA8[D_00372EA0]`) and sends it for every
command. TEX0 comes from the block's +288, with A+D register 6 at +296. Only the textured commands (types 2, 3, 6, 7
and 8) write +288. The original code does the same: in `src/asm/vu0_render_2.s` the `sw $v0,288($s6)` (or `$s5`) is
only in the jump tables' textured cases, for example at 0x001B4898, 0x001B5960, 0x001B6380, 0x001AC148, 0x001AD4AC,
0x001AE964 and 0x001AF430. All six builders (`func_001ab0e0`, `ae010`, `afac0`, `b1ab8`, `b3870`, `b6910`) share
this. So a call whose first commands are untextured sends whatever the block's last user left at +288. This is the
game's behaviour, not a port bug.

What that leftover is depends on which scratchpad user wrote that offset last, and that changes with the build. In one
build it is a sprite's XYZF2 from `func_001b8198`, whose CLD is 0. In the other it is two floats whose CLD is 2, so the
GS model loads a CLUT from a garbage CBP. That changes `clut_loads` and so the `state` part. It is not the stack:
`KH1_HOST_STACKPOISON` and a build with a shifted stack frame left the digests unchanged.

### The fix and its switch

The `VU0R_CALL` wrapper in `host/port/vu0r.c` zeroes the next scratchpad block's +288 (8 bytes, bounds-checked inside
`PlatSpr`) before each of the six builders. TEX0 0 has CLD 0, so it leaves the CLUT buffer alone, and the untextured
primitives read nothing else of it. A textured command writes its own TEX0 as before. This is bit 0x100 of `vu0rnat`
(`config.txt` `vu0rnat=`, host `KH1_HOST_VU0RNAT`). The default is now 0x150; `vu0rnat=0x50` is the off switch.
`vu0rnatab=1` keeps bit 0x100 when it flips the builders' bits.

### Checked (host)

ARM build under qemu (`kh1-armx`), the `tt` route to frame 5,800 with issue 229's flags (`KH1_HOST_VITALIKE=1
KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_RECQ=1 KH1_HOST_GPUQ=1 KH1_HOST_GSQ_CHECK=250 KH1_HOST_PPPPROF=1
KH1_HOST_CLOCK=2`), compared with `tools/host/hashsum.sh`. Logs are in the worktree's `build/r263/` (not kept in Git).

| build | fix | digests (`all`) | `memreg` |
| --- | --- | --- | --- |
| this branch's base (e729c7a7) | off | `49415d56` | `b0495463` |
| the base with a shifted stack frame | off | `49415d56` | `b0495463` |
| issue 229's head (115d7ee6) | off | `659cc9af` (differs from frame 3,500) | `b0495463` |
| the base with the fix, two runs | on | **`659cc9af`, `659cc9af`** | `b0495463` |
| the base with the fix, `KH1_HOST_VU0RPOISON=0xff` | on | **`659cc9af`** | `b0495463` |
| issue 229's head with the fix | on | **`659cc9af`** | `b0495463` |

With the fix, both builds and every run give the same digests, and the slot's earlier contents (poisoned with 0xff)
no longer matter. In all 594 traced TEX0 writes of that packet the word is 0. The fixed value matches issue 229's head
without the fix because there the leftover already had CLD 0.

### Vita3K

`build/VPK/KH-Vita-0.0.68.vpk` (SHA-1 2dccc17e, this branch with the fix), the `tt` route to frame 7,000
(`goto=3,0,0 mc=ux0:data/kh1/mc-autopilot skipscenes=1 cdasync=0 snd=0 frames=7000 pppsprite=2 pppgpu=2`), run in
`runtime/autopilot/runs/auto-263-1/chk/`. The watchdog printed `vu0rnat=0x150`. Over 59 windows `pppsprite=2` compared
177,121 sprite loops and counted **2 with differences**, one window each near frames 4,634 and 5,598. `pppgpu=2`
looked at every join with 0 chunks not the same bytes.

That count has a different cause from this issue's word, so the fix was not expected to change it. `pppsprite=2`
checks only the sprite tags that `dmawalk.c` `spr_loops` takes: PACKED tags of 7 registers, [TEX0, A+D, ST, RGBAQ,
XYZF2, ST, XYZF2] (`g->spr`), which are `func_001b8198`'s sprites. The builders' set-up is a 4-register A+D tag. It
never goes through `spr_loops`, so it is never part of the check. The check runs each loop twice from one saved state
(`kh1_gs_packed_sprite`, then `gif_qword` register by register) and compares the GS model's state, the calls out of
it and the stream's counts. A difference therefore lies inside one sprite loop, whatever TEX0 the builders send. The
count matches issue 229's runs before this fix (1, 1 and 3, also with issue 229's switches off) and stays 0 on the
host. What differs is still not known: `kh1_gs_sprite_check` counts a bad loop but does not say which field differed.

### What is left

- The 1-3 sprite loops a run that `pppsprite=2` counts as different in Vita3K (above). A next step is to have
  `kh1_gs_sprite_check` log the first bad loop's record qwords and the field of the saved state that differs.
