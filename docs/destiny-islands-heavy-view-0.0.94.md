# Integrated heavy-view hardware result — 0.0.94

The user installed 0.0.94 manually, loaded the same Destiny Islands save and
held the broad heavy view stationary. The capture used read-only FTP once at
each boundary, with no polling, remote control, configuration change or
application restart. The device log confirms build 0.0.94, vitaGL, native
rendering, wide view, ARM 444 MHz and GPU 222 MHz.

Evidence is retained outside Git in
`build/hw/3d-heavy-0.0.94/20261110-203342/`. The final log SHA-256 is
`623e06e741b88af1ede0bb7961a2e74756e1816e0a5186989c5422732108c8b1`;
the captured configuration SHA-256 is
`849f42396b7730b80a1802f35023b7810d447624f08e3958f71a1df048db9382`.

## Selected interval

The interior window covers watchdog **249,509–279,552 ms**, game frames
**7,620–8,386**, and 15 complete reporting intervals. Disc reads remain at 60.
It presents **383 pictures in 30.043 seconds: 12.748 pictures/s**. Individual
two-second windows range from **12.475 to 12.987 pictures/s**.

There are zero bad DMA sends, PPP fallbacks, native-matrix scalar fallbacks,
source changes, check-mode differences and explicit GPU waits in this interval.

## Comparison with 0.0.79

| Per presented picture | 0.0.79 supplied log | 0.0.94 live capture |
|---|---:|---:|
| Presentation rate | 11.418 FPS | **12.748 FPS** |
| Game-thread CPU | 76.274 ms | **68.460 ms** |
| GS-worker CPU | 62.257 ms | **56.347 ms** |
| Graphics-thread CPU | 70.020 ms | 70.969 ms |
| Recording, submit excluded | **29.991 ms** | 32.684 ms |
| Submission | 35.959 ms | **35.499 ms** |
| Native-source triangles | 53,792 | 54,584 |
| Backend draw calls | 641.023 | **599.935** |
| Texture-cache get | 4.181 ms | **3.120 ms** |

The new session is approximately **11.6% faster** than the 0.0.79 session.
Native-source triangle work is 1.5% higher, while backend draws are 6.4% lower.
The game and GS threads are approximately 10.2% and 9.5% cheaper per picture;
the graphics thread does not improve. The game-side broad "rest" category falls
from 46.82 to 36.16 ms/picture, while DMA walks rise from 33.95 to 36.58.

This is promising and consistent with useful merged work, especially because
the geometry is not simply lower. It remains a separate-session comparison,
not a causal same-build A/B. Camera, effects and scheduling can still account
for part of the difference.

## Coverage of merged features

### Executed heavily

- `gifbulk=1` processes **1,497,484 vertices**, approximately 3,910 per
  picture. PPP reports 95,683 sends in 766 owned batches and zero fallbacks.
- The log explicitly reports `vu0r=0xff fast`. It runs 8,320 b3870 and 43,584
  b8198 calls. The matrix subset performs approximately **1,202 NEON transforms
  per picture**, with zero scalar fallback.
- `texsrc=1` binds 84,964 uploads, including 7,822 repeated bindings. No source
  changes before use are detected. 486,157 blocks are still stored when later
  read, and no texture lookup is decoded directly from a source in this window.
- `primprep=1` remains active. The merged path now presents substantial strip
  coverage: 750,298 strip triangles and 749,000 reused batch keys.

These counters prove that `gifbulk`, `vu0rfast`, `texsrc` and `primprep` are
real participants in this scene. They do not by themselves assign the observed
FPS difference to one feature.

### Inactive in this view

- `pppstrip=1`: zero XYZ2 strip vertices and zero per-kick alternatives;
- `upkmask=1`: zero masked unpacks on its fast path;
- `natp0near=0`: no P0/P4 batch crosses or falls behind the near plane;
- no periodic P5/P6/P7/P8/P14/P16 activity is reported, and the VU1-program
  list contains none of those programs.

Those features may help other routes, but they cannot explain this heavy-view
result.

## What limits 0.0.94 here

The graphics thread is now the largest reported CPU consumer at approximately
70.97 ms/picture. With `recthread=0`, recording and submission run serially on
that thread. Submission is almost unchanged at 35.50 ms/picture. Its reported
components include approximately 11.20 ms in draw calls, 5.55 ms in target
uploads, 2.89 ms in palette readbacks and 5.02 ms in scene begin/end calls.

Recording rises to 32.68 ms/picture even though its sampled batching/new-command
part falls from 6.63 to 5.87 ms. The integrated stream now carries about 1,959
strip triangles per picture through the prepared strip path. Instrumentation
categories are nested and scheduling differs, so this observation does not
identify one regression by itself.

The next controlled test should use this same 0.0.94 executable and view, with
only the covered particle/builder group disabled:

```text
gifbulk=0
vu0rfast=0
pppstrip=0
```

`pppstrip` has zero coverage but belongs to the same merged group. Alternate
on/off order over at least two pairs before claiming a small gain. Keep
`texsrc=1` for that comparison; test `texsrc=0` separately only afterward.
This same-build A/B can determine how much of the lower game/GS cost belongs to
bulk vertices and fast VU0 operations. A resolution A/B is still the following
diagnostic if submission remains the limit.
