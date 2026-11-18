# Destiny Islands room 3: the game thread at 1.8 s of 2 s (#180)

2026-11-18, branch `auto/180-1`. The question: why the owner's Vita play of 2026-11-18 (build 0.0.170, log
`runtime/hw-pull-20261118T1342/kh1.log` in the main checkout) shows world 1 room 3 at 0-10 pictures/s for ~12 s,
frames ~5,680-6,370, with `split:` putting 1,824 ms of 2,003 in "the rest (the game's code)".

## The answer

**It is the game's own skip run of the first day's end event, and 80 % of it is the effect system (PPP) catching up
128 vblanks of game time on every step.** A skip run's step is 128 vblanks long (`src/screen/display.c`,
`func_001104e0`: `D_002BBDFC = 128.0f` while `D_002BC740 == 1`). The PPP effect stepper (`func_00181738`,
`src/ppp/pppsys.nostrict.c`) runs each live effect once for every 2 vblanks of game time
(`e->x9c += D_002BBDFC; for (e->x9c -= 2; e->x9c >= 2; e->x9c -= 2) func_00183840(e);`), so in a skip run every
effect in the room is stepped **64 times a game step**, with all its particles (`func_00182ec0`) and their matrices
(`func_00183be0`). The screen is black throughout (the skip run's fade), so none of it is seen.

Nothing here is the port's: the GS worker and the GPU thread are mostly idle, and no wait is involved.

## The room and the moment

World 1 room 3, entrance 10, is the islet at sunset where the first day ends (map `di00_03`, `di04.ard`, the event
files `di04_n041.evm`, `di04_n043.evm`, `di04_n042.evm`, voices `di_009`-`di_012`; the event then moves to Disney
Castle, world 2 room 0). The same event, played whole, is in `build/hw/0.7.80-day2-1` (room 3 at 5,727, n041 then
voices 010 / 011 / 012 with n043 and n042, Disney Castle at 13,443).

What the owner did, by the log's room changes, loads, menu and `kh1-skip` lines (2 s watchdog windows):

| frames | what | pictures a window | game thread | "the rest" | vblanks / hooks |
| --- | --- | --- | --- | --- | --- |
| 4,322 | room change to world 1 room 3; the room, three characters' models and `di04_n041.evm` read | | | | |
| 4,480-5,564 | the event plays (36-41 steps a window in `scenetime`) | 36-43 | 1,607-1,953 ms | 1,069-1,352 | 120 / 37-40 |
| 5,564-5,684 | **0 pictures**: the game ran 120 vblanks with 15 ms of work and drew only slot captures: the event pause, from a START pressed while `skipscenes` was 0 (tools/vita/hw.game's note: with 0, START is the game's event pause) | 0 | 15 ms | 4 | 120 / 120 |
| 5,684-5,971 | the pause closed, the event goes on | 23-49 | | | |
| 5,971 | the mod menu opened; Skip cutscenes turned on; closed (`kh1-skip: frame 5971: event starts`) | | | | |
| **6,024** | `kh1-skip: event skipped` (START) | | | | |
| 6,086-6,371 | **the skip run**: black screen; `di04_n043.evm` and `di04_n042.evm` read, no voices | 12-20 | 1,853-1,984 ms | 1,733-1,837 | 65-80 / 13-20 (5 a hook, the cap; 43-58 dropped) |
| 6,403 | room change to world 2 room 0 (Disney Castle) | | | | |
| 6,459 | `kh1-skip: the event's skip run is over` | | | | |

The slowest frame in the skip run's windows is 150-345 ms; a step is ~120-150 ms of game code, for ~7.5 pictures
(and steps) a second. The game speed cap (`gametime`, 5 vblanks a hook) drops the rest, which is harmless: the
skip run's step length is fixed at 128 vblanks whatever the port gives.

The same signature is in the owner's 0.7.0 play of the same event (`build/hw/main-0.7.0-user`, skipped at 11,222,
Disney Castle 11,587, skip run over 11,632): 11-23 pictures a window, "the rest" 1,556-1,799 ms, 5 vblanks a hook.
docs/game-time.md "Event scenes" measured it then (117 ms a step of the game's own code) and left "which code" open.

## Reproduced off the console

Route `tests/host/pads/di3_skip_vita.txt`: the card's newest save loaded as `tt_vita.txt` does, `goto=1,3,10`
(the room as its door asks for it), which starts this event at once (host frame 2,850; with no input it runs to
Disney Castle at 10,896), START at 4,000.

Host: the ARM Linux build (`python3 -I tools/vita/build.py --linux-arm`, kh1-armx container, qemu-arm-static) at
`auto/180-1`'s base (3fd07c3d), with a copy of Vita3K's `ux0:data/kh1/mc-autopilot` card:

```
KH1_HOST_MC=<card copy> KH1_HOST_GOTO=1,3,10 KH1_HOST_SKIPSCENES=1 KH1_HOST_SCENELOG=1 KH1_HOST_VITALIKE=1
KH1_HOST_PAD=tests/host/pads/di3_skip_vita.txt KH1_HOST_FRAMES=6000 KH1_HOST_PCPROF=3000:3000:pcprof.txt
```

The run: event starts 2,850; skipped at 4,000; Disney Castle at 4,388; skip run over at 4,414 (the Vita: 6,024 /
6,403 / 6,459, so the same ~400 frames of game time). Samples are milliseconds of the game thread's CPU under qemu
(`host/null/pcprof.c`), not A9 time; the room steps every 2 frames:

| stretch | frames | samples a step | of it PPP |
| --- | --- | --- | --- |
| the event playing | 3,000-3,998 | 17.9 | 11.2 % (2.0) |
| **the skip run** | 4,002-4,386 | **121.6** | **80.4 % (97.8)** |
| Disney Castle after it | 4,414-5,999 | 5.6 | 1.2 % |

"PPP" is every `ppp*` function and `func_00180000`-`func_00183fff` (`src/ppp/`). The skip run by function
(`tools/host/pcprof.py out/armlinux/kh1-arm pcprof.txt --from 4002 --to 4386 --by-caller`):

| % of the skip run | function | what it is |
| --- | --- | --- |
| 22.8 | `func_00183be0` (src/ppp/pppsys.c) | a particle's matrix from its rotation, scale and position (three builds, two matrix products) |
| 22.0 | `func_00182ec0` (src/ppp/pppsys.nostrict.c) | one PPP step of an effect: every program entry's frame function over every particle |
| 14.2 | `pppKeZCrctShpFrame` | a particle frame function |
| 8.2 | `pppKeDMatFrame` | a particle frame function |
| 3.3 / 3.1 | `pppDrawMatrixFrontFrame` / `pppColorFrame` | particle frame functions |
| 1.1 | `pppStepPrograms` | |
| ~5 | other `ppp*Frame`, `sceVu0*` helpers called from them | |
| 2.9 / 1.9 / 1.2 | `func_001636d0`, `kh1_vu0rn_func_001b3870`, `func_00162cd0` | models and bones: what dominates the event when it plays (20 / 18 / 8 %) |

So the event's own model work stays about as it was; the skip run adds ~96 samples a step of effects, ~49 times
their cost in a normal step (64 sub-steps, less the per-effect work done once a step).

On the Vita (not measured, from the shares above): the skip run's ~117-150 ms a step of game code would be ~95-120 ms
of PPP stepping. Without it a skip-run step would be ~25-35 ms, so the ~10 s black screen would take ~3 s at the
30 pictures/s cap. These are estimates; the hardware decides.

Vita3K (VPK `autopilot-c04fe5db`, `$RUNS/auto-180-1/di3skip`) was run once on an earlier form of the route (the
walk to Kairi from `di_day2_vita.txt`): on this card that talk is not the day's end (the event at 5,444 never leaves
room 0, skipped or not, on the host too), so it did not reach room 3. Vita3K's thread clocks read 0, and its timing
is not evidence anyway; the host profile is the reproduction.

## The opt-in run for the Vita (if the owner wants hardware numbers)

The kit's function profile needs a build made with `KH1_FNPROF=1` (tools/vita/build.py; host/vita/fnprof.c). On the
card whose newest save is on Destiny Islands (the tt routes' card), one run each, config lines one a line:

```
pad=di3_skip_vita.txt
goto=1,3,10
skipscenes=1
frames=6000
fnprof=1
fnprofstart=4002
fnprofend=4386
```

and a control run with `fnprofstart=3000` and `fnprofend=3998` (the event playing). Under a pad script `gametime`
is off, so the frames are the host's. Check the log's `kh1-skip` lines put the skip at 4,000 and Disney Castle near
4,388, then `tools/vita/fnprof.py`. Expected: `func_00182ec0`, `func_00183be0` and the `ppp*Frame` functions at the
top in the skip run and not in the control.

## The fix (#186): a skip run steps each effect once a step

2026-11-18, branch `auto/186-1`. `host/ovr/pppstep.c` (config.txt `pppffwd=1`, the default; `pppffwd=0` turns it off;
host `KH1_HOST_PPPFFWD`). The game's stepper `func_00181738` runs unchanged; the port overrides the two calls of its
catch-up loop (`host/ovr/overrides.tsv`: `func_00183840`, the step, already overridden for #187's counters, and
`func_00183878`, the check). While `D_002BC740 == 1` (a skip run's pass), an effect's **first** step and first check
run as they are; its later steps are left out, and its later checks only do `func_00183878`'s tail: the effect's
time moved on by `0x1000` and its end tested, without the drawn classes' frame functions (`pppStepPrograms`) or the
modules' end of step (`func_001823d8`). So:

- an effect's clock still runs the whole 128 vblanks, and one whose life ends inside them ends at the same sub-step,
  through the game's own code in the stepper: the sound stop `func_0011d3c8`, `func_00182788`, `func_001827f0`,
  flag `0x10`;
- its particles are one step on instead of 64 (not seen: the skip run's screen is black). Instances due inside the
  128 vblanks are made at the next pass's step (`func_001837a8` compares their time with the effect's);
- the exception is an effect that has no end time and ends with its last instance (`+0x84` and `+0x85` set): its
  instances die by their own steps, so it ends later than it did, at the pass its instances die in, or when the room
  goes. Paused effects (`D_0061621C`, the `+0xB0` flags) do not move on, as in the game.

The counts: `kh1-vita: pppffwd=N: E effects fast-forwarded in skip runs (stepped once a step), S steps left out`
on each watchdog window (the host prints the run's totals at its end). `ppp.steps` (docs/perfcount.md) drops with
it: the steps left out are not counted.

### Measured on the host

ARM Linux build of this branch (kh1-armx, qemu-arm-static), the route above to frame 6,000, the two runs side by side
(`build/r186/` in the worktree, not kept in Git):

```
KH1_HOST_ISO=out/en.iso KH1_HOST_MC=<card copy> KH1_HOST_GOTO=1,3,10 KH1_HOST_SKIPSCENES=1 KH1_HOST_SCENELOG=1
KH1_HOST_VITALIKE=1 KH1_HOST_PAD=tests/host/pads/di3_skip_vita.txt KH1_HOST_FRAMES=6000
KH1_HOST_PCPROF=3000:3000:pcprof.txt KH1_HOST_PPPFFWD=1   (and =0)
```

| stretch (samples a step, a step every 2 frames) | frames | `pppffwd=0` | `pppffwd=1` |
| --- | --- | --- | --- |
| the event playing | 3,000-3,998 | 12.3 | 12.3 |
| **the skip run** | 4,002-4,386 | **68.8** | **9.2** (-87 %) |
| Disney Castle after it | 4,414-5,999 | 5.1 | 3.2 |

(Two runs at once on the VM, so a sample is slower than #180's single run: 68.8 here is its 121.6.) With the fix the
skip run's top functions are the event's models (`func_001636d0` 23.6 %, `kh1_vu0rn_func_001b3870` 15.4 %,
`func_00162cd0` 9.9 %); without it `func_00183be0` 30.7 %, `func_00182ec0` 22.8 %, `pppKeZCrctShpFrame` 11.2 %,
`pppKeDMatFrame` 8.7 %. 423 effects were fast-forwarded and 26,649 steps left out. Both runs have the same room changes and
`kh1-skip` lines: event at 2,850, skipped at 4,000, Disney Castle (world 2 room 0) at 4,388, the skip run over at
4,414.

### Vita3K route `di3skip`

`autopilot/config.json` route `di3skip`: the pad above, `goto=1,3,10`, `mc=ux0:data/kh1/mc-autopilot`,
`skipscenes=1`, `cdasync=0`, `snd=0`, `frames=5000`. Three runs of the VPK before the fix (`autopilot-35a7b938`,
`$RUNS/auto-186-1/di3skip-base1..3`) all stop at 5,000 with the same lines (skipped 4,000, Disney Castle 4,388, over
4,414). Their `vpk-perfcount` lines show the skip run:

| window | ppp.steps | ppp.effects | ppp.parts |
| --- | --- | --- | --- |
| 3,601-3,900 (event) | 373 | 373 | 29,117 |
| 3,901-4,200 (skip at 4,000) | 12,966 | 303 | 1,155,228 |
| 4,201-4,500 (castle at 4,388) | 14,571 | 270 | 1,143,915 |

With the fix in a VPK, the batch's runs should show the same room-change and `kh1-skip` frames, `ppp.steps` in the
3,901-4,200 and 4,201-4,500 windows down to about `ppp.effects` (a few hundred, not ~13,000-14,500), `ppp.parts`
down by a similar factor, and a `kh1-vita: pppffwd=1: N effects fast-forwarded` line with N > 0 in the skip run's
windows.

### On the console

The owner's check, on the card whose newest save is on Destiny Islands (the tt routes' card), config lines one a line:

```
pad=di3_skip_vita.txt
goto=1,3,10
skipscenes=1
frames=5000
```

then the same with `pppffwd=0` added. Expected: Disney Castle at 4,388 in both; in the `pppffwd=1` run the watchdog
windows between 4,000 and 4,388 show the `pppffwd` line counting, the game thread's "the rest" well under the
`pppffwd=0` run's ~1.8 s of 2 s, and more pictures a window (the estimate above: ~25-35 ms a step instead of ~120,
the ~10 s black screen ~3 s). In ordinary play: skip the first day's end on Destiny Islands (START with Skip
cutscenes on) and time the black screen before Disney Castle.

## Follow-ups

- **Done in #186 (above).** Step the effects once a game step in a skip run. In `func_00181738`'s catch-up loop (or by giving PPP a frame
  time of its own), when `D_002BC740 == 1` run one PPP step (or a small fixed number) instead of 64. The effects are
  not drawn under the skip run's black, but an effect that ends inside the catch-up fires its end handlers
  (`func_00182788`, `func_001827f0`, the sound stop `func_0011d3c8`), so the change must still let effects end (for
  example by ending every effect whose life runs out within the 128 vblanks). On by default with an off switch;
  coverage counter: PPP sub-steps a window. Expected: the skip run's steps from ~120 to ~25 ms (not measured).
- **Done in #187 (docs/perfcount.md `ppp.*`).** A PPP counter on the watchdog lines (effects stepped, sub-steps, particles a window), so a stall like this one
  names itself in the next hardware log without a profile.
- The skip run is ordinary for every skipped event: the same catch-up runs wherever a room has many live effects;
  other skips (Traverse Town's arrival, the tt route's ~6,084) may show it to a smaller degree.

## Files

- `tests/host/pads/di3_skip_vita.txt`: the route above.
- This report. Host logs and the profile were under the worktree's `build/r180/` (not kept in Git).
