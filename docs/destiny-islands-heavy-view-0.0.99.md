# Destiny Islands heavy view: 0.0.99 CLUT semantics

## Capture

The user held the character and camera stationary in the broad Destiny Islands
view. After an uninterrupted 31-second wait, the complete log was fetched once
from `ux0:data/kh1/kh1.log` over read-only FTP.

The selected interval is watchdog 201,388–231,432 ms, game frames
7,205–7,963. It contains 15 complete watchdog windows and 380 presented
pictures in 30.044 seconds. Startup confirms build 0.0.99, vitaGL, the native
renderer and no skipped draws or crash.

Raw capture (ignored build output):
`build/hw/3d-heavy-0.0.99/live/kh1-heavy.log`, 2,039,223 bytes, SHA-256
`6cbcf97fb84feb003f46e88b6278a70d89712af44636b40c48b8e3c5cef1de2e`.

## Performance result

| Measurement | 0.0.97 | 0.0.99 | Change |
| --- | ---: | ---: | ---: |
| Presented pictures/s | 12.450 | **12.648** | +1.59% |
| Game-thread CPU, ms/picture | 69.770 | 68.842 | -1.33% |
| GS-worker CPU, ms/picture | 58.794 | 56.453 | -3.98% |
| Graphics-thread CPU, ms/picture | 74.198 | 73.489 | -0.96% |
| Recording, ms/picture | 34.824 | 34.705 | -0.34% |
| Submission, ms/picture | 36.570 | 36.324 | -0.67% |
| Draw operation, ms/picture | 11.393 | 11.239 | -1.35% |
| Backend draw calls/picture | 674.088 | 664.989 | -1.35% |
| Draw operation, us/call | 16.901 | 16.902 | +0.01% |

The workload is close to 0.0.97 and remains at the same approximately 12.5 FPS
ceiling. The additional semantic counters show no measurable cost.

## CLUT result

Across the selected interval, all 68,844 CLUT boundaries were classified:

| CLUT property | Total | Share of CLUT boundaries |
| --- | ---: | ---: |
| GPU no-op (`src == 0`, `fill == 0`) | **68,844** | **100.00%** |
| CPU palette fill | 0 | 0% |
| Target readback | 0 | 0% |
| Changed palette slot | **66,076** | **95.99%** |
| Same palette slot | 2,768 | 4.02% |
| Exactly one intervening CLUT command | 58,140 | 84.45% |
| Redundant for the incoming draw | **0** | **0%** |
| Otherwise state-compatible draws | **0** | **0%** |

`GPU no-op` means that the command does not upload or read back palette bytes;
it does not mean that the command is semantically redundant. It records which
cached palette the following indexed draw must bind. Almost every boundary
changes that slot. The few same-slot cases do not intersect the single-command
and incoming-draw conditions required for a redundant boundary.

## Decision

Do not remove or cross CLUT commands. The hardware result found zero safe
candidates. Crossing the observed commands would join draws that sample
different palettes and would corrupt indexed-texture colours.

The dominant alternative boundary in this capture is now the kept index-list
draw: 63,485 occurrences, or 167.07 per presented picture. The next diagnostic
should distinguish its three producers:

1. renderer-B chain lists kept by `natbjk`;
2. map-operation lists kept by `natjc`; and
3. cached-run joined lists replayed by `natjcb`.

It should also count how many kept-list boundaries pass all state checks except
`xi32 == 2`. That will identify whether materializing a CPU-available kept list
into the frame ring can reduce draw count without reading GPU-only memory.
