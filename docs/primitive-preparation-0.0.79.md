# Reuse primitive preparation while recording — 0.0.79

The [0.0.78 heavy-view capture](destiny-islands-heavy-view-0.0.78.md) confirmed
that native model projections execute, while presentation remains near 10 FPS.
Recording and submission each take approximately 36–37 ms per picture. This
iteration targets repeated CPU preparation in primitive recording. The
[user-supplied hardware log review](destiny-islands-heavy-view-0.0.79.md)
confirms that the path is active and reduces recorder-side work, but does not
demonstrate a controlled or noticeable frame-rate gain.

## Repeated work found in the recorder

The recording queue can combine adjacent primitive operations with identical
arguments into one operation. Within `r_prim`, each primitive previously:

1. Initialized another primitive assembler and fed its already completed GS
   vertices through it.
2. Rebuilt the vertex-conversion context from the same pass, depth format,
   PRIM and texture dimensions.
3. Reconstructed the same batch key before running the batcher's per-primitive
   grouping, transfer and draw-order logic.

`r_strip` already prepared one vertex context per operation, but still rebuilt
the batch key for every emitted triangle. These operations process state that
the ordered queue has already fixed for the whole operation.

## Implementation and boundaries

With `primprep=1`, `r_prim` prepares its vertex context and batch key once per
queued operation. Complete points, lines and triangles copy their one, two or
three input vertices directly. Strip/fan kicks received by `r_prim` are already
complete primitives in GS order, as in the old normalized-list path. Flat
shading copies only RGBA from the last vertex; Z, fog, Q and texture coordinates
remain per vertex. Copies have fixed sizes. Sprites and other input shapes use
the existing assembler, including its rectangle corner and provoking-color
rules.

`r_strip` reuses one prepared key for its emitted triangles. Its strip masks,
triangle order, vertex conversion and flat-color handling are unchanged.
Original input signatures are retained in both paths.

New `kh1_cmd_prim_key` / `kh1_batch_prim_key_sig` APIs accept an independently
stored immutable key equal to `kh1_batch_key(d,p)`. All per-primitive batch
logic still runs: DATE separation, feedback protection, column-group matching,
partial replay, widening, transfer barriers and event ordering. Commands and
vertices are copied into the existing owned rings and group storage. The key
is local to one queued operation; it is not reused across state operations,
transfers, frames or texture-binding updates. The original APIs remain
available and build their key normally.

This change preserves the submission list while reducing CPU work to prepare
it. It does not reorder or omit draws, change shaders, reduce resolution or
modify vitaGL. The driver and GPU receive the same workload when validation
succeeds.

## Defaults, comparison and counters

`primprep=1` is the compiled default and appears in both configuration
templates. Existing configs without the key enable it. To compare within this
build, set `primprep=0` and restart. That selects the old assembler and
per-primitive preparation path on the shared refactored batcher; it is not a
binary-identical reproduction of 0.0.78. The host control is
`KH1_HOST_PRIMPREP`.

Startup reports the effective switch. The watchdog adds:

```text
primitive preparation (primprep=1): N ops, N primitives, N direct lists,
N vertex contexts and N batch keys reused; N strip triangles
```

These are reporting-window deltas. Operations include `r_prim` and `r_strip`;
the primitive count covers `r_prim`, with strip triangles counted separately.
Direct lists are a subset of the primitive count. Context reuse counts the
additional primitives in a combined `r_prim` operation. Key reuse covers both
paths for visible draw states. No-op states do not count avoided key builds.
Counters accumulate once per operation, rather than adding timing calls per
vertex. They count avoided repeated preparation, not elapsed time, fewer draw
calls or a demonstrated speedup. Queue grouping and snapshot boundaries can
vary with scheduling.

The existing native projections, texture-cache improvements and coverage
controls remain enabled. Deep profiling stays opt-in; no new Vita plugin is
required.

## Validation

`tests/host/primprep_test.c` compares **60,000 primitive and GPU-vertex
conversions** against the original assembler, covering all primitive types,
flat/Gouraud colors, UV/STQ, multiple depth formats, offsets/scales, sprites
and fallback input sizes. All output bytes match; 25,640 cases use direct
lists.

Another **40,000 batch steps** compare complete batcher state and ordered event
hashes between normal and prepared-key APIs. The stream exercises changed
keys, no-op and multi-pass states, DATE, feedback, breaks, column repetition,
partial replay and frame boundaries. It prepares 6,005 keys for that test
stream and produces event hash `cafc4ff4`. A separate reference executable
uses the pre-change `batch.c` from commit `2ca9a29`, with a shim routing the
prepared API back to the old implementation; its event hash matches. The final
x86 and Cortex-A9 ARM/QEMU tests both pass. Generated reference code, binaries
and logs remain in ignored `build/reports/primprep-0.0.79/`.

The new test is integrated into `tests/port_selftest.sh`, including its ARM
case when the cross compiler and QEMU are available. A complete-game replay
also compares `primprep=0` and `primprep=1`; the submission hash includes pass
and command fields, vertex/uniform ring bytes, and uploaded texture/palette
contents. That check complements GS state/memory checkpoints and the focused
vertex/event tests. Host emulation is a correctness check, not a Vita FPS
benchmark or native-GPU visual validation.

For the full submission comparison, enable both `KH1_HOST_SUBHASH=1` and
`KH1_HOST_CLOCK=1`: the latter registers the exit report that prints the hash
and drains pending recording work. Use `KH1_HOST_GPUQ=1`, `KH1_HOST_RECQ=1`
and the same pad/save/frame limit for both `KH1_HOST_PRIMPREP=0` and `1` runs.
An absent submission summary is not a matching hash; it requires correcting
the capture setup and repeating that check.

The completed **5,800-frame off/on replay passes**: both runs hand 4,413
nonempty frames to submission, with **16,793 passes, 818,515 commands and
247,624 draw commands**. The full submission hash is **`035d933d`** in both
runs, including **873,590 KiB of vertex-ring bytes**. All 23 GS state/memory
checkpoints also match. Reuse/direct-list counters are nonzero with the
optimization enabled and zero with it disabled. This validates the exercised
submission stream and preparation coverage without claiming pixel-level
hardware validation or a speedup.

## Build and user-guided hardware check

Using Python 3.11+ and the existing VitaSDK/local vitaGL setup:

```sh
KH1_DEEP_PROFILE=0 python3 scripts/build_vpk.py --version 0.0.79 --lang ptbr
```

The user uploads and installs the versioned VPK, loads the same save and
returns to the same heavy view. First confirm `primprep=1`, nonzero direct-list
or reuse counters and no lost commands. Compare recording and submission
elapsed time, FPS and thread CPU at the same camera, clocks and resolution.
Check flat-colored effects, trails, sprites, HUD, fades and transitions. The
user guides gameplay and any timed capture; no hardware measurement is started
automatically by building this version.

The completed normal PT-BR build compiles all 517 game files and links 1,984
objects. The full `tests/port_selftest.sh` passes, and the standalone final
ARM primitive-preparation test passes. The Linux asset audit passes. Package
CRC, required files, SELF magic, title/version and SHA-256 checks pass; the
archived ELF contains the new switch, statistics and prepared-key entry points.
No profiler modules are bundled. Matching symbols and metadata are retained
in `build/symbols/0.0.79/kh1.elf` and `build/reports/0.0.79.json`.

## Hardware result

The final 30.040 seconds of the supplied 0.0.79 log present 343 pictures
(11.418 pictures/s). `primprep=1` directly handles 338,863 primitive lists and
reuses 330,297 contexts and keys in that interval, so the hardware path is not
disabled or unexercised. Recording is approximately 29.99 ms per picture,
versus 36.17 ms in the separate 0.0.78 capture, while submission remains
approximately 35.96 ms per picture. Because 0.0.79 also submits fewer draws and
triangles in a separately positioned session, this is not a causal A/B speedup
claim. The user's report of no noticeable improvement is consistent with the
unchanged submission workload remaining large.

The next focus is command submission, scene/pass transitions and target
upload/readback work, not further primitive-preparation micro-optimization.
