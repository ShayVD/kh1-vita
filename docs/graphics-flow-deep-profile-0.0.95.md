# Graphics-flow deep diagnostic — 0.0.95

## Purpose

0.0.95 is a separate diagnostic executable for the broad Destiny Islands view
that measured 12.748 presented pictures/s in normal build 0.0.94. It does not
claim an optimization and its frame rate must not be compared directly with a
normal VPK. Its purpose is to locate the CPU work hidden inside the graphics
thread before another implementation is selected.

The fact that Kingdom Hearts was designed for PS2 does not by itself establish
that its current Vita translation is cheap. The original renderer streamed DMA
and VIF packets into the VUs and GS. This port decodes that stream, reconstructs
PS2 state, converts or references vertices, builds a portable command buffer,
expands it into vitaGL calls and finally submits those calls to GXM. The Vita is
technically capable of rendering this scene, but excessive translation, command
count, state churn, memory traffic or synchronization can consume the budget
before the GPU receives equivalent work.

## Questions answered by this build

The diagnostic separates these hypotheses:

1. **Geometry conversion on ARM:** ordinary primitives, strips or native model
   batches spend most cycles in vertex/matrix work.
2. **Memory-system pressure:** data-cache, micro-TLB, read or write events rise
   disproportionately inside a recorder stage.
3. **Command expansion:** converting the portable command list to the vitaGL
   list is expensive even before driver calls are dispatched.
4. **Driver submission:** draw or state-setting calls dominate graphics-thread
   CPU time despite modest triangle counts.
5. **Transfers or synchronization:** uploads, readbacks, blits, scene boundaries,
   fences or target dependencies dominate instead of geometry arithmetic.
6. **Actual GPU saturation:** work remains queued for nearly the whole window;
   this is tested in a separate `gputime` run so its polling thread does not
   contaminate the PMU capture.

## Instrumented flow

`flowprof=1` adds sampled PMU brackets to the GPU-submit thread. Every bracket
records elapsed time and deltas for cycles, data-cache misses, data micro-TLB
misses, data reads, data writes, branch mispredictions and instruction rename.
Keep the current `recthread=0`: a bracket verifies PMU thread ownership before
reading counters, so recorder roles are deliberately not sampled if recording
is moved to a separate, unprofiled thread.

| Role | What it encloses | Sampling divisor |
| --- | --- | ---: |
| `record-prim` | ordinary GS primitive assembly, vertex conversion and command insertion | 512 |
| `record-strip` | strip vertex conversion, triangle selection and insertion | 256 |
| `record-native` | native model folding/conversion and native command insertion | 64 |
| `submit-frame` | the complete vitaGL graphics-thread frame call | 8 |
| `submit-expand` | portable command buffer expansion by `kh1_gxm_frame` | 8 |
| `submit-scene` | scene begin/end, framebuffer/depth setup, flush/fence work | 128 |
| `submit-transfer` | texture/palette/target upload, readback and blit calls | 128 |
| `submit-state` | programs, textures, region and uniform state calls | 1,024 |
| `submit-draw` | draw validation, uniforms, attributes and draw submission | 512 |

Selection uses an independent deterministic LCG for each role. The roles
intentionally overlap: `submit-frame` contains expansion and command dispatch,
for example. They are attribution views and **must not be added together**.

Hardware capture later found that masking the LCG's low bits with a power-of-two
divisor still selects a fixed phase. This can alias with recurring render-frame
work; the impossible `submit-frame` result was rejected. See the
[0.0.95 hardware result and erratum](destiny-islands-graphics-flow-0.0.95.md).
Future diagnostics must select from high random bits or hash the call ID.

Reading seven PMU values can itself perturb a frame. The timestamped cost of
the beginning and ending reads is accumulated as `probe_us`; sampled workload
time is reported separately as `sample_us`. Existing exact wall-time counters
remain the primary source for total contribution by command category. PMU
samples explain the character of that cost; they are not blindly multiplied by
the divisor to invent an exact total.

## Build and package

Build with the validated 3.60 provider copies and keep the normal build path
unchanged:

```sh
KH1_DEEP_PROFILE=1 \
KH1_LIBPERF_ROOT=../toolkit/libperf \
KH1_LIBPERF_BUILD=build/profilers/fw360/libperf \
KH1_GPUPROF_ROOT=../toolkit/psp2-cex-gpues4-prof \
KH1_GPUPROF_BUILD=build/profilers/fw360/gpu \
python3 scripts/build_vpk.py --version 0.0.95 --lang ptbr
```

The VPK embeds `libperf.suprx`, the matching `libperf.skprx`, and the matching
`psp2_gpuprof.skprx`. The user installs the VPK manually. After a reboot, open
the already installed **KH Profiler Compatibility** launcher once to load the
matching session providers, then launch KH. Do not add these providers to the
boot configuration.

## Capture protocol

Keep the character and camera stationary at the same broad Destiny Islands
view. The user decides when the scene is ready and when acquisition starts.
Preserve a complete log from launch so configuration and provider status can be
verified.

### Run A — graphics CPU flow plus GPU work observations

Merge `config/profile-manual.txt` into the current configuration. The essential
keys are:

```ini
pmuprof=1
flowprof=1
scopeprof=1
gpuprof=1
profmanual=1
profstart=0
gputime=0
```

Remain stationary for at least 30 seconds around the accepted manual GPU token.
Collect `kh1.log` and the newly completed `gpu-profile.csv` from the same launch.
The CSV is valid only when it has an `end` footer and the log says that export
completed.

### Run B — GPU-queue occupancy

Use the same VPK, save, position, camera and clocks, but avoid simultaneous PMU
and GPU-work sampling:

```ini
pmuprof=0
flowprof=0
scopeprof=0
gpuprof=0
gputime=1
```

This polling thread lowers performance. Its result is diagnostic: a busy time
near the complete watchdog window supports GPU saturation; materially lower busy
time while the graphics thread is slow supports CPU submission, ordering or
wait overhead.

### Run C — instrumentation control

Use the same diagnostic executable with all six options above set to zero. This
measures the instrumentation tax without changing executable layout or linked
providers. It is the only appropriate FPS control for Run A or B.

## Analysis

```sh
python3 tools/vita/analyze_deep_profile.py RUN/kh1.log \
  --gpu RUN/gpu-profile.csv --min-frame START --max-frame END > RUN/analysis.json
```

The analyzer now emits `graphics_flow` in addition to per-thread CPU and GPU
work summaries. For each role it reports calls, accepted samples, the observed
sample fraction, sampled span time, PMU-read overhead, mean cycles/time and event
rates per million counted cycles.

Interpret the result together with the normal telemetry:

| Observation | Strongest next implementation candidate |
| --- | --- |
| `record-prim`/`record-strip` dominates, high cycles but modest cache events | vectorize/fuse vertex conversion or preserve larger strips |
| recorder roles have high cache/TLB/read pressure | compact/reorder payloads and remove redundant copies/scans |
| `submit-expand` dominates | simplify portable-to-vitaGL expansion and cache expanded state |
| `submit-state` dominates with many state commands | state deduplication and larger command batches |
| `submit-draw` dominates with about 600 backend draws/picture | merge compatible draws and reduce per-draw vitaGL/driver entry cost |
| scene/transfer roles dominate | remove readbacks, target transitions, fence waits or redundant uploads |
| GPU busy is near the whole window | reduce pixels, overdraw, shader work or bandwidth before more ARM work |
| GPU busy is low while submit is slow | prioritize CPU command generation/submission and synchronization |

No single PMU event proves a cause. The decision requires consistent evidence
from flow samples, exact operation timings, draw/triangle counts, waits,
transfers and the separate GPU-occupancy run.

## Generated artifact

The completed PT-BR diagnostic package was produced from source commit
`774560390ac322465449fed56f1ee26bd266dfd0` with all 517 game files compiled,
1,987 objects linked and the native overlays retained.

- `build/VPK/KH-Vita-0.0.95.vpk`: 3,198,776 bytes, SHA-256
  `83990ac363458c5b64729eeabf1fd914a60beb61f12a28c9db90f9e1bb7333c0`.
- `build/symbols/0.0.95/kh1.elf`: 51,643,188 bytes, SHA-256
  `ad86c4942e593cfcd80e6e07f2f1dc5578b2b4e9791aa01ce6d3fff988918d58`.
- Embedded 3.60 providers: `libperf.skprx`
  `243440350e3b9f4224f74442be09f6865383ff6e060f1c8c8a36b94f7e1e8ada`,
  `libperf.suprx`
  `5dd470a1d5876580a25315fbd60996f8dd5871bc1a63be8a4d1df7a997ebc994`,
  and `psp2_gpuprof.skprx`
  `851050a1c0d22154f8e60e66bcdc96085d5191cc860a6778b21247eea1c6aeaf`.

ZIP CRC, required files, SELF magic, title/version, embedded provider names and
the four new flow/report symbols in the archived ELF were checked. Hardware
execution remains the user-guided next step.

