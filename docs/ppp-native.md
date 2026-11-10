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
