# Destiny Islands heavy view: 0.0.97 matrix-overlap joins

## Capture

The user held the character and camera stationary in the broad Destiny Islands
view. No FTP polling occurred during the measurement. The complete log was
fetched once after the 30-second window.

The selected interval is watchdog 157,306–187,347 ms, game frames
5,518–6,266. It contains 15 complete watchdog windows and 374 presented
pictures in 30.041 seconds. The two later windows are excluded because the user
had already been told that the stationary capture was complete and could move
the camera.

The log confirms build 0.0.97, `natvboverlap=1`, `unirows=1`, no skipped draws
and no crash.

Raw capture (ignored build output):
`build/hw/3d-heavy-0.0.97/kh1-heavy.log`, 1,649,509 bytes, SHA-256
`cd1ab1d008c1ed056106a6d281d97546c8c630e1c2b0fe7f35258efd5f826e41`.

## Performance result

| Measurement | 0.0.96 | 0.0.97 | Change |
| --- | ---: | ---: | ---: |
| Presented pictures/s | 12.649 | **12.450** | -1.57% |
| Game-thread CPU, ms/picture | 68.971 | 69.770 | +1.16% |
| GS-worker CPU, ms/picture | 57.337 | 58.794 | +2.54% |
| Graphics-thread CPU, ms/picture | 72.950 | 74.198 | +1.71% |
| Recording, ms/picture | 33.990 | 34.824 | +2.45% |
| Submission, ms/picture | 36.161 | 36.570 | +1.13% |
| Draw operation, ms/picture | 11.082 | 11.393 | +2.81% |
| Backend draw calls/picture | 637.679 | 674.088 | +5.71% |
| Draw operation, us/call | 17.378 | **16.901** | -2.74% |

The 0.0.97 window contains 5.7% more backend draw calls, so the total-time and
FPS differences are not an isolated cost of `natvboverlap`. The optimization
cannot create a draw: it either joins two existing adjacent draws or leaves the
old path unchanged. The scene/camera state therefore was not identical enough
for a direct performance A/B. The result still establishes that there is no
visible improvement in the stationary heavy view.

## Coverage of the new join

Across the selected interval:

- 23 cached runs joined because their overlapping matrices were identical;
- all 23 occurred in the first watchdog window;
- the following 14 stationary windows had zero identical-overlap joins;
- 3,740 overlaps had different bytes and correctly remained separate;
- the existing join path joined 23,566 cached runs for other reasons; and
- about 130,715 runs began after another command, approximately 350 per
  presented picture.

The `a home before the draw's matrices' end` total includes the differing
overlaps because that remains their final rejection category. In a typical
steady window, about 250 overlaps differed and none matched.

After the stationary window, the two excluded movement/transition windows
reported 315 and 96 identical-overlap joins. This suggests the path can remove
about eight draws per picture during some camera movement or changing scene
state. That observation is not a controlled performance result, but it is a
reason to keep the safe optimization enabled: its strict equality rule
preserves the old path whenever it cannot help.

## Decision

Keep `natvboverlap=1` enabled by default, but do not pursue more matrix-overlap
work. It has effectively no coverage in the stable heavy view and cannot solve
the approximately 12.5 FPS ceiling.

The next target is the much larger `after another command` category: about 350
cached runs per picture. Before changing ordering, add exact low-cost reason
counters that separate at least:

1. no preceding draw/current command;
2. a preceding transfer, texture upload or CLUT command;
3. a kept index-list draw (`xi32 == 2`) that cannot currently be extended;
4. a pass split or held command; and
5. any other structural rejection.

That classification will distinguish unavoidable texture/target ordering from
the likely opportunity to extend or replay kept index lists. It should be part
of the next normal build, not an intrusive profiler. The next implementation
must continue to preserve command order and state exactly.
