# Destiny Islands P2a: persistent opaque planning and P0 descriptor lookup

Implementation date: 2026-11-12. Source baseline: `7471e23`, branch `feat-vitaGL`.
Status: implementation and host/ARM validation; no new Vita performance result.
This is the first bounded slice of P2 in the
[hardware roadmap](destiny-islands-30fps-hardware-roadmap.md), not the complete
persistent command-queue architecture.

## P1 decision using the available samples

The user ended the exact-view repetition campaign and instructed us to use the
four existing samples. No additional P1 repetition is required before advancing.

| 0.0.105 diagnostic-off condition | Run 1 pictures/s | Run 2 pictures/s |
| --- | ---: | ---: |
| Split index cache | 13.51258 | 13.50909 |
| Shared index cache | 13.44396 | 13.39479 |

The samples do not demonstrate a substantial end-to-end improvement or a
30 FPS path from cache partitioning alone. Split mode had full map cache reuse
in both samples; chain pressure remained. The second shared run had 7.55% more
draw API calls per picture than the first, so the small cadence differences
cannot be causally assigned to partitioning. Approximate manual positioning is
an accepted constraint; record workload differences instead of requiring an
identical screen. The reports and raw samples remain available.

Keep the existing default split policy as the development baseline because it
isolates map lifetime from chain pressure; this is an engineering choice, not a
claim of proven FPS superiority. Keep its explicit off switch. Advance to
avoiding repeated CPU work instead of tuning quotas on this small dataset.

The device configuration was checked against the last staged P1 readback and
then restored from `benchmark-0.0.105-first-control/config-original.txt`.
Upload/download byte comparison passed. Snapshots are under
`build/reports/map-plan/`. No executable was changed or remotely restarted.
The running process retains its launch settings; the original config takes
effect on the next launch. In 0.0.106 the new performance options default on.

## What the existing renderer already avoids

`natgrid` already replays validated map cells without rewalking their VIF words
or redispatching their VU programs. `natgridpin`, `natgridchain`, `natgridsort`
and `natjc` already reuse geometry and joined index lists. Reimplementing those
same caches would not eliminate the remaining per-frame work.

This patch targets two remaining pieces of CPU work without retaining final
commands containing dynamic camera or GS state.

### Game thread: immutable material identities and opaque order plans

`host/port/natgrid.c`, option `natgridplan=1`:

- Intern recorded DIRECT packets by exact content. Their snapshots in `qws`
  are immutable until the existing synchronized grid reset. First use hashes
  the packet and resolves candidates with full byte equality; subsequent use
  reads its material identity without hashing or re-comparing the packet.
  Canonical identities do not represent current VRAM/palette contents.
- Cache one opaque flush's group order and sorted permutation of source batch
  indices. A hit compares every current batch pointer/state index and every
  DIRECT material identity, with matching batch/DIRECT counts. It skips
  rebuilding group counts, prefix offsets and insertion sorts.
- Replay the permutation using this flush's entry pointers and `tw` values.
  Emit the same DIRECTs, PATH1 counts and runs in the same order as the previous
  sorting implementation, including the final state-only DIRECT and last `tw`.
- Reset material identities and plan validity when the grid resets, after the
  existing flush/readers synchronization. Changed source DIRECTs still fail
  the original exact replay checks. Existing geometry pin, visibility and
  source validation is retained without expanding periodic-trust heuristics.

Only the already sorted opaque P0 path uses this plan. P2/P3 material ordering
and translucent order are unchanged. Disabling `natgridchain` or
`natgridplan` uses the previous grouping code. A changed visible list safely
builds a new plan; there is no requirement that the camera remain fixed.

The plan is a permutation, not ownership of GPU geometry. A geometry entry
reused at the same address still goes through the existing cell pin/visibility
checks; the plan consumes the current validated entry. No queued pointer to the
mutable plan is published. Multiple changing flush shapes can thrash the one
cached plan and make this optimization ineffective; counters expose this.

### Graphics recording thread: validated P0 descriptor hints

`host/port/cmdbuf.c`, option `natjcplan=1`:

- A 256-slot hint table points into existing `natjc` map descriptors. P0 hints
  use the first geometry address and record count for candidate selection.
- Every hit must match descriptor generation, live/in-map status, producer,
  record count and all four static identity words of every record. Hash or
  pointer equality alone never authorizes reuse.
- The original geometry page-epoch checksum is still checked before using
  the descriptor. Invalidation rebuilds through the original allocator;
  generation mismatches and collisions fall back to the original hash lookup.
- A validated hit skips the per-record hash calculations and bucket search.
  Current matrices, fragment state, culling and lifetime sequence numbers still
  pass through the existing recorder. Hints clear on index-cache reset.

P2/P3 map-form records and disabled mode retain hashing during the original
record-collection pass. No cache capacity, GPU lifetime policy, draw merge rule,
palette boundary or draw count is intentionally changed.

## Controls and measurement

Both options default to 1 in code and normal/debug templates:

```ini
natgridplan=1
natjcplan=1
```

Use 0 to disable either independently. Host equivalents:
`KH1_HOST_NATGRIDPLAN`, `KH1_HOST_NATJCPLAN`. Startup prints both modes.
The watchdog adds interval counts for:

- opaque plans reused/built and batch orders reused;
- material identity lookups reused/interned;
- validated P0 descriptor hits, lookup misses and record hashes avoided.

A descriptor candidate rejected by the page check is not a successful hit;
existing stale counters identify that case. Lookup-miss counts represent the
hint lookup, not every later fallback. The hardware-audit analyzer exports the
new fields as interval totals and per-picture counts. These counters measure
CPU planning/lookup coverage, not saved DMA words, GPU draws or milliseconds.
Diagnostics and deep profiling remain opt-in.

Same-flags ARM object comparison against the source baseline measured an
additional **372,824 B of BSS (about 364.1 KiB)** across natgrid/cmdbuf, plus 8 B
of initialized option data. This includes material tables, plan/scratch arrays,
hints and counters. Storage is bounded and allocated in both on/off conditions;
there is no per-frame heap allocation or additional GPU buffer.

## Validation

- Linux x86 32-bit map suite: 600 randomized P0/P3 chains, no differing batch
  states, final states, pinned-entry identities or order violations.
- New exact-stream suite: 200 chains comparing planning off/on, cold/hot hits,
  changed `tw`, split flush boundaries, full-hash material collision, source
  DIRECT mutation and reset. Also exercises 4096 batches, 2048 DIRECTs,
  duplicate entries, 2000-batch chunk boundaries and DIRECT-only flushes.
  The suite passes with AddressSanitizer/UndefinedBehaviorSanitizer on macOS.
- Descriptor unit tests reject changed static words, reused generations,
  dead/unmapped entries, wrong producer/count and reset handles.
- Linux x86 32-bit command-buffer suite: 119 checks, including byte-identical
  P0 commands off/on, joined indices independently reconstructed in `natjc=2`,
  current camera matrices, fragment uniforms, lifetime sequence numbers and
  geometry page invalidation.
- Shared/split allocator regressions pass at both 4096 and 8192 entries.
- Seven hardware-audit analyzer tests pass, including interval aggregation of
  the new counters.
- Vita Cortex-A9/NEON objects for both changed modules and Vita main syntax
  validation pass. Linux host main syntax validation passes with the container's
  multiarch headers. `git diff --check` passes.

The focused suites are integrated into `tests/port_selftest.sh`; the entire
repository test suite was not run. No full VPK link/package or actual-device
image/performance validation was performed for this change.

## User build and next hardware check

Keep the established user-controlled compile/install workflow. The vitaGL
submodule is unchanged and does not need rebuilding for this patch.
Version 0.0.106 was absent from `build/VPK/` when prepared.

```sh
cd "/Users/galetech/Documents/KH 1 - PS VITA/KH-Vita"
export VITASDK="$HOME/vitasdk"
export PATH="$VITASDK/bin:$PATH"
KH1_DEEP_PROFILE=0 make vpk PY=/opt/homebrew/bin/python3.12 LANG=ptbr RELEASE=0.0.106
```

Expected package after a successful build:
`build/VPK/KH-Vita-0.0.106.vpk`. Existing packages are preserved.

After installation, verify startup options and collect an approximately similar
heavy view with the user holding still during that window. Accept normal
positioning differences; report draw/run counts alongside cadence and CPU costs.
Check that plan/descriptor hits are nonzero and material creation settles after
warm-up, then inspect moving-camera behavior, actors, room transitions and
visual correctness. Do not require more exact-screen P1 repetitions. An off-mode
comparison can isolate this change if the user wants one, with the same build
and allocator settings. Coverage or fewer hashes alone is not proof of FPS gain.

## Remaining P2 work

This patch does **not** eliminate per-batch native stub generation, queue payload
copying, record assembly, matrix folding or final draw-command allocation.
VIF/DMA and backend draw counts are not expected to decrease from these changes.
The next architectural slice is an immutable native-segment handle crossing the
GS/graphics queues with explicit ownership, geometry/room generations, dynamic
state patching and ordered side effects. That requires lifetime and differential
stream tests across producer/consumer overlap before publishing cached segments.
No measured result yet supports a promised 2x improvement or stable 30 FPS.
