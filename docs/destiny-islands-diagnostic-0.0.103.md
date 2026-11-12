# Destiny Islands 0.0.103: entry pressure and individual presentation cadence

## Result

The first hardware capture of the new diagnostic completed on the user's
firmware 3.60 Vita. In the stationary horizon, **all 21,580 observed allocation
failures were attributed to the 4096-entry limit**, with no GPU/CPU byte-capacity,
contiguous-span or oversized-request failures in the selected interval. The
shared GPU index pool used only 3311–3459 KiB of its 8192 KiB capacity.

Kind-2 renderer-B chain lists occupied 3891 of 4096 entries at the final
selected report, about 95%. Reclamation was blocked by recently used map or
replay entries at the head of the FIFO allocation order. This is an entry-table
and lifetime/reclamation-policy bottleneck in this capture; simply enlarging
the GPU byte budget would not address the reported limiting resource.

The measured stationary CPU swap-return cadence is **13.513 pictures/s**, with
individual interval p50/p95/p99 of **74.653 / 77.594 / 82.158 ms**. These are
intervals between CPU returns from presentation of fresh game pictures, not
exclusive GPU durations, physical scanout timestamps or input latency.

## Launch and capture validation

The first read after an earlier user message still identified 0.0.102; that
read is not accepted as evidence of the new diagnostic. After the user
corrected the save-loaded notification, a fresh startup log confirmed:

- build 0.0.103, vitaGL, ARM 444 / bus 222 / GPU 222 / crossbar 166 MHz;
- jcdiag=1 and presenttrace=1;
- launch PID `09b1219f`, nonce `24883850752`, capture sequence 1;
- an accepted launch-specific start request;
- a matching completed export containing 1250 records, capacity_stop=0;
- a matching CSV completion footer and monotonically consistent timestamps.

The user built and installed the VPK. Its local manifest records source commit
`3133d88db407f807f60e9e5751331cedcb38883d`, version 0.0.103, and successful ZIP
CRC, required-file, SELF magic, title-ID and version checks. Runtime startup
matches the package version; the installed executable was not independently
downloaded and hash-compared. No remote executable, save or boot-plugin changes
were performed.

The existing configuration was backed up, diagnostic keys were merged and the
upload was read back identically. Runtime options left PMU, scope/flow sampling,
GPU work observations and gputime disabled. The new counters and manual
presentation capture were the only added measurement features.

Raw artifacts are in `build/hw/diagnostic-0.0.103/`:

| Artifact | SHA-256 / purpose |
| --- | --- |
| `present-trace.csv` | `0550fbba110d29cf1c3afee4ef079fa7800a965cd08a525256e4ef9b0b95b861` |
| `capture-final.log` | `43e8c81ff14003e07f2608946a43f1b710bd93005ffbdb13fafeda5bc39f1893` |
| `presentation-all.json`, `presentation-horizon.json` | validated percentile summaries |
| `watchdog-horizon.json` and `.csv` | interval counters, resource reasons and per-kind gauges |
| `selection.json`, `capture-manifest.json` | selection bounds, launch/package identity and file hashes |
| `config-before.txt`, `config-restored.txt` | exact original configuration and verified restoration |

## Interval selection and route coverage

The manual CSV begins at process time 105.674500 s, observed game frame 5511,
picture 4722. It ends at 197.889354 s, frame 8009, picture 5971. Its 1249
intervals span 92.214854 s and average 13.544 pictures/s. The first interval
has no predecessor and is correctly excluded.

The user's horizon-arrival message occurred during the readback confirming
start acceptance. There is no exact in-game position/camera event marker.
The stationary selection uses the final 30-second timestamp tail and filters
observed frames 7199–8009, requiring both interval endpoints inside the phase:
405 intervals / 29.971635 s. It lies well after the startup/acceptance transfer.

The early approach before the accepted trigger is **not individually timed**
by this CSV. The first ten captured seconds already average 14.510 pictures/s;
subsequent ten-second blocks are near 13.1–13.6. This is not a demonstrated
full low-load-to-high-load traversal. Earlier watchdog data remain available,
but should not be labeled per-picture timing for the unrecorded part of the
route. A repeated movement benchmark should wait for confirmed acceptance
before the user starts walking and record explicit phase marks.

The observed game-frame number is sampled at swap return. It is not a source
picture ID propagated through game, GS and graphics queues. This capture
validates cadence, not a cross-thread frame-latency trace.

## Stationary presentation intervals

| Metric | Result |
| --- | ---: |
| Selected individual intervals | 405 |
| Selected interval duration | 29.971635 s |
| Picture rate | 13.5128/s |
| p50 | 74.653 ms |
| p95 | 77.594 ms |
| p99 | 82.158 ms |
| Maximum | 83.006 ms |

Percentiles use nearest rank over individual intervals. The selection has
roughly four intervals in the upper 1%, so the p99 tail needs repeated captures
before it can support a stable regression threshold. The first capture did not
include an instrumentation-off control; the subsequent same-build control is
recorded below. No visual parity assessment was completed in this session.
The similar rate to prior builds is not a measurement of zero probe overhead.

## Cache allocation evidence

Thirteen complete watchdog intervals, 169,828–195,891 ms, cover 26.063 s and
352 presented pictures. These are wholly inside the stationary tail. Their
13.5057 picture/s agrees with the individual-interval measurement within the
different boundary alignment.

| Requesting producer | Attempts | Successes | Failures | Failures due to entry limit |
| --- | ---: | ---: | ---: | ---: |
| Kind 0: map-operation joined lists | 7,498 | 109 | 7,389 | 7,389 |
| Kind 1: renderer-B replay joined lists | 2,489 | 30 | 2,459 | 2,459 |
| Kind 2: renderer-B chain lists | 14,121 | 2,389 | 11,732 | 11,732 |
| Total | 24,108 | 2,528 | **21,580** | **21,580** |

About 89.51% of allocation attempts failed in this interval. All seven resource
categories were observed by the diagnostic; six have zero failures here. In
general reasons can overlap, but in this capture the entry-limit counts alone
equal each producer's failure count.

Reclamation was prevented by the oldest allocation's in-flight age guard:

| Requesting producer | Blocked by kind 0 map | Blocked by kind 1 replay | Blocked by kind 2 chain |
| --- | ---: | ---: | ---: |
| Kind 0 | 6,828 | 561 | 0 |
| Kind 1 | 2,202 | 257 | 0 |
| Kind 2 | 9,844 | 1,888 | 0 |
| Total | **18,874** | **2,706** | **0** |

The occupancy owner and the oldest blocking owner are different concepts.
Chains use most entries; map/replay entries at the FIFO head prevent freeing
subsequent allocations. The result does not establish that chain caching is
useless or that all later entries are safely reclaimable. Their individual
lifetimes still need to be respected.

At the final selected report:

| Resident owner | Entries | GPU index bytes, including charged ring padding | CPU record qwords |
| --- | ---: | ---: | ---: |
| Kind 0 | 170 | 334,112 | 1,969 |
| Kind 1 | 35 | 44,672 | 109 |
| Kind 2 | **3,891** | 3,154,384 | 3,891 |
| Total | **4,096** | **3,533,168** | **5,969** |

This is about 42.1% of the GPU index byte budget and 4.6% of the 2 MiB CPU
record budget, while all entry slots are occupied. Per-field atomic reads do
not provide a simultaneous whole-allocator snapshot; the totals above align
at this report, and each preceding selected interval also reports 4096 entries.

The older `natjc ... no room` counter totals only 9,848 here, matching kind 0
plus kind 1 failures. The new producer split also reveals 11,732 chain-list
failures. Therefore that older line alone undercounts failures across all
three producers; zero/low values there cannot rule out chain pressure.

## Other stationary costs

| Measurement | Per presented picture |
| --- | ---: |
| Game CPU | 63.065 ms |
| GS-worker CPU | 48.679 ms |
| Graphics CPU | 69.128 ms |
| Recording elapsed | 30.037 ms |
| Submission elapsed | 34.866 ms |
| Backend draws | 573.09 |
| Native source triangles | 54,562 |
| Widened index lists | 75.62 |
| Frame-ring copy | 307.95 KiB |
| Target-upload operations | 287.38 |
| Palette-readback operations | 18.00 |

The graphics thread consumes 93.36% of one core's wall time; game and GS
consume 85.17% and 65.74%. These concurrent times must not be added into frame
latency. The selected window has zero texture decodes and zero explicit GPU
waits in the existing four categories. The retained log reports zero skipped
draws and zero bad DMA sends; no visual correctness claim is inferred from
those counters.

Compared with previous captures, backend draw count, cache composition and
readback count differ. Do not attribute any between-version FPS or timing
difference to the diagnostics or an optimization. No exclusive GPU timing or
native PC/caller capture occurred in this run.

## Next controlled experiment

First test entry capacity and shared allocation policy, rather than increasing
GPU bytes alone. An independent entry-capacity A/B needs the same executable,
fixed byte budgets, an explicit capacity switch and the same route/history.
Count failures, reconstruction, recording/submit CPU and picture cadence;
raising a limit is useful only if those costs fall without a new bottleneck.

An existing same-build `natbjk=0/1` test can separately quantify the tradeoff of
chain-list caching: disabling it may free entry pressure but also forces more
chain indices to be rebuilt. Do not adopt the off condition as a fix based on
occupancy alone. A longer-term policy experiment could partition entries or
decouple metadata reuse from FIFO storage, preserving all GPU lifetime guards.

Early culling/HLOD remains a candidate for removing scene work before packet
translation. This cache result is a more specific immediate target than another
matrix kernel, an unmeasured draw-distance cutoff or a larger GPU memory pool.

## End state

Original configuration restored and read back identically, SHA-256
`849f42396b7730b80a1802f35023b7810d447624f08e3958f71a1df048db9382`.
The capture is stopped; the running process still has jcdiag/presenttrace
enabled until closed. Restarting applies the restored normal options.
No optimization or new VPK was created during collection. The next run should
be a separately labeled control or A/B, not a continuation assumed identical
to this first diagnostic.

## Subsequent same-build diagnostic-off control

The user restarted, reported save loaded, walked to the heavy view and confirmed
arrival. Startup identifies 0.0.103 with jcdiag=0 and presenttrace=0. The device
configuration is the original normal configuration. It was read for verification;
no configuration writes, requests or executable changes were performed in this
control run. After the arrival confirmation, the user held the horizon for a
30-second collection period.

Raw data and derived reports are under `build/hw/diagnostic-0.0.103/repeat2/`.
`start-marker.json` records the initial complete watchdog boundary at 69,207 ms,
game frame 3640, shown 3470. The selected final tail has 14 complete intervals
from 127,299–155,344 ms: 380 pictures in 28.045 seconds, **13.5497 pictures/s**.
Interval picture rates range 12.98–13.98/s. Normal watchdog logging remains
enabled; this is a control for the two new diagnostic features, not a completely
uninstrumented executable.

| Measurement | Earlier diagnostic-on watchdog window | Diagnostic-off control |
| --- | ---: | ---: |
| Pictures/s | 13.5057 | 13.5497 |
| Graphics CPU ms/picture | 69.128 | 69.892 |
| Game CPU ms/picture | 63.065 | 62.153 |
| GS-worker CPU ms/picture | 48.679 | 48.305 |
| Recording elapsed ms/picture | 30.037 | 32.439 |
| Submission elapsed ms/picture | 34.866 | 34.818 |
| Backend draws/picture | 573.09 | 607.99 |
| Native source triangles/picture | 54,562 | 55,378 |
| Widened index lists/picture | 75.62 | 308.43 |
| Ring-copy KiB/picture | 307.95 | 297.77 |
| Legacy shared no-room counter/picture | 27.98 | 44.12 |

The control's picture rate is 0.33% higher, while backend draw count is about
6.09% higher, source triangles 1.50% higher and widened-list count about four
times greater. The control's cache also changes from an 8192 KiB byte-full
state to 4636 KiB and ends at 4096 entries. This is further evidence of
history/state-dependent index-cache behavior, not an exact workload match.

The result confirms that the approximately 13.5 FPS horizon limit also occurs
with the new measurements disabled. It does not establish zero probe cost,
negative probe cost or a causal 0.33% improvement. A stable same-workload
alternating repeated test is needed to quantify instrumentation overhead.

No individual percentile capture is produced with presenttrace=0. The
previous p50/p95/p99 values remain measurements of the diagnostic-on run;
they must not be copied into the control's results. Detailed allocation reasons
are similarly unavailable with jcdiag=0, so the entry/byte reason split from
the earlier capture is not asserted for this control.

The original configuration remains in place and the running process already
has both new diagnostics disabled. `comparison.json` contains the two
watchdog summaries and workload deltas; `capture-manifest.json` preserves file
hashes and records that this control made no device writes.
