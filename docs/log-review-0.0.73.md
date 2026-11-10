# First enabled-PPP hardware session: 0.0.73

The user played a session with 0.0.73 and reported no noticeable performance
improvement. The existing `ux0:data/kh1/kh1.log` was fetched once over Wi-Fi;
no game launch, scripted input or configuration change was performed.

The retained snapshot is `build/hw/ppp-0.0.73/kh1.log`, 3,186,668 bytes,
SHA-256 `5a690b9272c2aa4d71f8d97111bb48de3a9a92739d58c37429ee60171a4b5d17`.
It identifies build 0.0.73 and explicitly prints `pppnative=1` at startup.
It contains 211 watchdog reports; the last is at 425.646 s, game frame 22,390,
with 12,975 cumulative presented pictures. The last ordinary frame line is
22,440. This is a log snapshot, not a claim of execution beyond its end.

## The optimized submission path ran

Across the 211 PPP counter windows:

| Counter | Total |
|---|---:|
| Accepted original sends | 409,918 |
| Published batches | 13,024 |
| Sends per batch | 31.47 |
| Owned payload reported | 283,774 KiB |
| Rejected-send fallbacks | 0 |
| Cumulative bad DMA sends at the last report | 0 |

The counters demonstrate actual batching on the hardware renderer. The final
callback fix did allow the normal send-counting path. The ratio is a reduction
in submissions at this boundary, **not a proportional reduction in particle
CPU time, draw calls, fragment work or total frame time**. Payload snapshots,
vertex assembly, primitive recording and the original translated VU0 builders
still execute. The log does not establish visual correctness by itself.

## Picture rate and remaining CPU work

There are 210 valid watchdog intervals. The existing active-3D heuristic
selects 168 intervals with at least 100 ms VU1 work and a presented picture.
Their median is **24.476 presented pictures/s**, with range 14.486–30.969.
Use shown-picture differences over actual wall time, not the game-frame count.

The sustained late section, frames 16,000–22,390, has 66 selected intervals:

| Measurement per approximately 2 s window | Median |
|---|---:|
| Presented pictures/s | 24.463 |
| Game thread CPU time | 1,731 ms |
| GS worker thread CPU time | 1,025 ms |
| GPU thread CPU time | 1,062.5 ms |
| Recording stage, excluding submit | 283 ms |
| Submit stage CPU elapsed time | 612.5 ms |
| Game split's residual work | 1,322 ms |
| Sampled `w_ppp` op time, where reported | 39 ms |

The late picture-rate range is narrow: 23.964–24.476. The game thread carries
more CPU work than the other two main rendering threads in this section.
This suggests game-side work as the next investigation priority. The residual
split is not a function profile and does not prove that the PPP builders alone
account for it. Concurrent thread times overlap; do not sum them. Submit CPU
elapsed time is not an exclusive GPU execution measurement.

During frames 8,000–11,999, median PPP traffic rises to 5,071 sends in 59
batches per window. The sampled `w_ppp` time where reported is 235 ms, with
median picture rate 28.971/s. The scene-dependent behavior is another reason
not to use a batch ratio alone to predict FPS.

`w_ppp` was resolved using the retained 0.0.73 ELF: link address `0x810dfbcc`,
runtime code relocation `+0x44000`, Thumb address `0x81123bcd`. The queue's op
timings sample one execution in eight and its displayed slots are bounded;
medians above use rows where that address is reported. They are not exact
function-exclusive timings or values to compare to a missing pre-change op.

For recording costs, use the explicit `rec/submit` stages. The older
`recording:` busy-time line includes submits when both run on the GPU thread
(`recthread=0`); the generic analyzer's `recording_ms` field reflects that busy
time. It must not be added to submit time as a separate exclusive cost.

## What this says about improvement

The report does **not establish a frame-rate gain**. The user did not observe
one, and the new counters only establish that batching is active. The earlier
0.0.70/0.0.71 sessions enter world 1 / room 0; this session records world 0 /
room 4 at frame 3,581. Input, camera, effects and session length are not matched.
Their aggregate medians cannot quantify a speedup or regression.

This implementation is the first PPP stage: ordered owned submissions and
bulk packed decoding. It is not yet the complete native vertex/build path.
Reducing submission overhead can leave frame rate nearly unchanged when the
game thread's remaining work determines throughput.

The next investigation should isolate game-side effect-building and conversion
costs before selecting the next optimization. Remaining implementation work
includes native/NEON builders and GPU-ready vertex data that avoids repeated
conversion and per-vertex recording. This capture does not justify promising
a particular gain from either. A causal A/B measurement would use this same
executable and matched scene with `pppnative=0` and `1`, under the user's
control; no new automated hardware route is authorized by this analysis.

## Retained analysis

`build/hw/ppp-0.0.73/summary.json` comes from:

```sh
python3 scripts/analyze_vita_log.py build/hw/ppp-0.0.73/kh1.log \
  --output build/hw/ppp-0.0.73/summary.json
```

`session-analysis.json` additionally retains the per-window PPP counts, thread
times, separate recorder/submit stages and frame-range summaries. Its adjacent
`analyze_session.py` associates the PPP line with the following watchdog
report, because the producer logs PPP counters before the watchdog header.
Raw data and generated results remain outside Git.
