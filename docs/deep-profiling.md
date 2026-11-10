# Optional hardware profiling on retail 3.60

Hardware results in Portuguese: [Profiling do KH no Vita 3.60](profiling-vita-360.pt-BR.md).

This adds measurement only, before the PPP and texture-cache roadmap changes.
Regular builds do not link the providers or invoke the measurement code.

## Build

Build the sibling libperf checkout with `LIBPERF_SELF_ONLY=ON` and the GPU
profiler with `GPUPROF_ENABLE_FW360_PROFILE=ON`. Both are experimental profiles
validated on the user's particular 3.60 console; keep their signature guards.
Then provide these variables to the existing versioned build script:

```
KH1_DEEP_PROFILE=1
KH1_LIBPERF_ROOT=/path/to/libperf
KH1_LIBPERF_BUILD=/path/to/libperf/build
KH1_GPUPROF_ROOT=/path/to/psp2-cex-gpues4-prof
KH1_GPUPROF_BUILD=/path/to/psp2-cex-gpues4-prof/build
```

The diagnostic VPK includes both kernel modules and `libperf.suprx`. Generated
packages remain under `build/VPK/`; preserve the matching unstripped ELF and
the provider hashes with each run. The regular build path stays independent
of these tools.

## Session prerequisites

Load the matching kernel providers through the installed diagnostic launcher
**before** launching KH. Confirm the loader's result for each provider; an
already-loaded result is acceptable only when the running build is known.
The kernel providers are session-resident. Reboot removes them; no boot config
entries are required. A failed hot-unload must never be reported as successful.
Do not unload a provider while an importing process exists.

The game configuration has three diagnostic keys, all off unless requested:

- `pmuprof=1`: thread-local cycles plus selectors 03, 05, 06, 07, 10 and 68
  (data-cache miss, data micro-TLB miss, data read/write, branch misprediction,
  instruction rename). Each of the game, GS-worker and GPU-submit threads owns
  its own PMU bank. This includes native calls; rename is not retired instructions.
- `gpuprof=1`: one bounded GPU work capture, 2,048 requested reads separated by
  requested 5 ms delays. Actual brackets, clocks, errors and observations are
  retained. Export happens after acquisition.
- `profstart=N`: the earliest game frame for that capture, default 600.

CPU rows appear in `kh1.log` at the watchdog cadence. They use actual snapshot
spans and unsigned deltas; stale or >=4 s intervals are omitted. GPU output is
`gpu-profile.csv`. A missing footer means an incomplete export, not a success.
The analyzer also requires a completed-export marker in the supplied game log;
keep files from the same run so an older CSV cannot mask a failed capture.

```
python3 tools/vita/analyze_deep_profile.py RUN/kh1.log \
  --gpu RUN/gpu-profile.csv --min-frame START --max-frame END
```

GPU results describe sampled application-associated fragment activity, not
utilization, per-draw times or a shader ranking. CPU output is by thread, not
automatic function or call-stack attribution. Retain existing PPP, DMA, texture,
thread-wait and fillstat telemetry to narrow the hot paths.

## Baseline and overhead

Future gameplay measurements are user-guided. The user controls the game;
coordinate the capture window without starting another scripted route.

Use the same diagnostic executable and kernel providers for collection-off
and collection-on runs. Preserve the user's configuration, eboot and logs,
script the same route, keep clock settings unchanged and restore the original
files afterwards. Confirm the scene and frame range from the resulting log;
do not compare a loading screen with gameplay. Measure instrumentation overhead
before interpreting a frame-rate difference as an optimization.

The standalone checks passed before integration: exact CPU software-event
counts across ten yields on cores 0-2; GPU transfer checks; rendering work reads;
timer calibration consistent with the existing reference; 16 GPU host tests.

## First KH hardware capture

Diagnostic 0.0.70 ran the PT-BR 0.0.68 route with collection enabled to frame
9,000. The saved door image requested the Destiny Islands entrance at frame
4,891, as in the original-build reference. All three measured CPU threads
initialized successfully and produced 22 watchdog windows in frames 6,500-8,900.
GPU export retained all 2,048 attempts: 2,046 valid reads and two transient
`0xbffffffe` returns. Median acquisition cost was 72 us; the timer rate at
observed 222 MHz was approximately 13.84060 ticks/us.

The scene has a stationary player. Median presented-picture rate was about
27/s in both the original 0.0.68 reference and the instrumented capture.
This does not reproduce the effect-heavy scenario or establish zero collection
overhead; compare collection-off on the identical executable separately.
Per-draw shader attribution and statistical call stacks remain outside this
integration. Keep raw logs, captures, provider hashes and the matching ELF.

The subsequent 0.0.70 collection-off run completed the same route to frame
9,000 with the same executable and resident providers. In the selected range,
both on and off had median 26.973 presented pictures/s across 21 windows
(observed range 26.960-27.473). This establishes no visible difference at this
measurement resolution in this scene, not zero overhead in other workloads.
The original 0.0.68 eboot and user configuration were restored with exact
readback checks. Reboot is used to clear session-resident providers.

Provider source revisions: libperf `5e98d02` with SELF-only mode; GPU profiler
`8249ebe` with the opt-in 3.60 profile. No provider is added to the boot config.
