# Destiny Islands heavy view: 0.0.98 boundary classification

## Capture

The user held the character and camera stationary in the broad Destiny Islands
view. The complete log was fetched once from `ux0:data/kh1/kh1.log` over
read-only FTP after the measurement window; no FTP polling occurred during the
window.

The selected interval is watchdog 95,237–125,281 ms, game frames 4,022–4,798.
It contains 15 complete watchdog windows and 389 presented pictures in 30.044
seconds. Startup confirms build 0.0.98, vitaGL, the native renderer,
`natvbjoin=1`, `natvboverlap=1`, `unirows=1`, and no skipped draws or crash.

Raw capture (ignored build output):
`build/hw/3d-heavy-0.0.98/live/kh1-heavy-live.log`, 1,079,055 bytes, SHA-256
`32d1e7a28a61f708ef38acc0c9e18fdedca1d012962aea280239f715396f8481`.

## Performance result

| Measurement | 0.0.97 | 0.0.98 | Change |
| --- | ---: | ---: | ---: |
| Presented pictures/s | 12.450 | **12.948** | +4.00% |
| Game-thread CPU, ms/picture | 69.770 | 67.728 | -2.93% |
| GS-worker CPU, ms/picture | 58.794 | 56.015 | -4.73% |
| Graphics-thread CPU, ms/picture | 74.198 | 76.044 | +2.49% |
| Recording, ms/picture | 34.824 | 39.450 | +13.29% |
| Submission, ms/picture | 36.570 | 36.411 | -0.43% |
| Draw operation, ms/picture | 11.393 | 10.424 | -8.51% |
| Backend draw calls/picture | 674.088 | 594.956 | -11.74% |
| Draw operation, us/call | 16.901 | 17.521 | +3.67% |

The classifier does not change rendering decisions, and this window contains
11.7% fewer backend draw calls per picture than 0.0.97. The apparent FPS gain
is therefore not attributed to 0.0.98; the scene/camera workload was not an
exact A/B match. The result remains in the same approximately 13 FPS range.

## Boundary distribution

The detailed counters exactly sum to all 77,694 broad
`after another command` rejections:

| Boundary reason | 30-second total | Per picture | Share |
| --- | ---: | ---: | ---: |
| CLUT/palette command | **70,709** | **181.77** | **91.01%** |
| Kept index-list draw | 5,821 | 14.96 | 7.49% |
| Held command | 1,164 | 2.99 | 1.50% |
| No current draw | 0 | 0 | 0% |
| Dropped command | 0 | 0 | 0% |
| Upload | 0 | 0 | 0% |
| Copy | 0 | 0 | 0% |
| Texture upload | 0 | 0 | 0% |
| Other command | 0 | 0 | 0% |
| Pass split | 0 | 0 | 0% |
| Non-native draw | 0 | 0 | 0% |
| Otherwise ineligible draw | 0 | 0 | 0% |

The classification is decisive: ordinary uploads, copies and pass splits are
not the reason cached draws stop joining in this stationary heavy view. CLUT
commands account for nine of every ten boundary rejections.

## Decision

Do not attempt a general command reorder and do not pursue the smaller
kept-list path yet. The next investigation should split the CLUT category
without changing its ordering:

1. palette metadata commands (`fill == 0`) versus real palette fills;
2. fills from a render target/readback versus CPU-backed palette data;
3. same palette slot as the preceding draw versus a changed slot; and
4. cases where the draws on both sides would otherwise have compatible batch
   keys, matrices and index span.

Only the fourth group can quantify a real draw-join opportunity. A CLUT command
may carry a required palette update or dependency, so the current 70,709 count
must not be treated as 70,709 safely removable commands. The next change should
remain diagnostic until those semantics are separated.
