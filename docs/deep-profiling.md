# Optional hardware profiling on retail 3.60

Environment, Wi-Fi tools and compatibility decisions: [Development and debugging](development-debugging.md).
The hardware results below are the English reference; the earlier
[Portuguese report](profiling-vita-360.pt-BR.md) is retained as session history.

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

The base diagnostic keys are off unless requested:

- `pmuprof=1`: thread-local cycles plus selectors 03, 05, 06, 07, 10 and 68
  (data-cache miss, data micro-TLB miss, data read/write, branch misprediction,
  instruction rename). Each of the game, GS-worker and GPU-submit threads owns
  its own PMU bank. This includes native calls; rename is not retired instructions.
- `gpuprof=1`: one bounded GPU work capture, 2,048 requested reads separated by
  requested 5 ms delays. Actual brackets, clocks, errors and observations are
  retained. Export happens after acquisition.
- `profstart=N`: the earliest game frame for that capture, default 600.

From diagnostic 0.0.75, `profmanual=1` adds a launch-token gate so capture can
wait until the user reaches the scene, and `scopeprof=1` measures inclusive
builder/PPP elapsed time. See [manual capture and the 0.0.74 crash fix](profiling-manual-0.0.75.md).

Diagnostic 0.0.95 adds `flowprof=1`, which samples PMU deltas inside nine
overlapping recorder and vitaGL-submission roles. It reports the PMU-read cost
separately and leaves the feature off by default. See the
[graphics-flow design and capture protocol](graphics-flow-deep-profile-0.0.95.md).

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
reproduce the same user-guided route, keep clock settings unchanged and restore the original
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

## Compatibility work and retained modules

The preliminary “KH Profiler Compatibility” VPK (`KHPRF0001`) was installed
and launched by the user. Its reports, followed by the session probe, checked
available imports and original driver/kernel signatures before any provider
was accepted. The original 3.65-oriented tooling was not assumed to work on
3.60 merely because application compatibility plugins were installed.

The libperf SELF-only adaptation excludes four missing ThreadMgr control
exports. Remote-thread and ALL operations return an argument error; each of
the game, GS-worker and submit threads configures its own PMU bank. In the
standalone test each application core counted 1,024 software events before
yielding and 11,264 after ten yield/work batches. Cycle and cache-miss counts
also responded; that is workload validation, not proof for every selector.

For the GPU adaptation, the first 54,472 implementation bytes were compared
against the supplied 3.65 TOOL ELF after normalizing the identified segment
pointer, stack-guard and Thumb MOVT relocation differences. The implementation
matched within that checked region; import trampolines and metadata were
outside the comparison. The accepted driver fingerprint is `0x4069f83b`.
All signature, bounds and hook-ownership guards remain in place. This result
applies to the tested driver and does not justify accepting arbitrary firmware.

The GPU standalone validation included eight successful transfer sessions,
7,446 rendering-work read attempts (7,444 successful, two transient busy
returns), and idle/heavy/bursty timer phases. At observed 111 MHz, median
timer rates were about 6.92044 ticks/us. The KH capture observed approximately
double that rate at 222 MHz. The 16 GPU host tests also passed. Per-draw
shader attribution remains unverified for this firmware.

Stable copied build artifacts are under `build/profilers/fw360/`:

- `libperf/libperf.skprx`: session-resident kernel provider.
- `libperf/user/libperf.suprx`: user API module; keep it loaded while measured
  threads still use it.
- `libperf/user/user_stubs/libScePerf_stub_weak.a`: matching CPU imports.
- `gpu/psp2_gpuprof.skprx` and `gpu/stubs/libpsp2_gpuprof_stub_weak.a`: matching
  GPU provider and imports.

These are local generated binaries, not tracked source. A diagnostic package
contains its matching providers and user module; retain their exact hashes
alongside the executable. The normal 0.0.71–0.0.73 optimization builds use the
ordinary path without diagnostic imports.

The libperf kernel hot-unload returned `0x8002d002`; a later probe still found
the injections. Cleanup therefore used a reboot. The final restoration record
verified the original game executable/configuration, both original CPU gate
signatures, all 14 checked GPU sites, continued Wi-Fi access, and absence of
the profiling providers from boot configuration. Do not treat an empty output
parameter as successful unload when the syscall reported failure.
