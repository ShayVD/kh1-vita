# Destiny Islands: hardware research and implementation roadmap to 30 FPS

Research date: 2026-11-11 (America/Sao_Paulo). Source baseline:
`3e174658f8b9787c0ec75780ca38cfeec3cc283d`, branch `feat-vitaGL`.
This is a research/design deliverable, not a new optimization or hardware run.
New reports are in English under the repository's documentation policy.

Implementation follow-up (2026-11-12): the 0.0.104 entry-capacity experiment is
recorded in the [paired observations](destiny-islands-entry-cap-comparison-0.0.104.md).
P1 now has an [independent cache-arena implementation and hardware gate](destiny-islands-p1-cache-partition.md);
its FPS effect is not yet measured. The original research below remains the design baseline.

P1 campaign closed at the user's request with the four available samples;
[P2a implementation](destiny-islands-p2-map-plans-0.0.106.md) now reuses opaque
material/order plans and validated P0 recording descriptors. Hardware impact
is unmeasured; the complete immutable queue-segment path remains future work.

## Engineering decision

The strongest immediate intervention is **shared index-cache capacity and
lifetime policy**, followed by **persistent scene commands that avoid repeated
PS2 packet translation across the game, GS and graphics threads**. Preserve the
current resolution and image semantics while testing these changes.

The evidence supports pursuing 30 FPS; it does not yet demonstrate that the
complete scene can fit that budget. The Vita has more memory and a programmable
GPU, but executing decompiled game C does not automatically replace PS2 DMA,
VIF, VU and GS behavior with an efficient Vita renderer. The existing port has
already migrated much of this work. Extend those native paths at a higher
level instead of starting the renderer again from zero.

Use the heavy horizon as the main throughput benchmark. Passing it is necessary
for this target, but not sufficient to declare the entire game stable: blended
finishers, animated actors, streaming, menus, other worlds and cold shaders have
different costs. The existing [GPU fill report](gpu-fill.md) already documents
effect workloads that remain slower than the landscape.

## Evidence reviewed and chronology

All 15 `destiny-islands*.md` documents in the active repository were read.
The two similarly named reports under `kh1-vita/kh1-vita/docs/` are byte-identical
copies of the 0.0.73 and 0.0.75 reports, verified by SHA-256. They are not extra
experiments. Related implementation notes, the hardware audit, GPU-fill study,
log reviews and the relevant historical sections of `native-plan.md`,
`native-renderer.md`, `native-overlays.md` and `VITAGL-MIGRATION.md` were also
reviewed. This document reconciles their findings; raw captures were not all
reprocessed and no new console measurement was performed.

| Report | Finding retained for this plan |
| --- | --- |
| [0.0.73 broad/ground](destiny-islands-heavy-view-0.0.73.md) | 10.220 versus 29.096 pictures/s; scene visibility increases work on all three CPU stages, not just fragments. |
| [0.0.75 deep capture](destiny-islands-deep-profile-0.0.75.md) | PPP/builders and texture lookups are substantial; inclusive scopes and sampled GPU signals are not exclusive execution times. |
| [0.0.76 cache implementation](texture-cache-0.0.76.md), [hardware log](log-review-0.0.76.md) | More slots plus indexed lookup removed stationary texture decode churn; approximately 10 FPS remained. |
| [0.0.77](destiny-islands-heavy-view-0.0.77.md), [0.0.78](destiny-islands-heavy-view-0.0.78.md) | First matrix kernels had zero coverage; later MAC projections executed heavily but did not establish a substantial FPS gain. |
| [0.0.79](destiny-islands-heavy-view-0.0.79.md) | Primitive preparation executed; approximately 11.418 FPS, with large submission and game costs left. |
| [0.0.94](destiny-islands-heavy-view-0.0.94.md) | Integrated paths reach 12.748 FPS in that capture; multiple simultaneous changes prevent individual attribution. |
| [0.0.95](destiny-islands-graphics-flow-0.0.95.md) | Graphics CPU pressure, approximately 75 ms/picture; queue occupancy is approximate, not a GPU throughput ceiling. |
| [0.0.96](destiny-islands-heavy-view-0.0.96.md) | Partial uniform copying reduces bytes and per-draw cost; final cadence remains approximately 12.6 FPS. |
| [0.0.97](destiny-islands-heavy-view-0.0.97.md) | Equal matrix-overlap joining has almost no stationary coverage. |
| [0.0.98](destiny-islands-heavy-view-0.0.98.md), [0.0.99](destiny-islands-heavy-view-0.0.99.md) | CLUT commands dominate boundaries, but zero observed boundaries were safely redundant/state-compatible. |
| [0.0.100](destiny-islands-heavy-view-0.0.100.md), [0.0.101 implementation](natjc-list-extension-0.0.101.md) | Map kept-list extension is valid only after all checks; initial candidate counts overestimate actual joins. |
| [0.0.102](destiny-islands-heavy-view-0.0.102.md) | Bulk recording saves about 9% of recording in the final pair, but FPS changes only 0.25%. |
| [Hardware audit](hardware-performance-audit-2026-11-11.md) | Resolution A/B/A has no observed benefit and cache-state confounding; full-byte and full-entry cache regimes both occur. |
| [0.0.103](destiny-islands-diagnostic-0.0.103.md) | Entry exhaustion isolated in one capture; 13.513 pictures/s with individual cadence samples, 13.550 with new diagnostics off. |
| [Post-main plan](destiny-islands-performance-plan-after-main.md) | Updated follow-up prioritizes cache policy; older unmeasured-baseline paragraphs are historical. |

Supporting implementation reports include `vu0r-matrix-0.0.77.md`,
`b3870-mac-projection-0.0.78.md`, `primitive-preparation-0.0.79.md`,
`vertex-uniform-rows-0.0.96.md`, `cached-matrix-overlap-0.0.97.md`,
`cached-join-boundary-reasons-0.0.98.md`,
`clut-boundary-classification-0.0.99.md`,
`kept-list-boundary-classification-0.0.100.md`,
`hardware-diagnostic-0.0.103.md` and `performance-action-plan-0.0.94.md`.

Three historical results prevent repeating failed directions:

1. `native-plan.md`, “A and B on the Vita”: the separate recording thread in
   0.0.57 regressed the heavy bin to about 10.2 FPS versus 15.8 for 0.0.55.
   Audio contention, two render-frame operations per picture, two ring slots
   and single GS snapshots serialized stages. The current `recthread=0` is an
   evidence-based choice.
2. The same file, “Stage 7”: moving unchanged GS work onto the graphics thread
   reduced total CPU work but reduced throughput in the tested Dive/Traverse
   routes. No completed Destiny Islands off-condition was available there.
   `gsworker=0` is not an established island optimization.
3. `VITAGL-MIGRATION.md`, 0.0.40/41: disabling SAFE_DRAW with the generic
   layout-cache experiment produced geometry problems and slower draw calls.
   The specialized packed path and partial uniforms are already implemented.

Version numbers from different development tracks can overlap. The GPU-fill
landscape at 26.8→30 FPS is not the user's heavy 13 FPS save/camera workload.
Old estimates of “these changes should give 27–30” are plans, not measurements.
The low-bit flow-sampling bug described by the earlier audit was subsequently
fixed in 0.0.103; current `deep_profile.c` calls the corrected selector.

## Quantitative target

The same-build 0.0.103 diagnostic-off control is the normal-performance
reference available today. The diagnosis comes from its separately measured
diagnostic-on run; do not attach its percentiles or allocator reason split to
the off run.

| Quantity | Current evidence | Necessary budget at 30 FPS with the current stage assignment |
| --- | ---: | ---: |
| Presentation rate, diagnostics off | 13.5497/s | 30/s |
| Mean interval, calculated from rate | 73.802 ms | 33.333 ms |
| Game CPU/picture | 62.153 ms | ≤33.333 ms, approximately 46.4% less |
| GS CPU/picture | 48.305 ms | ≤33.333 ms, approximately 31.0% less |
| Graphics CPU/picture | 69.892 ms | ≤33.333 ms, approximately 52.3% less |
| Recording / submission elapsed | 32.439 / 34.818 ms | Both must fit the serial graphics path or its proven replacement |
| Diagnostic-on cadence p50/p95/p99 | 74.653 / 77.594 / 82.158 ms | Re-measure after each accepted change |

The required throughput improvement is about **2.21×** against this control
(2.31× against exactly 13 FPS). These are budget calculations, not forecasts.
The three thread times overlap: never add them as frame latency. They may be
summed as CPU work: 180.35 CPU-ms/picture would demand about 5.41 core-seconds
per second at 30 pictures/s if unchanged. Merely redistributing that work over
the three application cores cannot solve it. Even a hypothetical free graphics
stage leaves the current game demand near a 16 pictures/s ceiling under the
same per-picture work assumption.

A proposed design budget is 25–28 ms for each principal CPU stage and ≤28 ms
for actual GPU service per picture, leaving margin before the 33.33 ms
deadline. Those are targets to verify, not current GPU measurements. Pipelined
latency can exceed one frame period even when throughput reaches 30 FPS.

## What the Vita hardware changes about the implementation

### CPU: several ARM cores, finite single-thread and memory throughput

Sony specifies four Cortex-A9 cores; Arm describes ARMv7-A, dual issue,
partially out-of-order execution and configurable caches. The relevant NEON
engine processes vector arithmetic, but does not turn dependent pointer walks,
per-command validation and synchronization into parallel arithmetic. Generic
Cortex-A9 maximum clocks/cache options are not Vita specifications.
[Sony specifications](https://sonyinteractive.com/jp/press-releases/2013/130909b/),
[Arm Cortex-A9](https://support.arm.com/compute-ip/cortex-a9),
[Arm reference manual](https://documentation-service.arm.com/static/5e7e23ffb471823cb9de5920?token=),
[NEON guide](https://documentation-service.arm.com/static/63b439743f28e5456434e408).

The measured build reports ARM/bus/GPU/crossbar 444/222/222/166 MHz. These are
the experiment's reported settings, not a statement that all Vita software
runs at these clocks. Record getters during future tests; battery temperature
is not a CPU die thermometer. [VitaSDK power API](https://docs.vitasdk.org/psp2_2power_8h.html).

VitaSDK exposes three user CPU masks and a separate system mask. This project's
logs show sound/logging on the fourth core, but that does not make it an idle
core available for a heavy critical-path stage. Use real scheduling evidence
before changing affinity. [VitaSDK CPU masks](https://docs.vitasdk.org/group__SceCpuUser.html),
[thread API](https://docs.vitasdk.org/kernel_2threadmgr_2thread_8h.html).

Port consequence: reduce dispatches, repeated validation, copies and cache
misses before more isolated NEON kernels. Inspect generated ARM instructions
for any new kernel: the historical override work found NEON comparison
intrinsics compiled as scalar operations. Preserve VU flags, Q/ACC state,
rounding and exceptional inputs; global fast-math is not a correctness fix.

### GPU: tile-based deferred rendering, not a PS2 GS

Sony identifies SGX543MP4+. The SGX Series5XT family uses programmable USSE2;
PowerVR divides geometry into tiles and rejects occluded opaque fragments
before shading. This helps opaque overdraw, but does not remove CPU draw
construction, vertex processing or tiling. Alpha-tested and blended content
have different costs. Four GPU cores are not four application command threads.
[Sony](https://www.sony.com/en/SonyInfo/IR/news/sce1_G.pdf),
[Imagination Series5XT datasheet, mirrored](https://ftp.radix-linux.su/3pp/Imagination/doc/SGX544/PowerVR/PowerVR_SGX_Series5XT_IP_Core_Family_%5B3.3%5D.pdf),
[TBDR architecture](https://docs.imgtec.com/starter-guides/powervr-architecture/html/topics/tile-based-deferred-rendering-index.html).

Imagination explicitly warns that many small draws can become CPU-limited.
Persistent indexed geometry and larger compatible submissions fit the observed
hundreds of backend draws and thousands of source runs per picture.
[Draw size](https://docs.imgtec.com/performance-guides/graphics-recommendations/html/topics/determining-optimal-draw-call-size.html),
[vertex/index buffers](https://docs.imgtec.com/performance-guides/graphics-recommendations/html/topics/optimising-vertex-and-index-buffers.html).

Keep render-target work contiguous when dependencies permit. Repeated target
switches can force intermediate data out of tile memory. The parameter buffer
also stores tiling data; extra geometry is not free merely because opaque
pixels are rejected. Increasing its reservation is only an experiment if
pressure is demonstrated. [State/target ordering](https://docs.imgtec.com/performance-guides/graphics-recommendations/html/topics/sorting-geometry-effectively-on-powervr.html),
[parameter buffer](https://docs.imgtec.com/performance-guides/graphics-recommendations/html/topics/the-parameter-buffer.html).

Do not add a generic opaque depth prepass as the first overdraw fix. Do not
replace KH alpha testing with blending simply because vendor advice prefers
it: visibility/depth semantics would change. Retain translucent order, fog,
water scroll and palette state. [Depth prepass guidance](https://docs.imgtec.com/performance-guides/graphics-recommendations/html/topics/z-pre-pass-and-powervr.html),
[discard/alpha-test behavior](https://docs.imgtec.com/starter-guides/powervr-architecture/html/topics/rules/do-not-use-discard.html).

Modern PowerVR documentation spans multiple generations. Vulkan, compute,
SSBOs, indirect draws, ASTC and pixel-local-storage techniques in that catalog
must not be assumed available on the Vita SGX543/GXM path. Use its actual
headers, shader compiler and device behavior. The public GXM interface includes
mapped memory, scene synchronization and precomputed-state/draw facilities;
their presence does not establish a performance gain for this port.
[GXM API](https://docs.vitasdk.org/gxm_8h.html),
[GXM header](https://github.com/vitasdk/vita-headers/blob/master/include/psp2/gxm.h).

### Memory: capacity, residency and access cost are different resources

Sony lists 512 MB main memory and 128 MB VRAM. These are physical totals, not
the application's allocatable budget or measured bandwidth. CPU-hot metadata
should use suitable cached memory; immutable GPU data should use a measured
GPU-friendly placement. Track actual RAM/CDRAM allocations, high-water marks,
alignment, fragmentation and free memory separately.
[Sony memory specifications](https://sonyinteractive.com/jp/press-releases/2013/130909b/),
[VitaSDK memory API](https://docs.vitasdk.org/group__SceSysmemUser.html).

Avoid repeatedly reading GPU-oriented memory from the CPU when a cached mirror
or immutable CPU record is cheaper. The project already uses an index mirror.
Do not assume all mapped memory is coherent or equally fast. Changing resources
still in use can stall or require copies; ring reuse must remain synchronized.
[In-flight buffers](https://docs.imgtec.com/starter-guides/powervr-architecture/html/topics/rules/do-not-update-data-buffers-mid-frame.html),
[unnecessary synchronization](https://docs.imgtec.com/starter-guides/powervr-architecture/html/topics/rules/do-not-force-unnecessary-synchronisation.html),
[VitaSDK mapped-memory example](https://github.com/vitasdk/samples/blob/master/ime/src/main.c).

### Why the PS2 comparison is useful but insufficient

PS2's Emotion Engine and Graphics Synthesizer are specialized components, with
embedded DRAM on the graphics side. Their implementation and memory topology
are different from the Vita's ARM/shader pipeline.
[Sony EE/GS description](https://sonyinteractive.com/en/press-releases/2003/emotionengine-and-graphics-synthesizer-used-in-the-core-of-playstation-become-one-chip/).
The port's own renderer specification and source show the VU/DMA/VIF/GIF/GS
contracts being reconstructed. More RAM makes persistent translated assets
possible; it does not make that reconstruction free. No theoretical FLOPS or
bandwidth comparison establishes 30 FPS for the current code.

Also separate display size, internal target size and view coverage. The context
is 960×544, while `main.c` describes `rscale=1` as the PS2 target scale and
`vitagl.c` applies it by target class. `view.c` widens the frustum for the Vita
aspect ratio. Widescreen can expose more cells even without increasing internal
pixel density. Log each target's actual width/height and the camera/FOV; retain
the user's current quality settings as the acceptance baseline.

## Source map and proposed architecture

The current flow already uses the GPU and multiple CPU cores:

```mermaid
flowchart LR
    A[Game logic and scene producers] --> B[DMA / VIF / native replay]
    B --> C[Ordered GS model and worker]
    C --> D[Recording and batching]
    D --> E[Portable commands and vitaGL packed draws]
    E --> F[GXM and SGX GPU]
    F --> G[Presentation]
```

The target fast path adds a persistent representation of proven static work:
scene producer → validated cell/material/geometry handles → ordered native
command segments → current backend. Dynamic or unsupported behavior continues
through the reference path. Cache invalidation is part of this design, not an
optional later improvement.

| Code | Responsibility / intended change |
| --- | --- |
| `host/port/cmdbuf.c:1050–1690` | Shared joined-index allocation, map/replay/chain ownership, generations and lifetime policy. |
| `host/null/pipes.c`, especially chain replay near `kh1_cmd_jc_live` | Stable owner handles, chain invalidation and index reconstruction. |
| `host/port/natgrid.c`, `natdraw.c`, `vu1.c`, `dmawalk.c` | Reuse cells/chains at an earlier boundary; count work bypassed before packet processing. |
| `host/port/view.c`; decomp `gfx/grideff.c`, `hand/vu0.c`, `game/field.c` | Existing visibility semantics; adaptation hooks belong in port/override code. |
| `host/port/gsmem.c`, `gsimage.c`, `texcache.c`, `palcache.c` | Content versions, palette identity and actual CPU/GPU data dependencies. |
| `host/port/gxmrec.c`, `host/vita/vitagl.c` | Target passes, transfers, command expansion, draw submission. |
| `third_party/vitaGL/source/custom_shaders.c:1768` | Existing `vglDrawElementsPackedKH1`, which already reaches `sceGxmDraw`. |
| `host/null/gsqueue.c`, `host/vita/display.c`, `host/vita/main.c` | Queue ownership, picture cadence and scheduling evidence. |

The API layer is [vitaGL](https://github.com/Rinnegatamante/vitaGL), with the
[KH1 fork](https://github.com/ggdrn/vitaGL-KH1). Local pinned source, rather than
the moving remote master, defines this build's behavior.

## Ordered implementation work

### P0 — Make the existing benchmark repeatable

Use 0.0.103 as the starting evidence, then one executable per controlled
experiment. Save source/ELF/submodule/config hashes, clocks, target sizes,
language, save identity, camera transform/FOV, room and scene phase. Add bounded
camera/position markers or deterministic input replay; user arrival messages
alone do not identify an exact frame. Include identical approach history and
warm-up because the allocator is history-dependent.

Run at least three 30-second stationary windows per condition in alternating
order, plus a separate route test. Collect after the interval. Retain normal
watchdog statistics and a separate opt-in cadence/allocator capture; compare
probe-off controls. Do not reopen the already completed resolution experiment
as though it never happened. Repeat it only after cache state is controlled or
CPU changes expose a new bottleneck.

Add per-producer rebuilt index bytes, allocation-size/lifetime distributions,
live references and loss of cache lookup membership. For CPU attribution use
exact ELF/relocation and validated native PC sampling; host/QEMU profiles rank
candidates but are not Vita timing. GPU pass durations remain unmeasured: use
validated timing/completion tooling if available, and label fence polling as
queue occupancy. Never inject `glFinish` around every draw for normal timing.

### P1 — Fix shared index-cache pressure first

**Measured problem:** 21,580 of 24,108 allocations failed in the diagnostic-on
window, all reporting the 4,096-entry limit. Chains occupied 3,891 entries;
GPU-index storage was only 3,533,168 bytes of 8 MiB. The blocking oldest entries
were map/replay owners. Previous runs also exhausted GPU bytes, so both limits
must remain observable.

**First implementation:** make the active entry limit selectable at startup,
for example 4,096 versus 8,192, with fixed GPU/CPU byte budgets and unchanged
bucket count/lifetime rules. These option names/values are proposed, not
already implemented. Audit every modulo, bound, handle and reset site; use
one binary for both limits, log the effective cap and memory overhead. A larger
table is a bounded experiment, not an unlimited allocation policy.

**Acceptance:** retained output and lifetime safety; entry-limit failures and
rebuilt bytes decline; graphics CPU/cadence improve beyond repeat variation
without worse memory pressure or p99. If failures disappear but time does not
improve, the cache was not the dominant remaining cost—continue to P2.

**Second implementation if capacity is insufficient:** partition ownership and
storage so short-lived renderer-B lists cannot exhaust map/replay retention.
Separate per-kind rings or retirement arenas address FIFO head blocking;
metadata quotas alone do not let a shared byte ring skip a live oldest span.
Use measured allocation sizes/hit lifetimes to choose quotas and admission,
including transient fallback for one-use chains. Avoid repeated allocation
attempts against an unchanged failure state within one picture.

Longer term, decouple stable metadata handles `(slot, generation)` from storage
retirement, with explicit ownership and completion/retirement generations.
Do not compact or recycle GPU-readable data while queued commands reference
it. Retain `JC_KEEP=4` until an equivalent completion-based lifetime proof and
tests exist. In particular, `jc_free_oldest` currently unmaps **before** checking
age. Moving the unmap after the guard can keep a hot FIFO head findable forever
and worsen blocking; it is not a standalone obvious fix.

Test entry exhaustion, byte exhaustion, wrap padding, contiguous fragmentation,
all entries in flight, owner invalidation, stale generations, map transitions
and diagnostic-off behavior. Independently compare existing `natbjk=0/1` to
quantify chain retention's benefit/cost; occupancy alone does not justify
disabling it. Maintain fallback rendering on allocation failure.

### P2 — Persistent native map segments before repeated packet translation

Existing `natgridpin`, `natgridchain`, `natgridmerge`, `natjc`, `natjcb` and
`natbjk` already cache portions of this work. A new implementation must prove
which per-frame loops it bypasses beyond these paths. Start with one static
opaque cell family and expand after coverage and correctness are demonstrated.

Build a persistent cell descriptor on load/first use: geometry/index handles,
bounds, exact material/palette/pass key, ordered state effects and content
versions. Separate static geometry/topology from camera matrices, fog, UV scroll,
lighting and actor pose. Each frame selects visible descriptors and patches
only the dynamic fields. Pass a larger immutable segment through the queue
instead of rebuilding the same per-run stubs, joins and command keys.

Key invalidation on geometry generation, material/texture/palette content,
room lifecycle and observable VU/GS side effects. Hash equality alone must not
substitute for full identity where collisions can change output. Existing
periodic trust heuristics must not silently expand to new dynamic data. Keep
volatile sources on the exact fallback until their write/invalidation path is
understood.

Group only proven reorderable opaque state-compatible work. P3 translucent
cells keep original order; preserve state-only commands even when a cell draws
nothing. Do not cross the CLUT boundaries rejected by 0.0.99. Caching palette
identity avoids rebuilding metadata; it does not make different palettes equal.

Counters: eligible/replayed/fallback cells, source runs avoided, DMA/VIF words,
GS operations, records, copied bytes, commands and backend draws per picture.
Use differential GS-state and normalized command/index checks plus matched
images. Raw submission hashes may legitimately change when storage changes;
compare the semantic draw stream and output, not only buffer offsets.

This is the main structural work with a chance to reduce several CPU stages
at once. No measured number yet supports a promised 2× gain.

### P3 — Remove work with conservative visibility, then evaluate HLOD

Audit existing frustum/cell/prop tests first. `kh1_vu1_grid_visible` can reject
a replay fast path and cause fallback walking; that is not equivalent to
culling the cell. Instrument provenance before chain construction and retain
all required state updates. Reuse world bounds; transform/test them once per
cell, not once per constituent run.

For invisible cells, reject before DMA/VIF/GS to save CPU and GPU work together.
For visible horizon geometry, ordinary frustum culling may have little benefit.
Use per-cell cost and screen contribution to decide whether HLOD is needed.
An HLOD prototype merges compatible static pieces while retaining smaller
visibility clusters; overlarge batches can destroy useful culling.

Distance cuts and simplified meshes are separate quality tiers, not the
default exact optimization. Use projected error, hysteresis and precomputed
meshes; preserve shoreline/sky silhouette, material seams and water. Keep
collision, scripts, interactable objects and actor simulation unchanged. A
wide-vs-4:3 test can identify visibility sensitivity but is not a performance
win at unchanged user settings.

### P4 — Retain target and palette results across proven dependencies

The current heavy captures include roughly 22 scene begin/end pairs, hundreds
of target-upload operations and 16–18 palette readbacks per picture. Counts
alone do not reveal bytes transferred or redundancy. Add source/target IDs,
rectangle, byte count, content version, consumer and reason for each operation.

Build explicit producer/consumer dependencies for render-target contents,
palette versions, depth, DATE/feedback and CPU reads. Preserve GPU results when
the next consumer can use them directly; coalesce only truly redundant uploads
and adjacent compatible passes. Keep live depth/stencil across consumers and
discard it only after its last use. Existing deferred uploads in `vitagl.c`
must be extended rather than duplicated.

The sun/lens-flare path historically reads GS data back. Determine whether a
read supplies CPU behavior before proposing asynchronous or GPU-only reuse.
Delaying that read can change behavior and needs an explicit semantic design.
Accept changes on actual copied bytes, scene work and stage time, with image
checks for water, palette animation, shadows, menus and framebuffer feedback.

### P5 — Target remaining dynamic producers and measured backend overhead

After P1–P4, rank actual native game/GS/graphics callers. PPP batching and NEON
builders already exist, but GPU-ready particle vertices may still remove a
build → packet → parse → convert cycle. Prototype one covered builder with
ordered native output; compare complete state and primitive semantics. Optimize
animation/collision only where native measurements show useful contribution.

If vitaGL validation/state work remains material, prototype one command-segment
entry or a precomputed GXM path within the current backend. Compare identical
commands using the same executable. The packed path already performs GXM draws;
switching the API name cannot remove upstream packet work. A full replacement
would also have to preserve target management, shader patching, uniforms,
palette textures, transfers and synchronization. Only expand a direct backend
after a bounded prototype proves a useful end-to-end gain.

Revisit scheduling only with a picture-ID timeline showing profitable overlap.
Any new ring/snapshot count changes memory use and retirement distances.
Additional buffering can improve overlap while increasing latency; measure
both, audio underflows and system-core contention. Never infer that splitting
32 ms recording plus 35 ms submit automatically creates a 35 ms frame.

### P6 — GPU optimization and full-game stability gate

Once CPU demand falls, re-evaluate GPU completion, resolution sensitivity,
opaque/alpha-tested/blended passes, shader variants and target traffic.
Keep `fastfs=2` as the current baseline, with `fastfs=0` for correctness/reference
comparisons where relevant. Shader warm-up and first-use compilation belong in
separate hitch measurements. Treat texture compression/mips as material-specific
asset work requiring confirmed Vita format support and palette/quality checks.

Half-resolution effects, layer limits and authored LOD are optional responses
to demonstrated GPU limits. They are not evidence that native-resolution exact
rendering has already been achieved. Benchmark finishers and dense effects as
well as the quiet horizon before declaring stability.

## Execution gates and acceptance

| Deliverable | Go/no-go evidence |
| --- | --- |
| P0 benchmark manifest and phase markers | Same scene/config/history; valid per-picture sample identity; repeat variation reported. |
| P1 entry-cap A/B, then policy experiment if needed | Fewer failures/rebuild bytes and lower critical CPU demand; no lifetime or image regression. |
| P2 one persistent map family | Nonzero coverage and avoided work on multiple stages; correct dynamic updates and fallback. |
| P3 visibility/HLOD experiment | Work rejected before translation; exact culling parity or explicitly approved quality differences. |
| P4 one dependency optimization | Proven bytes/passes removed with correct CPU and GPU consumers. |
| P5 producer/backend/scheduling prototype | Measured remaining bottleneck shrinks; no speculative broad rewrite. |
| P6 stability campaign | 30 FPS cadence in heavy horizon and representative gameplay, without growing queues or resource pressure. |

Use 29.9–30.1 pictures/s as a proposed steady 30 FPS acceptance band at the
configured refresh rate, with ≥99% of measured presentation intervals within
the two-refresh budget plus a documented clock/pacing tolerance. Report all
late intervals, p50/p95/p99, maximum and repeat distribution; do not hide long
stalls in an average. CPU swap-return intervals are a cadence proxy, so also
check physical presentation/capture if the claim concerns displayed pacing.

Before release, test at least three sustained horizon runs, approach/turn/return,
room changes, save load, combat/finishers, water and lens flare, menus/HUD, dense
actors, Traverse Town and other representative worlds. Include a longer soak
for memory growth, cache-history degradation and audio underflows. Keep shader
cold-start hitches separate but visible in the report. These gates establish
tested coverage; no single room proves every game scene.

Every runtime improvement should have an explicit off/reference switch and
coverage counters, be enabled by default for Vita testing under project policy,
and retain the old path when eligibility fails. Intrusive diagnostics stay
opt-in. Preserve previous packages and matching symbols. The user installs
versioned VPKs; this research did not alter the device or build a package.

## Research scope and unresolved facts

The linked primary sources cover CPU execution/NEON, GPU architecture, draw
granularity, tiling, buffer ownership, synchronization, memory, clocks and GXM.
They are a curated technical reference set, not a claim to exhaust the internet.
VitaSDK and vitaGL are primary sources for their open implementations, not Sony
guarantees about every undocumented hardware detail. The mirrored Imagination
datasheet describes the SGX family, not all Vita-specific “+” modifications.

Not established: exclusive GPU pass time, true memory-controller bandwidth,
native caller costs for this exact capture, full CPU-to-scanout latency, exact
Vita cache configuration from the cited generic A9 manuals, or guaranteed 30
FPS after any proposed phase. None is replaced with peak hardware arithmetic.
The next concrete engineering deliverable is P1's controlled entry-capacity
experiment and allocator policy work; P2 is the main architectural follow-up.
