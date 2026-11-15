# Destiny Islands 0.0.105: second split-cache control

On 2026-11-12 the user confirmed loading the heavy scene for the next alternating
control. Startup verified 0.0.105/vitaGL, `natjcsplit=1`, 8192 entries, 8 MiB GPU
index storage, ARM/bus/GPU/crossbar clocks 444/222/222/166 MHz and
`jcdiag=0 presenttrace=0`. The downloaded configuration exactly matched the
previously staged split configuration, including `rscale=1.0000`.

The user was instructed to keep character and camera still. No device polling
occurred during the quiet measurement period. Complete watchdog intervals were
selected with the same 4000 ms exclusion margins after the initial snapshot's
last timestamp and before the final snapshot's last timestamp. Requested bounds:
135284–199402 ms; selected bounds: 135290–199395 ms.

## Result

32 complete intervals contain 866 pictures over 64.105 seconds:
**13.50909 pictures/s**. No disc reads occurred. Approximately two-second window
rates range from 13.4731 to 13.9790/s, not individual-frame percentiles.

| Metric | Second split run |
| --- | ---: |
| Graphics CPU ms/picture | 68.294 |
| Graphics CPU occupancy | 92.26% |
| Recording elapsed ms/picture | 30.715 |
| Submission elapsed ms/picture | 34.536 |
| Game CPU ms/picture | 62.738 |
| GS CPU ms/picture | 48.617 |
| Native runs/picture | 2575.155 |
| Index lists widened/picture | 47.028 |
| Vertex copy KiB/picture | 225.207 |
| Map operations / hits | 184458 / 184458 |
| Map lists made / stale / no-room events | 0 / 0 / 0 |
| Chain lists written / taken back / no-room events | 8192 / 0 / 4628 |
| Total resident entries | 4904–4905 |
| Total GPU index occupancy | 7117–7268 KiB of 8192 KiB |

Chain counters are summed from the 32 selected `natbjk` lines. Resource failure
reasons remain unknown with allocator diagnostics off. Full map reuse does not
mean chain pressure is solved. CPU thread times overlap and must not be added
as frame latency; submission is a CPU scope, not exclusive GPU execution.

## Running comparison

| Condition | Run 1 FPS | Run 2 FPS |
| --- | ---: | ---: |
| Split | 13.51258 | 13.50909 |
| Shared | 13.44396 | Pending |

The split cadence repeats closely. It does not yet establish an advantage over
shared mode: only one shared window exists and the alternating three-per-mode
protocol is incomplete. Camera alignment, approach and allocator history remain
confounders; no visual-correctness confirmation was collected in this turn.

This window is longer than the earlier approximately 58.1-second windows because
boundary collection timing varied. As a duration sensitivity check, the first
29 complete intervals alone contain 785 pictures in 58.095 seconds, or 13.51235/s.
This check is archived separately, does not replace the full-window result, and
is not an independent repetition. No per-frame p95/p99 is available without
presentation tracing. There is still no demonstrated substantial FPS gain or
30 FPS result. See the [first pair](destiny-islands-shared-control-0.0.105.md).

## Next run and evidence

After measurement, the current device configuration was backed up and verified
against the prior readback. Only `natjcsplit=1` was changed to `natjcsplit=0`.
Upload/readback byte comparison passed. The next user restart will select shared
mode for its second control; the current process still uses split mode. No
executable/save was changed and no remote restart was issued. The campaign's
original configuration remains at
`build/reports/benchmark-0.0.105-first-control/config-original.txt` for restoration.

Artifacts: `build/reports/benchmark-0.0.105-split-control-2/`, with boundary logs,
analysis script, JSON/CSV, duration sensitivity check, chain counters, configs,
bounds and SHA-256 manifest. Final log SHA-256:
`6881456b7d3168bf50ffac9b225f4afb68eb36548e948bc297befc22216d21a0`.
