# Destiny Islands 0.0.105: second shared-cache control

On 2026-11-12 the user confirmed loading the heavy scene. Startup verified
0.0.105/vitaGL, `natjcsplit=0`, 8192 entries, an 8 MiB GPU index budget,
ARM/bus/GPU/crossbar clocks 444/222/222/166 MHz, `jcdiag=0 presenttrace=0`.
The downloaded device configuration matched the prior staged file exactly,
including `rscale=1.0000`.

## Measurement

The user was instructed to keep character and camera stationary. Boundary FTP
reads bracketed a quiet period without device polling. The same complete-report
selection and 4000 ms boundary exclusions were applied. Requested bounds were
199379–259490 ms; selected bounds were 199386–259484 ms.

30 complete intervals contain 805 pictures in 60.098 seconds:
**13.39479 pictures/s**. There were zero disc reads. Approximately two-second
window rates range from 12.9741 to 13.4798/s; these are not individual-frame
time percentiles. For duration sensitivity, the first 29 intervals alone yield
778 pictures in 58.094 seconds, or 13.39209/s. This separate check is not an
independent repetition and does not replace the full-window result.

| Metric | Second shared run |
| --- | ---: |
| Graphics CPU ms/picture | 71.365 |
| Graphics CPU occupancy | 95.59% |
| Recording elapsed ms/picture | 31.922 |
| Submission elapsed ms/picture | 35.516 |
| Game CPU ms/picture | 63.298 |
| GS CPU ms/picture | 48.714 |
| Native runs/picture | 2614.080 |
| Draw API calls/picture | 632.514 |
| Palette readback calls/picture | 18.000 |
| Index lists widened/picture | 55.313 |
| Vertex copy KiB/picture | 225.529 |
| Map operations / hits | 178205 / 177253 |
| Map lists made / stale / no-room events | 129 / 0 / 1232 |
| Chain lists written / taken back / no-room events | 7916 / 0 / 2944 |
| Resident entries | 2450–8192 |
| Resident GPU index KiB | 6422–8191 of 8192 |

Chain counters are summed from the 30 selected `natbjk` lines. Exact allocation
failure reasons remain unavailable with diagnostics off. CPU thread times
overlap and cannot be summed as frame latency; submission is a CPU scope,
not exclusive GPU execution.

## Interpretation

| Condition | Run 1 FPS | Run 2 FPS | Run 3 |
| --- | ---: | ---: | --- |
| Split | 13.51258 | 13.50909 | Pending |
| Shared | 13.44396 | 13.39479 | Pending |

The second shared sample contains more work per picture than the first:
632.514 versus 588.133 draw API calls (about 7.55% more), 18 versus 16 palette
readbacks and 2614.080 versus 2566.392 native runs. Camera/scene alignment,
animation and cache state are potential contributors, not verified causes.
The difference in workload weakens causal comparison; do not attribute the
lower cadence or higher CPU cost solely to the cache policy or pool size.

No substantial FPS gain, equivalence, or 30 FPS result is established. Complete
the planned third alternating pair with the same position/camera, record this
workload mismatch in the final interpretation, then use matched diagnostics to
investigate remaining pressure. More repetition alone does not eliminate scene
mismatch. No per-frame p95/p99 or user-confirmed visual validation was obtained.
See the [second split control](destiny-islands-split-control-2-0.0.105.md).

## Next run and artifacts

After measurement, the current configuration was downloaded and verified against
the previous readback. Only `natjcsplit=0` was changed to `natjcsplit=1`.
Upload/readback byte comparison passed. The next user restart will select split
mode for its third control; the running process remains shared. No executable
or save was changed, and no remote restart was issued. The original configuration
remains at `build/reports/benchmark-0.0.105-first-control/config-original.txt`
for restoration at the end of the campaign.

Artifacts: `build/reports/benchmark-0.0.105-shared-control-2/`, with boundary logs,
analysis script, JSON/CSV, chain counters, duration sensitivity check, configs,
bounds and SHA-256 manifest. Final log SHA-256:
`4b4d3bdb4b7a9ce269d448a784c987e09ec3449ebefb06558bfd31e3caba91cc`.
