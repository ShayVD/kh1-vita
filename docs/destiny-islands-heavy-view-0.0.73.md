# Destiny Islands: broad view versus ground, 0.0.73

The user identified a view of almost the entire map as a 10–20 FPS scene.
Two stationary captures used the same running 0.0.73 application and player
position; the user pointed only the camera at the ground for the comparison.
The host performed read-only log collection, without input, restart or
configuration changes.

## Conditions and bounds

VitaGL native renderer, PPP enabled, wide view, `rscale=1.0000`, sound on,
`recthread=0`; ARM 444 MHz, bus/GPU 222 MHz, crossbar 166 MHz. The vitaGL context
is 960×544, distinct from the internal 3D resolution selected by `rscale`.
The configuration was downloaded after the first window.

Each capture selects 15 complete watchdog intervals, ending at the first
header at or after start + 30 seconds. Additional transfer time is excluded.
PPP counter lines belong to the following watchdog header.

| Capture | Watchdog span, ms | Game-frame bounds | Presented pictures |
|---|---|---|---:|
| Broad view | 131,226–161,265 (30.039 s) | 5,056–5,672 | 307 |
| Ground | 375,534–405,572 (30.038 s) | 11,288–13,036 | 874 |

The user confirmed the same location; dynamic effects and background animation
can still vary between these sequential windows. Frame counts are not FPS.

## Results per presented picture

| Measurement | Broad view | Ground |
|---|---:|---:|
| Aggregate presented pictures/s | **10.220** | **29.096** |
| Window-rate range | 9.486–10.984 | 28.957–29.471 |
| Game-thread CPU ms/picture | 83.482 | 27.884 |
| GS-worker CPU ms/picture | 77.316 | 18.760 |
| Graphics-thread CPU ms/picture | 84.635 | 21.858 |
| Recording stage elapsed ms/picture | 40.785 | 8.201 |
| Submit stage elapsed ms/picture | 40.860 | 25.884 |
| Game wait for GS ms/picture | 11.889 | 0.915 |
| DMA walk elapsed ms/picture | 33.818 | 7.843 |
| VU1 elapsed ms/picture | 13.485 | 3.596 |
| Texture lookup elapsed ms/picture | 14.349 | 1.540 |
| Texture-cache get elapsed ms/picture | 12.583 | 0.915 |
| CLUT load elapsed ms/picture | 6.332 | 1.637 |
| Backend draw calls/picture | 674.326 | 187.058 |
| Native-source draws/picture | 2,114.137 | 392.000 |
| Native-source triangles/picture | 54,212 | 12,734 |
| GS queue ops copied by walk/picture | 3,259.866 | 855.936 |
| Accepted PPP sends/picture | 180.231 | 4.005 |
| Owned PPP payload KiB/picture | 136.306 | 0.189 |

Values divide summed interval counters by summed presented pictures. The
ground view presents about 2.85 times as many pictures in the same duration,
so comparing only two-second counter totals would obscure the difference.

These are nested, overlapping measurements, not independent additive frame
costs. Texture get is within lookup, VU1 within DMA, and thread times overlap.
Submit elapsed time is not graphics-thread CPU time or GPU execution time.
With `recthread=0`, the older `recording:` busy line includes submits; the
table uses the separate `rec/submit` stages. The GPU queue's `busy` counter
does not cover all work on that OS thread.

Both selected windows have zero recorded bad DMA sends and PPP fallbacks.
Broad-view PPP totals are 55,331 sends in 616 batches (89.8 sends/batch);
ground totals are 3,500 sends in 875 batches. The optimization is active.

## Interpretation and next experiments

The heavy view increases work across **all three main CPU threads**. Median
two-second CPU times there are game 1,718 ms, GS 1,568 ms and graphics 1,764 ms.
The measurement does not support treating game arithmetic as the only limiter.
Looking down changes geometry, effects, textures and recording together; it
does not isolate opaque geometry or GPU fragment execution. `fillstat` is
GS-path bounding-box coverage, not the whole native scene's GPU utilization.

The following are candidates to test, not measured improvements:

1. **Texture entry pressure and lookup cost.** The broad view has median ten
   slot evictions and ten repeat decodes per two-second window, with zero
   memory-budget evictions. Ground has neither. `KH1_TEXCACHE_SLOTS` is 128;
   `texcache.c::take` evicts an LRU entry when slots run out independently of
   memory budget. More texture RAM alone will not remove this entry limit.
   Test capacity and lookup/index behavior together, since increasing entries
   can also increase linear scans. Preserve dynamic-texture invalidation and
   render-target semantics.
2. **Visible map/native command work and draw submission.** Investigate
   retaining or combining compatible geometry/state to reduce repeated cell,
   record and draw work across the busy CPU stages. The broad view has about
   674 backend calls per picture and substantial recorder/submit cost.
   Preserve transparency order and validate visibility/culling.
3. **Effect builders and native vertex output.** Measure builder math versus
   conversion/recording before targeting native/NEON builders or GPU-ready
   vertices. The PPP workload is significant, but batching does not remove
   those calculations and the capture does not attribute the entire cost to it.

Change one component and repeat the broad view under matched conditions.
Further attribution can use a matching diagnostic build and the validated
PMU/GPU providers, with collection in the agreed scene. This normal-build
pass does not provide PMU events, stacks or validated GPU execution timing.
The current menu applies internal-resolution changes after restart, so this
was not a live resolution/fill-rate experiment.

## Retained evidence

Raw snapshots and results are under `build/hw/3d-heavy-0.0.73/`, outside Git:
`stationary/` and `ground/` each contain `start.log`, `end.log`, `bounds.json`
and `analysis.json`; the parent has `config-device.txt`, `comparison.json`,
`session-plan.json` and `analyze_window.py`.

End-snapshot SHA-256:

```text
broad: 61aa7101f24f6bfe01bb74c204832817bc7d1d71f282d2f8775eac228b27d9ab
ground: ab3063436b842b1f1b36567c38a943de2ab51d806f1cf99652366a6446fbb6bd
```

Sampled GS op names use the retained 0.0.73 ELF and this launch's relocation
**+0x2d000**, not prior-session addresses. Slots are bounded and the last
aggregates overflow, so they are not a complete exclusive function profile.
Both windows were checked for positive spans, 15 intervals, at least 30 s,
zero recorded bad DMA counts and zero rejected PPP sends.
