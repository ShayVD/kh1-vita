# Heavy-view hardware result — 0.0.78

The user reported being in the heavy scene with approximately 10 FPS and asked
for log review. The existing local `build/VPK/kh1.log` was the earlier 0.0.76
session, so the current device log and configuration were fetched read-only
from `192.168.1.30:1337`. Startup confirms **0.0.78**, vitaGL, native rendering,
`vu0rmat=1`, `vu0rcover=1`, the 256-slot indexed texture cache, resolution scale
1.0000 and sound enabled. Reported startup clocks are ARM 444 / GPU 222 MHz.

The user was asked to hold character and camera stationary. FTP was used once
at each capture boundary, with no polling during the interior window. No
application restart, controls, configuration writes or diagnostic provider
triggers were performed.

## Selected interval

The initial snapshot reaches watchdog 135,268 ms. The final snapshot reaches
197,347 ms. The selected interior window is **151,288–181,326 ms**, game frames
**4,997–5,615**, with **15 complete reporting intervals**:

- **309 presented pictures in 30.038 seconds: 10.287 pictures/s**.
- Individual windows: **9.985–10.490 pictures/s**.
- Disc reads remain at 62; the selected window contains no room transition.
- All recorded bad-DMA counts and PPP fallback counts are zero.

Evidence is retained outside Git in
`build/hw/3d-heavy-0.0.78/20261110-155741/`: `before.log`, `after.log`,
`config.txt`, `metadata.json`, `rows.json` and `comparison.json`.
The reusable analysis for this capture is
`build/hw/3d-heavy-0.0.78/analyze.py`. Final-log SHA-256:
`62d12963152af1dcd74ca2318c929a307f6bee9d9eaf674527711c2eec317c72`.

## The new kernel is now exercised

The selected reporting windows show **378,781 total NEON matrix transforms**,
of which **378,780 are reported in the MAC-producing subset**, and **zero
scalar fallbacks**. This is approximately 1,226 MAC projections per presented
picture. The near-equal aggregate/subset counts are independent watchdog reads,
not an atomic instruction trace.

| Coverage PC | Reported visits |
|---|---:|
| `001b3870` builder entry | 7,014 |
| `001b3b6c` packed projection | 71,688 |
| `001b3c04` packed projection with secondary matrix | 307,087 |
| `001b4068` packet dispatch | 7,015 |
| `001b5fcc` triangle-loop entry | 267,919 |
| `001b6044` continuation after optional face test | 266,065 |
| `001b68b0` final DMA path | 7,014 |

Small differences between loop and transform totals are consistent with
non-atomic reporting boundaries. The counter names identify original PS2 PCs,
not current ARM instruction addresses. Unlike 0.0.77, this build reaches the
migrated arithmetic in the user's heavy scene. The normal numeric guard is
not forcing these projections back to scalar code.

The cache holds **183 entries**, with **zero slot evictions, budget evictions,
decodes or redecodes** in the selected interval. Cache-get elapsed time is
approximately **4.337 ms per presented picture**. Increasing cache capacity or
the byte budget again is not supported as the next fix for this interval.

## Remaining work visible in normal telemetry

| Per presented picture | 0.0.77 capture | 0.0.78 capture |
|---|---:|---:|
| Presentation rate | 10.087 FPS | 10.287 FPS |
| Game-thread CPU | 84.799 ms | 83.152 ms |
| GS-worker CPU | 72.079 ms | 70.531 ms |
| Graphics-thread CPU | 78.274 ms | 76.916 ms |
| Recording elapsed, submit excluded | 37.162 ms | 36.168 ms |
| Submission elapsed | 37.356 ms | 36.916 ms |
| Native-source triangles | 54,771 | 54,437 |
| Backend draw calls | 676.007 | 664.023 |

These are separate sessions with user-positioned cameras, different cache
occupancy and slightly different geometry/draw workloads. They are not a
same-executable on/off test. The roughly 0.20 FPS difference does **not**
establish a causal speedup, and there is no substantial FPS improvement
demonstrated here. Normal logs do not measure exclusive b3870 CPU time, so
they also do not establish that the native math saved no time.

With `recthread=0`, recording and submission run sequentially on the graphics
thread. Their approximately **36 + 37 ms per picture** remain substantial.
Concurrent thread CPU times overlap and must not be summed into a frame time.
The native-source draw count is not the backend draw count: joining, packet
conversion and passes produce different quantities.

Reported submission components include approximately **11.738 ms/picture in
draw calls**, **5.460 ms in target uploads**, **3.029 ms in palette readbacks**,
and **5.172 ms in scene begin/end**. Recording's sampled subparts include
approximately **6.563 ms in batching/new commands** and **4.023 ms folding
native matrices**. These are overlapping or nested instrumentation categories,
not additive exclusive savings estimates.

The explicit GPU-wait counter is zero, but the normal build does not establish
GPU utilization or exclude implicit waits inside driver calls. Do not infer
that the GPU is idle or that CPU-side submission is the sole FPS limiter.

## Resolving operation addresses correctly

The runtime executable text segment starts at **`0x8100b000`**; the matching
archived ELF's executable `LOAD` segment starts at **`0x81000000`**. For code
addresses in this run, clear the Thumb bit and subtract **`0xb000`** before
using `arm-vita-eabi-addr2line -f -C -e build/symbols/0.0.78/kh1.elf`.
Data segments can have different relocation deltas.

Examples from the recording-operation log:

| Runtime function pointer | ELF address | Symbol |
|---|---|---|
| `810fcd69` | `810f1d68` | `r_frame` |
| `810fc7d1` | `810f17d0` | `r_prim` |
| `810fe7e5` | `810f37e4` | `r_nat_dir` |
| `810fec5d` | `810f3c5c` | `r_nat_chain` |

Using runtime addresses directly would name unrelated symbols. Queue operation
timings sample one operation in eight and scale the elapsed time. In
particular, `r_frame` calls the submission hook when `recthread=0`; its sampled
cost is not pure recording and must not be added to the submission total.

## Next target

Coverage is now confirmed. Keep the native projections and focus the next
investigation on **primitive/native command recording, batching and repeated
submission work**, using the existing draw/state/transfer counters. Review
`r_prim`, native recording and frame/pass handling while preserving draw order,
clipping, target dependencies and palette behavior. Select a specific reusable
or redundant operation before implementing another change; 664 draw calls per
picture alone do not prove which calls can be combined safely. Further b3870
work should target remaining covered packet/math costs, not assume another
matrix kernel alone will resolve the roughly 10 FPS workload.
