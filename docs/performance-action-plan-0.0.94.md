# Integrated performance action plan — 0.0.94

## Why the plan changes

The 0.0.79 Destiny Islands log proves that primitive preparation is active and
reduces recorder-side work, but does not establish a noticeable causal FPS
gain. In its final steady 30.040-second window the port presents 11.418
pictures/s. Per picture, the game, GS and graphics threads report 76.27, 62.26
and 70.02 ms of CPU time; recording and submission report 29.99 and 35.96 ms.
The threads overlap, so these numbers must not be added. They show that no
single additional arithmetic micro-optimization is likely to move the scene
substantially by itself.

The merge of `origin/main` adds several larger changes on top of the 0.0.79
work. They are retained in the integrated build, with their normal comparison
switches:

- `gifbulk=1`, `vu0rfast=1` and `pppstrip=1`: bulk particle GIF vertices,
  inline/NEON VU0-builder operations and strip hand-off;
- `texsrc=1`: renderer-B texture uploads bound to their EE source instead of
  being compared and stored immediately in GS memory;
- native P5, P6, P7, P8, P14 and P16 paths, plus the additional game-math NEON
  overrides;
- `upkmask=1` and the additional native Gummi path;
- `natp0near=0` on Vita, avoiding near-plane work that hardware testing found
  unnecessary on the real GPU.

These features are not one uniform expected gain. Existing hardware evidence
shows that `texsrc=1` reduces image-piece work by approximately 14% but only
reduces total GS-worker time by approximately 0.5%, with no measurable FPS
change on its tested Dive route. `natp0near=0` improved a Traverse Town walk by
approximately 3.5% in paired Vita runs. The 0.0.93 particle/VU0 group has strong
host and ARM exactness/coverage evidence, but its Vita performance measurement
was still pending in the merged documentation. Several native VU1 programs and
the Gummi changes are route-specific and may have zero coverage in the heavy
Destiny Islands view.

The correct question for 0.0.94 is therefore not whether every merged feature
is faster everywhere. It is which group executes in the target scene, reduces
the limiting stage and preserves the picture.

## Validation of the integrated source

The conflict resolution keeps both sides of all three overlapping changes:

- the 256-slot layout index and the new source-backed texture fields coexist in
  `KH1TexCache`;
- `vu0rmat`, `vu0rcover`, `primprep` and `vu0rfast` are all parsed;
- the translator keeps the 0.0.78 coverage/matrix fusion and the new store-aware
  register analysis.

The complete host suite passes. The complete Cortex-A9/NEON suite also passes,
including 60,000 matrix states, 60,000 primitive conversions, 40,000 batch
steps, 300,000 VU1 NEON cases and 1,148,000 VU0-operation checks. The merge
exposed a test-only link failure because the expanded VU1 translation brought
unused `natvb` functions into the ARM test object. Function/data sections and
linker garbage collection now remove those unreachable functions; the focused
and complete ARM runs pass. The proprietary-asset audit passes.

## Measurement sequence

### 1. Integrated baseline

Install 0.0.94 manually, load the same save and hold the same broad Destiny
Islands view for at least 40 seconds. Select an interior 30-second interval.
Confirm the startup version and defaults, then record:

- pictures/s and per-window range;
- game, GS-worker and graphics-thread CPU per picture;
- recording and submission separately;
- backend draws, native-source triangles, scene counts, target uploads and
  palette readbacks;
- coverage for `gifbulk`, `vu0rfast`, the native VU1 programs, `texsrc` and
  `primprep`;
- bad DMA, fallbacks, differences, source changes and cache churn.

This answers whether the integrated package is better than the prior session,
but it is still a separate-session comparison and does not assign causality.

### 2. Same-build grouped A/B

Only groups with nonzero coverage in the baseline deserve an A/B. Keep the
save, camera, clocks, resolution and all unrelated switches fixed. Alternate
the order when repeating runs.

1. Particle/builder group: defaults against
   `gifbulk=0 vu0rfast=0 pppstrip=0`.
2. Texture-source group: `texsrc=1` against `texsrc=0` only if bindings and
   source-backed texture hits are nonzero.
3. Native-program group: disable only a P5/P6/P7/P8/P14/P16 path whose counter
   is nonzero; do not group inactive programs into the conclusion.

Use at least two alternating pairs for a small claimed gain. Compare workload
as well as FPS; a camera run with fewer draws or triangles is not a valid
causal result. Check modes are for correctness and must not be used as the
performance-on measurement.

### 3. CPU/driver versus GPU precision test

If submission remains approximately 30–36 ms/picture, one temporary resolution
A/B at the same view is more informative than another broad CPU profile. A
large FPS or draw-call-time change at lower resolution indicates GPU/fill or an
implicit driver wait; little change points to CPU command construction and
driver call overhead. Restore full resolution after the diagnostic run.

The normal explicit GPU-wait counter is insufficient by itself: zero explicit
wait does not exclude time blocked inside a driver call. Retain the existing
per-call categories (draw, scene begin/end, target upload and palette readback)
and add narrower instrumentation only around the category that remains large.

## Implementation order after measurement

1. If particle/VU0 coverage is high and its A/B wins, keep the merged defaults
   and continue the unfinished native-particle operation so vertices are not
   converted and recorded through the remaining per-kick path.
2. If submission remains the graphics limit, reduce the command stream itself:
   attribute scene breaks and draw-join failures, then remove one proven
   redundant state transition, safe adjacent draw boundary or target
   upload/readback. Preserve painter order, DATE/feedback behavior, palettes
   and target dependencies.
3. If resolution affects performance materially, investigate shader/fill and
   render-target bandwidth before more CPU-side batching.
4. Once graphics submission falls, remeasure. The game thread is already close
   to the graphics thread; its approximately 34 ms/picture of DMA walks and
   broad remaining-game cost become the next limit. Use path counters or a
   short PMU sample to select a specific VIF1/game function before changing it.

This sequence provides enough precision to choose structural work. Deep
profiling is not required before the 0.0.94 baseline; it becomes useful only
when the grouped A/B and resolution test still cannot identify the limiting
stage.

## First integrated baseline result

The [live 0.0.94 heavy-view capture](destiny-islands-heavy-view-0.0.94.md)
presents 383 pictures in 30.043 seconds (**12.748 pictures/s**), versus 11.418
in the separate 0.0.79 session. Geometry is comparable and slightly higher in
native-source triangles. The game and GS threads fall by approximately 10%,
while the graphics thread remains approximately 71 ms/picture and submission
remains approximately 35.5 ms/picture.

`gifbulk` and `vu0rfast` have strong coverage; `texsrc` and `primprep` are also
active. `pppstrip`, `upkmask`, `natp0near` and the newly native P5/P6/P7/P8/P14/
P16 paths have no observed coverage in this view. The next measurement is the
same-build particle/builder grouped A/B, not another implementation or a broad
profile.
