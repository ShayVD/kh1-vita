# User-guided heavy-view measurement — 0.0.77

The user reported being in the heavy scene and requested Wi-Fi measurement.
They controlled the character and camera and were asked to remain stationary.
The established scene is the broad Destiny Islands view; its precise camera
orientation is user supplied, not independently verified by a screenshot.
Only the log and configuration were read. There was no restart, controller
input, configuration change, executable replacement or deep-profiler trigger.

## Capture and boundaries

Read-only FTP connected to `192.168.1.30:1337` once at each boundary. No FTP
polling occurred inside the measurement. Transfer-start UTC timestamps are
2026-11-10 18:26:24.797 and 18:27:30.933. The first snapshot ends at watchdog
153,323 ms and the final snapshot reaches 219,408 ms. An interior interval
avoids both transfer boundaries:

| Boundary | Watchdog time | Game frame | Presented pictures |
|---|---:|---:|---:|
| Start anchor | 179,356 ms | 5,666 | 3,675 |
| End anchor | 209,395 ms | 6,270 | 3,978 |

There are **15 complete reporting intervals**, **30.039 seconds** and **303
presented pictures**. The presentation rate is **10.087 pictures/s**, with
individual intervals between **9.985 and 10.490 pictures/s**. Game-frame deltas
are not the displayed FPS. Disc reads remain at 60 and no room transition is
recorded during the capture.

Evidence and analysis are retained outside Git in
`build/hw/3d-heavy-0.0.77/20261110-152624/`: `before.log`, `after.log`,
`config.txt`, `metadata.json`, `rows.json` and `summary.json`.
The final log SHA-256 is
`54f8b76c16b43fd30894f467013ff9b2487afd8149165cf7e05b2498cf092050`.
Per-process host monotonic values start at separate origins in this execution
environment and must not be subtracted across tool processes. Device watchdog
timestamps define the reported window; UTC records transfer timing.

## Effective configuration and results

Startup identifies 0.0.77, vitaGL, native rendering, `pppnative=1`,
`texslots=256`, `texindex=1`, `vu0rmat=1`, ARM 444 MHz and GPU 222 MHz.
The existing config has no override for the new switches, so their compiled
defaults apply. Resolution scale remains 1.0000 and sound is enabled.

| Measurement | Result in the selected interval |
|---|---:|
| Occupied texture-cache slots | 169 throughout |
| Slot / budget evictions | 0 / 0 |
| Decodes / redecodes | 0 / 0 |
| Cache-get elapsed per presented picture | 4.432 ms |
| `b3870` builder calls | 6,862 |
| `b8198` trail-builder calls | 36,693 |
| New matrix-kernel NEON transforms | **0** |
| New matrix-kernel scalar transforms | **0** |
| Primitive recording elapsed per picture | 37.162 ms |
| Command submission elapsed per picture | 37.356 ms |
| Game-thread CPU per picture | 84.799 ms |
| GS-worker CPU per picture | 72.079 ms |
| Graphics-thread CPU per picture | 78.274 ms |

Reported bad-DMA counts, including cumulative counts, are zero. All PPP
fallback counters in the collected log are zero. Concurrent stage/thread
times overlap and must not be summed. Graphics-thread CPU and command-submit
elapsed time are not actual GPU utilization or exclusive GPU execution time.

## Consequence for the next implementation

The cache retains more than the old 128-entry limit without churn in this
window. The roughly 10 FPS heavy workload remains. Its rate is close to the
[0.0.76 session's 10.100 FPS](log-review-0.0.76.md), but this is not a controlled
same-executable on/off comparison and must not be presented as a precise gain
or regression.

The crucial finding is **coverage**: b3870 runs repeatedly, while neither
execution counter for its nine newly migrated matrix sites advances. The
counters are also zero throughout the collected session. The matching archived
0.0.77 ELF contains all nine calls to `vu_mat`; the feature is enabled, not
missing from the package. Both zero counters distinguish unexecuted sites from
numeric rejection, which would increment the scalar-transform counter.

Therefore the 0.0.77 matrix kernels did not accelerate this scene's executed
work. Their unit tests validate arithmetic equivalence, not workload coverage
or hardware speedup. A CPU scope identifying the whole builder was insufficient
to identify which of its branches should be migrated first.

Next, identify coverage inside the remaining b3870 paths and target the
actually executed transform/packet work. Remaining early projection sequences
include matrix operations whose MAC flags are consumed by `cfc2 vi17` and
conditional branches; the current flag-free matcher intentionally excludes
them. Their exact contribution is not established by these counters. Preserve
MAC/ACC/Q semantics and descriptor alignment when extending native coverage,
then require nonzero new-path counts in this same user-guided scene before
interpreting another FPS comparison. Do not disable visual effects to obtain
a performance result.
