# Autopilot routes and benchmark scenes

Issue: #174. The autopilot (`autopilot/config.json`) runs every route in Vita3K on each gate and batch, and phase 8
reads the per-frame work counters (`vpk-perfcount` lines, `perf_report.py`) over the `benchmark[]` scenes. Before
#174 the only route, `di` (`distart=1`, `frames=6000`), stayed on the title screen in Vita3K, so the round-1 baseline
measured the title (~14 draws and ~270 vertices a frame) and no phase-8 change could show a gain.

## Why `distart=1` stayed on the title in Vita3K

`distart=1` with no `pad=` makes the game write its embedded copy of `tests/host/pads/di_start.txt`
(`host/vita/di_start.h`, 5,876 bytes) to `ux0:data/kh1/di_start.txt` with `sceIoOpen(..., SCE_O_WRONLY |
SCE_O_CREAT | SCE_O_TRUNC)` and then play it (host/vita/main.c `di_start`). In the Vita3K data folder that file was
left over from an older, longer script (6,917 bytes), and in Vita3K the write did not shorten it: the new script was
followed by the old file's tail. The batch-1 log says so in one line:

    kh1-host: ux0:data/kh1/di_start.txt:532: lines out of frame order: 14880

Line 532 is the leftover tail (`14880 40`, the end of an old `goto -8670 -14880 40` line) after the new script's
last line (`28950 end`). A script that fails to load leaves the Vita's own controls in charge (host/null/pad.c), and
nobody presses anything, so the title stays up to the run's end. It is not `waittitle`: with a clean script the
title wait ends ~20 frames after it starts (`pad wait over at frame 1266` in the `tt` runs).

The routes therefore pass their pad script with `pad` (v3k_run.sh copies it on the host, as `hw-pad.txt`, so no stale
tail can follow it). With `pad=` given, `distart=1` does nothing (`distart=1: pad=... given, played instead`), so
the `di` route drops it. The game-side fix (remove the file before writing it, or write it under a new name) is a
code change and is left to its own issue.

## The save folder the TT routes need

`tt_vita.txt` and `tt2_vita.txt` load the newest save on the memory card and then jump with `goto=3,0,0` /
`goto=3,1,0` (world 3 Traverse Town, room 0 First District / room 1 Second District). Vita3K's own card
(`ux0:data/kh1/mc0`) has saves 04-06 only, so the routes use a copy of the Vita's card:

    cp -R $MAIN/runtime/vita-mc0 "$HOME/Library/Application Support/Vita3K/Vita3K/fs/ux0/data/kh1/mc-autopilot"

and pass `mc=ux0:data/kh1/mc-autopilot`. The folder is game data: it stays in Vita3K's fs, never in the repo.
v3k_run.sh's `SAVE=` cannot provide it: it fills `HW_SAVE_DIR`, which `tools/vita/hw.game` leaves empty, and the
autopilot's route runner passes only `PAD=`. If the folder is missing, the game uses an empty card, the load screen
finds no save and the route never reaches the field (the run then ends at `frames=` with only title rooms in the log:
check for `room change 3 at frame ~2850: world 3` when a TT route looks wrong).

`skipscenes=1` is passed as on the hardware routes (`tools/vita/hw.game`): on the Vita's card `goto=3,0,0` lands
in Traverse Town's arrival event, and `tt_vita.txt`'s START at 5,700 must be the port's scene skip, not the game's
event pause (docs/tt-route-skipscenes.md). Without it the `tt` run stands still from ~5,750 to its end at ~1 draw
a frame (run `tt-try1` below).

## The routes

All runs: Vita3K, `realtime=0`, `autopilot`'s VPK copy `runtime/autopilot/vpk/autopilot-0e9ef03f.vpk`, run
folders under `runtime/autopilot/runs/auto-174-1/`.

| route | pad | config | timeout | what it reaches |
| --- | --- | --- | --- | --- |
| `di` | `di_start.txt` | `frames=17000` | 1200 s | the Dive to the Heart: first station (world 0 room 1) at ~11,400 |
| `tt` | `tt_vita.txt` | `goto=3,0,0 mc=... skipscenes=1 frames=7000` | 900 s | First District (world 3 room 0) at ~2,850 |
| `tt2` | `tt2_vita.txt` | `goto=3,1,0 mc=... skipscenes=1 frames=5000` | 900 s | Second District (world 3 room 1) at ~2,850 |

Three passes in a row of each final config (all exit 0, the stop line `kh1-vita: N frames: stop`):

| route | runs (folder: seconds) | room changes (frame: world room) |
| --- | --- | --- |
| `di` | `di` 294, `di-r2` 294, `di-r3` 292 | ~23: 0 0 (title); 11,413: 0 1 (all three) |
| `tt` | `tt` 134, `tt-r2` 130, `tt-r3` 130 | ~23: 0 0; ~2,545: 1 1 (the save's room); ~2,853: 3 0 |
| `tt2` | `tt2` 98, `tt2-r2` 100, `tt2-r3` 96 | ~22: 0 0; ~2,544: 1 1; ~2,852: 3 1 |

The whole set (`di`, `tt`, `tt2`) takes ~9 minutes of Vita3K time a gate, plus the lock waits.

`di` stays a route (the Dive's gameplay, the boot with no save) but has no benchmark scene: its draws are 20-70 a
frame, and the Vita3K title and opening make its room changes vary by thousands of frames (the Dive's first room
at ~11,400 here, ~4,700 on the host). It stops before the Destiny Islands room (~35,000 frames in Vita3K, ~15 min a
run). `tt2` stops at 5,000: from ~5,400 Sora has left the town's view and every window repeats the same
counters (21 draws a frame to the run's end, in both 10,000-frame tries; see "The tt2 route after 5,000" below),
and Vita3K draws the Second District as folded triangles in every build, so only its counters are of use.

## Benchmark scenes

`perf_report.py` counts the 300-frame `vpk-perfcount` windows that lie wholly inside `[min_frame, max_frame]`.

| scene | route | frames | windows | what is on screen | draws / frame | natmap / natvb |
| --- | --- | --- | --- | --- | --- | --- |
| `tt-first-district-event` | `tt` | 3,600-5,700 | 7 | First District, the arrival event (skipped at 5,714) | 124 (all three runs) | P0 chains up to 61; natvb up to ~15,300 cached runs a window |
| `tt-first-district-walk` | `tt` | 6,000-6,900 | 3 | First District, Sora walking (the pad's stick) after the skip run ends (~6,084) | 100-106 | as above |
| `tt2-second-district-fight` | `tt2` | 3,900-4,800 | 3 | Second District, the fight presses from 4,000 | 99-157 (the fight varies run to run) | P0 chains up to 61; natvb up to ~3,250 |

The baseline's old scene (`di-islanders-room`, title only, ~14 draws a frame) is gone: the `di` route no longer
reaches that frame range on the title, and no scene of it is benchmarked. The `tt2` scene varies more between runs
than the noise limit (`limits.noise` 0.02) on draws; compare its counters with care, or read it with the `tt`
scenes, which agree to within a few draws a frame.

The tries before the final configs (kept for reference): `tt-try1` (no `skipscenes`: stood still from 5,750),
`tt2-try1` / `tt2-try2` (10,000 frames: still from ~5,400), `di-try1` (30,000 frames, 514 s: the Dive's third room
at 28,171, no Destiny Islands room).

## The tt2 route after 5,000 (#177)

The `tt2` route's "still picture" from ~5,400 is not a freeze, a game over or a menu. Run `tt2-cap1`
(`runtime/autopilot/runs/auto-177-1/`, VPK `autopilot-23c95a6d.vpk`, the route's config with `frames=7000` and
`hold=3000,4400,5000,5300,5500,5800,6400,6900`, the Vita3K window grabbed at each hold) shows what happens:

- **No fight.** No Heartless appear in the Second District on this save. The save is a Destiny Islands one (world 1
  room 1), and `goto=3,1,0` jumps past the story. After the room change at ~2,852 the log loads only the room, its
  music and voice, `xa_ex_1031` and Sora's weapon and limit files, and no capture from 3,000 to 6,900 shows an
  enemy. The "fight" (`fight_en.txt`'s cycle from 4,000) is Sora swinging at the air.
- **Sora walks off the view.** The cycle's stick round and the combos' lunges carry him away from the arrival
  spot. At 4,400 the town is behind him. At 5,300 only a corner of a building is in view. From ~5,800 the camera
  faces only the night sky. Draws fall from ~100 a frame (4,501-4,800) to 64, 50, 28, 23 and then 21 (6,301 on).
- **Why the counters repeat.** The HP gauge is full and the command menu shows Attack in every capture. The
  room never changes, and no disc read follows the last one at 2,934 (`xl_limit.x`). Once Sora stands against the room's edge,
  the pad's cycle (60 frames) brings him back to the same place each time. A 300-frame window holds five cycles, so
  each window draws exactly the same thing (6,264 draws, 1,544,526 vertices) up to 10,000. The game is still
  running: the pad's presses and Sora's swings go on in every capture.

The pad is not changed. A try with the stick at rest from 4,800 on (run `tt2-neutral1`, frames up to 4,800
unchanged, 10,000 frames) did not keep the town in view either. The combos carried Sora into a wall, and from
~5,500 to 9,500 the camera was inside the room's geometry (Vita3K's folded triangles, ~190 draws a frame). That is
a worse scene than the sky, not a fight. A pad cannot fix the missing fight, because the save has no enemies there.
It also cannot be tuned against Vita3K's picture of this room, since Vita3K draws the room wrong in every build.
So `tt2` keeps `frames=5000`. Its benchmark scene (`tt2-second-district-fight`, 3,900-4,800) is Sora swinging in
view of the town. The Vita runs that use `tt2_vita.txt` (`frames=10000` in its header) show the same drift
after ~5,000. Read them up to ~5,000 only. A real Second District fight needs a save at that point of the story,
and that is new work.

**The `tt2` timeout in batch 5's rerun.** `runs/batch-5-rerun/tt2` ran to the 900 s timeout (55,000+ frames)
because of its config, not because of any state left by earlier routes. Its `config.txt` holds
`goto=3,1,0 mc=ux0:data/kh1/mc-autopilot skipscenes=1 frames=5000` on one line: the four keys were passed as a
single argument. So `mc=`, `skipscenes=` and `frames=` were never read. The game used Vita3K's own card, loaded
another save (room change to world 16 room 29 at 2,530) and had no frame limit. v3k_run.sh writes each config
argument as its own line, so each key must be its own argument (as `batch-test.sh` passes them, unquoted). Run alone
with its keys split, `tt2` stops at 5,000 like the batch runs (`tt2-cap1` and `tt2-neutral1` here ran with no
route before them).
