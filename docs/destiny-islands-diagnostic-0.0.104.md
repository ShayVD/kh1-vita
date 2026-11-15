# Destiny Islands 0.0.104: 8192-entry diagnostic capture

Date: 2026-11-11 (America/Sao_Paulo). Source implementation: 8905588.

## Validation and selection

Startup confirmed 0.0.104, natjcentries=8192, 8 MiB index buffer, jcdiag=1, presenttrace=1, clocks ARM/bus/GPU/crossbar 444/222/222/166 MHz. Capture 1, PID 07d82239, nonce 28616267496: start and stop accepted, 1609 samples exported, capacity_stop=0. CSV header/footer and log export identity, monotonic picture IDs, observed frames and timestamp differences passed the existing analyzer. No VPK was built or executable uploaded.

User confirmed arrival at the heavy horizon and was instructed to hold position. Start snapshot ended at runtime 93377 ms. Select complete watchdog intervals whose start is at least 4000 ms later and whose end precedes the final trace sample by at least 4000 ms. Selected runtime 97389–143502 ms: 23 windows, 46.113 seconds. Corresponding observed-game-frame filter 4418–5610 selects 597 presentation intervals totaling 46.032632 seconds. Both interval endpoints are filtered. Frame markers identify a phase, not an exact source-picture timeline across queues. There was no FTP polling during the quiet 40-second wait.

## Results

| Measure | Result |
| --- | ---: |
| Individual presentation cadence | 12.9691 pictures/s |
| Watchdog presentation cadence | 12.9681 pictures/s |
| p50 / p95 / p99 | 77.381 / 79.138 / 83.450 ms |
| Maximum selected interval | 84.682 ms |
| Graphics thread CPU occupancy | 98.79% |
| Index entries | 2080–2634 of 8192 |
| Index buffer occupancy | 8159–8192 KiB of 8192 |

Cadence means CPU swap-return intervals for fresh pictures, not physical scanout or exclusive GPU duration. Thread CPU times overlap.

| Producer | Attempts | Successes | Failures | GPU capacity reasons | Entry-limit reasons |
| --- | ---: | ---: | ---: | ---: | ---: |
| Map | 47475 | 118 | 47357 | 47357 | 0 |
| Replay | 62212 | 51 | 62161 | 62161 | 0 |
| Chain | 26884 | 799 | 26085 | 26085 | 0 |

Total failures: 135603. All report insufficient total free GPU-index ring bytes; CPU capacity/span, GPU span, oversized requests and entry exhaustion are zero in this interval. Failure reasons generally overlap, but no overlap occurred among the resource reasons here.

Of the blocked attempts, 129857 name a chain at the FIFO head, 4749 a map entry, and 997 a replay entry. These sum to the failure count in the selected windows. At the final snapshot, map allocations hold 7126912 GPU bytes, replay 481152, and chains 780416; charges include wrap padding. The owner consuming most bytes is not necessarily the owner blocking oldest-first retirement. Snapshot fields are atomic individually, not as a complete group.

## Decision

This run is GPU-index byte-capacity pressure with in-flight FIFO head blocking, not metadata-entry pressure. The word GPU here describes the index buffer's consumer; it does not establish a GPU execution-time bottleneck. Raising the metadata cap cannot directly solve this observed regime.

Do not yet infer that increasing the cap caused it: approach history is manual and historical 0.0.103 captures had both pressure regimes. The earlier same-build diagnostic-off run reached 13.3695 pictures/s; this single pair does not isolate instrumentation overhead or performance regression. No 30 FPS improvement is demonstrated.

Next, measure 4096 entries with the same 0.0.104 executable and diagnostics, repeating the same approach and camera. Only after paired repeats should the next implementation choose ownership/storage partitioning, admission/transient fallback or repeated-failure suppression. Preserve JC_KEEP=4 and fallback rendering. Increasing byte storage is not a substitute for the lifetime-policy investigation.

## Device state and evidence

The next-launch configuration changes only natjcentries from 8192 to 4096. It was uploaded, downloaded and byte-compared successfully. jcdiag=1 and presenttrace=1 remain enabled. User must close/reopen and reload the save; the currently running process still uses 8192. No restart or application installation was performed remotely.

Original pre-experiment config remains in `build/reports/benchmark-0.0.104-first-control/config-original.txt`. Restore and verify it when the campaign ends; it is intentionally not restored while the comparison is pending.

Raw logs, CSV, exact analysis script, JSON summaries and configuration snapshots are archived in `build/reports/benchmark-0.0.104-8192-diagnostic/`. Full trace SHA-256: ebe9c8762a820709f47e9aef88a1a7f00a0277f379d588a8fbce1f193a5bfb01.
