# The sound on core 1 by default (0.7.10)

Written 2026-11-15. Branch `feat/sndcore-default`.

## What changed

The sound runs on three threads (host/vita/audio.c): the tick thread (the disc's driver, 240 Hz), the mixer, and the
output. `sndcore=` in config.txt says where the first two run.

Before 0.7.10, with no `sndcore=` line the port asked for core 3 (the system's, `SCE_KERNEL_CPU_MASK_SYSTEM`). That
core is only granted with the CapUnlocker kernel plugin; refused (`0x80028025`), the two threads ran on any of cores
0-2 above the game's threads (`sndprio=-4`), so they took ~445 ms of each 2 s window from the game thread (core 0),
the GS worker (core 1) and the GPU thread (core 2) by turns.

From 0.7.10, with no `sndcore=` line the port still asks for core 3 and, refused, **pins the tick thread and the mixer
to core 1**, the GS worker's, which has room (the worker ran 869 ms of 2,000 in the First District in 0.6.0). The log
then says `kh1-vita: sound: core 3 refused (0x80028025), the sound on core 1 (the default; sndcore=-1 for any of
cores 0-2)`. The output thread is unchanged (any of cores 0-2; it only copies and waits).

| config.txt | core 3 granted (CapUnlocker) | core 3 refused |
| --- | --- | --- |
| no `sndcore=` line (the default) | core 3, as before | **core 1** (before 0.7.10: any of cores 0-2) |
| `sndcore=-1` (the off switch) | any of cores 0-2 | any of cores 0-2, as before 0.7.10 |
| `sndcore=3` | core 3 | any of cores 0-2, as before |
| `sndcore=0`, `1`, `2` | that core | that core |

Not changed: `gsworker=0` / `gsworker=2` already moved an unset `sndcore` to core 1 (the worker's core is free
there); `dmaasync` with its walker on core 3 moves it to core 0; a walker on core 1 (`dmaasync=1|2 dmacore=1`) keeps
the old fallback, so the sound never shares the walker's core.

## Why

The 0.6.0 Vita runs (docs/native-plan.md "0.6.0 on the Vita", `build/hw/0.6.0-tt-sndcore1-1` and `-2`) measured
`sndcore=1` against the default on Traverse Town's route, two runs each, within 0.1 of each other:

| stretch | default (floating) | `sndcore=1` |
| --- | --- | --- |
| First District (frames 4,450-5,700) | 25.1 | 25.8 / 25.7 |
| busier view (6,560-6,950) | 18.7 | 19.7 / 19.6 |
| pause menu (5,745-6,095) | 24.0 | 24.1 / 24.1 |
| 3,000-7,000 | 24.4 | 24.8 / 24.8 |

It was the only switch of that round that helped the busier view, where the game thread is the limit. That section
asked for a fight and a Destiny Islands run before the default changed; those are the Vita runs below.

## Checked

- **Host**: host/vita/audio.c and main.c are Vita-only; the driver and the mix (host/port/iop.c, spu2.c) are not
  touched, so the host builds and tests/host/snd_test.c see no change. Nothing was run there.
- **Vita3K** (which refuses core 3 like a Vita without the plugin, so the default takes the new path), the
  Dive route (`renderer=native fps=1 wide=1 pad=ux0:data/kh1/dive_en.txt frames=7600`), one run each
  (`build/v3k/sndcore-def`, `sndcore-off`):

  | | default (core 1) | `sndcore=-1` |
  | --- | --- | --- |
  | reached `7600 frames: stop` | yes | yes |
  | tick and mix threads' mask (`threads:` line) | `20000` (core 1) | `70000` (cores 0-2) |
  | buffers played, 2 s windows | 24,756 in 66 | 23,622 in 63 |
  | short buffers | 14, all in the first window (boot) | 0 |
  | ticks run | 31,696 | 30,260 |
  | most voices on in a window | 27 | 27 |

  Both play ~375 buffers a window (48,000 / 256 x 2) with no short buffer after the first window. The 14 short
  buffers at boot are in the window where the driver starts; an earlier log from the same emulator (another session's build of the same
  day, the sound floating) has 7 there. Vita3K's thread times are not the Vita's, so this says the sound keeps up, not what it costs.
  Not listened to by ear.

## On the Vita (0.7.10, 2026-11-15)

Seven runs (`build/hw/0.7.10-*`), `renderer=native fps=1 wide=1 skipscenes=0`, the default against `sndcore=-1`.
The log of the default: `sound: core 3 refused (0x80028025), the sound on core 1`. The batch was stopped at the
user's word before the second default run of Traverse Town, so the default has one run there and `sndcore=-1` two.
ms are of a 2 s window; g / w / gpu are the game, GS worker and GPU threads' run time, tick / mix the sound's two.

| stretch | setting | pictures/s | g | w | gpu | tick | mix | short buffers |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| TT, First District (4,450-5,700) | default | **26.8** | 1,731 | 948 | 1,580 | 154 | 327 | 0 |
| | `sndcore=-1` | 25.9 / 25.9 | 1,681 / 1,687 | 914 / 912 | 1,523 / 1,527 | 152 / 154 | 329 / 328 | 0 |
| TT, busier view (6,560-6,950) | default | **20.1** | 1,868 | 1,017 | 1,859 | 149 | 327 | 0 |
| | `sndcore=-1` | 18.6 / 18.6 | 1,733 / 1,741 | 927 / 926 | 1,713 / 1,726 | 141 / 141 | 322 / 321 | 0 |
| TT, pause menu (5,745-6,095; uncapped) | default | **35.8** | 457 | 1,588 | 1,033 | 97 | 307 | 0 |
| | `sndcore=-1` | 43.4 / 43.4 | 553 / 553 | 1,929 / 1,922 | 1,194 / 1,195 | 106 / 106 | 318 / 317 | 0 |
| TT, the save's room (3,030-4,070) | default | 29.6 | 1,170 | 846 | 1,559 | 140 | 336 | 0 |
| | `sndcore=-1` | 29.6 / 29.5 | 1,175 / 1,173 | 859 / 859 | 1,537 / 1,535 | 143 / 143 | 341 / 339 | 0 |
| TT, 3,000-7,000 | default | 26.8 | 1,405 | 972 | 1,468 | 139 | 329 | 0 |
| | `sndcore=-1` | 26.7 / 26.7 | 1,402 / 1,404 | 971 / 969 | 1,443 / 1,445 | 140 / 141 | 331 / 330 | 0 |
| DI, 4,500-5,000 | default | 22.6 | 762 | 577 | 796 | 110 | 264 | 0 |
| | `sndcore=-1` | 22.2 | 789 | 578 | 768 | 116 | 265 | 0 |
| DI, 4,000-6,000 | default | 27.0 | 905 | 586 | 986 | 112 | 255 | 0 |
| | `sndcore=-1` | 27.2 | 923 | 634 | 1,012 | 115 | 256 | 0 |
| DI, 6,000-12,000 (the 30 cap) | default | 30.0 | 1,270 | 637 | 1,277 | 114 | 240 | 0 |
| | `sndcore=-1` | 30.0 | 1,269 | 707 | 1,283 | 118 | 242 | 0 |
| the fight, Second District (4,200-6,600; the 30 cap) | default | 30.0 | 1,581 | 1,146 | 1,689 | 138 | 388 | 0 |
| | `sndcore=-1` | 29.8 | 1,560 | 1,153 | 1,579 | 141 | 390 | 0 |

- **First District +0.9, busier view +1.5** for the default, more than 0.6.0's +0.7 / +1.0; the two `sndcore=-1`
  runs agree to 0.1, the default has one run.
- **The pause menu loses 7.6** (35.8 against 43.4 / 43.4; 3-4 windows a run, one default run). There the GS worker
  is the limit (busy 2,000 of 2,000 either way) and the sound now takes its core's time: the worker ran 1,588 ms
  against 1,925. It stays above the 30 pictures/s the game shows outside `fps=1`, but it is the case the default
  costs: any view the GS worker limits. A second default run of this route would confirm the size.
- **Destiny Islands: no change** (22.6 / 22.2 in the slow stretch, the cap elsewhere).
- **The fight: at the cap both ways** (30.0 / 29.8); the game thread waits 332 ms a window for the vblank with the
  default against 218, so it has a little more room.
- **Sound:** no short buffer in any measured stretch either way. One window of the default's fight run has 4 short
  buffers, at frame ~2,858 while the `goto` room jump loads (before the fight); the `sndcore=-1` run has none there.

Not run: the second default Traverse Town run. `tests/host/pads/summon_fight_vita.txt` does not reach its fight on
the Vita (native-plan.md "Routes") and `fight_en.txt` needs the English disc's card, so the Second District
(`tests/host/pads/tt2_vita.txt frames=6800 goto=3,1,0`) is the fight. After the runs the owner's config.txt was
restored (147 bytes); the card holds app 0.7.10's eboot.
