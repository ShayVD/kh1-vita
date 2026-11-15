# Destiny Islands graphics-flow result — 0.0.95

## Result

The user installed diagnostic 0.0.95, loaded the same Destiny Islands save and
held the character and camera stationary in the broad, heavy map view. Two
separate runs on 2026-11-11 distinguish CPU graphics-flow attribution from GPU
queue occupancy. The normal configuration was restored byte-for-byte after the
captures.

The scene is **CPU graphics-thread limited**, not continuously GPU saturated.
In the isolated occupancy run the graphics thread consumed 75.338 ms per
presented picture, while GPU work was queued for 69.92% of the measured wall
time. Recording and submission run serially on that thread and account for
74.462 ms/picture together. The observed rate was 12.615 pictures/s.

This does not show that Cortex-A9 lacks the arithmetic capacity for PS2
geometry. It shows that the current PS2-to-vitaGL translation performs too much
fine-grained recording, batching, state handling and driver submission per
picture. Geometry volume is technically viable; command granularity and CPU
translation are the immediate constraints.

## Capture provenance

Build 0.0.95 ran at ARM 444 MHz, bus/GPU 222 MHz and GPU crossbar 166 MHz,
with `recthread=0`, the native renderer and the normal optimization defaults.
The CPU provider loaded with status zero and all three PMU-owning threads
reported. The GPU provider fingerprint remained the validated 3.60 value
`0x4069f83b`.

The retained local artifacts are under `build/hw/3d-heavy-0.0.95/live/`:

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| CPU-flow run `final.log` | 1,929,106 | `09437b4c1dc29fff843888a5d84e1a6168022316459216844bacba6c4dfe32e8` |
| GPU observations `gpu-profile.csv` | 1,051,604 | `f019a3c75910fc9460db7fb5a1e12b62eb2d43389b141003aad13922606d09f2` |
| Analyzer output `analysis-capture.json` | — | `ad4de1865288b3be4112e1732fe1a4c41e9d8179588fd5cd3f3f2b0189781dac` |
| Occupancy run `gputime-final.log` | 1,668,926 | `7bde9f82ce3c8608e501db27955e655cc611586232d7d41af38642bb71707a66` |
| Preserved/restored normal config | — | `849f42396b7730b80a1802f35023b7810d447624f08e3958f71a1df048db9382` |

The GPU capture token was accepted at game frame 5,447. Its 2,048 calls span
frames 5,447–5,745 and 12.714474 seconds: 2,041 valid observations and seven
transient `0xbffffffe` results. Median acquisition cost was 74 us. Every valid
core observation names the application PID; application-active hit fractions
were 52.33%, 54.19%, 53.01% and 53.90%. These are work observations, not a
utilization percentage.

## Isolated 30-second occupancy window

The second run disabled PMU, flow scopes and the GPU work sampler, then enabled
only `gputime=1`. The selected interval is watchdog 137,285–167,329 ms, game
frames 5,259–6,017. It contains 15 complete watchdog windows and 379 presented
pictures in 30.044 seconds.

| Measurement | Result |
| --- | ---: |
| Aggregate picture rate | **12.615/s** |
| Per-window range | 11.982–12.987/s |
| GPU work queued | **21.007 s / 30.044 s = 69.92%** |
| GPU queued median | 1,418 ms per ~2 s window |
| GPU queued range | 1,326–1,430 ms |
| Game thread CPU | 69.127 ms/picture |
| GS-worker CPU | 56.240 ms/picture |
| Graphics-thread CPU | **75.338 ms/picture** |
| Recording on graphics thread | **35.375 ms/picture** |
| Submission on graphics thread | **39.087 ms/picture** |
| Recorded render frames | exactly 2.000/picture |

GPU queue occupancy is intrusive and approximate, but a stable 70% is far from
the continuously queued ~100% expected from a purely GPU-limited scene. The
graphics thread is simultaneously the largest CPU-thread value and its serial
recording/submission total nearly equals its complete time. This is consistent
evidence for a CPU translation/submission bottleneck.

## Submission cost

Existing exact wall timers, which are more appropriate for total contribution
than sampled PMU spans, divide submission as follows:

| Submit stage | ms/picture |
| --- | ---: |
| Portable-command expansion | 3.148 |
| Vertex-ring copy | 1.047 |
| Scene handling | 5.156 |
| Draw handling | **14.710** |
| Transfers | **8.858** |
| Unclassified/remainder | about 6.17 |

The operation-level view explains most of that cost:

| Operation | ms/picture | calls/picture |
| --- | ---: | ---: |
| Draw | **13.259** | **686.404** |
| Target upload | **5.290** | 282.369 |
| Begin scene | 2.773 | 22.301 |
| End scene | 2.369 | 22.301 |
| Palette readback | 2.926 | 16.000 |
| Texture state | 0.995 | 293.338 |
| Uniform state | 0.565 | 686.404 |
| Program state | 0.420 | 142.000 |

The scene sends about 53,934 native triangles/picture through roughly 2,118
native recorder draws, which later become 686 backend draws: only about 78.6
triangles per backend draw. CPU draw submission alone costs 13.26 ms/picture.
Begin/end, uploads and palette readback add another 13.36 ms/picture. The
3.15-ms portable-command expansion is measurable but is not the primary submit
cost.

## Recording cost

The exact recording subparts account for about 20.17 of 35.37 ms/picture:

| Recording subpart | ms/picture |
| --- | ---: |
| Batcher/new commands | **7.404** |
| Joining draws/lists | **4.464** |
| Native matrix folding | **3.989** |
| Native record assembly | 2.140 |
| Command matrices | 1.132 |
| Other timed draw work | 0.842 |
| Triangle listing | **0.193** |
| Other recording work not in these subparts | about 15.21 |

Triangle listing itself is negligible. Matrix folding is relevant but much
smaller than batching, joining and the remaining recording machinery. The VU1
program total was 14.839 ms/picture on its producing path; it is important but
does not explain the 75.34-ms graphics-thread ceiling by itself.

## PMU flow evidence and sampling limitation

Across the exact GPU-capture frame range, the PMU reported 7 windows and these
representative sampled means:

| Sampled role | Calls | Samples | Mean sampled span |
| --- | ---: | ---: | ---: |
| `record-prim` | 12,074 | 23 | 15.26 us |
| `record-strip` | 14,239 | 56 | 75.29 us |
| `record-native` | 49,197 | 769 | 41.64 us |
| `submit-expand` | 329 | 41 | 3,048.02 us |
| `submit-scene` | 7,319 | 57 | 207.75 us |
| `submit-transfer` | 50,197 | 393 | 32.60 us |
| `submit-state` | 185,453 | 181 | 5.18 us |
| `submit-draw` | 109,135 | 213 | 23.11 us |

`record-strip`, `record-native`, `submit-expand` and transfers show substantial
data-read intensity; this agrees with repeated conversion/list traversal rather
than one exceptional arithmetic kernel.

One instrumentation defect was found: the selector uses low LCG bits with
power-of-two divisors. Those bits select a fixed phase rather than the intended
non-periodic sample. `submit-frame` consequently sampled a cheap recurring
phase and reported an impossible 24.32 us mean even though its nested
`submit-expand` mean was 3.05 ms and exact submission was 39.09 ms/picture.
`submit-frame` is rejected, sampled roles are not extrapolated into totals, and
the exact timers above drive the conclusion. A future diagnostic must select
from high random bits or hash a monotonic call ID before another flow capture.

## Implementation decision

The measurements do **not** support spending the next iteration primarily on
per-triangle ARM math. They support this order:

1. **Reduce backend draw count and per-draw driver entry work.** Preserve larger
   compatible native lists through the recorder, and coalesce state-compatible
   commands before vitaGL. The target metric is 686 backend draws/picture and
   13.26 ms/picture in draw operations.
2. **Remove repeated recording/batching work.** Cache or directly replay the
   final command/list representation for unchanged map geometry. Batcher plus
   joins cost 11.87 ms/picture, while triangle listing costs only 0.19 ms.
3. **Reduce target transitions and transfers.** Begin/end scenes, target uploads
   and palette readbacks cost about 13.36 ms/picture. Determine which unchanged
   map/CLUT operations can retain their GPU-side result.
4. Re-measure GPU occupancy after the CPU cuts. At the current workload a rough
   extrapolation places the GPU ceiling near 18 pictures/s, but `gputime` is
   intrusive and that value is not a performance promise.

The first implementation focus should therefore be a cache/replay or larger
batch path for stable native map commands, with an explicit off switch and new
exact counters. Only after backend draw and recording costs fall should shader,
pixel or additional vertex-math optimization become the primary focus.

