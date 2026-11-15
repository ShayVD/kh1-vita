# Destiny Islands P1: independent index-cache retirement arenas

Implementation date: 2026-11-12. Source baseline: `f763009`, branch `feat-vitaGL`.
Status: implemented and host-tested; no new hardware result or VPK build.
This continues P1 of the [30 FPS roadmap](destiny-islands-30fps-hardware-roadmap.md).

## Why this is the next experiment

The [0.0.104 comparison](destiny-islands-entry-cap-comparison-0.0.104.md)
observed 135,603 GPU-byte allocation failures at 8192 entries, with chains
blocking retirement. At 4096 entries, 21,920 failures included 20,101 entry-limit
reasons; map/replay owners blocked retirement instead. The respective diagnostic
cadences were 12.9691 and 13.7909 pictures/s. One window per condition does not
establish a causal capacity gain or an optimal cache size.

Those observations motivate isolating storage lifetimes: metadata quotas alone
would still leave a shared byte ring blocked by another owner's oldest span.
This patch is a testable policy candidate, not evidence that cache changes alone
can achieve 30 FPS. P2 persistent map commands remains the structural follow-up.

## Implementation

`host/port/cmdbuf.c` partitions the index cache into two FIFO arenas:

| Resource at default 8192 entries / 8 MiB GPU budget | Map and replay | Renderer-B chains |
| --- | ---: | ---: |
| Entry slots | 4096 | 4096 |
| GPU index bytes | 4 MiB | 4 MiB |
| CPU record bytes | 1 MiB | 1 MiB |

Each arena has independent head, tail, occupancy and retirement. Entry handles
and stored GPU/CPU offsets remain absolute; ring positions are local. Hash
lookups, generation checks, room resets, `JC_KEEP=4` and existing uncached
rendering fallbacks remain in place. Allocation pressure in one arena cannot
retire or unmap an entry in the other. Map and replay still share one arena;
same-arena blocking remains possible. This does not replace the existing
in-flight retention mechanism with fences.

Total byte storage and the 524,288-byte entry table are unchanged. At 4096 total
entries each arena has 2048 slots. GPU partitions are aligned to 16 bytes;
very small or uneven budgets safely fall back when a request cannot fit.
There is no borrowing between arenas. Equal halves are provisional: they can
strand free memory or entry slots and increase fallback frequency for an uneven
workload. The measured owner distribution does not prove this ratio optimal.

`natjcsplit=1` is enabled by default, including the normal/debug config templates.
`natjcsplit=0` selects a shared arena for same-executable comparisons. This option
is startup-only, accepts exactly 0 or 1, and is printed in the startup log.
Host equivalent: `KH1_HOST_NATJCSPLIT`. `natjcentries=4096|8192` is retained.
Diagnostics remain opt-in. With splitting enabled, `jcdiag` capacity/span/entry
reasons refer to the requesting arena, while legacy usage gauges sum both arenas.
An arena may therefore report full even when aggregate occupancy is below the
total budget. Per-kind resident bytes include charged ring-end padding.

## Ring accounting correction

Mixed-allocation stress exposed an existing corner case: a physical gap could
fit a request while its charged size, including previously retained wrap padding,
exceeded the ring budget. The allocator now verifies available charged capacity
and any additional wrap padding before accepting a physical span. A synthetic
case exceeded a 512-byte arena's accounting before this fix. No historical device
failure is attributed to it without hardware evidence.

The correction applies to both shared and split modes. Consequently,
`natjcsplit=0` is not a byte-for-byte recreation of the old executable; compare
0 versus 1 in this new executable to isolate partitioning.

## Validation completed

- Linux x86 32-bit `jcdiag_test` passes at 4096 and 8192 entries with shared mode:
  resource reasons, lifetime blocking, generation/reset behavior and charged
  capacity/wrap regression cases.
- Linux x86 32-bit `jcsplit_test` passes at both capacities: mixed-owner pressure,
  independent retirement, absolute offsets and index copies, entry and CPU quotas,
  contiguous-span failure, wrap padding, generations, resets, startup locking,
  tiny/uneven storage, and 10,000 mixed allocations checking surviving data stamps
  and per-arena occupancy bounds. Both variants are wired into `port_selftest.sh`.
- Linux x86 32-bit command-buffer suite passes all 90 checks.
- Vita Cortex-A9/NEON compilation of `cmdbuf.c` and syntax validation of Vita
  `main.c` pass. Hardware-audit analyzer regression suite passes all six tests.

These checks do not validate GPU timing, actual device lifetime behavior, image
correctness, a full VPK link, or end-to-end FPS. No executable/configuration was
installed on the device for this implementation.

## User build

Keep the established workflow: the user compiles and installs the VPK.
The vitaGL dependency is unchanged. Version 0.0.105 was absent from `build/VPK/`
when this implementation was prepared; the archive helper prevents overwrites.

```sh
cd "/Users/galetech/Documents/KH 1 - PS VITA/KH-Vita"
export VITASDK="$HOME/vitasdk"
export PATH="$VITASDK/bin:$PATH"
KH1_DEEP_PROFILE=0 make vpk PY=/opt/homebrew/bin/python3.12 LANG=ptbr RELEASE=0.0.105
```

Expected package after a successful build: `build/VPK/KH-Vita-0.0.105.vpk`.
Full build/link/package validation remains part of that command.

## Hardware gate before P2

1. Preserve the installed configuration. Use the same new executable with
   `natjcentries=8192`, `natjcmb=8`, current resolution, clocks and all other
   rendering options fixed. Restart for each `natjcsplit` change; verify startup.
2. Compare `natjcsplit=0` and `1` with at least three stationary heavy-horizon
   windows per condition, alternating order. Repeat the same approach, camera,
   warm-up and capture duration. Avoid FTP polling during measurement windows.
3. Separate diagnostic-off throughput controls from matched diagnostic-on runs
   (`jcdiag=1`, `presenttrace=1`). Use the existing nonce/capture-identity and
   complete-trace validation protocol. Do not compare differently instrumented
   windows as an FPS gain.
4. Check per-owner failures, occupancy and oldest-owner blockers. Split mode must
   have zero chain requests blocked by map/replay and zero map/replay requests
   blocked by chains. Remaining same-arena failures are expected possibilities,
   not proof that isolation failed. Check index-list rebuilds and upload volume,
   graphics recording/submission cost, other thread costs, picture cadence and
   p50/p95/p99 intervals. Do not sum overlapping thread times as frame latency.
5. Verify no missing draws, unexpected skips, corruption or flicker; exercise
   actor animation, camera turns, room transitions and warm/cold loading. A lower
   failure count alone is insufficient: require repeatable end-to-end improvement
   without visual or tail-latency regression. Retain `natjcsplit=0` if splitting
   regresses the workload; use per-owner evidence to revise quota/admission policy.
6. Record the result before layering P2 persistent map commands onto the chosen
   policy. A 30 FPS heavy view is a milestone, not proof of whole-game stability.
   No current result demonstrates the required 33.33 ms picture cadence.
