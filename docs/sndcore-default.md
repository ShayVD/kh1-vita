# The sound's default core

## 2026-12-18: cores 1-2 when the recording thread has core 3

With the recording thread on core 3 (the default with CapUnlocker since 0.4.13) and no `sndcore=` line, the sound's
tick and mix now go to cores 1-2 (`sndcore=12`) and the recording runs above the sound's priority there (`recprio=-5`):
core 3 could not hold the recording (~1,030 ms a 2 s window) and the sound (~520 ms) beside the system's share. 0.4.43
at Destiny Islands' horizon: 60 pictures a window, the GS worker never waiting for the recording, 1 short sound buffer
in the run (docs/native-rb.md "recprio=-5 with sndcore=12"). `sndcore=3` is the off switch.

## 2026-11-20 (#218): cores 1-2 and a load-following setting, for the console's A/B

**Not a new default.** With no `sndcore=` line the sound still floats over cores 0-2 (#213, below). Two new values are
there to be measured against it on the console:

| config.txt | tick thread and mixer | mask (`threads:` line) |
| --- | --- | --- |
| no `sndcore=` line (the default) / `sndcore=-1` | any of cores 0-2 | `70000` |
| `sndcore=1` (the 0.7.10 default) | core 1, the GS worker's | `20000` |
| **`sndcore=12`** (or `sndcore=1-2`) | cores 1-2, never the game thread's core 0 | `60000` |
| **`sndcore=-2`** | core 1 while the GS worker leaves room, core 2 otherwise | `20000` or `40000` |

The output thread is unchanged (any of cores 0-2; it only copies and waits).

**Why.** The owner's Destiny Islands cutscene run with floating (`runtime/hw-manual-20261119-di/kh1.log`, world 1
room 3) had a sound thread last seen on core 0, the game thread's, in 74 of 77 windows, the mixer there in 57 at
about 350-390 ms a window. The game thread was the cutscene's limit (1,873 ms of CPU in 2,003, preempted ~230 times
a window), while core 1 (the GS worker, ~875 ms) and core 2 (the GPU thread, 1.1-1.5 s) had room. In Traverse Town's
fights floating beat core 1 (#213) because there core 1 was the full one. `sndcore=12` keeps the sound off core 0 in
both scenes; `sndcore=-2` chooses between 1 and 2 itself.

**`sndcore=-2`'s rule** (host/vita/audio.c `follow_pick`, once a watchdog window of ~2 s, from the threads' run
clocks): it starts on core 1. It moves to core 2 when the GS worker's ms plus the sound's (tick + mix) pass 85% of the
window *and* the GPU thread ran at least 10% of the window less than the worker. It comes back to core 1 when worker +
sound fit in 75% of the window, or the worker ran 10% less than the GPU thread. With no GS worker (`gsworker=0` / `2`)
it stays on core 1. Each move is logged:
`kh1-vita: sound: sndcore=-2: core 1 -> 2 (GS worker N ms, GPU thread N ms, sound N ms in N ms)`. A move the system
refuses is logged with ` refused` and the threads stay where they were. Vita3K reads every run clock as 0, so there it
never moves; only the console exercises the rule.

**Other switches still win:** `sndcore=0`, `1`, `2`, `3`, `-1` behave as before. A DMA walker (`dmaasync=1|2`) on
core 1 or 2 puts `sndcore=12` / `-2` on the other of the two (the start line then says that core).

**What the log says at start** (one line each; the second is new and is written for every setting):

```
kh1-vita: sound: the disc's driver ticking and mixing on cores 1-2 (never the game thread's core 0; sndcore=12), 64 ms ahead, 48 kHz
kh1-vita: sound: sndcore=12: tick and mix threads' mask 0x60000 (cores 1-2), the output's 0x70000
```

For `sndcore=-2`: `... on core 1, moved to core 2 when the GS worker leaves it no room (sndcore=-2: each move
logged) ...` and `sndcore=-2: tick and mix threads' mask 0x20000 (core 1) ...`. With no `sndcore=` line: `core 3
refused (0x80028025), the sound on cores 0-2 (...)` and `sndcore=-1: ... mask 0x70000 (cores 0-2) ...`.

### The console A/B (owner, by hand)

Build: the VPK of this change (`auto/218-1`), installed as usual. Same `config.txt` as the 2026-11-19 runs
(`runtime/hw-manual-20261119-di/config.txt`: `renderer=native wide=1 fps=0 ...`), changing only the `sndcore=` line.
Six runs, a fresh launch each (the setting is read at start):

| scene | `sndcore=1` | `sndcore=-1` | `sndcore=12` | optional: `sndcore=-2` |
| --- | --- | --- | --- | --- |
| Destiny Islands, world 1 room 3: the cutscene played through (as `hw-manual-20261119-di`) | run A1 | run A2 | run A3 | run A4 |
| Traverse Town, world 3 room 24: a fight in the room (as `hw-manual-20261119-tt` / `-sndcore`) | run B1 | run B2 | run B3 | run B4 |

Play each scene the same way in all its runs (the same save, the same cutscene from its start; in Traverse Town, stay
in room 24 and fight until the wave is cleared). Keep each run's `ux0:data/kh1/kh1.log` and `config.txt`, for
example as `runtime/hw-manual-YYYYMMDD-di-sndcore12/`.

**What to read in `kh1.log`**, over the windows while the log's last `kh1-host: room change` says `world 1 room 3`
(DI) or `world 3 room 24` (TT):

1. **The setting took**: the start line `kh1-vita: sound: sndcore=N: tick and mix threads' mask 0x...`; and in every
   `kh1-vita: threads:` line, `sound ticks` and `sound mix` show that mask (`mask 20000` / `70000` / `60000`).
2. **Pictures/s**: `kh1-vita: [O5] natobj=2: N pictures this window` (a ~2 s window: N/2 a second; or the difference
   in `... S shown` between two `kh1-vita: watchdog` lines): the mean over the room, the worst window and the 10th
   percentile, as #213's table below.
3. **Where the sound ran**: `threads:` → `sound ticks ... (core C, ...)` and `sound mix ... (core C, ...)`: how many
   windows have either on core 0. With `12` or `-2` this must be none.
4. **The game thread**: `threads:` → `game N ms (core 0, ..., K preempted)`: its ms and preemptions per window. The
   DI cutscene is game-bound: fewer preemptions and more pictures/s with `12` is the expected win.
5. **The other cores**: `gs worker` ms (core 1), `gpu` ms (core 2), and `kh1-vita: gs worker: N ms busy; the game
   waited N ms` (the game's wait for the worker: #213's TT fight number, 150-470 ms floating, 300-840 ms on core 1).
6. **The sound keeps up**: `kh1-vita: sound: ... buffers played (N short)`: short buffers must stay 0 outside loads.
7. With `-2`: the `sndcore=-2: core a -> b` lines (how often it moved, and in which windows).

`python3 tools/vita/sndab.py kh1.log F0,F1 --threads` prints the sound and the threads' ms per window for a frame
stretch (take F0, F1 from the room-change lines), and `python3 tools/vita/runstat.py LO-HI RUNDIR` the stretch's
pictures/s and the game's wait for the worker.

**What decides the default**: the setting with the best pictures/s (mean and worst window) over *both* scenes, with no
short buffers outside loads. If `12` wins or ties in TT and wins in DI, it becomes the default (`sndcore=-1` and
`sndcore=1` stay as switches). If `-2` beats all three, it does. Until then nothing changes for players.

### Checked here

- **Vita build**: `make vpk` on this branch, no warning in audio.c or main.c. `make test`: PASS.
- **Vita3K** (clocks and core placement there are not the Vita's; nothing about speed is read from it): the
  `di3scene` route (`goto=1,3,10`, `tests/host/pads/di3_scene_vita.txt`, `skipscenes=1 cdasync=0 frames=7500`) with
  `snd=1 sndcore=12`. It reached `7500 frames: stop` after 152 s, exit 0, and both start lines above are there. All 70
  `threads:` lines show `mask 60000` for `sound ticks` and `sound mix` (the output `70000`). The 70 sound lines
  played 26,260 buffers, 0 short. Vita3K reports every thread on core 0 with 0 ms, even the GS worker pinned to
  core 1, so the core placement and `sndcore=-2`'s moves can only be read on the console. `sndcore=-2` was not run
  in Vita3K.

---

## 2026-11-19 (#213): floating over cores 0-2 again

With no `sndcore=` line, and core 3 refused (no CapUnlocker), the tick thread and the mixer now run on **any of cores
0-2** again. `sndcore=1` pins them to core 1 as 0.7.10 to 0.8.x did, and is the off switch for this default. The log
says `kh1-vita: sound: core 3 refused (0x80028025), the sound on cores 0-2 (the default; sndcore=1 pins it to core 1)`.

**Why.** In Traverse Town's fights (world 3 room 24, the owner's hand-played runs on build 0.8.226), core 1 was full:
- The GS worker's particle draws (`w_ppp_ref`) took 400-850 ms a 2 s window.
- The sound took 650-800 ms on the same core.
- The game waited 300-840 ms a window for the GS worker.

With `sndcore=-1` (floating), in the same room with a fight:

| room 24, whole stay | core 1 (0.7.10 default) | floating (`sndcore=-1`) |
| --- | --- | --- |
| pictures/s (mean) | 22.9 | 24.8 |
| worst 2 s window | 8.5/s | 14.0/s |
| 10th percentile | 16.5/s | 18.5/s |
| game's wait for the GS worker, busy windows | 300-840 ms | 150-470 ms |

Logs: `runtime/hw-manual-20261119-tt/kh1.log` (core 1) and `runtime/hw-manual-20261119-sndcore/kh1.log` (floating).
These were two hand-played fights, not frame-identical runs. The 0.6.0 walk measurement below (+0.7 pictures/s for
core 1 in the First District without a fight) still stands. The fights' gain is the larger one, and the owner chose
floating.

`gsworker=0` / `gsworker=2` still move an unset `sndcore` to core 1 (no GS worker there), and a DMA walker on core 3
still moves it to core 0, as below.

---

## 0.7.10: the sound on core 1 by default (superseded by the section above)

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

## Vita runs: owed

**Run on the console, 2026-11-17** (VPK 0.8.180; [owed-vita-checks.md](owed-vita-checks.md) "On the Vita"): Traverse
Town with `goto=3,0,0` twice each way and Destiny Islands once each way. Every window of every run played 376
buffers with 0 short. In the First District `sndcore=1` is +0.65 pictures/s (28.85 against 28.2), the same in the
heavier stretch (22.65 / 22.6), and +0.7 in the busier view; on the island both hold 29.9. **The default stays.** In the
Second District's fight it is +0.9 (29.5 against 28.6). What follows is the earlier state, kept for its record.

No A/B of the default against `sndcore=-1` has run on the console yet. **2026-11-16** (ticket 8 of the 0.8.0 run's
triage; [owed-vita-checks.md](owed-vita-checks.md)):

- **Done, from the owner's 0.8.0 play run** (`build/hw/run-2026-11-16/kh1.log`, about 8.5 minutes from End of the
  World to Traverse Town, no pad): the log reads `the sound on core 1 (the default; ...)`; 253 of its 254 sound lines
  report 0 short buffers and one reports 3, in the window of a room change into the First District (a load). So the
  default keeps the sound up in real play. It does not say what `sndcore=-1` would have done there. Vita3K, VPK
  0.8.180 (current main), six Traverse Town and Destiny Islands runs: core 1 taken, 376-377 buffers a window, 0 short.
- **Left**: the batch below, now part of the one batch of owed-vita-checks.md on VPK 0.8.180 (current main):
  `tools/vita/owed_checks.sh speed` runs Traverse Town with `goto=3,0,0` and `sndcore=-1` twice (the defaults' two
  runs are the `pictures` part's),
  Destiny Islands (`distart=1 frames=12000`) and the Second District's fight (`tt2_vita.txt frames=6800
  goto=3,1,0`), default and `sndcore=-1` once each; `report` prints pictures/s, the threads' ms, the sound's tick and
  mix ms and short buffers per stretch. **Note**: the plan below wrote `tt_vita.txt` without `goto=3,0,0`; on the
  console's card that pad plays Destiny Islands (pr99-review-fixes.md "The route"), so the batch adds it.

The plan as first written (0.7.10, superseded by the batch above):

No Vita run of 0.7.10 has been made (the console is shared between sessions and this batch has not had its turn).
`build/VPK/KH-Vita-0.7.10.vpk` is built. The batch, about 60 minutes, default against `sndcore=-1`:

| stretch | route | default | `sndcore=-1` |
| --- | --- | --- | --- |
| Traverse Town (First District, pause menu, busier view) | `tests/host/pads/tt_vita.txt frames=7000` | 2 runs | 2 runs |
| Destiny Islands (4,500-5,000 and the 2,000-frame stretches) | `distart=1 frames=12000` | 1 run | 1 run |
| a fight: the Second District's (4,200-6,600) | `tests/host/pads/tt2_vita.txt frames=6800 goto=3,1,0` | 1 run | 1 run |

All with `renderer=native fps=1 wide=1 skipscenes=0`. To report per stretch: pictures/s, the game / GS worker / GPU
threads' ms a window, the sound's tick and mix ms, short buffers. What would turn the default back: more short
buffers than `sndcore=-1` in any stretch (the sound breaking up when the worker is full), or a lower picture rate in
the fight or on Destiny Islands. `tests/host/pads/summon_fight_vita.txt` does not reach its fight on the Vita
(native-plan.md "Routes") and `fight_en.txt` needs the English disc's card, so the Second District is the fight.

## 2026-11-21 (#218): the console's A/B, and the default kept at `-1`

0.8.248 (PR #255's head, `c9ea5ca0`) on the Vita, from `runtime/hw-pr255/`: the owner's config.txt with only the
`sndcore=` line changed, one run each. Scene B is the Deep Jungle fight (`dj_fight_vita.txt`, goto=5,2,6), standing in
for Traverse Town room 24, which has no pad route.

| scene | `sndcore=1` | `sndcore=-1` | `sndcore=12` |
| --- | --- | --- | --- |
| DI w1 r3 cutscene, frames 2,900-7,500: pictures/s | 28.2 | 27.9 | 28.3 |
| the game's wait for the worker, ms a window | 68 | 55 | 54 |
| Deep Jungle fight, frames 3,000-4,500: pictures/s | 26.9 | **28.8** | 28.4 |
| the game's wait for the worker, ms a window | 526 | **251** | 344 |
| fight windows with the sound on core 0 | 0 | 39 | 0 |

No run had short buffers. `12` ties in the cutscene (within 0.4/s of the others) and does not beat `-1` in the fight, so
by the rule above **the default stays `-1`** (cores 0-2). `sndcore=12` and `-2` stay as switches. The fight runs are 12-13
windows each, so a difference under 1/s may be noise.
