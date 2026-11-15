# Destiny Islands 0.0.105: first same-build cache-policy pair

On 2026-11-12 the user confirmed the same heavy scene after restarting and
loading the save. Startup verified 0.0.105/vitaGL, `natjcsplit=0`, 8192 entries,
8 MiB GPU index storage, clocks ARM/bus/GPU/crossbar 444/222/222/166 MHz,
`jcdiag=0` and `presenttrace=0`. Device configuration matched the staged control
exactly, retaining `rscale=1.0000` and all other options.

## Measurement and first comparison

The user was asked to keep character and camera stationary. Boundary FTP reads
bracketed a quiet period with no device polling. The existing hardware-audit
analyzer selected complete intervals starting at least 4000 ms after the last
initial watchdog timestamp and ending at least 4000 ms before the last final
watchdog timestamp: requested bounds 113274–171380 ms; actual selected interval
113281–171374 ms. There are 29 complete intervals, 781 pictures, 58.093 seconds,
and zero disc reads. Cadence is **13.44396 pictures/s**. Two-second window rates
range from 12.9805 to 13.4798/s; they are not individual-frame percentiles.

| Metric | Split, first run | Shared, first run |
| --- | ---: | ---: |
| Picture cadence /s | 13.51258 | 13.44396 |
| Graphics CPU ms/picture | 67.645 | 68.181 |
| Graphics CPU occupancy | 91.41% | 91.66% |
| Recording elapsed ms/picture | 30.024 | 30.442 |
| Submission elapsed ms/picture | 34.401 | 34.575 |
| Game CPU ms/picture | 62.971 | 63.252 |
| GS CPU ms/picture | 47.852 | 48.337 |
| Native runs/picture | 2571.628 | 2566.392 |
| Index lists widened/picture | 49.038 | 47.844 |
| Vertex copy KiB/picture | 222.975 | 223.711 |
| Map ops / cache hits | 167218 / 167218 | 165738 / 165286 |
| Map lists made / no-room events | 0 / 0 | 78 / 539 |
| Chain lists written / no-room events | 4786 / 3585 | 7430 / 3365 |
| Resident entries | 4932–5367 | 2274–8192 |
| Resident GPU index KiB | 6344–7032 | 7169–8192 |

Both modes reported zero stale map entries and zero chain lists found taken
back. Chain counters are summed from the 29 selected `natbjk` lines. Totals
cover slightly different picture counts; use per-picture costs for throughput
comparisons. CPU scopes overlap; these are not exclusive GPU execution times.
The prior result is documented in [the split control](destiny-islands-first-control-0.0.105.md).

## Decision

The observed split advantage is only **0.5104%**. One manual window per mode
cannot establish a repeatable improvement, regression, or equivalence. Camera
alignment, approach and cache history remain confounders. No per-picture
p95/p99 measurement exists with `presenttrace=0`; no visual-correctness result
was supplied by the user in this capture.

Map reuse is more stable in this split sample, but both modes now show similar
index widening and vertex-copy volume. Therefore the large reduction relative
to historical 0.0.104 cannot be attributed to cache partitioning from these
observations. Both 0.0.105 modes also include the ring accounting correction.
The shared allocator reaches the entry limit by the end, with bytes falling
below their maximum; diagnostics are required to assign exact failure reasons.

Continue the prescribed alternating repeated controls (at least three per
condition), then matched diagnostic captures. This first pair does not pass the
performance acceptance gate and does not justify claiming progress to 30 FPS.
P2 remains the structural follow-up after recording the policy decision.

## Staged next run and artifacts

After the window, the device configuration was downloaded and verified against
the previously staged shared configuration. Only `natjcsplit=0` was changed to
`natjcsplit=1`; upload and download byte comparison passed. This prepares the
second split control. The running process remains shared until the user fully
closes/reopens the game. No executable or save was changed, and no remote
restart was issued. The original configuration remains in
`build/reports/benchmark-0.0.105-first-control/config-original.txt` for restoration
at the end of the campaign.

Artifacts are in `build/reports/benchmark-0.0.105-shared-control/`: initial/final
logs, analysis script, bounds, analyzer JSON/CSV, chain totals, configurations
and SHA-256 manifest. Final log SHA-256:
`bca918c27286ed9e83a0f2b10ef5deefe7e59825092c0feb899b1833fcc574cc`.
