# MAC-producing model projections and path coverage — 0.0.78

Hardware follow-up: [the user-guided heavy-view capture](destiny-islands-heavy-view-0.0.78.md)
confirms approximately 379,000 NEON projections without scalar fallback in
30 seconds, but approximately 10.29 FPS remains. Coverage is established;
a substantial FPS improvement is not demonstrated. Command recording and
submission are the next investigation target.

The [0.0.77 hardware measurement](destiny-islands-heavy-view-0.0.77.md)
reported 6,862 b3870 calls but zero executions of its nine migrated matrix
sites. This follow-up first records internal path coverage, then extends
native arithmetic to projection sequences exercised in the local replay.
Whether the user's heavy Vita view uses the same paths must be confirmed with
the new counters. There is no hardware FPS result for 0.0.78 yet.

## Evidence before choosing the new kernel

A coverage-only host executable is linked from the validated 32-bit game,
overlay and platform objects, rebuilding `host/null/main.c` and
`host/port/vu0r.c`. The 5,800-frame PT-BR replay uses `di_jump.txt` and the local
`di_start.sav`, with translated VU1 and GS command recording. It is not a replay
of the user's exact camera or a native-GPU hardware benchmark.

Its reported coverage windows contain:

| Original PC | Meaning | Reported visits |
|---|---|---:|
| `001b3870` | Builder entry | 776 |
| `001b3b6c` | Packed-vertex projection loop | 7,286 |
| `001b3c04` | Packed-vertex loop with a secondary matrix | 857 |
| `001b4068` | Packet dispatch | 776 |
| `001b5fcc` | Triangle-loop entry for this packet form | 4,018 |
| `001b6044` | Continuation after the optional face test | 3,126 |
| `001b68b0` | Final DMA/return path | 776 |

Both versions of the coverage-only replay (counter switch off/on) exit
successfully with **23 identical GS state, memory and command checkpoints**.
Counts cover the emitted reporting windows, not an independently counted total
of every call through the replay's final frame. Raw logs and metadata are in
ignored `build/reports/b3870-0.0.78/`.

## Native projection with flags

Four additional four-column matrix sequences start at original PCs
`001b3a34`, `001b3aac`, `001b3b90` and `001b3c28`. Their final MADD produces
MAC flags that subsequent `cfc2 vi17` and branches consume. The earlier
flag-free matcher deliberately left them scalar. The two packed-input paths
above reach two of these sequences.

The generator now emits `vu_mat_mac` for those four sites, retaining the nine
previous sites. The kernel preserves separate multiply/add rounding, ACC's
penultimate sum, aliases, register-zero behavior, and the original final-result
MAC/status update. It uses the existing `vu_flags(15, result)` semantics before
writing the destination; Q updates and surrounding branches remain in their
original translated positions. Intermediate FMACs that produce observable
flags are not eligible. Partial masks and control-flow boundaries still
prevent fusion. Other six builders' generated bodies are unchanged.

The numeric guard remains zero or magnitudes in `[2^-30, 2^30]` and
round-to-nearest. Exceptional inputs, other rounding modes and the disabled
kernel use the original scalar sequence, including its flags. Boolean NEON
guard lanes are reduced in NEON before transferring one word to the CPU.

## Controls and reading the log

The compiled defaults and both configuration templates use:

```ini
vu0rmat=1
vu0rcover=1
```

An existing config without these keys also enables them. `vu0rmat=0` selects
scalar math for all 13 sites and preserves effects. `vu0rcover=0` disables the
28 lightweight coverage counters. Restart after changing either switch.
Host equivalents are `KH1_HOST_VU0RMAT` and `KH1_HOST_VU0RCOVER`.

The matrix-statistics line now includes `MAC subset N NEON/M scalar`; those
counts are a subset of the total matrix counts, not additional transforms.
The separate `b3870 coverage` line prints nonzero deltas as `original-PC=count`.
`host/port/vu0r_cover.def` defines stable IDs and PCs shared by C and Python;
generation fails on a missing or duplicated anchor. The census tracks that
file as a generation dependency.

The 28 points include builder entry, four projection loops, normal/weighted
paths, packet dispatch, nine triangle-loop entries and their continuations,
and final DMA handling. They count visits, not exclusive CPU time, unique
triangles, acceptance after every clip test or GPU work. They add logging and
increment overhead; once hardware coverage is established, disable them for a
cleaner same-build performance comparison. No PMU, kernel module or deep
profiling provider is required or enabled by this normal build.

## Validation

The ARM Cortex-A9/QEMU test compares **60,000 complete VU states**, with 30,000
cases producing final MAC/status flags. Results: **27,535 NEON / 32,465 scalar**
overall, including **13,250 NEON / 16,750 scalar** flag-producing cases. All
states match the original FMAC sequence, including signed zero, cancellation,
aliases, discarded destination-zero writes, exceptional floats, FZ and rounding
modes, unrelated flags and Q. The 32-bit x86 fallback build also passes.

The generator tests reconstruct original generated C by expanding all 13
kernel calls and removing only the 28 counter increments. They check forbidden
boundaries and intermediate flag writes, stable counter IDs, missing anchors
and unchanged generated bodies for the other six builders. The existing
descriptor-alignment fix and PPP ownership behavior remain in place.

A second 5,800-frame replay with the final kernels reports **8,143 executions
of the MAC-producing projection sites**. On this x86 host these correctly use
the scalar fallback. Matrix switch off/on runs both exit successfully with
23 matching state/memory/command checkpoints. Those checkpoints also match the
coverage-only executable before the new kernel rewrite. ARM native arithmetic
is validated separately by the complete-state test above. This demonstrates
host workload coverage and preserved replay output, not native Vita speed.

## Build and hardware follow-up

Build with Python 3.11+, the existing VitaSDK and local vitaGL library:

```sh
KH1_DEEP_PROFILE=0 python3 scripts/build_vpk.py --version 0.0.78 --lang ptbr
```

The user uploads and installs the versioned VPK manually. Keep the current
configuration, load the same save and return to the heavy view. The first
hardware check must show nonzero coverage and a nonzero `MAC subset` count;
distinguish native execution from scalar fallback before interpreting FPS.
The user guides the scene and any subsequent timed collection. Retain the
same clocks, camera and scene for comparisons. A gain is not established by
offline coverage or arithmetic correctness alone.

The completed normal PT-BR build compiles all 517 game files and links 1,984
objects. `tests/port_selftest.sh` passes; the new ARM test was also executed
separately in the ARM-enabled Docker image. `tools/check_no_assets.sh` passes
under Linux. VPK CRC, required files, SELF magic, title/version and SHA-256
checks pass. Matching symbols are archived in `build/symbols/0.0.78/kh1.elf`;
the ELF contains the translated builder, MAC counters and coverage formatter.
No profiler modules are bundled. Build metadata is in
`build/reports/0.0.78.json`; the subsequent user-guided hardware result is
linked above.
