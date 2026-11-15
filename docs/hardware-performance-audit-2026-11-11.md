# Hardware and renderer performance audit — Destiny Islands

Implementation follow-up: [0.0.103 diagnostic](hardware-diagnostic-0.0.103.md)
adds opt-in index-allocation reasons and bounded CPU presentation cadence,
and corrects the optional flow selector. Its first user build and manual
hardware capture are now documented in [the 0.0.103 result](destiny-islands-diagnostic-0.0.103.md).
That capture identifies entry-table pressure and supplies individual cadence
percentiles. All hardware results below remain measurements of
0.0.102; the new diagnostic does not provide exclusive GPU pass timing or
native caller stacks.

## Scope and evidence status

This is a source audit and an on-device watchdog benchmark of PT-BR 0.0.102,
including the user's save load, approach to the horizon and stationary view on
2026-11-11. It consolidates the post-main plan and the earlier experiments.
It is not a completed per-draw GPU/CPU stack profile. Unavailable measurements
are identified below rather than substituted with theoretical hardware peaks.
No new executable was built, uploaded or installed during this audit.

The final dynamic GPU-queue capture also reproduced a full index-list cache at
**original resolution**. The cache-pressure finding is therefore not confined
to the low-resolution run. The original device configuration was restored and
verified after all captures; restarting ends the running gputime instrumentation.

The strongest current result is that the horizon greatly increases scene
processing and nearly occupies the graphics CPU thread. The renderer already
uses Vita GPU transforms, indexed GPU buffers, generated shaders, native SIMD
paths and a specialized vitaGL entry point. There is no evidence that merely
enabling the GPU, NEON or another CPU core is a missing universal switch.

## Provenance and reproducibility

The local audit directory is `build/hw/hardware-audit-2026-11-11/`. Raw captures,
configs, JSON and CSV stay outside Git. Device access was sequential FTP on
192.168.1.30:1337, without gameplay input or executable replacement. Files were
fetched at capture boundaries rather than polled throughout gameplay.

| Item | Verified value / reference |
| --- | --- |
| Installed application startup | build 0.0.102, backend vitaGL |
| Package manifest | `build/reports/0.0.102.json` |
| Package source commit | `6970151d27bf2142421e11c0623e984eb50bf2e2` |
| Package ELF SHA-256 | `6fb62417b53f81c55ee630a82b6ae505818d57a12b985e221bec4d4e5e8cb4be` |
| Decomp pin | `48384f8b7457cbcd924f73f9368d1198c4b9adff` |
| vitaGL pin | `49fd9933251613b82862e174eed9dc7c7ef6eed3` |
| Local audit source before changes | `bbcf036` |
| Clock request reported at startup | ARM 444, bus 222, GPU 222, crossbar 166 MHz |
| Display / quality | 960 × 544 vitaGL context, MSAA off, wide=1, rscale=1.0000 |
| Renderer scheduling | game core 0; GS worker core 1; recording + submission core 2 |
| Background work | sound and asynchronous log on core 3 in the observed log |
| Important active paths | native, primbulk=1, fastfs=2, natjcext=1, unirows=1 |
| Device configuration | `config-device.txt`, `config-before-resolution.txt` |
| Runtime measurement limitations | no camera transform, position, frame timeline or true GPU duration in normal log |

The package identity is associated with the local manifest and startup version;
the installed executable itself was not downloaded and hash-matched in this
session. Startup clocks are not a continuous thermal/clock trace. Core affinity
and thread times do not constitute whole-system per-core utilization.

## Existing studies: what survives review

| Study / experiment | Useful conclusion | Qualification for this audit |
| --- | --- | --- |
| [0.0.73 broad/ground view](destiny-islands-heavy-view-0.0.73.md) | camera-visible scene complexity matters; about 10.22 versus 29.10 FPS | old executable; not today's A/B |
| [0.0.75 deep capture](destiny-islands-deep-profile-0.0.75.md) | builder, GS and recording all carry work; texture slot pressure existed | PMU scopes overlap; fragment hit fractions are not utilization |
| [0.0.76 texture cache](texture-cache-0.0.76.md) | 256 slots and layout index address repeat lookup/eviction | no controlled FPS gain established; byte budget alone was not the problem |
| [0.0.77](destiny-islands-heavy-view-0.0.77.md), [0.0.78](destiny-islands-heavy-view-0.0.78.md) | bounded matrix/projection kernels gained verified execution coverage | coverage is not speedup; stationary FPS stayed near 10 |
| [0.0.79 primitive preparation](primitive-preparation-0.0.79.md) | conversion contexts and batch keys can be reused | no isolated visible gain demonstrated |
| [0.0.94 integrated result](destiny-islands-heavy-view-0.0.94.md) | merged paths execute; about 12.75 FPS | simultaneous changes cannot identify one cause |
| [0.0.95 graphics flow](destiny-islands-graphics-flow-0.0.95.md) | strong graphics CPU pressure; 75.34 ms CPU/picture; separate approximate queue occupancy 69.92% | queue occupancy is neither shader utilization nor exclusive GPU execution time |
| [0.0.96 uniform rows](destiny-islands-heavy-view-0.0.96.md) | less uniform copying and lower per-call CPU cost | different draw counts; FPS almost unchanged |
| [0.0.97 overlap](destiny-islands-heavy-view-0.0.97.md) | identical overlapping matrix joins have almost no steady-view coverage | do not continue optimizing this tiny stationary opportunity |
| [0.0.98 boundaries](destiny-islands-heavy-view-0.0.98.md) | 91% of classified boundaries involved CLUT commands | counts alone do not authorize deleting them |
| [0.0.99 semantics](destiny-islands-heavy-view-0.0.99.md) | changing palette bindings explain those boundaries; zero safely redundant candidates | GPU no-op metadata can still carry required state |
| [0.0.100](destiny-islands-heavy-view-0.0.100.md), [0.0.101](natjc-list-extension-0.0.101.md) | narrow natjc list extension is valid for compatible state/ranges | matrix/vertex-span rejection sharply reduces actual coverage |
| [0.0.102 bulk A/B](destiny-islands-heavy-view-0.0.102.md) | recording 35.47 → 32.29 ms/picture; FPS 13.345 → 13.379 | approximately 9% lower recording cost, only 0.25% FPS change; workload differs slightly |
| [GPU fill study](gpu-fill.md) | fast fragment math and direct texture reads can help other scenes | its 26.8 → 30 FPS landscape is a different route/view/build, not a contradiction or baseline for this 13–14 FPS horizon |

The post-main plan's statement that the merge has not been measured is now
historical. 0.0.102 baseline and bulk comparisons exist. Its remaining calls for
resolution sensitivity, CPU caller samples, GPU duration and a frame timeline
are still valid. The low-bit LCG sampling defect is still present in
`host/vita/deep_profile.c`: `pick & (divisor-1)` selects a repeating phase.
Do not extrapolate its sampled flow means into exact stage totals.

## Actual implementation: hardware responsibilities

The implemented flow is:

```text
ARM game / tasks / animation / collision / PPP
  -> PS2 DMA and VIF stream / translated VU0 and VU1 work / native cached paths
  -> GS worker: GIF/GS state, texture/palette memory model and ordered operations
  -> recording queue: primitives / cached native runs / matrices / pass construction
  -> portable command buffer -> KH1GxmRec calls
  -> vitaGL state / uniforms / indexed draws / transfers / scene boundaries
  -> GXM -> Vita GPU vertex processing, clipping, raster, fragments, blending
  -> presentation and vblank pacing
```

Names such as `gpu thread`, `gpu ops` and `submit` in telemetry refer primarily
to ARM code issuing work. They must not be presented as measured GPU time.
The stages overlap across frames; adding game, GS and graphics CPU time gives
aggregate CPU work, not elapsed frame latency.

| Resource | Implementation and source location | Existing evidence | Remaining measurement |
| --- | --- | --- | --- |
| ARM core 0 | `host/vita/main.c`, translated game C, `host/port/ppp.c`, `vu0r*.c`, `vu1*.c` | game CPU, DMA split, VU1/program and builder scopes | native PC/caller samples, exclusive function costs |
| ARM core 1 | `host/null/gsqueue.c`, `dmawalk.c`, GS model, `host/port/texcache.c`, `palcache.c` | worker CPU/waits, CLUT and texture lookup/decode counters | where stalled cycles and data traffic occur |
| ARM core 2 | recording queue in `host/null/gsqueue.c`, `pipes.c`, `host/port/cmdbuf.c`, `gxmrec.c`, `host/vita/vitagl.c` | exact recorder/submit scopes, draw/state/transfer CPU brackets | critical-path timing, callers inside vitaGL |
| Core 3 in this configuration | audio ticks/mixing/output, asynchronous logging | per-thread consumed CPU; successful mask 0x80000 | system contention and scheduling gaps, not an assumed free game core |
| NEON / VFP | translated VU paths, `vu0r_mat.h`, `vu0r_fast.c`, native batch preparation | kernel/coverage counters and previous parity tests | profile useful arithmetic sites rather than indiscriminate vectorization |
| GPU vertex stage | `host/port/shadergen.c`, native indexed vertex buffers and matrix uniforms | native transform path; cached map, lit and skin variants | vertex/tiling duration and cache behavior |
| GPU fragment stage | generated GS-equivalent shaders and fastfs variants | fastfs=2 active, alpha/fog/palette paths retained | real fragment duration, sampler/memory stalls, tested overdraw |
| GPU driver entry | `vitagl.c: kh1_vita_gxm_frame`, fork `custom_shaders.c: vglDrawElementsPackedKH1` | indexed packed entry eventually invokes sceGxmDraw | validation, patching, textures, uniform and draw call attribution |
| Main memory / CDRAM | GS model, queues, CPU caches, mapped GPU buffers, targets and texture pools | pool sizes, allocation/error/high-water telemetry | actual memory-controller bandwidth, cache/TLB stalls and CDRAM residency |
| Storage | `host/port/cd_image.c`, `mc_dir.c`, shader cache | disc reads; warm horizon no additional reads | cold-load seek latency, shader compilation and save I/O, separately |
| Audio | `host/vita/audio.c`, `host/port/snd.c`, `spu2.c`, translated IOP | buffer/voice/underflow and thread CPU counters | same-scene snd=0 sensitivity if core interference is plausible |
| Presentation | `kh1_host_vblank`, `display.c`, vitaGL scene fences | shown count, vblank wait, explicit queue waits | presentation timestamps, queue latency and per-picture p95/p99 |

Source inspection verifies GPU use already: `vitagl.c` issues glDrawElements or
the packed fork entry; the latter prepares GXM vertex attributes, textures,
programs and uniforms and calls sceGxmDraw. Replacing vitaGL wholesale would
require rebuilding all these responsibilities; an API rewrite alone has no
measured benefit. The specialized packed path already bypasses some general
OpenGL draw handling.

The SDK names mask 0x80000 as a system-reserved CPU. This unlocked console's
observed sound/log threads run there, but that is not proof that a heavy fourth
render thread improves throughput. `recthread` is currently off; recording and
submission are serial on core 2. A proposed split must account for shared
caches, queue copies, GPU memory ownership and system/audio contention.
[VitaSDK CPU masks](https://docs.vitasdk.org/group__SceCpuUser.html),
[thread affinity API](https://docs.vitasdk.org/group__SceThreadMgrUser.html).

### Memory, cache and transfer interpretation

Startup reports 48/48 MiB RAM/CDRAM vitaGL pools, a 16 MiB parameter buffer,
GXM rings x1 and eight scenes per target. These are configured reservations,
not measured peak resident usage or the console's total memory. The startup
native vertex cache is 16 MiB and natjc list storage is 8 MiB. The GS queue is
requested at 8 MiB, native reference pool at 4 MiB and recording queue at 2 MiB
in `main.c`. Do not add these blindly: allocation placement, shared backing,
allocator overhead and actual liveness need inspection.

`host/include/platform/ring.h` defines two ring slots, 4 MiB vertex and 512 KiB
uniform capacity per slot. Its historical comment still mentions 256 KiB;
the macros and runtime allocations take precedence. These ring capacities
also are not the measured bytes copied each picture.

The Vita texture cache uses 256 slots and a runtime 48 MiB byte budget; the
header's generic 16 MiB default does not override that runtime setting. A heap
`used/total` value is allocator telemetry, not all-process RAM consumption.
Zero decodes in a stationary interval excludes fresh decode work there, while
lookup, stamps, palette binding and target uploads can still be expensive.
Likewise, target-upload call counts do not state physical bus bytes: compare
blocks, actual copied bytes, caching and transfer implementation separately.

The existing NEON copy experiment regressed versus memcpy and was reverted
(`vitagl.c` comment, 0.0.11). That is concrete evidence against equating hand
SIMD code with an automatic bandwidth win. Preserve buffer lifetimes and fence
ownership when removing copies; GPU-addressable bytes may still be expensive
for CPU reads.

## New on-device route and stationary measurements

The first read captured menus. The `save-loaded.log` boundary reaches watchdog
75,177 ms / game frame 3,766 / shown 3,590 and includes subsequent load reads.
It is a coarse host collection boundary, not the exact user button timestamp.
The user then confirmed arrival at the heavy horizon. The full process is
preserved in `horizon.log`; `horizon-repeat.log` extends the same launch.

The phases below are selected from observed changes in counters. The log has
no position/camera trace, so the exact instant of stopping and each movement
cannot be reconstructed or asserted. Avoid labeling the full launch's 30.47
FPS average as gameplay performance: it includes high-FPS menus.

| Selected phase | Watchdog bounds, ms | Pictures / wall s | FPS | Backend draws/picture | Native triangles/picture |
| --- | --- | --- | ---: | ---: | ---: |
| Approach, after load activity | 79,184–101,218 | 592 / 22.034 | 26.868 | 273.51 | 18,881.55 |
| Initial heavy plateau | 103,221–145,288 | 574 / 42.067 | 13.645 | 618.48 | 53,711.98 |
| First final 30 s window | 145,288–175,337 | 426 / 30.049 | 14.177 | 619.31 | 53,852.87 |
| Later independent 30 s window | 229,422–259,470 | 431 / 30.048 | 14.344 | 619.00 | 53,810.13 |

The approach windows range 20.47–30.45 FPS; the initial heavy plateau ranges
13.47–13.98, and the later window 13.97–14.48. These are **two-second interval
rates**, not per-picture percentiles. The two steady final windows differ by
1.18%; changes of this scale should not be called reliable improvements from
one unmatched test. Recording and vertex-copy demand also drift within the
stationary launch. Similar triangle/draw counts do not guarantee byte-identical
animated state, cache contents or scheduler behavior.

| Cost | Approach ms/picture | Initial heavy ms/picture | Later heavy ms/picture |
| --- | ---: | ---: | ---: |
| Game CPU | 30.863 | 62.167 | 60.111 |
| GS-worker CPU | 22.267 | 44.627 | 45.181 |
| Graphics CPU | 29.840 | 72.916 | 65.940 |
| Recording, elapsed | 12.248 | 37.991 | 29.367 |
| Submission, elapsed | 20.139 | 35.233 | 34.021 |
| VU1 programs, elapsed | 8.007 | 10.333 | 12.223 |
| Backend draw operations, elapsed | 4.476 | 10.418 | 10.659 |
| Scene begin + end operations | 1.701 | 4.833 | 4.977 |
| Target uploads | 1.875 | 5.115 | 5.169 |
| Palette readbacks | 2.302 | 2.713 | 2.775 |

The initial heavy graphics thread consumed 99.49% of wall time on its assigned
core; the later heavy window consumes 94.58%. Later game and GS thread values
are 86.22% and 64.81%. These percentages describe those threads' CPU consumption,
not whole CPU or GPU utilization. In the later window the three audio threads
consume approximately 25.08% of one core in aggregate; logging consumes 0.16%.
Audio is therefore real work but not the largest observed thread.

Later heavy work per picture includes 22.30 scene begins and ends, 16 palette
readback operations, 275.36 target-upload operations, 137 program operations,
291.43 texture operations and 619 uniform operations. Around 53.8k source
triangles reach roughly 2,077 native draws and then 619 backend draws. Their
ratio is a workload indicator, not guaranteed triangles per backend call: GS
effects/UI and native/source triangle counting have different coverage.

The later heavy window has zero texture decodes, no additional disc reads and
zero explicit GPU waits in the four instrumented categories. This supports
investigating stable scene processing; it does not prove zero GPU work, zero
memory cost or a GPU that can render 30 pictures/s. Broad-view submission
already costs about 34 ms/picture before the other serial recorder work.

### Frame-budget implications

At 14.344 FPS the average presentation interval is 69.72 ms. A 30 FPS target
allows 33.33 ms. As a workload-budget calculation, the measured per-picture
CPU consumption would need to fall by approximately 49% on the graphics
thread, 45% on the game thread and 26% on the GS thread if the same work and
scheduling remained. These are necessary budget comparisons, not predicted
speedups: the pipeline can change, work overlaps and the GPU may become the
limit first.

Even hypothetically removing all 10.66 ms of backend draw operation cost
would leave much of the roughly 66 ms graphics CPU demand. A draw-entry
micro-optimization cannot alone establish a 30 FPS solution. A successful
change likely needs to eliminate work across producer, GS and recorder paths,
or change their overlap while avoiding increased copies and contention.

## Draw distance, culling and LOD: proposed design

**Yes, test them, especially early visibility and cell-level workload reduction.**
Distance should be measured from the camera or view-space bounds; character
distance alone fails when the camera turns or an object extends around it.
The current code already performs CPU visibility work. `host/port/view.c`
builds widened frusta, `decomp/src/game/field.c: func_00100988` updates field
selection through `func_00107548`, and `roommdl.c: func_00114a38` transforms eight
bounding corners and calls `func_0024edf0` before inserting an object draw.
`natgrid.c` and `vu1.c: kh1_vu1_grid_visible` gate cache/replay eligibility for
near/z-plane conditions. That last function is not a general distance culler:
a failed eligibility check can fall back to walking, not discard geometry.

The original field grid selection lives in `decomp/src/gfx/grideff.c`.
Its mask filter is `func_00107520`; `func_00107548` calls
`decomp/src/hand/vu0.c: func_00107ab8` on eight cell-bound corners and selects
different chains from the returned classification. The portable helper retains
the original first-seven-corners +z classification behavior; replacing it with
a generic culler needs parity tests and an explicit conservative visibility
rule, not an assumption that the existing behavior is accidentally absent.
`decomp/src/gfx/mdlpkt.c: func_00108d90` resumes the selected VIF chain. These
are inspection points for a visibility experiment, not authorization to skip
arbitrary chain contents. Keep adaptations outside matching game sources.

| Technique | Potential savings | Required implementation / caution |
| --- | --- | --- |
| Conservative CPU frustum reject before chain construction/walk | game, VIF, GS, recorder, driver and GPU work | audit existing tests first; log tested/visible/rejected cells and bounds; keep state-only commands needed later |
| Distance cull of small decorative props | same broad savings when rejected early | use bounds nearest distance and a camera metric; whitelist non-gameplay decoration; keep collision/scripting active |
| Per-mesh geometric LOD | vertex/tiling and some conversion work | authored/generated alternate indices or meshes; preserve seams, winding, materials, UVs, palettes and animation |
| HLOD / larger static cell batches | fewer upstream records and backend draws | combine only compatible material/palette/pass state; separate dynamic overlays and transparent ordering |
| Fog-distance cut | fewer distant draws if fully invisible in final composition | fog is shading, not an automatic CPU cull; prove contribution is negligible, including alpha, sky and water |
| Coarse occlusion / room visibility | invisible cells disappear early | use conservative static visibility or delayed results; avoid synchronous per-object GPU queries/readbacks |
| Lower effects resolution / reduced layer count | fragment/blend bandwidth | separate effects pass; scene-dependent visual loss; evaluate after GPU evidence |

Reducing triangles **inside an unchanged 619-draw layout** may leave much of
the expensive state/recording structure. HLOD or early cell culling can reduce
both geometry and command count and is therefore a better first controlled
geometry experiment. Rejecting triangles only in the fragment shader saves
none of the ARM packet preparation and generally adds fragment work.

Use a prototype with original behavior as the reference and adjustable tiers,
not an arbitrary production cutoff. First collect per-cell camera distance,
projected bounds, source vertices/triangles, material/palette IDs, native and
backend commands, and measured CPU cost. Replay the same view to estimate
which tiers remove expensive work. Keep the sky and horizon silhouette; a
sky mesh can have giant or camera-relative bounds. Do not treat water,
transparent overlays, interactable actors or shadow dependencies as ordinary
small static props.

For a mesh with geometric error `e` at camera depth `d`, a candidate screen-space
error estimate is `e * H / (2 * d * tan(fov_y / 2))` pixels. Start with a stated
pixel-error tolerance and validate screenshots; derive world thresholds from
the actual projection rather than guessing Vita-specific world units. Use
hysteresis when switching tiers to avoid oscillation. Runtime simplification
every frame would itself add CPU cost; prefer cached/prepared alternatives.

## GPU architecture and effects review

PowerVR's tile-based deferred renderer benefits from opaque hidden-surface
removal. General front-to-back sorting is not a substitute for removing CPU
work; material/state grouping can help submission. Transparent ordering must
remain correct, and alpha testing/discard can defer depth writes until after
the shader. This matters for vegetation, water and GS-style effects, but the
exact impact on this scene still requires a GPU experiment. The guidance is
architectural background, not measured SGX543 cycle counts.
[PowerVR sorting guidance](https://docs.imgtec.com/performance-guides/graphics-recommendations/html/topics/sorting-geometry-effectively-on-powervr.html),
[alpha test/discard guidance](https://docs.imgtec.com/starter-guides/powervr-architecture/html/topics/rules/do-not-use-discard.html).

The game's static map is not one uniform pass. Renderer A covers sky, opaque
grid and translucent grid layers; P2/P3 include fog, UV scroll and special
environment mapping. Renderer B supplies rigid, lit and skinned actors/props.
PPP supplies effects. The native path has already moved important transforms,
lighting, fog and cached skin variants to GPU shaders while preserving CPU
fallbacks. Inspect `native-renderer.md` and decomp `docs/renderer-spec.md`
sections 2.2, 2.3, 4.12–4.14 for ordering and packet semantics.

`fastfs=2` reduces GS rounding work and permits direct/projective texture reads
where eligible; some shader forms retain exact processing. It is active in
this baseline. Further loss of numerical precision, alpha thresholds or palette
semantics is a visual change, not free optimization. Shader compilation should
be warmed before timing; cold shader setup belongs in a separate hitch test.

The fork was built with STORE_DEPTH_STENCIL and SAFE_UNIFORMS/SAFE_DRAW.
Their costs require representative profiling, not blind removal. Approximately
22 scene boundaries per picture and recurring readbacks/uploads make target
dependency reduction a credible candidate. Retain GS ordering and texture alias
correctness; the 0.0.99 results explicitly rule out deleting the observed CLUT
binding metadata merely because it transfers no bytes.

## Benchmark coverage and what cannot yet be concluded

| Metric | Available now | Needed to complete the requested detailed benchmark |
| --- | --- | --- |
| Presented FPS along route and stationary | watchdog interval deltas, CSV | repeated identical route with movement/camera markers |
| Per-role CPU consumption | thread runtime and assigned core | PC/caller sampling against exact ELF and relocated image |
| Per-stage CPU time | recorder, submit, operation and VU scopes | bounded parent/child trace with preemption/wait separation |
| GPU workload | draw/scene/transfer counters; new isolated queue occupancy | isolated duration/completion capture on this executable |
| GPU vertex vs fragment pressure | hypotheses only | fixed-geometry resolution/shader sensitivity and pass timing |
| Cache/memory | cache hits/evictions/decodes/copies; older PMU events | corrected sample selector, memory event rates and copy-byte attribution |
| Frame pacing | interval FPS and worst game CPU span | every presented picture timestamp for p50/p95/p99 |
| Bandwidth | selected copy/transfer counters | physical memory-controller measurements or explicitly labeled estimates |
| Energy/temperature | not measured | validated sensors/tooling and time series, if exposed |

The normal log's `slowest frame` is a game-vblank CPU span excluding the
following wait; it is not presentation latency. No per-picture percentile can
be reconstructed from 15 aggregate windows. Similarly, hardware theoretical
FLOPS, fill rate or memory bandwidth cannot be converted into a meaningful
"percentage of Vita potential used" for this translation pipeline.

### Remaining experiments, in decision order

1. **Resolution sensitivity, same 0.0.102.** Compare rscale 1.00 and 0.75, then
   restore 1.00 and repeat. 0.75 means approximately 56.25% of pixel area, not
   75%. Keep save, position, direction, wide/FOV, clocks and fastfs fixed. Verify
   geometry/draw counts per picture and warm shaders. Resolution also changes
   target and transfer work, so an FPS response is evidence of pixel/target
   sensitivity, not an exclusive fragment-timing measurement.
2. **Independent CPU graphics samples.** Preserve the exact ELF and runtime
   `image:` relocation. Sample game, GS and graphics threads with callers;
   rank native functions, recorder/batcher code, memory operations and vitaGL
   internals. The available SELF PMU counters do not provide stacks. Existing
   toolkit presence alone does not establish a working Wi-Fi stack sampler.
3. **GPU completion/occupancy in isolation.** The final capture below completes
   the queue-occupancy part; exclusive pass duration remains unavailable.
   gputime=1 is implemented with a
   0.5 ms polling thread and scene-fence observations. It perturbs scheduling
   and reports approximate outstanding-work occupancy. Compare against an
   otherwise identical instrumentation-off run; do not label it exact shader
   execution or combine its FPS directly with normal measurements.
4. **Bounded timeline if pacing/overlap remains ambiguous.** Assign a monotonic
   picture ID across game, GS, recorder and submit queues. Record enqueue,
   dequeue, stage begin/end, GPU submit/complete, present, thread/core, queue
   depth, parent scope and dropped events. Capture to a fixed-size binary ring
   and export after the interval. Record timestamp units/domain; no print per
   draw during the timed run. Current source does not yet supply this trace.
5. **Early geometry workload sweep.** Instrument cell/batch provenance before
   chain/VIF work; test conservative frustum/visibility, then distance/HLOD
   prototypes. Compare upstream work avoided, commands, triangles and CPU cost,
   not triangles alone. Preserve gameplay simulation and palette/order state.
6. **Target and palette dependencies.** Identify content versions, target IDs,
   actual bytes and reasons for each upload/readback/scene break. Evaluate
   retaining GPU-side results and larger compatible command replay. Do not
   reorder dependent transfers or translucent layers.
7. **Effect-specific GPU test.** Only if pixel/overdraw remains dominant after
   CPU savings, test half-resolution effects, emitter batching and bounded
   layers with independent switches and visual comparisons.

Run at least three 30-second stable windows per condition in alternating order.
Report each repeat, workload differences and instrumentation overhead. The
moving route is a separate benchmark: fixed start/save, timed input/camera
markers, then a stationary hold. The current user-driven route is useful
observational evidence but cannot isolate the causal cost of distance alone.

### Implementation acceptance criteria

Every optimization needs a reference/off switch, counters proving coverage,
unchanged behavior on failed eligibility, and tests against original outputs
where applicable. Compare warm-cache runs on the same executable before
attributing a gain. Preserve palettes, alpha-test edges, fog, water scroll,
transparency order, actor animation, shadows and collision/scripting. For an
intentional LOD/effects quality tier, document the visual change explicitly.

## Build and analysis commands

The installed 0.0.102 already supports resolution and gputime experiments;
these require configuration/restart, not another VPK. The user performs builds
and installations. For the next normal package, from the active repository:

```sh
cd "/Users/galetech/Documents/KH 1 - PS VITA/KH-Vita"
export VITASDK="$HOME/vitasdk"
export PATH="$VITASDK/bin:$PATH"
python3 --version
make deps
make vpk LANG=ptbr
```

Python must be 3.11+. The packaging helper chooses an unused version above the
existing packages and saves `build/VPK/KH-Vita-VERSION.vpk`, the matching ELF,
manifest and build log. For a specific unused release use
`make vpk LANG=ptbr RELEASE=0.0.103`; if that version exists, choose another.
No runtime optimization is added by this documentation/analyzer change, so a
new package is not necessary for the current normal benchmark.

Do not enable deep-profile imports for ordinary timing. A separate diagnostic
build and provider workflow is documented in
[graphics flow profiling](graphics-flow-deep-profile-0.0.95.md); correct the
sampling selector before using that flow profiler again.

Reproduce the route and stable-window exports:

```sh
python3 scripts/analyze_hardware_audit.py \
  build/hw/hardware-audit-2026-11-11/horizon.log \
  --start-ms 79184 --end-ms 101218 \
  --output build/hw/hardware-audit-2026-11-11/approach.json
python3 scripts/analyze_hardware_audit.py \
  build/hw/hardware-audit-2026-11-11/horizon-repeat.log \
  --start-ms 229422 --end-ms 259470 \
  --output build/hw/hardware-audit-2026-11-11/horizon-repeat-summary.json
python3 tests/host/hardware_audit_test.py
```

The analyzer exports JSON and CSV, uses cumulative shown/time boundaries but
interval stage costs, requires a completed report footer, and excludes a
partially downloaded final report. It was cross-checked against both documented
0.0.102 bulk-condition totals: 401 pictures / 30.048 s off and 402 / 30.047 s
on, with matching record/submit/thread and draw totals. Five synthetic tests
cover cumulative-vs-interval accounting, truncation, restart boundaries and
non-additive cache occupancy gauges and GPU-queue/CPU separation.

## Live resolution experiment and newly exposed index-cache pressure

Original config is retained byte-for-byte at `config-before-resolution.txt`.
A variant changing only `rscale=1.0000` to `rscale=0.7500` was uploaded and
read back identically as `config-resolution075-verified.txt`. The user restarted,
loaded the save, walked to the horizon and confirmed arrival. After a 30-second
hold, `resolution075.log` was fetched. Startup explicitly confirms rscale=0.75,
0.0.102, the same clocks and fastfs=2. Fourteen complete intervals wholly in
the final 30-second bound are retained: watchdog 109,254–137,299 ms, 370
pictures / 28.045 s = **13.193 FPS**, interval range 12.97–13.48.

The original config was then uploaded and compared byte-for-byte with the
download `config-restored-resolution.txt`. SHA-256 is
`849f42396b7730b80a1802f35023b7810d447624f08e3958f71a1df048db9382`.
The user restarted and returned to the heavy view. The confirmation log is
`resolution100-confirm.log`; it has no non-default rscale startup override.
Watchdog 123,296–151,341 ms contains 378 pictures / 28.045 s = **13.478 FPS**.
There are 622.65 backend draws and 54,393 source triangles/picture. Graphics
CPU is 69.077 ms/picture, recording 30.981 and submission 35.140. The cache
returns to about 3.6 MiB at the final report and 4096 entries, with only 0.41
shared no-room events and 55.74 widened lists/picture. Its occupancy varies
within the selected window, reaching 8191 KiB before reclamation.

Thus the A/B/A sequence is 14.344 → 13.193 → 13.478 FPS. Both original-scale
runs exceed the 0.75 result, but baseline drift and the very different index
cache state prevent claiming a causal resolution regression or measuring
fragment cost from this sequence. It provides **no observed FPS benefit** for
reducing resolution in this horizon workload. No quality reduction should be
adopted from this test alone.

A separate final capture used the original config plus only gputime=1.
Its readback matched `config-gputime.txt`. The user restarted, explicitly marked
save-loaded and horizon-arrival events, and held the heavy view for collection.
Results and final restoration are recorded below.

### Why this is not an isolated GPU pixel-cost result

| Metric | Original-scale later window | 0.75 window |
| --- | ---: | ---: |
| FPS | 14.344 | 13.193 |
| Native triangles/picture | 53,810 | 54,176 |
| Backend draws/picture | 619.00 | 617.57 |
| Graphics CPU ms/picture | 65.940 | 75.462 |
| Recording ms/picture | 29.367 | 39.692 |
| Submission ms/picture | 34.021 | 36.157 |
| Vertex ring copy KiB/picture | 149.66 | 675.63 |
| Index lists widened/picture | 57.25 | 1,630.68 |
| Shared index-cache no-room events/picture | 7.41 | 255.78 |
| Map operations/picture | 215.39 | 212.55 |
| Kept-list hits/picture | 209.84 | 79.81 |
| Index-cache resident KiB, range | 2,516–2,542 | 8,192–8,192 |
| Index-cache entry count, range | 4,096–4,096 | 2,075–2,075 |

Both conditions have similar geometry/draw counts and zero stationary texture
decodes, but their index-cache state is materially different. The low-resolution
run reconstructs many more index lists and copies about 4.5 times the vertex
ring bytes per picture. The counter called `vertex copy` includes the frame
ring content, including widened indices; this does not mean the mesh itself
has 4.5 times as many vertices. The shared no-room counter is incremented by
multiple producers; do not label all failures as map-list allocations.

This is evidence of repeated CPU reconstruction and index-cache pressure,
not proof that reducing pixel resolution is inherently slower or that the GPU
has unlimited headroom. Different approach history, cached list composition,
animation/entry variants and allocation order must be controlled or recorded.
The full launch's cold-cache/load data must remain outside steady timing.

### Allocation-policy source inspection

`host/port/cmdbuf.c` defines JC_ENTRIES=4096, a 2 MiB CPU metadata/record ring,
and GPU index storage set by natjcmb (8 MiB here). Kind 0 map lists, kind 1
joined renderer-B replay lists and kind 2 renderer-B chain lists share the
allocation mechanism. Allocation uses rings in allocation order, not a fully
associative LRU. `jc_alloc` tries to reclaim the oldest entry when bytes,
contiguous ring space or entry count are unavailable. `jc_free_oldest` first
unmaps it, then refuses reclamation if fewer than JC_KEEP=4 render frames
have passed since its last use. Later safe entries cannot simply be reclaimed
past that live oldest allocation in this FIFO layout.

This can cause head-of-line allocation blocking and is a concrete candidate
for scene/history sensitivity. The current log does not identify whether a
particular failure was due to GPU bytes, CPU bytes, entry capacity, contiguous
space or the in-flight guard. The 0.75 GPU pool is full; the original-scale
run instead reaches the 4096-entry ceiling at much lower byte usage. A single
"increase GPU cache size" intervention therefore cannot address all observed
resource limits.

The next cache diagnostic should report failure reason, oldest-entry age and
kind, live/in-flight occupancy, per-kind byte/entry totals, allocation-size
distribution, hit rate and index bytes rebuilt. Then compare a larger byte
budget independently of entry capacity and test admission/partition/reclamation
policies. Preserve GPU fence/lifetime rules. Do not remove JC_KEEP or recycle
an in-flight index list merely to make the benchmark faster.

This new finding elevates shared index-cache policy and reconstruction cost
alongside early culling/HLOD and target dependency reduction. It is a stronger
next investigation than another small matrix or per-triangle arithmetic change.

## Final dynamic route with isolated GPU-queue polling

User messages mark the route boundaries. Host UTC timestamps and last complete
watchdog records are stored in `gputime-route-markers.json`:

| Event | Host UTC | Last complete watchdog / game frame / shown |
| --- | --- | --- |
| Save loaded / route start | 22:57:43 | 67,194 ms / 3,393 / 3,233 |
| Arrived at heavy horizon | 22:58:38 | 123,284 ms / 5,737 / 4,404 |

These are coarse FTP snapshot alignments. They do not timestamp the exact
player input or provide a camera trace. `gputime-route-start.log`,
`gputime-horizon-arrival.log` and `gputime-route-final.log` preserve the launch
and subsequent growth. Start/arrival snapshots can perturb nearby intervals;
the selected route excludes boundary-adjacent reports, and the stationary
selection starts well after the arrival transfer.

The route uses 24 complete intervals from 71,200–119,278 ms, 1,039 pictures in
48.078 s. The horizon uses 14 complete intervals from 151,329–179,375 ms, 372
pictures in 28.046 s. A 30-second trailing bound retains 14 full ~2-second
reports rather than claiming a partial report makes a full 30-second sample.

| Measurement | Marked route, conservative bounds | Stationary horizon |
| --- | ---: | ---: |
| Presented pictures/s | 21.611 | 13.264 |
| Interval FPS range | 12.97–31.45 | 12.97–13.48 |
| Approx. queued GPU work / wall time | 35.743 / 48.078 s | 18.761 / 28.046 s |
| Approx. GPU queue occupancy | 74.34% | **66.89%** |
| Game-thread CPU / wall time | 83.11% | 82.74% |
| GS-thread CPU / wall time | 60.02% | 63.07% |
| Graphics-thread CPU / wall time | 82.54% | **99.22%** |
| Graphics CPU ms/picture | 38.194 | 74.804 |
| Recording ms/picture | 16.961 | 39.522 |
| Submission ms/picture | 21.666 | 35.745 |
| Native source triangles/picture | 26,807 | 53,790 |
| Backend draws/picture | 319.94 | 593.73 |
| Shared index-cache no-room events/picture | 52.87 | 245.65 |
| Widened index lists/picture | 420.36 | 1,648.79 |
| Ring-copy KiB/picture | 174.31 | 631.30 |

The stationary index pool again stays at 8192/8192 KiB, this time with 2088
entries and zero new lists made during the selected interval. Kept-list hits
are 91.77/picture against 214.49 map operations/picture. There are zero texture
decodes in that interval. This reproduces the expensive reconstruction regime
at rscale=1: it cannot be dismissed as a cost peculiar to smaller render targets.
The source's shared byte/entry rings and oldest-live-entry guard deserve
reason-level diagnostics and an independent policy/capacity A/B.

The graphics CPU is effectively fully occupied while the outstanding-scene
fence is pending for about two thirds of wall time. This independently agrees
with the earlier 0.0.95 CPU-pressure diagnosis, now on 0.0.102. The GPU has
substantial work and can become the next constraint; the result does not prove
that its vertex, fragment or memory pipeline has 33% spare throughput. Fence
polling measures an outstanding-work predicate at scheduler-dependent samples,
not internal ALU utilization, exclusive per-pass GPU duration or a linear FPS
ceiling. The 50.43 queued ms/picture is likewise not an exclusive GPU shader
time and must not be added to CPU stage times.

The normal restored-scale control was 13.478 FPS with a different cache state;
the diagnostic is 13.264. That is not an isolated estimate of polling overhead.
The route is also observational: any pauses, actions or camera changes before
the arrival message remain inside it. Fixed-input replay or in-game markers
are required for an exact repeatable movement benchmark.

### Final device state and deliverables

`config-final-restored.txt` matches `config-before-resolution.txt` byte for byte,
SHA-256 `849f42396b7730b80a1802f35023b7810d447624f08e3958f71a1df048db9382`.
No executable, save or boot-plugin configuration was replaced. The current
process retains gputime=1 until closed; the next launch uses the restored
normal configuration. No further test condition is left staged.

`capture-manifest.json` records raw file sizes/hashes and final restoration.
`benchmark-comparison.json` collates the selected condition summaries. Each
analyzer run also exports interval CSV data so the route and cache pressure
can be inspected without averaging menus into gameplay. Source changes in this
session are documentation and the offline analyzer/tests only.

The remaining unavailable measurements are native PC/caller samples, bounded
cross-thread per-picture latency and exclusive GPU pass timings. They require
additional validated instrumentation; this audit does not claim they were
measured. The immediate engineering priority supported by the new captures is
to explain shared index-cache allocation failures and eliminate repeated index
construction, while preparing an early cell-culling/HLOD experiment that removes
work before DMA/VIF/GS/recording. Shader or resolution cuts alone did not show
a benefit sufficient to explain or solve the heavy-horizon limit.
