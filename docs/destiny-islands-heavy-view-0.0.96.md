# Destiny Islands heavy view: 0.0.96 vertex-uniform rows

## Capture

The user held the character and camera stationary in the same broad Destiny
Islands view used for the 0.0.95 graphics-flow measurement. No FTP polling was
performed during play. After a 30-second interval, the complete log was fetched
once over Wi-Fi from `ux0:data/kh1/kh1.log`.

The selected interval is watchdog 145,298–175,341 ms, game frames 5,235–5,997.
It contains 15 complete watchdog windows and 380 presented pictures in 30.043
seconds. The log confirms build 0.0.96 and `unirows=1`.

Raw capture (ignored build output):
`build/hw/3d-heavy-0.0.96/kh1-heavy.log`, 1,501,973 bytes, SHA-256
`602f57a15d2b1796cc05c40ead2bf8fbbc4d6413475d2dc2af0b66efb98cfb90`.

## Result against 0.0.95

| Measurement | 0.0.95 | 0.0.96 | Change |
| --- | ---: | ---: | ---: |
| Presented pictures/s | 12.615 | **12.649** | +0.27% |
| Game-thread CPU, ms/picture | 69.127 | 68.971 | -0.23% |
| GS-worker CPU, ms/picture | 56.240 | 57.337 | +1.95% |
| Graphics-thread CPU, ms/picture | 75.338 | **72.950** | -3.17% |
| Recording, ms/picture | 35.375 | 33.990 | -3.92% |
| Submission, ms/picture | 39.087 | **36.161** | -7.49% |
| Draw stage, ms/picture | 14.710 | **12.463** | -15.27% |
| Draw operation, ms/picture | 13.259 | **11.082** | -16.42% |
| Backend draw calls/picture | 686.404 | 637.679 | -7.10% |
| Draw operation, us/call | 19.317 | **17.378** | -10.03% |

The scene workload is comparable rather than byte-identical: the 0.0.96
windows carried roughly 54.5 thousand native triangles per picture versus 53.9
thousand in 0.0.95, while backend draw count varied in the opposite direction.
The per-call draw reduction is therefore the cleanest timing signal, but this
is not a controlled `unirows=1` versus `unirows=0` A/B and should not attribute
every difference to the new optimization.

The picture-rate difference is only 0.034 pictures/s and is not a meaningful
visible gain. The build remains in the same approximately 12.6 FPS regime.

## Did the new path execute?

Yes. Across the selected interval vitaGL reported:

- 146,688 actual partial vertex-uniform copies;
- 109,205 KiB copied in those operations;
- 386.0 partial copies per presented picture; and
- an average of about 762 bytes per partial copy.

The native shader declares a 2,048-byte `u_m` array. An average partial copy is
therefore about 62.8% smaller than copying that complete array. Some first
draws/program transitions still require a full copy, and small non-native
programs do not have a 2 KiB buffer, so this percentage describes the native
partial uploads rather than total graphics memory traffic.

The implementation is correct and active. Its main measurable result is lower
submission/draw CPU time, not a higher final picture cadence.

## Other submission stages

| Submit stage | 0.0.95 ms/picture | 0.0.96 ms/picture |
| --- | ---: | ---: |
| Portable-command expansion | 3.148 | 2.868 |
| Vertex-ring copy | 1.047 | 1.221 |
| Scene handling | 5.156 | 5.113 |
| Draw handling | 14.710 | 12.463 |
| Transfers | 8.858 | 9.390 |

Scene handling is unchanged and transfer cost is slightly higher in this
sample. Uniform rows removed only one component of per-draw work; recording,
hundreds of backend draws, scene changes, target uploads and palette readbacks
remain serial on the graphics thread.

## Decision

Keep `unirows=1` enabled by default: it executed safely, reduced the amount
copied, and lowered the measured per-draw cost. Do not spend the next iteration
on further uniform micro-optimization, because the final FPS did not move.

The next implementation should reduce backend entries themselves, focusing on
the stable map commands that still become about 638 backend draws per picture.
The preferred design is to preserve or replay larger state-compatible native
lists across the recorder/command boundary, with an enabled-by-default switch
and exact counters for draws removed. If draw coalescing is blocked by texture
or target state, the next target is the repeated target-upload/palette-readback
sequence rather than ARM vertex arithmetic.

An optional later A/B with `unirows=0` can isolate the exact contribution, but
it is not required before moving to draw-count reduction: the current counters
already prove coverage and the overall outcome is clear.
