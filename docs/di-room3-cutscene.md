# Destiny Islands room 3: the day's-end cutscene played whole (#217)

2026-11-19, branch `auto/217-1`. The owner's Vita runs of build 0.8.226 (`runtime/hw-manual-20261119-di/kh1.log` and
`.../hw-manual-20261119-di2/kh1.log` in the main checkout) play the first day's end event in world 1 room 3
(entrance 10, the islet at sunset; `di04_n041` / `n043` / `n042.evm`, voices `di_009`-`di_012`, then Disney Castle) at
a median of 46.5 pictures a 2 s window (23/s). The limit is the game thread on core 0: 1.87-1.93 s of CPU in every
2 s window. In the window at frame 5,466 of the first log the game thread's time is 1,245 ms of "the rest (the game's
code)" and 758 ms of DMA walks, 401 ms of them renderer B's mesh (`walk by kind: B mesh 401 / 261`). The frame's
commands (801 ms) are on the GPU thread (core 2) and the GS worker on core 1; neither is waited for.

This is not #180's skip run (`docs/di-room3-game-stall.md`): here the event plays, nobody presses START, and its
effects step normally (`ppp.steps` ~1 a frame).

## Stage 1: the route and the benchmark scene

`tests/host/pads/di3_scene_vita.txt` is `di3_skip_vita.txt` without its START: the card's newest save loaded,
`goto=1,3,10` asks for the room as its door does, the event starts at once and, with no input, plays to Disney
Castle. `skipscenes=1` stays in the config as on the other goto routes; only START skips, and the script never
presses it (the owner's runs had `skipscenes=1` too).

`autopilot/config.json`:

- route `di3scene`: the pad above, `goto=1,3,10`, `mc=ux0:data/kh1/mc-autopilot`, `skipscenes=1`, `cdasync=0`,
  `snd=0`, `frames=7500`, timeout 900 s;
- benchmark scene `di3-day-end-cutscene`: frames 3,300-7,200 (13 perfcount windows, all inside the event).

Vita3K run (VPK `autopilot-95189ff7`, `$RUNS/auto-217-1/di3scene/kh1.log`, exit 0, 140 s): room 3 at 2,838, `kh1-skip:
frame 2850: event starts`, `di04_n041.evm` and `di04_n043.evm` loaded, voices `di_009` to `di_011`, stop at 7,500 still
in the event (the host reaches Disney Castle at ~10,900, past the route's end). Per frame over 3,300-7,200
(`perf_report.py`): 116 draws, 34,692 vertices, 548 VU1 runs (513 native), 15.6 VU1 kicks, 1.2 PPP steps, 95 PPP
particles. The counters swing by window as the event's shots change (28,114-54,847 draws a window).

## Stage 2: the game thread ranked (host, qemu-arm)

**Which profile.** The host's (`KH1_HOST_PCPROF`, `host/null/pcprof.c`), not the Vita's `fnprof`: a `KH1_FNPROF=1`
build is a VPK build, which this batch's workers do not make. ARM Linux build of `auto/217-1`'s base (91ebff70;
`python3 -I tools/vita/build.py --linux-arm`, kh1-armx, qemu-arm-static), the route above to frame 7,500:

```
KH1_HOST_ISO=out/en.iso KH1_HOST_MC=<copy of mc-autopilot> KH1_HOST_GOTO=1,3,10 KH1_HOST_SKIPSCENES=1
KH1_HOST_SCENELOG=1 KH1_HOST_VITALIKE=1 KH1_HOST_PAD=tests/host/pads/di3_scene_vita.txt KH1_HOST_FRAMES=7500
KH1_HOST_PCPROF=3300:3900:pcprof.txt
```

The host plays the same event at the same frames as Vita3K (room 3 at 2,838, the event at 2,850). 38,160 samples
(ms of the game thread's CPU under qemu) over frames 3,300-7,200, ranked with `tools/host/pcprof_ra.py` (a sample on a
call's return address counted as the callee's: qemu delivers the signal at the end of a translation block, so a NEON
callee's time lands on its caller's next instruction):

| % | samples | function | what |
| --- | --- | --- | --- |
| 15.3 | 5,837 | `kh1_vu0rn_func_001b3870` | the model builder's native form (the host runs `b3870gpu=0`; the Vita's 1 hands 824 of 1,014 calls a window to the GPU, so this row is smaller there) |
| 14.5 | 5,520 | `func_00162c5c` | a 4x4 product (NEON override); **5,008 samples (13.1 %) from `func_001636d0`**, 204 from `func_001655e0`, 188 from `func_00162d00` |
| 7.9 | 3,000 | `func_00162cd0` | P21, a bone's angles to its matrix (NEON override, cos / sin memo) |
| 6.9 | 2,648 | `clip8` | the map grid cell's eight-corner clip (`func_00107ab8`'s NEON form) |
| 5.6 | 2,139 | `sceVu0MulMatrix` | 952 from `func_00183be0`, 437 `pppKeZCrctShpFrame`, 341 `pppKeDMatFrame` (the effects: #215's) |
| 3.4 | 1,307 | `func_00162848` | a point through a matrix (NEON override); 1,171 from `func_001636d0` |
| 3.3 | 1,261 | `func_001a9c30` | |
| 2.8 | 1,068 | `mdldraw_neon` | a model's bone matrices through the camera (override) |
| 2.7 | 1,044 | `func_00164768` | a motion key curve (623 from `func_001655e0`) |
| 2.7 | 1,021 | `kh1_vu0rn_func_001b8198` | the sprite / trail builder's native form (the effects' trails) |
| 2.6 | 984 | `func_00182ec0` | an effect's step (PPP: #215's) |
| 1.9 | 730 | `sceVu0ScaleVectorXYZ` | 499 from `func_001636d0` |
| 1.5 | 593 | libc / libm | |
| 1.5 | 568 | `sceVu0ApplyMatrix` | mostly the effects |
| 1.5 | 555 | `func_0015fd20` | mdlgs: a model's bone matrices into its packets |
| 1.3 | 480 | `func_001655e0` | the motion's pose builder |
| 1.3 | 479 | `kh1_ovr_cap_on` | the host's override capture test (not in the Vita build) |
| 1.2 | 477 | `func_001636d0` (self) | the skeleton's pass |
| 1.0 | 389 / 349 / 207 | `sceVu0RotMatrixZ` / `X` / `Y` | |
| 0.7 | 270 | `func_001627d0` | |

**By subsystem.** The skeleton (`func_001636d0` with what it calls: `func_00162c5c` 5,008 + 92, `func_00162cd0`
3,038, `func_00162848` 1,171 + 118, `sceVu0ScaleVectorXYZ` 715, its own 477; and the motion `func_001655e0` 480 with
`func_00164768` 1,044) is **~12,100 samples, ~32 %**: the largest row, as it was on the Vita's 0.8.171 `fnprof` at the
island (docs/game-thread-tables.md: ~14-18 % of the game thread's running samples there, the largest row of the game's
own code). Then the model builder `b3870` (15 % here, overstated: see the table), the map's `clip8` (7 %) and the
effects (PPP and its `sceVu0MulMatrix` / `ApplyMatrix` calls, ~10 %, left to #215).

qemu emulates each NEON / VFP instruction with a helper, so float-heavy NEON code weighs more here than on the A9:
the shares rank where the work is, they are not the Vita's milliseconds. The Vita's own split (owner's logs, the
median of 75 cutscene windows): "the rest" 1,243-1,280 ms, DMA walks 687-689, renderer B's mesh 323-326 of them
(208-212 VU1), `nd_13` 201-212, natone's runs 130-141 and its staleness tests 38-40, grid P3 121-154.

The one call site that stands out is `func_001636d0`'s plain bone: the inner switch's case 0 of its default path (the
bone's angles to its local matrix, the product with its parent's, the three scaled rows and the position), which
alone takes the 5,008 samples of `func_00162c5c` at one return address (0xf35f8 in this build) and the 1,049 of
`func_00162848` at another.

## Stage 3: the skeleton's plain bones in one piece (`neon=` bit 10, "ik")

`host/ovr/ik.c` overrides `func_001636d0` (`host/ovr/overrides.tsv`, bit 10 of the `neon=` mask, on by default; the
game's code runs with `neon=0x3ff` on the Vita, `KH1_HOST_NEON=0x3ff` on the host). The function is the draft the
build already links (`nonmatchings/session23-match/s23m3__001636d0_394w_b2.c`, shift/drafts.tsv) with one change: a
**plain bone** (the outer switch's default, the inner switch's case 0, flags `0x01E00003` and the bone-number field
clear; most of a character's bones) is done in one inline piece instead of eight calls:

- its scale, the parent's times its own (`func_001627d0`, xyz);
- its position, the parent's world matrix applied to its translation (`func_00162848`);
- its local matrix from its angles (`func_00162cd0`, unless flag `0x02000000` keeps last frame's);
- the local matrix by its parent's (`func_00162c5c`), rows 0-2 only: the product's row 3 is written over by the
  draft's `vf0` store after the switch and never read, so it is not computed;
- the world matrix's rows 0-2, those rows scaled by the scale (three `sceVu0ScaleVectorXYZ`), and its row 3 the
  position (`sceVu0CopyVector`).

Every step is the form the call reaches today (forms.h's `ovr_apply1` / `ovr_p21` / `ovr_mtxmul` operations when their
`neon=` bits are set, the matching C when they are not), in the draft's order, so the results are the same bits; the
three scalings are NEON multiplies (a denormal operand or result becomes a zero of its sign: forms.h's tolerance).
Every other bone (the IK pairs, the aim bones, the ones with a parent pose or a ground ray) runs the draft's code
unchanged.

**Coverage.** The host prints `kh1-host: ik (neon bit 10): P of B bones done as plain bones` at the end of a run; on
the Vita, `neonprof=1`'s `neon=` watchdog line has the pass's calls (`ik N calls`) and `ik plain P of B bones` a
window.

**Check mode** (host, `KH1_HOST_IKCHECK=1`): each pass runs the game's code first, keeps everything the pass writes
(the bones' scales, world and local matrices, `D_00351E10`'s rows, the animation flags and the object's `xC`), puts
the inputs back, runs the override and compares the bytes.

### Measured on the host

ARM Linux build of this branch (kh1-armx, qemu-arm-static), the `di3scene` route to frame 7,500 (logs under the
worktree's `build/r217/`, not kept in Git):

| check | result |
| --- | --- |
| `KH1_HOST_IKCHECK=1` | **42,724 passes compared, 0 differ** (the final build too); coverage `4595399 of 6068920 bones done as plain bones` (76 %, ~142 bones a pass) |
| the submission hash (`KH1_HOST_TRACE=2 KH1_HOST_QUIET=1 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=250 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_CLOCK=1 KH1_HOST_SUBHASH=1`, with `KH1_HOST_VITALIKE=1`) | base binary (91ebff70), this branch, and this branch with `KH1_HOST_NEON=0x3ff`: all three **7,500 frames (5,043 drawn), 516,971 draws, 2,684,189 KiB of vertices, hash `b92228ef`**, and the same 30 GS digests (state, memory, registers every 250 frames) |
| room changes and `kh1-skip` lines | the same in every run (room 3 at 2,838, the event at 2,850) |

**The game thread's time** (`KH1_HOST_PCPROF=3300:3900`, samples = ms of the game thread's CPU under qemu over frames
3,300-7,200; the two `on` and two `off` runs side by side in one VM, so all four are slower than stage 2's lone run):

| run | samples | the skeleton's pass (with its calls) |
| --- | --- | --- |
| ik on, run 1 / run 2 | 55,388 / 56,007 | ~12,900 / ~13,300 |
| ik off (`KH1_HOST_NEON=0x3ff`), run 1 / run 2 | 60,218 / 60,345 | ~16,800 / ~16,800 |
| **change** | **-7.6 %** (60,282 to 55,698 on average) | **-22 %** |

In a 2 s window (120 frames) that is ~1,855 qemu-ms of game-thread CPU off and ~1,714 on (arith.).

**On the Vita: not measured.** qemu runs each NEON and VFP instruction through a helper, so the calls and moves this
removes are a smaller share of the A9's time than of qemu's; the skeleton was ~14-18 % of the Vita's game-thread
samples at the island on 0.8.171 (docs/game-thread-tables.md). The owner's run should show the game thread's "the
rest" lower in the `di3scene` stretch with the default build than with `neon=0x3ff`, the pictures the same.

## Stage 4: defaults

The override is on by default (`neon=` defaults to every bit), as AGENTS.md asks of new speed-ups once their check
shows no difference: check mode 0 of 42,724 passes, the submission hash and the GS digests the same with it on and
off. `neon=0x3ff` (host `KH1_HOST_NEON=0x3ff`) is its off switch; `neon=0` still turns every override off.

## Stage 5: the motion pass (`neon=` bit 11, "motion", #225)

2026-11-20, branch `auto/225-1` (on `auto/217-1`). `host/ovr/motion.c` overrides `func_001655e0`, the motion's pose
builder (`host/ovr/overrides.tsv`, bit 11 of the `neon=` mask, on by default; `neon=0x7ff`, host `KH1_HOST_NEON=0x7ff`,
runs the game's code).

**The ranking, confirmed.** The `off` runs below (this branch's ARM Linux build with `KH1_HOST_NEON=0x7ff`, the same route
and window as stage 2, ranked by return address with `racallers.py`), of ~32,100 game-thread samples:

| samples (run 1 / run 2) | what |
| --- | --- |
| 955 / 946 | `func_00164768`, the key curve (586 / 587 at its call in `func_001655e0`, the rest its own time there) |
| 397 / 431 | `func_001655e0` itself (`kh1c_func_001655e0`) |
| 200 / 232 | `func_00162c5c`, the joints' product |
| ~120 | `func_001626f0` with its `sceVu0RotMatrixX / Y / Z` |

The pass and its curves are ~1,640 samples, **5.1 %** of the thread, as #217 had it (4-5 %). Two numbers set the cut:
each pass evaluates **~100 key curves** (5,238,338 in 52,028 passes over the route) but builds only **~26 joints a
frame** (196,270 over 7,500 frames). So the curves are the pass; the joints' matrices are not.

**What was done.** The game's code with its key curves evaluated by a copy of `func_00164768` inlined into its two loops:
the same operations in the same order, no call per curve (the pass does nothing else differently).

**What was not, and why.**

1. *The search from the last key.* `func_00164768` does not search linearly: it is a binary search over the curve's keys
   (log2 of a dozen keys is ~3-4 probes), and its Hermite step is most of its time. A span remembered from the last call
   gives the same value only if the curve's keys are in time order (then a `t` strictly inside the span cannot end the
   search anywhere else). That cannot be proved cheaply: a per-curve "keys in order" flag, made when the curve was first
   seen, goes stale when another motion is loaded at the same address. A fuzz on the Mac (the game's function against the
   remembered-span form, random curves with out-of-order keys and the table kept across them) left 246 of 6.3 million
   values different; without out-of-order keys it found none in 6.3 million. The first host build had the span without
   the flag and its hash changed (516,913 draws in place of 516,971), so it was dropped.
2. *The joints' matrix and product in one piece.* Built in NEON registers (libvu0.c's rotations, every lane, the row 3
   rotation left out as its w is always 1 for finite angles, then `ovr_mtxmul`), a fuzz against libvu0's code on the Mac
   (1 million joints) and check mode on the host (52,028 passes) both found **0 differences**, yet every host run with it
   on drew a different cutscene from frame ~3,000 (GS digests from the frame-3,000 one on), and not the same one each time
   (hashes `cef56286` 5 times, `2562adeb`, `0d1f28c6` in 7 runs), while every run without it, and every run in check mode
   (which runs the game's calls first), matched the base. So some state outside the pass depends on the game's calls being
   made; libvu0.c's own cos / sin memo (`vu0_cs`, filled by `sceVu0RotMatrix*`, which the fused form no longer calls) is
   the likely one, and a run-to-run difference points at a thread race on it or near it. At ~26 joints a frame (~120
   samples) it is not worth more here; see "What is left".
3. On the first full check run (before the fixes) the check mode hung: the form's results were what the check left in
   place, and the divergence above fed an angle the game's own `inl_wrap` loop never brings back into range (an
   infinite loop in `kh1c_func_001655e0` at frame 2,598). The check now puts the game's results back after each compare,
   prints its first differences to stderr, and keeps all of a model's rows and joints (up to 1,024 bones and 256 joints;
   past 64 joints the game's own writes go on over `D_00574F10` / `F20`, and the snapshot covers them).

**Check mode** (`KH1_HOST_MOTIONCHECK=1`): every call runs the game's code first, keeps what it writes (the model's
object, its bones' `x150` / `x154` / `x158` rows, `D_00351E10`, `D_00573F10`, `D_00574F10` / `F20`, the joints, the
flags), puts the inputs back, runs the override, compares the bytes and puts the game's results back.

**Coverage.** The host prints `kh1-host: motion (neon bit 11): P passes, C key curves evaluated inline` at the end; the
Vita's `neonprof=1` line has `motion N calls` with the pass's estimated ms and `motion P passes C curves` a window.

### Measured on the host

The final ARM Linux build of this branch (kh1-armx, qemu-arm-static), the `di3scene` route to frame 7,500 (logs under the
worktree's `build/r225/`, not kept in Git):

| check | result |
| --- | --- |
| `KH1_HOST_MOTIONCHECK=1` | **52,028 passes compared, 0 differ**, none too large to keep; room 3 at 2,838, the event at 2,850 as before |
| the submission hash (stage 3's flags, with `KH1_HOST_VITALIKE=1`) | on (two runs) and off (`KH1_HOST_NEON=0x7ff`): all three **516,971 draws, 2,684,189 KiB of vertices, hash `b92228ef`**, the same 30 GS digests; #217's own binary gives the same in this worktree's setup |

**The game thread's time** (`KH1_HOST_PCPROF=3300:3900`, the four runs side by side in one VM):

| run | samples | the pass with its curves |
| --- | --- | --- |
| motion on, run 1 / run 2 | 31,956 / 32,064 | 1,529 / 1,513 |
| motion off (`KH1_HOST_NEON=0x7ff`), run 1 / run 2 | 32,106 / 32,086 | 1,607 / 1,671 |
| **change** | **-0.27 %** (32,096 to 32,010 on average) | **-7.2 %** (1,639 to 1,521) |

A small cut: the call per curve was the part of the pass that could go without changing a value; the curves' arithmetic
stays. On the Vita a call and its return are cheaper relative to the A9's float work than under qemu, so expect less
there, not more. **Not measured on the Vita.**

## What is left

Not done here, each worth its own issue:

1. **Renderer B's P13 hand-over on the Vita.** `nd_13` is 201-212 ms a window in the owner's cutscene logs (natone's
   runs 130-141, its staleness tests 38-40), nearly all of it cache hits (`22720 P13 runs not parsed`), ~9 us a hit.
   The host profile above does not see it (no `KH1_HOST_NATIVE`), so it needs a split on the Vita or a host profile
   with the native renderer on (`KH1_HOST_TRACE=2 KH1_HOST_QUIET=1 KH1_HOST_NATIVE=1 ...` as the hash runs) before a
   cut is chosen. Drawing P13 natively is #127's.
2. **The motion pass**: done in stage 5 as far as it stays exact (the curves inline, -7 % of the pass on the host). Left:
   the joints in one piece, which needs libvu0.c's cos / sin memo (`host/port/libvu0.c` `vu0_cs`) looked at first: why a
   run that skips `sceVu0RotMatrix*` for ~26 joints a frame draws a different cutscene each run though every pass's results
   are the same (a thread race on the memo is the likely answer, and would be a bug of its own).
3. **A Vita measurement of stage 3**: `di3scene` (or the owner's own play of the event) with the default build and
   with `neon=0x3ff`, `neonprof=1` for the coverage line; and a `KH1_FNPROF=1` VPK's `fnprof` of frames 3,300-7,200
   for the Vita's own ranking of this cutscene.
4. **The host profile's model builder**: the host runs `b3870gpu=0`, the Vita 1, so `kh1_vu0rn_func_001b3870`'s 15 %
   here overstates it; a host switch for `b3870gpu` would make the host's ranking match.
5. The effects (`func_00183be0`, `func_00182ec0`, the `ppp*Frame` functions and their `sceVu0MulMatrix` /
   `ApplyMatrix` calls, ~10 % here) are #215's.
