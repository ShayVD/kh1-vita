# Destiny Islands performance plan after main integration

## Current follow-up

The [first 0.0.103 diagnostic](destiny-islands-diagnostic-0.0.103.md) now isolates
4096-entry-table exhaustion, with no byte-capacity failures in its stationary
window, and records individual CPU presentation interval percentiles. Prioritize
a controlled entry-capacity/policy experiment; enlarging GPU bytes alone does
not address the limiting resource in that capture. Exclusive GPU-pass timing
and statistical native caller samples remain separate outstanding measurements.

The merged 0.0.102 baseline and same-build primbulk comparison are now recorded
in [the 0.0.102 report](destiny-islands-heavy-view-0.0.102.md). The consolidated
[hardware audit](hardware-performance-audit-2026-11-11.md) adds a live approach
and stationary-horizon benchmark, maps hardware responsibilities to source,
reviews the prior optimization evidence and defines early culling/LOD tests.
The pre-measurement statements below describe the original planning state;
they are not the current status of merged-build hardware validation.

## Evidence and integration

The pre-merge scene remains near 12.4–13 presented pictures/s. Graphics-thread
CPU time is close to a whole watchdog interval. This is CPU time on the
graphics thread, not elapsed GPU execution time. Zero explicit GPU waits does
not prove the GPU is idle: CPU submission can hide GPU work.

The 0.0.101 extension materializes about 200 lists per two-second interval,
copies about 43 KiB, and joins every materialized list. This is roughly eight
extensions per picture, much less than the state-compatible candidate count.
Matrix ranges and vertex span still reject candidates. A same-build on/off
comparison is required before attributing a timing benefit.

Main adds bulk primitive recording, shader fast paths and other changes. The
merge preserves prepared batch keys, primitive preparation and flow-profile
wrappers while integrating bulk recording. The command-buffer suite passes
90 checks. The merged executable has not yet been measured on hardware.
See gpu-fill.md for the incoming shader analysis; its different captures are
hypotheses for this scene, not direct comparisons with our measurements.

## Capture contract

Use one save, exact player position, camera direction, field of view, language,
clocks, render resolution and warm shader cache. Record all configuration and
source/submodule revisions. The user positions the scene and starts each run.
Take three 30-second windows per condition, alternating A/B order. Fetch logs
after each window. Record presented pictures separately from game frames.
Report median, p95 and p99 frame latency, plus variation between repeats.

First establish the merged baseline with intrusive profiling disabled. Then
compare natjcext=0/1, primbulk=0/1 and fastfs variants independently. Check
geometry, alpha-test edges, fog, palettes and transparency for every variant.
Do not compare an old executable with several simultaneous new optimizations
and attribute its difference to one feature.

## Measurements needed

| Hypothesis | Experiment | Evidence that supports it |
| --- | --- | --- |
| Pixel/shader cost | Lower internal resolution with identical geometry; compare exact and fast shaders | GPU duration falls with pixel count, CPU recording remains similar |
| Geometry/translation cost | Same position, broad versus ground-facing camera; count visible cells, runs, vertices and triangles | CPU stage time follows geometry or packet count |
| Texture/assets | Count decode/hash/upload bytes and time, cache misses/evictions, texture and palette identities | Costs concentrate in decoding, residency churn or uploads |
| vitaGL CPU work | Sample graphics-thread PCs and callers inside draw/state/uniform submission | Samples concentrate in vitaGL validation, allocation, shader or buffer handling |
| Decomp/game work | Sample game and GS threads with caller context | Samples concentrate in translated game functions, DMA walks or GS/VU parsing |
| Synchronization | Timestamp enqueue, dequeue, submission and completion with queue depth | Long idle or blocked spans and producer starvation explain wall time |
| GPU execution | Separate GPU timing capture by pass | GPU execution, rather than CPU submission, consumes the frame budget |

## Frame timeline and attribution

Add bounded, opt-in binary capture for a small number of frames. Assign a
monotonic picture ID across game, GS, recorder and submit queues. Record
enqueue/dequeue, CPU stage begin/end, GPU submission and completion, queue
depth, thread/core and dropped trace events. Preserve timestamp units and clock
domain. Export after capture, outside the measured interval.

Do not print every call during gameplay. Full execution logging changes the
workload and produces misleading bottlenecks. Use aggregate counters for every
frame and statistical PC sampling with caller context for CPU attribution.
Use the exact linked ELF and runtime image base for symbolization. Investigate
inlined/translated code and unresolved samples before ranking functions.

Within recording, separate matrix folding, vertex conversion, joins, new
commands, pass construction and command expansion. Within submission, separate
state validation, uniforms, buffer copies, draws, transfers and scene changes.
Nested scopes must carry parent IDs: inclusive times cannot be added together.
Fix the documented low-bit sampling alias before reusing flowprof estimates;
use independent high-bit sampling and report probe overhead and sample counts.

For assets, label draws by geometry/program, texture/palette and render pass.
Collect top contributors by calls, vertices, triangles, copied bytes and CPU
time. GPU attribution should use pass batches first; timing every tiny draw
can distort the result. Bounding-box fill is an estimate, not measured shaded
fragments. Retain culling and transparency order when testing asset changes.

## Execution order and decisions

1. Validate merged bulk and prepared-key paths with host parity tests, then
   create a versioned VPK using the user's build workflow.
2. Capture the normal merged baseline and independent feature A/Bs.
3. Run resolution sensitivity and a separate GPU-duration capture. This
   distinguishes pixel pressure from CPU translation/submission first.
4. Capture CPU PC/caller samples on game, GS and graphics threads; use a
   separate instrumentation-control run of the same diagnostic executable.
5. Add the bounded cross-thread timeline only where queue/wait attribution
   remains ambiguous. Add per-material attribution if asset cost remains a
   plausible dominant cause.
6. Optimize the dominant measured stage and repeat the baseline protocol.

At present there is no evidence that asset size alone causes the slowdown, no
proof of a vitaGL internal-thread issue, and no basis to blame decomp as a
whole. The PS2 packet renderer is reconstructed on ARM before vitaGL submits
GPU work; redundant state and translation can dominate even with modest
geometry. The experiments above discriminate those causes before another
draw-joining change is selected.
