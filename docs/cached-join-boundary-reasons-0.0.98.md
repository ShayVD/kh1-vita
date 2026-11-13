# Cached-join boundary reasons (0.0.98)

## Purpose

The 0.0.97 stationary Destiny Islands capture showed approximately 350 cached
runs per presented picture in the broad `after another command` rejection
category. That category was much larger than the safe matrix-overlap
opportunity, but it combined unrelated causes and was not precise enough to
justify reordering or extending commands.

Build 0.0.98 therefore adds non-intrusive counters to the existing early exit
in `vb_join`. It does not change whether any run joins, command ordering,
uniform data, index data, passes, or render state.

## Classification

Every increment of `kh1_cmd_natvb_nojoin[0]` now increments exactly one entry
of `kh1_cmd_natvb_boundary`:

| Log field | Meaning |
| --- | --- |
| `no-current` | No preceding open draw exists. This normally includes the first cached run in a sequence. |
| `dropped` | The command recorder has exhausted its command capacity. |
| `after upload` | An image upload command follows the preceding draw. |
| `copy` | A GS local-to-local copy follows the preceding draw. |
| `CLUT` | A palette command follows the preceding draw. |
| `texture` | A decoded texture upload follows the preceding draw. |
| `other-command` | A different command separates the runs. |
| `split` | The recorder requires a render-pass split. |
| `held` | A held column group prevents extension of the draw. |
| `kept-list` | The preceding draw reads a kept 32-bit index list (`xi32 == 2`) and cannot currently be extended. |
| `no-native-draw` | The preceding draw is not an extendable cached native draw. |
| `ineligible-draw` | The cached draw is lost, samples a wide target, belongs to another pass, or the native arena is unavailable. |

The Vita watchdog emits one `kh1-vita: natvb boundary:` line per interval.
All values are interval deltas, matching the existing cached-join report.

## Cost and safety

The classification runs only on cached runs that the existing code already
rejects at the first boundary check. It adds a few integer comparisons and one
counter increment to that rejection path. No deep profiler, per-draw text log,
allocation, timer, or GPU synchronization is introduced.

The host command-buffer suite passes 85 checks. It verifies the first-run,
upload-boundary and kept-list categories and verifies that the detailed reasons
sum exactly to the broad boundary-rejection count.

## Hardware procedure

Use the same stationary broad Destiny Islands view as the 0.0.96 and 0.0.97
captures:

1. Load the save and hold the character and camera still.
2. Allow the scene to settle.
3. Capture at least 30 seconds without polling FTP during the window.
4. Fetch the complete log once after the window.
5. Sum only complete watchdog intervals from that stationary period.

The first decision after the capture should follow the dominant reason:

- `kept-list`: investigate safe extension or replay of kept index lists;
- transfer/CLUT/texture: quantify whether the command is required there before
  considering any ordering change;
- `no-current`: identify why cached sequences repeatedly start new draws;
- split/held/pass conditions: inspect pass construction rather than cached
  matrix or index handling.

No ordering optimization should be implemented until the hardware distribution
identifies a dominant, semantically safe target.
