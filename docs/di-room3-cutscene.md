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
