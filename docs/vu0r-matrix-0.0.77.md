# b3870 native matrix kernels — 0.0.77

Hardware follow-up: the [user-guided heavy-view capture](destiny-islands-heavy-view-0.0.77.md)
runs at 10.087 FPS but reports zero executions of these nine kernel sites,
despite 6,862 b3870 calls. This build does not demonstrate a speedup in that
scene. Broader coverage of the executed builder paths is required next.

The [0.0.76 hardware log](log-review-0.0.76.md) confirms texture retention above
128 entries with no eviction in its stable heavy interval, but approximately
10 FPS remains. The preceding deep capture identifies `func_001b3870` as a
significant inclusive model-builder cost. This change starts its arithmetic
migration; it does not replace the entire builder or remove the PPP traversal.

## Scope and state contract

`tools/host/vu0r_translate.py` recognizes adjacent, full-lane, flag-free
MUL-to-ACC followed by broadcast MADD sequences in **b3870 only**. The real
builder has six eligible four-column and three eligible three-column sites.
Labels, Q commits, intervening operations, different broadcast registers,
partial masks and flag-producing operations prevent a match. No instruction
is reordered across a control-flow or memory operation.

`host/port/vu0r_mat.h` evaluates those matrix/vector operations with explicit
ARM NEON loads and separate multiply/add instructions. It writes both the
destination and ACC's **penultimate** sum: the final original MADD writes the
destination, not ACC. All operands are loaded before the destination is stored,
so destination/source aliases retain their original behavior. Register zero
writes are discarded. Q, MAC, status, clip and unrelated registers stay intact.
The descriptor-alignment correction from 0.0.75 is retained.

The fast path accepts zero or magnitudes in `[2^-30, 2^30]` for every operand
lane and requires round-to-nearest. In this domain products and partial sums
remain normal or zero, including cancellation; NEON's fixed denormal/NaN rules
cannot change the result. Other inputs, other rounding modes, disabled kernels
and non-NEON platforms execute the original scalar FMAC sequence. Compiler
contraction stays disabled. The remaining translated builder, packet writes,
DMA submission, divider scheduling and other six builders are unchanged.

## Default and diagnostics

`vu0rmat=1` is the compiled default and appears in both configuration templates.
An existing config without the key also enables it. To compare, set
`vu0rmat=0` and restart; this uses scalar math while retaining all builder
effects. Do not use `vu0r=0` for that comparison: it disables drawing effects.
The host control is `KH1_HOST_VU0RMAT`.

Startup logs report the switch. Each builder-statistics line appends NEON and
scalar transform counts for that reporting window. Nonzero NEON counts confirm
that the actual scene exercised the kernel; a builder call alone does not.
Fallbacks are valid and keep output intact. These counts are not elapsed time
or a claim of FPS improvement. The 0.0.77 VPK is a normal PT-BR vitaGL build;
deep profiling remains opt-in.

## Validation

`tests/host/vu0r_mat_test.c` compares the entire VU register file against the
original scalar sequence over **60,000 cases**, including both column counts,
all destination/source register numbers and aliases, cancellation, signed zero,
subnormals, extreme floats, infinities/NaNs, disabled kernels, FZ modes and
rounding modes. On ARM Cortex-A9 NEON under QEMU, **27,535 fast-path cases and
32,465 scalar cases match bit for bit**. The 32-bit x86 scalar-fallback build
also passes all 60,000 cases. Tests use separate multiply/add rounding and
disable compiler automatic vectorization of the scalar reference.

`tests/host/vu0r_mat_translate_test.py` checks eligible aliases and rejected
boundaries, then translates all seven real builders. Expanding the nine new
kernel calls back into FMAC calls reconstructs the original generated C
exactly; the other six builders are identical without expansion. This makes
the arithmetic differential test applicable to the narrowly replaced code.
Both tests are integrated into `tests/port_selftest.sh`; the ARM case runs when
the ARM Linux compiler and QEMU are available.

The isolated Docker test environment adds Debian's
`gcc-arm-linux-gnueabihf`, `libc6-dev-armhf-cross` and `qemu-user` to the existing
host-test image. The ARM test is compiled with `-DKH1_HOST -O2
-fno-tree-vectorize -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon
-mfloat-abi=hard -static -Iinclude -Ihost/include` and run with `qemu-arm`.
No console connection or remote executable replacement is involved.

The normal package is built with Python 3.11+ and the existing VitaSDK setup:

```sh
KH1_DEEP_PROFILE=0 python3 scripts/build_vpk.py --version 0.0.77 --lang ptbr
```

Use a fresh version number for another build; the helper refuses to overwrite
an archived VPK. Matching symbols belong in `build/symbols/0.0.77/kh1.elf` and
build/validation metadata in `build/reports/0.0.77.json`. Generated game code,
test binaries, raw logs, the ISO and saves remain outside Git.

The completed build compiles all 517 game files and links 1,984 objects.
`tests/port_selftest.sh` passes in the Linux host-test container, with the new
ARM test also run separately in the ARM-enabled container. The repository's
`tools/check_no_assets.sh` passes under Linux. VPK CRC, SELF magic, required
files, title/version and SHA-256 checks pass; the archived ELF contains the new
controls and counters. No profiler modules are bundled. Hardware gameplay and
performance validation of the new kernel paths remain pending; the measured
heavy scene bypasses them, as documented in the follow-up above.

## User-guided hardware check

Install the new VPK manually, load the same save and check models, trails,
animated effects, scene transitions and stability. Return to the same broad
Destiny Islands view and hold the camera stationary before collecting the log.
Check `vu0rmat=1` and nonzero NEON counts, then compare FPS/frame time at the
same clocks. The bounded kernels' effect on hardware performance is pending;
the earlier inclusive 17.260 ms builder scope is not the amount this partial
migration can necessarily save.
