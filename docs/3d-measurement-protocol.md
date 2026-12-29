# User-guided measurement of a heavy 3D scene

The next measurement targets a scene the user observes at roughly 10–20 FPS.
The purpose is to identify the limiting work before choosing another
optimization. The first pass keeps 0.0.73 and the current configuration, with
PPP enabled, and uses its existing watchdog telemetry. Do not restart the
application or replace its configuration while the user is reaching the scene.

## First pass: preserve the scene and collect a baseline

1. Record the area, camera direction and relevant enemies/effects. Keep the
   build, renderer, clocks, resolution, sound and cache conditions unchanged.
2. Once loading and initial shader preparation settle, collect approximately
   30 seconds with the player and camera stationary, facing the heavy view.
3. Identify that window before beginning another action. Collect approximately
   30 seconds of movement, combat or effects separately, when repeatable.
4. Fetch the game log after the agreed window, preserving it before any new
   application launch. Avoid continuous FTP polling during gameplay.
5. Retain the configuration and matching 0.0.73 ELF with the run metadata.
   Associate user actions with explicit frame/time ranges in the log. Do not
   classify a loading transition as steady gameplay.

The user controls all gameplay. A request to collect measurements does not
authorize a scripted route, simulated controller input or a scene change.

## What to analyze

| Evidence | Question |
|---|---|
| Presented-picture deltas over watchdog wall time | How fast does the scene actually present, and how variable is it? |
| Game, GS-worker and GPU-thread CPU time | Which threads carry the most CPU work? |
| Queue/ring/pool waits and frame pacing | Is a thread doing work or waiting for another stage? |
| DMA, VIF/VU1, PPP sends/batches and op timings | Which parts of the geometry/effects pipeline account for the work? |
| Separate `rec/submit` stages | Is the CPU cost primitive recording or driver submission? |
| Draws, triangles, primitive groups and coverage estimates | Is the scene dominated by geometry, state changes or potentially overlapping transparent effects? |
| Upload, texture-cache and CLUT counters | Is repeated transfer/decoding or cache churn significant? |
| Error counters and scene transitions | Is the sample valid and comparable? |

The game's frame count is not rendered FPS. Concurrent thread times overlap
and are not additive. With `recthread=0`, the older `recording:` busy-time line
includes submit work; prefer the separate `rec/submit` values. Coverage from
`fillstat` is the triangles' area inside the target since #527 (bounding boxes
before, several times more) and is not actual fragment execution or GPU
utilization. A large PPP batch ratio does not prove that particle calculations
or primitive recording became cheap.

## Deeper instrumentation, if the baseline requires it

Version 0.0.73 is a normal optimization build. It does not import the optional
PMU/GPU providers. Its normal log supports a broad pipeline investigation, but
it cannot supply statistical CPU call stacks, exclusive per-function timings
or a validated GPU shader ranking.

For additional CPU events and bounded GPU work observations, prepare a
matching diagnostic build using [Deep profiling](deep-profiling.md). Load the
exact validated providers before launching that build, then let the user
return to the scene. Schedule acquisition in the agreed scene; a default
early-frame capture can otherwise measure startup or another room. Do not
silently substitute the old 0.0.70 diagnostic for the current implementation.

Any additional builder timings should distinguish transform/build/conversion
work from submission and queue waits. Compare collection off/on on the same
diagnostic executable in the heavy scene to check measurement overhead.
`gputime=1` is also intrusive; do not enable it in the first baseline and then
attribute its frame-rate cost to the game optimization.

Once the limiting stage is supported by evidence, select one change and test
it in the same scene. An on/off comparison using the same executable can
isolate PPP's contribution, but a new uncontrolled route cannot.

The initial plan and future raw captures for this measurement are retained in
`build/hw/3d-heavy-0.0.73/`, outside Git. The completed first comparison is
[Destiny Islands broad view versus ground](destiny-islands-heavy-view-0.0.73.md),
with bounds, normalized costs and retained evidence.
