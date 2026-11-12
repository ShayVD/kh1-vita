# Destiny Islands: implementation kickoff and P1 experiment

Date: 2026-11-11 (America/Sao_Paulo).

## Recovered reference

The requested report was found locally as `docs/destiny-islands-30fps-hardware-roadmap.md` in `/Users/galetech/Documents/KH 1 - PS VITA/KH-Vita`. It was added in commit `e2f77fc` on `feat-vitaGL`, by the accessible chat “Analisar relatórios de Destiny Islands”. Recovery did not require access to the other account.

The report's source baseline is `3e174658f8b9787c0ec75780ca38cfeec3cc283d`. The local repository's origin is `https://github.com/ShayVD/kh1-vita.git`; the pinned rendering dependency is the [KH1 vitaGL fork](https://github.com/ggdrn/vitaGL-KH1), commit `49fd9933251613b82862e174eed9dc7c7ef6eed3`, as recorded in `build/deps/vitagl.json`. These identify the implementation, rather than a hypothetical replacement renderer.

The complete roadmap was read, its immediate cache proposal checked against the allocator, handle consumers, startup configuration, diagnostic report and current build instructions. This kickoff does not claim to independently reproduce every historical capture or audit every cited hardware document.

## Engineering interpretation

The same-build diagnostic-off baseline is 13.5497 pictures/s, approximately 73.802 ms per picture. Thirty pictures/s requires 33.333 ms, roughly 2.21 times the throughput. Game, GS and graphics CPU work overlap; summing their times does not give frame latency. Improving only one stage cannot guarantee the target.

The separate diagnostic-on capture reports 21,580 allocation failures attributed to the 4,096-entry limit, with GPU index storage below half of its 8 MiB budget. Map, replay and renderer-B chains share that table. This justifies a controlled capacity experiment before changing eviction or rebuilding the renderer.

The vendor references checked during this kickoff support avoiding modification of resources still used by the GPU and measuring draw-call granularity: [PowerVR buffer lifetime guidance](https://docs.imgtec.com/starter-guides/powervr-architecture/html/topics/rules/do-not-update-data-buffers-mid-frame.html) and [draw-call size guidance](https://docs.imgtec.com/performance-guides/graphics-recommendations/html/topics/determining-optimal-draw-call-size.html). They do not establish a measured FPS gain for this port.

## Implemented first experiment

- `natjcentries=8192` is the default; `natjcentries=4096` selects the reference condition in the same executable.
- Only those two values are accepted. Capacity changes are rejected after first cache initialization, including after an empty reset, protecting the ring modulus and live handles.
- Entry exhaustion diagnostics, allocation bounds, ring wrap and handle validation use the active limit. Reset clears the entire reserved table.
- GPU index budget, 2 MiB CPU record storage, 4,096 hash buckets, FIFO policy, unmap-before-age behavior and `JC_KEEP=4` remain unchanged.
- The table reserves 524,288 bytes in both conditions, 262,144 bytes more than the former table. This was verified in the Vita ARM object. Same-build A/B therefore does not change static metadata reservation.
- Startup logs record the selected limit, reserved metadata and byte-budget configuration. Intrusive diagnostics remain opt-in.
- The chain consumer stores entry IDs and generations as `u32`; there is no 12-bit handle truncation at that boundary.

Changed implementation: `host/port/cmdbuf.c`, `host/include/platform/cmdbuf.h`, `host/vita/main.c`. Regression coverage: `tests/host/jcdiag_test.c` and `tests/port_selftest.sh`.

## Local verification

- Linux 32-bit command-buffer suite: PASS, 90 checks.
- Linux 32-bit allocator suite: PASS with both 4,096 and 8,192 active entries.
- Native macOS allocator suite: PASS in both conditions.
- Tests cover entry exhaustion while GPU bytes remain available, in-flight blocking, retirement at four frames, stale generations, upper-bound handles, multiple metadata/byte-ring wraps, reset invalidation, rejected capacity changes, byte exhaustion, contiguous fragmentation and diagnostics-off behavior.
- Vita ARM syntax checks: PASS for `main.c` and `cmdbuf.c`; ARM object compilation of `cmdbuf.c`: PASS.
- `git diff --check`: PASS.

No VPK was compiled, installed or uploaded. No new hardware performance result exists. The user explicitly requested to compile the VPK themselves.

## Build command for the user

The already-built vitaGL dependency is unchanged; no dependency rebuild is required for this patch.

```sh
cd "/Users/galetech/Documents/KH 1 - PS VITA/KH-Vita"
export VITASDK="$HOME/vitasdk"
export PATH="$VITASDK/bin:$PATH"
KH1_DEEP_PROFILE=0 make vpk PY=/opt/homebrew/bin/python3.12 LANG=ptbr RELEASE=0.0.104
```

Expected package: `build/VPK/KH-Vita-0.0.104.vpk`. The existing archive helper refuses to overwrite prior versions and preserves symbols and manifests. A full build/link/package check remains for this command.

## Hardware experiment after user installation

The user compiles and installs. FTP is available for subsequent log/configuration work and measurement requests; do not replace application executables remotely.

1. Confirm startup version 0.0.104, selected `natjcentries`, clocks and existing quality settings from a fresh log. Preserve the user's complete configuration before changing only experiment keys.
2. A uses `natjcentries=4096`; B uses `natjcentries=8192`. Restart for every condition. Keep `natjcmb=8`, camera, save, route history, warm-up, language and all other optimization settings identical.
3. Run at least three 30-second stationary windows per condition, alternating A/B, with matching approach and warm-up. Record room, character/camera position, orientation/FOV or matching reference screenshots, exact config and executable hashes. Camera/phase identity is still manual; deterministic replay and full cross-thread picture IDs are not implemented here.
4. Use `jcdiag=1` and `presenttrace=1` for diagnosis, with the existing launch-token start/stop capture protocol. Collect after completion; verify CSV/footer/log identity. Use diagnostic-off runs with both flags zero as separate normal-performance controls.
5. Compare entry/byte/span failures, successful allocations and residency by owner, watchdog CPU time per picture, recording/submission, normal cadence, p50/p95/p99 and repeat variation. Existing gauges are not a per-producer rebuilt-byte histogram; that instrumentation remains P0 follow-up.
6. Check stationary image parity and approach/turn/return, water, palette changes, room transitions, menus and combat. Add a sustained route to expose memory pressure and cache-history effects.
7. Restore and verify the preserved configuration after the comparison; restarting applies startup settings.

Accept the capacity change as a performance improvement only if failures/reconstruction and critical CPU demand fall beyond repeat variation without worse p99, output or memory behavior. If failures disappear without meaningful timing improvement, proceed to P2 instead of assuming more capacity will reach 30 FPS. If pressure remains, inspect byte limits and FIFO ownership before a separate retention-policy experiment. Do not change `natbjk` simultaneously; its off/on comparison is a separate experiment.

## Remaining roadmap, with explicit gates

| Phase | Next concrete task | Decision evidence |
| --- | --- | --- |
| P0 | Complete reproducible manifest/phase identity and rebuilt-byte attribution | Comparable repeated runs; clearly separated diagnostic and control results |
| P1 | User build/install, then capacity A/B; partition storage only if needed | Lower failures and useful end-to-end gain with safe lifetime |
| P2 | Prototype persistent native commands for one static opaque map-cell family | Work avoided before DMA/VIF/GS on multiple stages; semantic parity and fallback |
| P3 | Audit actual early rejection, then test conservative visibility | Rejected translation work without missed geometry/state; HLOD remains a separate quality choice |
| P4 | Trace one target/palette producer-consumer dependency | Proven transfer/pass reduction with correct CPU/GPU consumers |
| P5 | Profile remaining dynamic producers/backend cost | One measured bottleneck improves; no speculative full API rewrite |
| P6 | Reassess GPU limits and representative gameplay | Sustained 30 FPS cadence, bounded memory/queues, correct rendering and audio |

P1 capacity selection is implemented in source; P1 hardware acceptance is pending. P0 is partial. P2–P6 are planned, not implemented. The target is not yet achieved.
