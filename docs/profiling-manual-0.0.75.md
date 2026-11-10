# Manual diagnostic capture and the 0.0.74 save-load crash

Version 0.0.74 added launch-token-gated GPU capture and inclusive elapsed
timings for the seven translated VU0 builders and the entire PPP traversal.
The initial title-screen check confirmed PMU operation on all three measured
threads and an armed, untriggered GPU sampler. The user then loaded a save;
the game crashed. **Use 0.0.75 instead of 0.0.74.**

## Crash evidence and fix

The saved dump is `build/hw/3d-heavy-0.0.74/crash.psp2dmp`; its paired log,
decoded notes, converted ARM core, GDB traces and local analysis remain in
the same ignored directory. Grarak's `devkit/parse_core.py` and the exact
0.0.74 ELF resolve the main-thread fault as:

```text
runtime PC 0x811b1c0a -> vu_lq, vu0r_ops.h:234
caller: kh1_vu0r_func_001b3870, generated vu0r_tr.c:9799
read fault: 0x15637f60
```

The dump contains the model descriptor at **0x87900a48**, aligned to 8 bytes
but not 16. Its RGBA field at +0x18 is **0x15637f64**; its valid matrix pointer
at +0x20 is **0x865a0550**. Each model builder starts by copying five quadwords
from the descriptor using translated EE LQ semantics, which round addresses
down to 16 bytes. The misaligned descriptor therefore shifts the fields by
eight bytes: RGBA is copied into the matrix-pointer position. The following
matrix LQ aligns that bogus color value down to 0x15637f60 and faults.

The native C descriptor type does not require 16-byte alignment. Stack-layout
changes can expose this latent dependence; the failure must not be attributed
to GPU hardware execution. At the fault, the GPU sampler was still waiting
for its request and had not begun acquisition.

0.0.75 bridges the six model builders' input ABI: if the descriptor is
unaligned, copy its first **80 bytes** into an explicitly 16-byte-aligned
temporary before entering the translated routine. Aligned inputs retain their
original pointer. The builders already copy exactly those five quadwords into
scratchpad. The separate trail builder does not use this descriptor bridge.
EE LQ semantics and matrix addresses are preserved; the fix does not mask an
invalid pointer or omit an effect.

`vu0r_params_test` first reproduces the captured RGBA-as-matrix error with the
old five-LQ copy, then verifies the fix, all 16 byte alignments, preservation
of all 80 bytes, unchanged source memory and destination guards. The change
is enabled independently of diagnostic flags. Hardware save-load validation
of 0.0.75 is pending the user's manual installation.

## Diagnostic features

The existing [3.60 providers](deep-profiling.md) and normal performance
settings remain unchanged. The new options are opt-in:

| Key | Behavior |
|---|---|
| `pmuprof=1` | Existing SELF-only PMU cycle/event counters on game, GS and graphics threads |
| `scopeprof=1` | Elapsed call timing of builders ab0e0, ae010, afac0, b1ab8, b3870, b6910, b8198 and `ppp-total` |
| `gpuprof=1` | Existing bounded 2,048-observation GPU capture |
| `profmanual=1` | Wait for the current launch's request token before GPU acquisition |
| `profstart=0` | Allow arming immediately; the manual request still controls acquisition |

`config/profile-manual.txt` is a fragment to merge, not a replacement for the
user's controls, save-card and graphics configuration. All measurements remain
off when their flags are absent. PPP remains enabled by default.

Scope rows have `dt_us`, `calls` and `inclusive_elapsed=1`. Builder timings
are inside `ppp-total` and must not be added to it. They include scheduling,
waits and instrumentation overhead, not just arithmetic or exclusive CPU time.
The new clock reads can affect performance; compare collection settings on
the same executable before interpreting small frame-rate changes.

The GPU sampler reports:

```text
kh1-profile: GPU manual armed pid=XXXXXXXX nonce=N request=ux0:data/kh1/gpu-profile.request
```

After the user reaches the scene, write one line `XXXXXXXX N` to that request
file, using the PID and nonce from **this launch's** log. The gate requires
the exact canonical token, accepts LF/CRLF, and rejects stale PID/nonce,
prefixes and extra text. A previous launch's request cannot trigger sampling.
One capture runs per application launch; the CSV footer and matching log
completion marker are still required. `profile_gate_test` checks 13 cases.

CPU and scope rows run during navigation too; select the agreed scene's frame
range. GPU work observations remain experimental, non-atomic activity samples,
not utilization, exclusive draw timing or a validated shader ranking.

## Installation and session state

The user now handles VPK upload and installation. No further executable
replacement or package installation is performed remotely. The 0.0.74
preparation already backed up the original 0.0.73 executable/configuration,
the diagnostic launcher and any existing provider files; it temporarily
replaced those app files and enabled diagnostic keys. Those backups and exact
readback hashes are in `build/hw/3d-heavy-0.0.74/original/` and `prepared.json`.
Game saves and boot plugin configuration were not modified.

Both kernel providers loaded successfully in that session, with fresh IDs
`400200b1` and `400200af`. They remain session-resident after an application
crash. **Reboot before the next diagnostic run** to clear the previous hooks;
do not claim they were hot-unloaded.

For the user's next test:

1. Reboot the Vita, then upload and install `build/VPK/KH-Vita-0.0.75.vpk`.
2. Open the existing **KH Profiler Compatibility** bubble once. In this
   session its temporary launcher loads the matching providers from the KH
   application folder and exits; it writes `ux0:data/kh-profile-loader.txt`.
3. Open KH, load the save and return to the agreed broad view. Report any
   new failure and retain its dump. The host verifies startup/arming before
   issuing a capture request; no automatic controller route is used.

The earlier device config already has the diagnostic keys enabled. When
finished, restore the saved normal config and original launcher as agreed,
and reboot to remove the session providers. Restoration is **pending**, not
complete. Keep the stable 0.0.73 VPK available.

## Package provenance and validation

0.0.74 reused the verified 1,984-object 0.0.73 build and recompiled main,
deep_profile, gsqueue, vu0r and ppp with matching diagnostic flags/imports.
0.0.75 recompiles main for its version and vu0r for the alignment bridge,
then retains the canonical overlay enumeration, link, process-parameter,
weak-symbol and VPK checks. Matching ELFs and manifests are retained under
`build/symbols/0.0.74`, `build/symbols/0.0.75` and `build/reports/`.

The manual gate test, alignment regression and 30-check VU0 translation fixture
are the targeted checks; PPP scope and 2,100-send renderer equivalence checks
also passed after instrumentation was added. The deep profiling source passed
strict VitaSDK warnings. These local checks do not replace the pending
on-console save-load test.

The subsequent [user-guided 0.0.75 session](destiny-islands-deep-profile-0.0.75.md)
successfully loaded the save and completed CPU, builder and manually triggered
GPU collection in the heavy view. That report records results and cleanup
status; this earlier preparation section is retained as implementation history.
