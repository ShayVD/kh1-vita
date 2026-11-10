# Heavy-view log review — 0.0.79

The user supplied `build/VPK/kh1.log` after testing 0.0.79 in the heavy
Destiny Islands view and reported no noticeable performance improvement. No
device access or live measurement was used for this review. The supplied file
is 5,197,354 bytes and has SHA-256
`38ac626ab72ca055900ed06c16eecc850668151c9bb502e54a69672b6927f3bd`.

Startup confirms build 0.0.79, vitaGL, ARM 444 MHz, GPU 222 MHz and the expected
defaults: `pppnative=1`, `vu0rmat=1`, `vu0rcover=1`, `primprep=1`,
`texslots=256` and `texindex=1`. There is no crash, bad DMA send, PPP fallback,
native-matrix scalar fallback, texture eviction or texture decode in the
selected steady interval.

## Selected interval

The final 15 complete watchdog windows cover **617,923–647,963 ms**, game
frames **16,064–16,750**, with the disc-read count fixed at 62. They present
**343 pictures in 30.040 seconds: 11.418 pictures/s**. Individual two-second
windows range from **10.984 to 11.489 pictures/s**.

This is numerically above the 0.0.78 capture's 10.287 pictures/s, but it is not
a controlled on/off result. The user positioned the camera in separate
sessions, and 0.0.79 submits approximately 3.5% fewer backend draws and 1.2%
fewer native-source triangles per picture. The difference can therefore
include workload and camera variation. It does not establish a causal or
visually meaningful frame-rate gain from primitive preparation.

## Primitive-preparation coverage

The new path is enabled and heavily exercised. Across the selected interval it
reports:

- 29,475 combined recording operations;
- 359,772 raw primitives, or approximately 1,049 per presented picture;
- 338,863 direct lists, or approximately 988 per picture;
- 330,297 vertex contexts and 330,297 batch keys reused, approximately 963 of
  each per picture.

Consequently, the absence of a noticeable gain is not caused by a disabled
switch or a coverage miss. The optimization removes repeated CPU preparation,
but intentionally preserves every batch decision, command, pass, transfer and
draw sent to vitaGL.

## Comparison with 0.0.78

| Per presented picture | 0.0.78 | 0.0.79 supplied log |
|---|---:|---:|
| Presentation rate | 10.287 FPS | 11.418 FPS |
| Game-thread CPU | 83.152 ms | 76.274 ms |
| GS-worker CPU | 70.531 ms | 62.257 ms |
| Graphics-thread CPU | 76.916 ms | 70.020 ms |
| Recording, submit excluded | 36.168 ms | 29.991 ms |
| Submission | 36.916 ms | 35.959 ms |
| Native-source triangles | 54,437 | 53,792 |
| Backend draw calls | 664.023 | 641.023 |
| Texture-cache get | 4.337 ms | 4.181 ms |

The total recording counter is approximately 6.18 ms/picture lower. That is
consistent with less recorder-side work, but it cannot be assigned wholly to
`primprep` because the workload is also lower and this was not a same-build
`primprep=0/1` comparison. The sampled `batcher and new commands` component is
essentially unchanged (6.563 versus 6.633 ms/picture), as expected: all
per-primitive batch logic still runs. Submission changes little and remains
larger than recording.

Thread times overlap and must not be added into a frame time. The game thread
is now the largest reported CPU consumer, while the graphics thread still runs
recording and submission serially with `recthread=0`. The game-side split is
approximately 33.95 ms/picture in DMA walks, 46.82 ms in the remaining game
work and 6.72 ms waiting for the GS worker. This means that eliminating only
the preparation cost cannot by itself move this scene toward 30 FPS.

## Next focus

Do not extend primitive-context or matrix micro-optimizations as the immediate
next step. The next graphics investigation should target the **submission
workload that 0.0.79 deliberately leaves unchanged**:

- approximately 641 backend draws per picture and 11.74 ms/picture in reported
  draw calls;
- approximately 5.22 ms/picture in target uploads;
- approximately 3.01 ms/picture in palette readbacks;
- approximately 5.20 ms/picture in scene begin/end calls.

First attribute scene breaks, draw-join failures and target upload/readback
dependencies to their passes. Then select a repeated state transition, safe
adjacent draw group or avoidable target operation while preserving painter
order, DATE/feedback behavior, palettes and render-target dependencies. A
change at this layer can reduce the driver/GPU command stream instead of only
preparing the same stream faster.

The game thread is close enough to the graphics thread that it becomes the
next limiter if submission falls. Its VIF1/DMA walks and broad "rest" category
should therefore remain the following focus, using narrower counters before
another implementation.
