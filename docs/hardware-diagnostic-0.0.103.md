# 0.0.103: index allocation diagnosis and bounded presentation cadence

Hardware follow-up: the user completed the build and installed 0.0.103. The
first validated manual capture and its measured allocator/cadence results are
recorded in [the hardware result](destiny-islands-diagnostic-0.0.103.md).

## Purpose and exact scope

The [hardware audit](hardware-performance-audit-2026-11-11.md) found a full
8 MiB shared index cache, high no-room counts and repeated index widening in
the heavy horizon. 0.0.103 adds instrumentation to identify allocation pressure
and collect individual CPU presentation intervals. It does not change cache
admission, eviction, GPU lifetime guards, draw distance, geometry or shaders.

| Measurement | 0.0.103 support |
| --- | --- |
| Cache allocation failure by resource and producer | new opt-in jcdiag counters |
| CPU presentation interval p50/p95/p99 | new bounded manual capture and offline analyzer |
| Recording, submission, transfers, scene operations | existing watchdog timers and counters retained |
| Culling/HLOD benefit | no prototype in this build; existing geometry counters remain |
| Exclusive GPU time per pass | not implemented; current vitaGL path provides no validated elapsed-time query |
| Statistical native PC samples and complete caller stacks | not implemented; SELF PMU counts are not a stack sampler |
| Physical scanout or input-to-display latency | not measured by CPU swap-return timestamps |

Both new features default **off**. They need no additional kernel or user
profiling providers. Enabling diagnostics is not a performance optimization.
The optional deep-profile selector is also corrected to use high LCG bits;
rebuilding that optional profiler does not turn its scopes into caller stacks
or exact exclusive GPU durations. Existing scope nesting/overhead limits apply.

## User build and install

No game or VPK build was run by the agent. The user builds and installs:

```sh
cd "/Users/galetech/Documents/KH 1 - PS VITA/KH-Vita"
export VITASDK="$HOME/vitasdk"
export PATH="$VITASDK/bin:$PATH"
make deps
KH1_DEEP_PROFILE=0 make vpk PY=/opt/homebrew/bin/python3.12 LANG=ptbr RELEASE=0.0.103
```

The expected package is `build/VPK/KH-Vita-0.0.103.vpk`. The archive helper
uses Python 3.11 or later. On this Mac, `/usr/bin/python3` is Python 3.9.6;
the verified Homebrew interpreter is `/opt/homebrew/bin/python3.12`. The `PY`
argument selects it for the helper and its `sys.executable` subprocesses.
After a successful `make deps`, retry only the VPK command if the old Python
was selected; rebuilding vitaGL is unnecessary for this interpreter error.

The archive helper
refuses to overwrite an existing version. Keep the matching archived ELF,
manifest and log. A successful local syntax check is not a completed build,
link, package check or hardware validation. The user installs through VitaShell
and confirms installation before device configuration is changed for this build.

## Diagnostic configuration

Merge `config/hardware-audit.txt` into the user's existing configuration;
preserve ISO, memory-card and quality settings. Do not replace the whole config
with that overlay. Capture settings are:

```ini
jcdiag=1
presenttrace=1
pmuprof=0
gpuprof=0
flowprof=0
scopeprof=0
gputime=0
```

Use the same executable with jcdiag=0 and presenttrace=0 for the instrumentation
control. Run gputime separately. Preserve the original config and verify every
remote readback. No new configuration was staged on the device during this
implementation session.

## Cache diagnosis

`jcdiag=1` adds one interval line for each allocation producer:

- kind 0: map-operation joined lists (natjc);
- kind 1: joined renderer-B replay lists (natjcb);
- kind 2: renderer-B chain index lists (natbjk).

Each line supplies allocation attempts, successes and failures, followed by
non-exclusive failure reasons:

- gpu-cap: insufficient total free GPU-index ring bytes;
- gpu-span: enough total free bytes, but no contiguous GPU-index span;
- cpu-cap/cpu-span: corresponding CPU-record ring conditions, in qwords;
- entries: shared 4096-entry table is full;
- gpu-oversize/cpu-oversize: request exceeds that ring's complete capacity.

The `blocked-by=A/B/C` counts identify the oldest in-flight allocation kind
that prevented reclamation, separated by the requesting producer. The age
guard remains JC_KEEP=4 render frames. Resident GPU bytes, CPU qwords and entry
counts are current gauges by kind, not values to sum over watchdog intervals.
GPU occupancy charges include ring-end padding assigned to an allocation.

A final line gives the last failed request sizes and oldest-entry kind/age.
An unknown oldest entry is represented by 4294967295. Individual fields are
atomic, but the entire snapshot is not simultaneous; events near the report
boundary can fall into adjacent reports. Failure reasons overlap and must not
be added as if they were exclusive categories. There is still no allocation
size histogram, per-material attribution or memory-controller bandwidth counter.

Counters observe the existing allocator and its existing unmap-before-age-test
behavior. They do not bypass in-flight checks or choose a different victim.
The normal allocator path retains the same resource/age decisions.

## Bounded presentation capture

`presenttrace=1` prints a launch-specific PID/nonce token. It records no samples
until a valid `ux0:data/kh1/present-start.req` is consumed by the watchdog.
The next new game-picture presentation starts collection. Request contents are
exactly the token, generated from that launch's log:

```sh
python3 scripts/present_trace_request.py RUN/kh1.log \
  --output RUN/present-start.req
VITA_IP=192.168.1.30 python3 -I tools/vita/hw_ftp.py \
  put RUN/present-start.req ux0:data/kh1/present-start.req
```

The agent handles these agreed measurement triggers after the user reports
"save loaded". The user walks the route and reports horizon arrival, then
holds the camera/character stationary for at least 30 seconds. Stop uses the
same launch token, with a different remote filename:

```sh
VITA_IP=192.168.1.30 python3 -I tools/vita/hw_ftp.py \
  put RUN/present-start.req ux0:data/kh1/present-stop.req
```

Consumption can race the FTP client's post-upload size check. An accepted-token
log marker determines success; do not automatically resend after a missing-file
size result. Reusing a token from another launch is rejected and consumed.
The watchdog checks requests every two seconds. A stop waits for the next new
picture to complete ownership transfer; a frozen/paused game may leave that
stop pending. No unsafe concurrent buffer export is attempted.

The capture stores at most 4096 records (about 96 KiB of static sample storage),
then stops automatically with capacity_stop=1. It never overwrites old samples.
Each record contains a monotonically increasing picture number, the game-frame
counter observed at swap return, a 64-bit process-clock timestamp, interval from
the previous sample and CPU time inside presentation. Redraws without a fresh
game target and movie presentations are excluded. The first interval is zero.

The observed game-frame counter is **not** the source-picture ID propagated
across queues: the game can be ahead of the graphics thread. Frame filters
therefore select an observed phase, not an exact game/GS/GPU latency timeline.
Intervals are unsigned 32-bit microseconds; uninterrupted pauses above about
71 minutes are outside the supported capture and are rejected by the analyzer's
64-bit timestamp consistency check.

There is no per-sample file write or printf. After capture stops, the watchdog
exports `ux0:data/kh1/present-trace.csv`, including PID, nonce, capture sequence,
count and completion footer, then logs the matching export marker. CPU sampling
uses two clock reads per presentation when enabled, and request polling adds
file checks. Neither cost is assumed free. Diagnostic-off control and repeated
same-scene runs are required to quantify perturbation. Static storage/executable
layout also differs from 0.0.102, so use a same-build control.

Download the CSV and log sequentially after completion. Collect them before
starting another capture or relaunching, since the paths are reused.

```sh
python3 scripts/analyze_present_trace.py RUN/present-trace.csv \
  --log RUN/kh1.log --output RUN/presentation-summary.json
```

Optional `--min-frame N --max-frame M` filters by observed game-frame phase.
Both interval endpoints must lie inside the bounds. The analyzer requires the
exact PID/nonce/capture/count completion marker, footer and monotonic timestamp
consistency. Percentiles use nearest rank over individual intervals; they are
CPU swap-return cadence, not GPU-pass time, physical scanout or input latency.
Do not mix the route, steady horizon and capture/export phases in one reported
stationary percentile.

## Validation and remaining hardware work

Local validation completed:

- Existing synthetic command-buffer suite: 90 checks pass on Linux x86/32-bit.
- New allocator test: capacity, contiguous-space fragmentation, in-flight
  retention, delayed reclamation, per-kind occupancy and diagnostic-off behavior.
- Presentation core test: disabled capture, first sample, manual stop, timestamp
  wrap boundary, rearm and automatic bounded stop.
- Presentation analyzer: four tests covering exact percentiles, interval-endpoint
  selection, truncation, mismatched launch/capture and inconsistent timestamps.
- Watchdog analyzer: six tests pass, including overlapping diagnostic reasons
  and non-additive per-producer occupancy.
- Request token test plus high-bit selector phase-coverage check pass.
- Vita ARM syntax checks pass for main.c, display.c and cmdbuf.c; optional
  deep_profile.c also passes with the provider headers.

The first user build/package and console capture have now completed; see the
hardware follow-up above. For subsequent captures, verify startup 0.0.103 and both diagnostic
flags, perform one short start/stop/export smoke capture, then conduct the
marked dynamic route and steady horizon. Confirm footer/log identity and visual
correctness before interpreting the counters. Restore the user's configuration
and verify it after testing; a restart applies restored flags.

Exclusive GPU-pass timing and native PC/caller stacks remain separate tooling
work. The pinned vitaGL source exposes scene fences and draw submission, not a
validated GPU elapsed-time query. The SELF PMU implementation counts per-thread
events, while the investigated stack/Razor tools use a different USB/firmware
workflow that is not established on this 3.60 Wi-Fi setup. This package does
not install firmware modules or substitute CPU wall time for those measurements.
