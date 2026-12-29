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

On the console "the newest save" is whatever the owner saved last: see "Check the scene before the numbers" below.

`skipscenes=1` is passed as on the hardware routes (`tools/vita/hw.game`): on the Vita's card `goto=3,0,0` lands
in Traverse Town's arrival event, and `tt_vita.txt`'s START at 5,700 must be the port's scene skip, not the game's
event pause (docs/tt-route-skipscenes.md). Without it the `tt` run stands still from ~5,750 to its end at ~1 draw
a frame (run `tt-try1` below).

## The routes

All runs: Vita3K, `realtime=0`, `autopilot`'s VPK copy `runtime/autopilot/vpk/autopilot-0e9ef03f.vpk`, run
folders under `runtime/autopilot/runs/auto-174-1/`.
Since #407 most of them have a `goal=` too, the scene the run has to reach: see "Each route's goal" below.

| route | pad | config | timeout | what it reaches |
| --- | --- | --- | --- | --- |
| `di` | `di_start.txt` | `frames=17000` | 1200 s | the Dive to the Heart: first station (world 0 room 1) at ~11,400 |
| `startsnd` (#515) | `start_snd_vita.txt` | `mc=... snd=1 frames=400` | 180 s | the boot and the title's first two logos, with the disc's sound driver (see "The startsnd route" below) |
| `tt` | `tt_vita.txt` | `goto=3,0,0 mc=... skipscenes=1 cdasync=0 snd=0 frames=7000` (the two switches since #193) | 900 s | First District (world 3 room 0) at ~2,850 (2,838 with the switches) |
| `tt2` | `tt2_vita.txt` | `goto=3,1,0 mc=... skipscenes=1 cdasync=0 snd=0 frames=5000` (the two switches since #193) | 900 s | Second District (world 3 room 1) at ~2,850 (2,838 with the switches) |
| `dj` (#192) | `dj_fight_vita.txt` | `goto=5,2,6 mc=... skipscenes=1 cdasync=0 snd=0 frames=4500` | 900 s | Deep Jungle's Bamboo Thicket (world 5 room 2) at ~2,840, a fight (see "The dj route" below) |
| `gummi` (#205) | `gummi_vita.txt` | `mc=... cdasync=0 snd=0 frames=9000` | 900 s | the Agrabah save's room (world 8 room 7) at 2,530, then the Gummi Ship to the Warp Hole: in flight from ~7,200 (see "The gummi route" below) |
| `di3scene` (#217) | `di3_scene_vita.txt` | `goto=1,3,10 mc=... skipscenes=1 cdasync=0 snd=0 frames=7500` | 900 s | Destiny Islands room 3 at ~2,838, the day's-end event playing from 2,850 to the run's end (docs/di-room3-cutscene.md) |

Three passes in a row of each final config (all exit 0, the stop line `kh1-vita: N frames: stop`):

| route | runs (folder: seconds) | room changes (frame: world room) |
| --- | --- | --- |
| `di` | `di` 294, `di-r2` 294, `di-r3` 292 | ~23: 0 0 (title); 11,413: 0 1 (all three) |
| `tt` | `tt` 134, `tt-r2` 130, `tt-r3` 130 | ~23: 0 0; ~2,545: 1 1 (the save's room); ~2,853: 3 0 |
| `tt2` | `tt2` 98, `tt2-r2` 100, `tt2-r3` 96 | ~22: 0 0; ~2,544: 1 1; ~2,852: 3 1 |

The whole set (`di`, `tt`, `tt2`) takes ~9 minutes of Vita3K time a gate, plus the lock waits; `dj` (#192) adds ~90 s and `gummi` (#205) ~160 s.

`di` stays a route (the Dive's gameplay, the boot with no save) but has no benchmark scene: its draws are 20-70 a
frame, and the Vita3K title and opening make its room changes vary by thousands of frames (the Dive's first room
at ~11,400 here, ~4,700 on the host). It stops before the Destiny Islands room (~35,000 frames in Vita3K, ~15 min a
run). `tt2` stops at 5,000: from ~5,400 Sora has left the town's view and every window repeats the same
counters (21 draws a frame to the run's end, in both 10,000-frame tries; see "The tt2 route after 5,000" below),
and Vita3K draws the Second District as folded triangles in every build, so only its counters are of use.

## What `di` needs from the Mac: a working sound output (#417)

`di` runs with the sound on (no `snd=0`; since #515 `startsnd` does too), so it needs the host's CoreAudio to
start an output queue. When it cannot, Vita3K logs, at its start,

    |E| [init]: SDL audio error: CoreAudio error (AudioQueueStart): -66681

and the run crashes 18-20 s in, once the game opens its sound output: `Unhandled EXC_BAD_ACCESS`, then
`[signal_handler]: Unhandled access to 0x0`, exit 2, `result=exited`, the log cut at ~77 lines (the async log's
thread has not written the rest). The other routes carry `snd=0` (the null sound server), never open an output and
pass with the same error in their `vita3k.txt`.

#417's cause: the Mac's screen locked at 00:11 on 2026-12-15 (`ioreg -l -d1`: `CGSSessionScreenIsLocked=Yes`,
`CGSSessionScreenLockedTime` 00:11:03), between batch 91's last pass (22:36) and batch 92's first `di` (00:32). With
the session locked, CoreAudio refuses every new output queue on this machine, not only Vita3K's:
`afplay -v 0 /System/Library/Sounds/Tink.aiff` fails with `AudioQueueStart failed (-66681)` too. Batch 91's runs
have no `AudioQueueStart` line; every batch 92 run has one. Runs in `runtime/autopilot/runs/issue-417-1/`, batch 91's
VPK (359e8dc4), screen locked:

| run | config | result |
| --- | --- | --- |
| `di-v91-now` | `frames=17000` (the route) | exited after 20 s, the crash above |
| `di-v91-mcap` | + `mc=ux0:data/kh1/mc-autopilot` | exited after 18 s, the same crash: not the memory card |
| `di-v91-snd0` | + `snd=0` | stop at 17,000 after 296 s (batch 91's pass: 294 s); room changes at 19, 11,293, 16,625 |

So `di` needs an unlocked login session (or any state in which `afplay -v 0 ...` exits 0). Before blaming a build
for a `di` crash, check `vita3k.txt` for the `AudioQueueStart` line and run the `afplay` check. Unlocking the Mac
restores the route as it is; `snd=0` makes it pass while locked, but leaves out the sound path that only `di` and
`startsnd` cover.

## The startsnd route: a short start with the real sound driver (#515)

#514's hang at the start needs the disc's sound driver (LIBSSL.IRX) on its own thread. `startsnd` is the boot alone with
`snd=1`: nothing pressed, 400 frames, 18-20 s in Vita3K. `dktitle.x` (the title's code) is loaded at frame ~21, the first
picture is shown at ~24, the second logo comes at ~346.

**Exit 0 alone does not say that the game started.** `frames=` counts vblanks, and they go on while the game waits for
ever on a black screen, so a hung start still prints `frames: stop`. No benchmark scene can catch it either:
`perf_report.py` reads 0 draws as "better". A route's `goal=` (#407, "Each route's goal" below) cannot judge it: it names a
room or a flight, and this route never leaves the title. What can judge it is `HW_FAIL_RE` in `tools/vita/hw.game`, a line
that fails a run (exit 7). The watchdog's own line does, when it says that no picture has been shown by frame 200:

    watchdog [0-9]+ ms: frame ([2-9][0-9][0-9]|[0-9]{4,}), .*[)], 0 shown;

**Without that part of `HW_FAIL_RE`, neither this route nor `di` catches such a hang.** With it, every Vita3K route does.
The watchdog writes every ~2 s (frames ~112, ~237, ~358), so 400 frames give it two lines after frame 200.

Runs in `runs/issue-515-1/` (`v3k.txt`), judged by the kit's own `batch_run`. "Forced" is #514's test build with
`sndcount=0` and the game thread held for `sndlate=` ms after the send:

| build | `hw.game` | runs | result |
| --- | --- | --- | --- |
| 8ed187e3 (batch 128) | as it was | 1 | pass |
| 8ed187e3 | with `HW_FAIL_RE` | 3 | pass, all three |
| forced, 60 ms | as it was | 1 | **pass, on a black screen** |
| forced, 60 and 15 ms | with `HW_FAIL_RE` | 2 | fail, exit 7, after 16 s |
| forced, 60 ms, the `di` route | with `HW_FAIL_RE` | 1 | fail, exit 7, after 16 s |
| the forced build, no hold; and 60 ms with `sndcount=1` | with `HW_FAIL_RE` | 1 each | pass |

The pattern was also run over the logs on this Mac: of 166 console logs it matches only #514's hang, and of 1,784
Vita3K and host logs only #514's two forced hangs.

**What it covers:** the driver's load, the first bank's hand-over (`se000.dat`), the title's two music files, the
default threads and `cdasync`, and the first pictures. `di` starts in the same way and goes on for 17,000 frames;
`startsnd` is the short run to repeat when a start is in doubt.

**What it does not cover:**

- A rare hang. #514's came once in 134 console starts, and the gate starts once a batch. The route finds a start that
  hangs often, not one that hangs now and then.
- The title menu (up at ~1,266), a save's load, sound effects, voices, and whether the sound is right.
- What is in the pictures: a black picture counts as shown.
- A stop after the first picture: the vblanks still reach `frames=`.
- The console's thread timing: Vita3K refuses core 3 to the sound.

It has no benchmark scene, so it needs no baseline: the first batch with it does not look for one. It needs an unlocked
Mac, as `di` does (above).

## Benchmark scenes

`perf_report.py` counts the 300-frame `vpk-perfcount` windows that lie wholly inside `[min_frame, max_frame]`.

| scene | route | frames | windows | what is on screen | draws / frame | natmap / natvb |
| --- | --- | --- | --- | --- | --- | --- |
| `tt-first-district-event` | `tt` | 3,600-5,700 | 7 | First District, the arrival event (skipped at 5,714) | 124 (all three runs) | P0 chains up to 61; natvb up to ~15,300 cached runs a window |
| `tt-first-district-walk` | `tt` | 6,000-6,900 | 3 | First District, Sora walking (the pad's stick) after the skip run ends (~6,084) | 100-106 | as above |
| `tt2-second-district-walk` | `tt2` | 3,900-4,800 | 3 | Second District, Sora swinging at nothing from 4,000 (no enemies: "The tt2 route after 5,000" below) | 99-157 (varies run to run) | P0 chains up to 61; natvb up to ~3,250 |
| `dj-bamboo-thicket-fight` | `dj` | 3,300-3,900 | 2 | Bamboo Thicket, the party locked onto Heartless and fighting them (#192) | 104 (all runs, the same to the draw) | 32,400 vertices, 474 VU1 runs a frame |
| `gummi-warp-hole-flight` | `gummi` | 7,200-8,100 | 3 | the Gummi Ship flying the Warp Hole, its HUD (score, radar, gauges) on (#205) | 296 (all runs, the same to the draw) | 41,600 vertices, 595 VU1 runs (447 native) a frame |
| `di3-day-end-cutscene` (#217) | `di3scene` | 3,300-7,200 | 13 | the day's-end event on the islet, three characters talking | 116 (28,114-54,847 a window as the shots change) | 548 VU1 runs (513 native) a frame |

The baseline's old scene (`di-islanders-room`, title only, ~14 draws a frame) is gone: the `di` route no longer
reaches that frame range on the title, and no scene of it is benchmarked. `tt2-second-district-walk` was
`tt2-second-district-fight` until #192: it has no enemies in it, so it now says what it is. The `tt2` scene varies more between runs
than the noise limit (`limits.noise` 0.02) on draws; compare its counters with care, or read it with the `tt`
scenes, which agree to within a few draws a frame.

The tries before the final configs (kept for reference): `tt-try1` (no `skipscenes`: stood still from 5,750),
`tt2-try1` / `tt2-try2` (10,000 frames: still from ~5,400), `di-try1` (30,000 frames, 514 s: the Dive's third room
at 28,171, no Destiny Islands room).

## Each route's goal (#407)

**A route that feeds a benchmark scene says in its config where its run has to be, and in which frames.** `frames=` stops a
run wherever it got to. In batches 85 to 89 the `gummi` route never left Agrabah's Storage (#403 below) and still exited 0;
the gate set the Storage's 67 draws a frame against the flight's 271 and called it "-75 % better".

`goal=PLACE@FIRST-LAST` (config.txt; host/null/room.c) names a place: `W,R` is world W room R, `flight` a Gummi flight, which
changes no room. The run must be there from frame FIRST to frame LAST. `PLACE@F` is one frame, and `PLACE` alone any time
before the stop. Up to 8 of them are joined by `;`. Where `frames=` stops the run, the game says how it went, right before
its stop line:

    kh1-goal: met: 3,0@3600-6900
    kh1-goal: missed: flight@7200-8100 (never reached)
    kh1-goal: missed: 3,0@3600-6900 (there from frame 2926 to 5025)

`HW_FAIL_RE` in `tools/vita/hw.game` takes the `missed` line, so the Vita3K runner ends the run with exit 7, and `fail_line=`
in `run.txt` names the goal. Without the key nothing is checked and nothing is printed.

Each route's config has one goal, and its run must log this line before its stop line:

| route | the line | the scene | first frame there |
| --- | --- | --- | --- |
| `tt` | `kh1-goal: met: 3,0@3600-6900` | First District: the arrival event, then the walk | 2,926 |
| `tt2` | `kh1-goal: met: 3,1@3900-4800` | Second District | 2,894 |
| `dj` | `kh1-goal: met: 5,2@3300-3900` | the Bamboo Thicket | 3,006 |
| `gummi` | `kh1-goal: met: flight@7200-8100` | the flight to the Warp Hole | 7,107 |
| `di3scene` | `kh1-goal: met: 1,3@3300-7200` | Destiny Islands room 3, the day's-end event | 2,906 |
| `po7` | `kh1-goal: met: 6,7@4200-6900` | the Hundred Acre Wood's room 7 | 2,942 |
| `dcscene` | `kh1-goal: met: 2,0@3600-3900;2,3@10800-11400` | Disney Castle: the courtyard, then the library | 3,435; 7,669 |
| `di3skip` | `kh1-goal: met: 1,3;2,0` | the event's room, then the one its skip run leads to | 2,906; 4,214 |
| `dc2skip` | `kh1-goal: met: 2,1;2,4` | the same | 2,900; 3,496 |

The first frames are those of batches 116 to 138, the same in every run (`di3skip`'s second one since batch 133). The run logs
each as `kh1-goal: frame 2926: 3,0@3600-6900 reached`. `di3skip` and `dc2skip` feed no benchmark scene; their goals say that
the skip run left the event's room. `di` and `startsnd` have none.

**How a run is judged:**

- **The frames are the scene's `min_frame` and `max_frame`.** A latest frame for the arrival alone would not do. A run that
  comes late measures something else first, and one that leaves early measures something else at the end, as the console's
  `tt` did with another save (it walked into world 3 room 9 at ~5,026, #484 below).
- A run is in a room from the first frame with its player (the `kh1-facts` room line, #487 below) to the next room change; in
  a flight from the ship's setup (`wm_00f2c518`, host/ovr/gumshot.c) to the next room change.
- It is nowhere after the last frame in which the game read its pad. The vblanks of a game that hangs go on to `frames=`
  (#515), so a hang in the right room is a miss too.
- A goal that cannot be read (`3.0`, `flihgt`, a `;` too many) is a missed one. The game says so as it reads config.txt, and
  the run ends within seconds.
- After a missed goal the stop line comes 3 s later. The runner looks for the fail line, then for the stop line; if both were
  written between the two, the run would pass.

**What a goal does not say:** what happens in the room. `dj`'s proves the thicket, not the fight, and a flight counts as going
on until the room changes. For the events and positions compare the `kh1-facts` lines (#487 below). The console's runner
(`hw_run.sh`) does not read `HW_FAIL_RE`: there, `grep kh1-goal kh1.log`.

**A new benchmark scene, or other frames:** put the scene's frames in its route's goal. LAST must lie some frames before
`frames=`, because the game reads its pad once a picture, not once a vblank. `make test` (tests/port_selftest.sh,
tests/host/routegoal_test.c) fails when a scene's frames are not covered by its route's goal, when a goal cannot be read, and
when a route stops too early to meet it. A misspelt `goal=` itself is caught only there: the game ignores a key it does not
know.

**Checked in Vita3K** (`runs/issue-407-2/`, `v3k.txt`; the branch's VPK and its `hw.game`):

| run | result |
| --- | --- |
| `gummi` with the pad from before #403 | exit 7 after 158 s, `missed: flight@7200-8100 (never reached)` |
| `gummi` | exit 0, in flight at 7,107 |
| `tt2`'s pad with `goal=5,2` | exit 7 after 96 s, `missed: 5,2 (never reached)` |
| `tt2`'s pad with `goal=3.1@3900-4800` | exit 7 after 12 s, `cannot be read` |
| `tt` | exit 0; over the whole run every counter is batch 138's, but for `gpu.gsreads` and `gs.snap.pages`, which differ from run to run anyway |
| `po7`, `di3scene`, `di3skip` | exit 0 |

The saved logs of batches 71 to 138 were also played through the same code (`replay.py` there; logs from before batch 116 have
no line for the player, whose arrival was taken as 170 frames after the room change). Every run of the nine routes meets its
goal, except `gummi`'s in batches 85 to 89 and in `base-7469296f`: the ones #403 found. `gummi`'s logs of batches 71 to 81 are
older than the flight's log line and say nothing here.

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
So `tt2` keeps `frames=5000`. Its benchmark scene (`tt2-second-district-fight`, 3,900-4,800; renamed
`tt2-second-district-walk` in #192) is Sora swinging in view of the town. The Vita runs that use `tt2_vita.txt` (`frames=10000` in its header) show the same drift
after ~5,000. Read them up to ~5,000 only. A real Second District fight needs a save at that point of the story,
and that is new work (#192: the `dj` route below has the fight instead).

**The `tt2` timeout in batch 5's rerun.** `runs/batch-5-rerun/tt2` ran to the 900 s timeout (55,000+ frames)
because of its config, not because of any state left by earlier routes. Its `config.txt` holds
`goto=3,1,0 mc=ux0:data/kh1/mc-autopilot skipscenes=1 frames=5000` on one line: the four keys were passed as a
single argument. So `mc=`, `skipscenes=` and `frames=` were never read. The game used Vita3K's own card, loaded
another save (room change to world 16 room 29 at 2,530) and had no frame limit. v3k_run.sh writes each config
argument as its own line, so each key must be its own argument (as `batch-test.sh` passes them, unquoted). Run alone
with its keys split, `tt2` stops at 5,000 like the batch runs (`tt2-cap1` and `tt2-neutral1` here ran with no
route before them).

## The dj route: a fight (#192)

The `tt2` scene has no enemies (above), so #192 looked for a fight the autopilot's card (`mc-autopilot`, the
Vita's saves 01 and 04-07) reaches with a pad. Run folders: `runtime/autopilot/runs/auto-192-1/`, VPK
`autopilot-23c95a6d.vpk`; captures are the Vita3K window at each `hold=` frame (`run.sh` there, with #177's
`watch.sh` and `v3k_window`, started once the run holds the Vita3K lock).

**What was tried.** `goto=` jumps from a save's field to any room, so the tries load a late save and jump:

| run | save, goto | what the captures show |
| --- | --- | --- |
| `fight-try1` | 07 (Traverse Town, Accessory Shop), `goto=3,1,0` | Second District; the room loads three enemy model sets (`xa_ex_2230`, `2280`, `2320`) but no Heartless come and the command menu stays blue (no battle). From ~5,700 the counters repeat as in `tt2` |
| `al-try1` | 06 (Agrabah, Storage), `goto=8,5,0` | the Bandits' street (room 5), no enemies |
| `dj-try1` | 06, `goto=5,2,0` | Bamboo Thicket at entrance 0: Sora on the room's edge, the ground not drawn, no enemies |
| `djfull-try1` | 06, `dj_vita.txt` (the Gummi Ship to Deep Jungle, the walk from the camp), 15,800 frames, 346 s | Bamboo Thicket at 11,686 by **entrance 6** (the camp's trail); the command menu turns red (battle) and munny drops, but the walk ends facing a rock and no Heartless is in view |
| `djs-try1` | 06, `goto=5,2,6`, `dj_vita.txt`'s last walk, then attacks | battle, no Heartless in view (the walk faces the rock again) |
| `djs-try2` | 06, `goto=5,2,6`, R1 at 3,250, CIRCLE every 40 frames | **Heartless on screen**, "LOCK ON!" and the enemy's HP bar from ~3,400 |

So the fight is Deep Jungle's Bamboo Thicket entered by its trail entrance (6), with Sora standing where he
arrives. Entrance 0 puts him outside the room, where nothing comes. The lock-on (R1) turns the camera to the
Heartless; without it the camera faces the rock behind the arrival spot.

**The pad** (`tests/host/pads/dj_fight_vita.txt`): `summon_fight_vita.txt`'s load of save 06 (five DOWNs), then
`waitplayer` at 2,890, R1 at 3,250 and CIRCLE every 40 frames from 3,300 to the end (4,500). The `waitplayer` holds the
script's clock while the Bamboo Thicket loads (the Storage's player is gone from the room change at ~2,840; the new
one is there at ~3,006), so the presses count from the party's arrival.

**Why `cdasync=0 snd=0`.** With the default config the fight came out differently from run to run, by 20 % on
draws (`dj-r1` against `dj-r2`, 3,300-5,700). The game is deterministic for a given arrival frame: `dj-r2` and `dj-r3`
both reached the room at frame 2,879 and gave the same counters to the draw, while `dj-r1` came at 2,880 and differed.
The arrival moves by a frame because the loads finish on other threads (the disc's read thread and the sound's
transfers) at a time the game's frame count does not decide. Syncing the pad to the arrival (`djw-r1` / `djw-r2`) did
not help: the absolute frame still differed by one (2,880 / 2,879) and so did the fight. `cdasync=0` alone (reads on the game thread) still let the arrival
move by one frame (`djc-r1` 2,839, `djc-r2` 2,840). With both `cdasync=0` and `snd=0` (the null sound server) every
run reached the room at 2,838 and the player at 3,006: `djcs-r1`, `djcs-r2`, the capture runs `djcs-cap` and
`djcs-cap2` (with `hold=`) and the final config's `dj-final1` / `dj-final2` all show the same counters (`perf_report
--noise 0.02`: every counter "same"; `dj-final-perf.txt`). The two switches only fix the timing of the route. They
leave what is drawn alone, but the route's counters leave out the sound and the read thread. The defaults
(`cdasync=1`, `snd=1`) stay as they are for the game and the other routes.

**The scene** `dj-bamboo-thicket-fight`, frames 3,300-3,900 (two windows, 3,301-3,600 and 3,601-3,900). Captures
(`djcs-cap2`): at 3,100 and 3,250 the party stands at the trail's end, no enemies yet; at 3,500 a Heartless is locked
on in mid-screen; at 3,600 and 3,800 the camera is next to the locked one, with its HP bar and spell bursts; at 3,900
another Heartless is locked on in the open; at 4,050 and 4,200 the group is beaten (munny, Sora swinging at nothing).
`djcs-cap` shows three Heartless on screen at 3,400. After ~4,000 the room stays in battle (red command menu) but the
enemies left are out of view, so the scene stops at 3,900. Counters (`dj-final1`): 104 draws, 32,400 vertices, 474
VU1 runs and 4.2 particle effects a frame. That is the heaviest of the benchmark scenes. The route takes ~88 s
(`dj-final1` 88 s, `dj-final2` 86 s) and stops at `kh1-vita: 4500 frames: stop`.

On the Vita the route needs the same card (save 06 five DOWNs from 01). `hw_run.sh` with this pad, `goto=5,2,6` and
`frames=4500` should reach the same fight, but it has not been run there. The Vita's loads are slower, and the
`waitplayer` at 2,890 needs the goto's room change to come before it (it does at ~2,840 in Vita3K).

## The gummi route: a Gummi flight (#205)

No route reached a Gummi flight, so a change to the Gummi code (#196's `gumskip=1`) had nothing in the gate to
show a wrong ship, a crash in the flight or a change in its counters. Run folders:
`runtime/autopilot/runs/auto-205-1/`, VPK `autopilot-3192103d.vpk`; captures are the Vita3K window at each `hold=`
frame (`run.sh` there, with its own `watch.sh`: see "Captures with another Vita3K open" below).

**The pad** is `tests/host/pads/gummi_vita.txt` as it was (2026-11-08): `gummi_en.txt` for the Vita's card, so it
loads save 06 (Agrabah, five DOWNs on the load list, as `dj_fight_vita.txt` does) from the `mc-autopilot` folder
(above), walks to the save point, picks the Save Menu's Gummi Ship, turns Select World to the Warp Hole and
departs. No `goto=` and no `skipscenes=1`: the route never leaves the save's world by a jump, and the Gummi
Ship's own screens are what the CIRCLEs answer. Every run reached the save's room (world 8 room 7) at 2,530 and
loaded wm.x (the flight's code) before the flight.

**What the captures show** (`g-cap2`; `g-try1`, 11,000 frames, agrees): at 7,200 the flight has started (score
0000, radar, the ship in the middle of the screen); at 7,400, 7,650, 7,900 and 8,150 the ship flies through the
Warp Hole's crystals and blocks, with targets and the score rising. By 8,390 a white flash covers the screen and at
8,600 it is all white; at 8,900 (and 9,000 in `g-try1`) the flight goes on (an enemy ship ahead, score 0041). On
the host the flight's radar is up from ~7,400 to ~10,100 (`gummi_en.txt`'s header); in Vita3K `g-try1` shows it
to ~9,900.

**The scene** `gummi-warp-hole-flight`, frames 7,200-8,100 (three windows: 7,201-7,500, 7,501-7,800,
7,801-8,100), ends before the flash. Counters (`g-r1`): 296 draws, 41,600 vertices, 595 VU1 runs (447 native),
24 GS stores (9,176 quadwords) and 3.1 particle effects a frame: the heaviest scene in draws and VU1 runs.

**Stable.** `perf_report.py --noise 0.02`, `g-r1` against `g-r2` (the route's config, `gummi-perf.txt`): every
counter "same", +0.0 %. The scene's three `vpk-perfcount` lines are byte for byte the same in `g-r1`, `g-r2` and
the capture run `g-cap2` (`hold=` does not move them), and `g-try1` differs by 6 draws in one window (every counter
"same"). All runs exit 0 with `kh1-vita: 9000 frames: stop`; the route takes ~160 s (`g-r1` / `g-r2` 160 s each,
the capture runs ~230 s). `cdasync=0 snd=0` are passed as on the other routes (see "The dj route").

**Captures with another Vita3K open.** #177's `watch.sh` grabs the window of the first Vita3K that `pgrep`
finds. When another project's Vita3K is running at the same time (it does not take this game's lock), that is
the wrong window: `g-cap`'s pictures are another game's loading screen. `runs/auto-205-1/watch.sh` picks the
Vita3K started with this run's `vita3k-config.yml` (`pgrep -f "Vita3K.*-c $out/vita3k-config.yml"`).

On the Vita the route needs the same card (save 06 five DOWNs from 01) and has not been run there.

### A Gummi ship talk scene (#563, #564)

The characters' talks over a flight (two windows, a speaking head in each) play from `worldmap/ev/*.ev`, once each, by the
story's progress, so no route's save reaches one. `wmev=NAME[,OFF,VAL]` (config.txt; host `KH1_HOST_WMEV`; host/null/room.c)
opens every flight with `worldmap/ev/NAME.ev`; a scene that looks at the story first gets save block 2's byte OFF set to
VAL, in memory only. The one the owner reported, the first landing in Deep Jungle:

```
CAPTURE=1  the gummi route's pad and settings, and:
wmev=tz_start,0x2f3,0 wide=1 hold=7200,7500,7700,7900,8200,8800 frames=8900
```

The log says `kh1-facts: frame N: wmev=tz_start: every course starts with it` when it takes hold. The upper window opens at
~7,200, the lower at ~7,500, both close at ~8,800. The disc's other flight scenes: `dc_start`, `meet_ship`, `meet_whale`,
`tw_return` (not tried; what each asks of the story is not looked up).

**No ship shows in it, only its engines' flames: that is the game's.** `func_00f43430` (wm.x, a flight's main) clears
D_00F9B1C8, makes the ship and its flames (`func_00f307b0`), plays the course's start event to its end (`func_00f46cb8(64, 1)`)
and only then sets D_00F9B1C8, without which the draw loop (`func_00f42f20`) neither uploads the ship's textures nor calls its
draw (`func_00f344f0`). The flames are effects, drawn by another path. Only a flight that begins with the warp's arrival
(`func_00f422c0`, D_00F850BC) has the ship on the screen in its start event.

On the console this is the scene for the pictures a second (`datefetch=1` against `0`: 9 pictures a second before #563) and
for the heads' looks (`tgtalpha=1` against `0`: the colours; `headz=1` against `0`: what is in front). In Vita3K the heads show
only with `datefetch=1` (docs/target-snapshots.md "DATE in the draw's own shader").

### The Save Menu on the triangle (#403)

Since 5d5702da (trictx, docs/command-triangle.md; `trictx=1` is the default on the Vita and the host) the save
point's Save is the triangle's context action, and the command menu's 4th entry holds the summons. The pads' old
`4600 UP` / `4800 CIRCLE` then opened the summons (or the dash) instead of the Save Menu, so the run stayed in
Agrabah's Storage (world 8 room 7) to its end: no wm.x, no flight.

**Vita3K did not reach the flight either.** The `gummi` route's Vita3K config (autopilot/config.json: `mc=ux0:data/kh1/mc-autopilot
cdasync=0 snd=0 natvbreb=0 gumhome=-8 frames=9000`, pad `gummi_vita.txt`) has no `trictx=` line, so it ran the
same menu. Its exit code stayed 0 (the run stops at `frames=`), but from batch 85 (the first batch with trictx) its
log has only the title's and the save's room changes (`runs/vita/batch-85/gummi/kh1.log` to `batch-88`), and the
`gummi-warp-hole-flight` scene measured the Storage instead: 67 draws a frame against 271 in batch 84
(`batch-85.log` reported it as -75 % "better"). Batches 85-88's numbers for that scene are not a flight.

**The fix** is in the pads, not the switch: every pad that walks onto the Agrabah save point (`gummi_*`, `wm*`,
`gbx_*`, `garage*`, `shop_*`, `aw_*`, `he_*`, `dj_en.txt` / `dj_vita.txt`) presses `4800 TRIANGLE` in place of
`4600 UP` / `4800 CIRCLE`, so the routes keep the game's default menu and the Vita3K route and the host route stay
in step with no extra config line. A run with `trictx=0` (host `KH1_HOST_TRICTX=0`) needs the old two presses back.
The check (`runtime/autopilot/runs/issue-403-1/`, the ARM host runner `out/armlinux/kh1-arm` at develop 3d0cecb6,
`gummi_vita.txt` on a copy of `runtime/vita-mc0`, `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1 KH1_HOST_FRAMES=9000`):
with the old pad (`run-old.log`) the run stays in world 8 room 7 and `gumcall=3` replays 0 chains; with the new
one (`run-new.log`) wm.x loads (its entry returns at 6,327), the `gumi/` files load and `gumcall=3` replays
235,062 CALLed chains by 9,000. The next batch's `gummi-warp-hole-flight` numbers compare with batch 84's, not
with 85-88's.

The Dive pads (`dive.txt`, `dive_en.txt`, `fight_en.txt`) also choose the 4th entry with UP + CIRCLE (the chest
and the door at 18,600-27,040, the log at 72,400); no route plays them that far, and they are left as they are.

## The tt and tt2 routes with cdasync=0 snd=0 (#193)

Batches 5 and 6 had to rerun `tt` / `tt2` and lean on the noise rule: between runs of the same VPK their texture
counters moved by up to ~0.07 KiB a frame (batch 5 against 5b, `tt2` `tex.kib` 0.124 against 0.089; the First
District event +20-27 % in 5b and 6). That is the `dj` route's wobble (above): the room's arrival moves by a frame
with the read thread and the sound's transfers. #193 ran both routes twice with `cdasync=0 snd=0` added, VPK
`autopilot-23c95a6d.vpk` (batch 6), run folders `runtime/autopilot/runs/auto-193-1/` (`tt-r1`, `tt-r2`, `tt2-r1`,
`tt2-r2`; all exit 0 with the stop line, `tt` 134 / 130 s, `tt2` 96 / 96 s).

Every run reached the save's room at 2,530 and the town at 2,838 (the batch-6 runs without the switches: 2,544 and
2,852). `perf_report.py --noise 0.02`, r1 against r2 (`tt-perf.txt`, `tt2-perf.txt`):

| scene | result |
| --- | --- |
| `tt-first-district-event` | every counter "same"; draws 123.51 / 123.47, the largest change 0.1 % (`pipe.sets`, `tgt.uploads`, `clut.readbacks`), `tex.kib` 0.227 both |
| `tt-first-district-walk` | every counter identical |
| `tt2-second-district-walk` | every counter identical |

So both routes now carry `cdasync=0 snd=0`, as `dj` does. Like `dj`'s, their counters then leave out the disc's
read thread and the sound server (the null one); the game's defaults (`cdasync=1`, `snd=1`) are unchanged. The
arrival is 14 frames earlier than without the switches, and the counters differ from batch 6's runs
(`vs-batch6.txt`: `tex.kib` -20 % in the event and -24 % in the walk, `ppp.parts` -18 % in the walk, `tt2`
`tex.kib` +40 %), so a baseline taken without the switches does not compare with these routes: the next baseline
has to be run with them. The scenes keep their frame ranges and windows (2,100, 900 and 900 frames counted).

## The dcscene route (#222)

`dcscene`: `dc_scene_en.txt` (New Game through the Dive's start, then no input), `goto=2,0,2 cdasync=0 snd=0
scenelog=1 frames=12500`, 900 s. The goto leaves the Dive for Disney Castle's courtyard (world 2 room 0) at 3,373;
the room's script plays Donald's walk and moves to the library (world 2 room 3) at 7,625 and back to world 1 at
11,589. No save folder is needed. Four Vita3K runs (`runtime/autopilot/runs/auto-222-1/dc-*`, ~220 s each) hit the
same frames, and two VPKs' counters were the same in both benchmark scenes:

- `dc-courtyard-still` (3,600-3,900): the 512 x 512 still the GPU thread converts every picture (`tex.kib` ~345 a
  frame);
- `dc-library-shadow-chains` (10,800-11,400): up to five shadow chains a picture, 5.2 scenes a frame.

See docs/disney-castle-gpu.md.

## Fixed-frame pictures in Vita3K (#410)

Counters do not show a draw that went missing (kb `gpu-path-can-drop-effects-while-counters-trade`): a draw-path
change also needs pictures of the same frames before and after. Take them with Encore's `v3k_run.sh` and `CAPTURE=1`,
the route's own pad and config, `hold=` at the frames wanted and `frames=` just past the last one:

    CAPTURE=1 PAD=tests/host/pads/tt_vita.txt VPK=build/work/vita/kh1-decomp.vpk HW_GAME=tools/vita/hw.game \
      $KIT/targets/vita/tools/v3k_run.sh $RUNS/NAME 900 goto=3,0,0 mc=ux0:data/kh1/mc-autopilot skipscenes=1 \
      cdasync=0 snd=0 hold=1501,3001 frames=3100

`CAPTURE=1` adds `shot_hold=20000` to the run's config.txt. With it, at each `hold=` frame the game thread stops,
waits 2 s for the GS worker and the GPU thread to show that frame, writes `ux0:data/kh1/hold.req` (the frame's number),
and waits (at most `shot_hold=` ms) for the `hold.ack` that v3k_run.sh writes once it has grabbed the window; the game
then removes `hold.ack` and goes on (host/vita/main.c, the spyro-vita `shot_hold` protocol v3k_run.sh was written for).
The grabs are `OUT/win-N.png`, N the frame the hold took place at (the first frame at or past the `hold=` value; up to
8 holds a run), and `OUT/capture.log` lists any grab that failed. The log line `kh1-vita: hold at frame N: captured`
(or `no hold.ack`) follows each one. Compare two runs' grabs with `cmp` or Encore's `shots_cmp.py`.

Without `shot_hold=` (hardware runs: `hw_run.sh` never sets it) `hold=` writes no file and stands still 8 s as before,
and the watchers earlier issues used (#177's `watch.sh`, #356's `holdwatch.sh`, which read the `hold at frame` line)
are no longer needed. v3k_run.sh grabs the window of the Vita3K it started (its PID), so another project's Vita3K
does not get in the way. The holds count as game time: take no timings from a capture run.

Checked (#410, `runtime/autopilot/runs/issue-410-1/`): the `tt` route's config with `hold=1501,3001 frames=3100`, a
`make vpk` of the branch (`build/VPK/KH-Vita-0.4.0.vpk`, the same as `build/work/vita/kh1-decomp.vpk`), twice
(`v3k-r1`, `v3k-r2`): both exit 0 in ~73 s, `win-1501.png` (the title) and `win-3001.png` (Traverse Town's opening
scene) in each, the two runs' grabs byte-identical, and every hold logged `captured`. No watcher ran.

## Check the scene before the numbers (#484)

**Before comparing two runs of a route, check that both played the same scene.** A pad that loads the card's newest
save and jumps with `goto=` plays what that save's story flags give in the room, and the console's newest save changes
whenever the owner plays. Compare these four in the two logs, in this order:

1. `room change 3 at frame ~2,550`: the save's own room (world, room, entrance);
2. the first `kh1-vita: view: player X Y Z` with numbers after the goto's room change;
3. the `loaded *.evm` lines;
4. the frames of `kh1-skip: frame N: event starts / ends`.

An A/B inside one session, both sides on the same save, stands whatever the scene was, but it measured that scene. A
comparison with Vita3K, or with a session on the other side of a save change, needs the check first.

**What the console's newest save was** (`runtime/hw-*/**/kh1.log`; sessions with no log left are not judged):

| sessions | newest save's room | the same as Vita3K's `mc-autopilot` |
| --- | --- | --- |
| 0.8.282 to 0.8.301 (2026-11-24 to 12-16) | world 1 room 1, entrance 5 (Destiny Islands) | yes |
| 0.8.304, 0.8.305 (12-17, 12-18) | world 3 room 10, entrance 51 (Traverse Town) | no |
| 0.4.6-rc1, 0.8.310 (12-23) | world 4 room 3, entrance 8 (Wonderland) | no |

The owner's play of 2026-12-16 (0.8.303) still started from the Destiny Islands save: the change came after it.

**The routes** (Vita3K: `runs/vita/batch-112`, `batch-113`; the console's frames are ~50 later, its loads being slower):

| `hw_routes` | Vita3K | console, same scene | console, another scene |
| --- | --- | --- | --- |
| `tt` | -1770 -240 650; `tw01_t011`, `t012`; START skips the event at 5,700 | up to 0.8.301 | 0.8.304, 0.8.305: 100 -240 30; `tw01_t021`, over by itself at ~4,980. 0.8.310: 65 0 -3822, no scene file, an event of ~200 frames, and Sora walks into world 3 room 9 at ~5,026 |
| `tt2` | 65 0 -3822; no scene file | 0.8.287, 0.8.292 (room and events; those logs have no positions) | not run since the save changed |
| `di3` | 0 414 0; `di04_n041`, `n043` | up to 0.8.301 | 0.8.304, 0.8.305, 0.4.6-rc1: 1980 -400 1590; `di03_n011`, `n012` |
| `dj` | save 06; 8386 0 -761; no scene file | every session, 0.8.310 too | none (the fight itself differs from run to run) |
| `items` | not a Vita3K route | 0.8.292: world 3 room 10 (save 07), as the pad means | not run since |
| `dc` | New Game; `dh01_t011`, `dc03_a011` | 0.8.284, 0.8.292 | none: no save |
| `di5storm` | New Game; `di06_n011`, `n021`, `n022` | 0.8.310, all six runs | none: no save |

**Past results this touches:**

- `tt` 35.0-35.1 pictures/s (0.8.304, 0.8.305) is not a drop from 37.5 (0.8.301), nor `di3` 39.4-39.8 a gain on 37.0:
  other scenes. 0.8.304 against 0.8.305 stands (one save), and so do docs/spu2-ngs.md's figures.
- 0.8.305's note on #457 ("tt's first event was not lifted by the skip guard on the console; it ended at frame 4997")
  says nothing about the guard: `tw01_t021` ended before the pad's START at 5,700, so no skip ran. The fix for #457 has
  not been seen on the console.
- #453's console shots and counters (0.8.304, 0.8.305 `di3-c5-*`) are of `di03_n012`, not of the scene whose
  polygons were wrong in Vita3K. The A/B between the two sides stands for that scene only.
- #440's storm runs (0.8.304): see docs/destiny-islands-profile.md, #455.
- 0.8.310's `tt` runs (#470, `atfobj`): the A/B stands, but it measured a free walk and then room 9, not the arrival event;
  do not set its numbers beside any earlier session's `tt` or Vita3K's.
- Sessions 0.8.282 to 0.8.301 are not affected.

**Routes that need no save.** `tt_new_vita.txt`, `tt2_new_vita.txt` and `di3_scene_new_vita.txt` start a New Game as
`di5_storm_vita.txt` does and jump out of the Dive; use them on the console. The old pads stay as they are for the
Vita3K routes and their baselines.

Vita3K, VPK 2deb46b6, `cdasync=0 snd=0`, runs in `runs/issue-484-1/`. Card a is the autopilot's (newest save 01, Destiny
Islands); card b is a copy without 01, whose newest save is in world 16 room 29:

| pad | card | goto's room | first position | scene files | event |
| --- | --- | --- | --- | --- | --- |
| `tt_new` | a, b | 3,373 | -1770 -240 650 | `tw01_t011`, `t012` | skipped at 6,459, over at 6,601 |
| `tt_vita` (old) | b | 2,837 | 65 0 -3822 | none | over at 2,999 |
| `tt2_new` | a, b | 3,373 | 65 0 -3822 | none | over at 3,445 |
| `tt2_vita` (old) | b | 2,837 | 69 0 -3722 | none | over at 3,091; the fight's walk then leaves the floor |
| `di3_scene_new` | a, b | 3,373 | 0 414 0 | `di04_n041`, `n043` | playing to the end |
| `di3_scene_vita` (old) | b | 2,837 | 1980 -400 1590 | `di03_n011`, `n012` | leaves for world 2 at 6,731 |

Against batch 113's old pads, a frame: the `tt` event draws 75.5 (76.7) and 36,400 vertices (36,700); `di3` 73.3 (73.5)
and 42,100 (42,000). The parts under the player's control differ (no party): the `tt` walk 73.9 draws (64.9), `tt2` 80.9
(76.2). So the new routes start their own console series; do not continue the old one with them.

**`dj` and `items` still need the card** (#487 below: new pads that do not). They count DOWNs (five to save 06, six to 07) from the newest save, so they
work only while the newest save is in slot 01, as in every console log so far. With card b `dj_fight_vita.txt` loads
nothing: the log ends with `world 0 room 0` as its only room (`dj-old-b`), so a failure is plain to see. Two ways round it
did not work: UP presses to the list's top first (`dj-slot-a`, `-b`: nothing loads, on card a either), and a New Game
with `goto=5,2,6` (`dj-new-a`, `-b`: the thicket with no fight, 20-28 draws a frame against 52-99). `items` needs a
save's items.

## The scene's facts in the log (#487)

Every run's `kh1.log` says which scene it played, in one form, always on (host/null/room.c; `grep kh1-facts`):

    kh1-facts: frame 2530: save slot 6: world 8 room 7 entrance 63
    kh1-facts: frame 2598: room 8 7 entrance 63 asked 2530 player -418 0 288
    kh1-facts: frame 2864: event starts

The lines: the save loaded, with its slot and room, or `new game`; each room on the first frame it has its player, with
the frame of its change and the player's whole-unit position; `evm NAME`, a scene file asked for; `event starts`,
`event ends` and `event ends skipped`; and `saveslot=N: ...` (below). Nothing is printed per frame, and a run prints at
most 500 of them.

**Compare two runs with the tool, before their numbers:**

    python3 tools/vita/scene_facts.py A/kh1.log B/kh1.log [C/kh1.log ...]

It prints the facts side by side and compares each log with the first. Exit 0: the same scene. 1: the scenes differ; each
difference is named, and so is the frame of the first one (up to there two runs can still be compared). 2: a log holds too
little (nothing loaded, or no room change lines). Times may be 60 frames apart; use `--frames 200` for the console
against Vita3K, whose loads are shorter. When one run stopped earlier, the other's later facts are left out.

A log from before these lines is read from its `room change`, `loaded *.evm`, `kh1-skip: ... event` and `view: player`
lines. It does not have the save's slot, the `.evm` frames or the exact first positions, and it has the events only with
`skipscenes=1` or `scenelog=1`; the tool says so. What it found in the old logs:

| logs | answer |
| --- | --- |
| `tt` 0.8.301 against 0.8.304 | differ: the save's room, the first position, the scene files, the event's end |
| `tt` 0.8.304, two runs | the same |
| `tt` 0.8.301, two runs | the same up to 6,755, where only one run's walk starts another event |
| batch 113 against batch 114, all ten Vita3K routes | the same |
| `dj` 0.8.310 against batch 114, `--frames 200` | the same |

## The save slot key (#487)

`saveslot=N` in config.txt (1-99; host `KH1_HOST_SAVESLOT`) opens the load screen's list on save slot N, not on the newest
save. It is for test routes. Without it, or with 0, the game chooses as before. If the slot is empty or its save cannot
be read, the log says `nothing is loaded`, and every row of the list is empty, so no press can load another save. The key
only changes the load screen's tables in memory; it never writes to the card.

| pad | config | reaches |
| --- | --- | --- |
| `dj_fight_slot_vita.txt` | `saveslot=6 goto=5,2,6 skipscenes=1 frames=4500` | `dj_fight_vita.txt`'s fight |
| `items_slot_vita.txt` | `saveslot=7 frames=8600` | `items_vita.txt`'s menus |

They are the old pads without the DOWNs, every other press on its old frame. The old pads stay for the Vita3K baselines.

Vita3K, `cdasync=0 snd=0`, runs in `runs/issue-487-1/`. Card a is a copy of the autopilot's (newest save 01, Destiny
Islands), card b the same without 01 (newest save in world 16 room 29):

| run | card | save loaded | room, first position | events | `scene_facts.py` |
| --- | --- | --- | --- | --- | --- |
| `dj-a`, `dj-b` | a, b | 06, both | 5 2 at 2,838 / 2,837; 8386 0 -761 | 2,864-3,024 / 2,863-3,023 | the same scene |
| `items-a`, `items-b` | a, b | 07, both | 3 10 at 2,570 / 2,569; 478 80 133 | 2,583-2,662 / 2,582-2,661 | the same scene |
| `dj-empty` (`saveslot=2`) | a | none | stays on the title | none | too little (exit 2) |

`dj` arrived a frame earlier on card b, so its fight was not the same to the draw (3,601-3,900: 25,952 draws against
29,615). The scene is the same; compare counters only between runs on one card.

**Why UP presses did not work (#484).** The list wraps: a fresh UP on the first of its 99 rows goes to row 99
(`func_001fd858`, winmenu_cursor.nostrict.c). Ten UPs from slot 01 so end near slot 90, and the five DOWNs after them on
another empty row, where CIRCLE loads nothing. This is read from the code, not watched in a run.

## Picture hashes on the item menu (#519)

The ARM host (`kh1-arm-gxm` under qemu, docs/host-container.md) with `KH1_HOST_GXM` set seemed to stop at frame ~3,606 of the
items route, when the item menu opens (#516), and at frame ~3,025 of `tt` (#513). Neither was a hang. The software stand-in for
the GPU (`tests/host/gxm_mock.c`) was drawing one very expensive frame, and the game waited for it. Left alone, the unchanged
host went on by itself both times.

**What it drew.** On `tt` it was the first picture that was due (`KH1_HOST_GXM=101 KH1_HOST_GXM_START=3001`: frame 3,028). On the
items route no picture was due yet. The menu's background does not change, so the port draws it once into a target of its own and
copies that (`bgkeep=1`, docs/gpu-fill-2.md). The stand-in draws this scene in whatever frame it falls, also before
`KH1_HOST_GXM_START`, because later pictures copy it. The items route has two of them:

| route, frame | pixels | before | after |
| --- | --- | --- | --- |
| items, 3,609 | 2,584,440 | ~520 s | ~25 s |
| items, 3,623 | 3,756,024 | over 380 s, not finished | ~37 s |
| `tt`, 3,028 | ~3.5 million | ~925 s | not timed alone |

(Four or five hosts shared the VM on a busy Mac. The times show the ratio, nothing more.)

**What cost the time.** For every pixel the stand-in read the shader's Cg text again, line by line and name by name
(`kh1_shader_run`). It now decodes each shader's text once and runs the decoded statements for each pixel.

**How it was seen.** A preloaded watcher printed the frame counters every 10 s and, once the game's frame had not moved for 30 s,
the stack of every thread. On the items route the counters moved in every one of the 93 readings (pixels drawn, or the frame). In
all ten takes there, about 22 s apart, the threads were:

- the GPU frame's thread: running, in `kh1_shader_run` or the rasteriser around it, below the stand-in's `flush`;
- the GS worker: in its frame op, waiting for the recording queue to be empty; the GPU frame's thread runs that queue;
- the game: in `vblank_one`, waiting for the GS worker to finish an earlier frame.

On `tt` the GPU frame's thread was drawing in all 18 takes. In 13 of them the game waited for room in the native payload pool
(`kh1_pool_room`, `kh1_pool_get`) with the GS worker idle, in 5 as above. In every take the waits end at a thread that is working.

**On the Vita.** The code that was slow is not in the Vita's build; its GPU draws these frames. The console's log of this menu
(0.8.312, `runtime/hw-0.8.312/items`) has both kept backgrounds made within one 2 s window that shows 79 pictures.

**Checked** (`runtime/autopilot/runs/issue-519-1/`, the ARM host before and after, picture hashes and GS digests):

| route | hashes the same | digests the same |
| --- | --- | --- |
| items to 8,600, every 8th pixel each way (`KH1_HOST_GXM_SPARSE=8`) | 150 of 150 | 344 of 344 |
| `tt` to 4,500, every 8th pixel | 45 of 45 | 180 of 180 |
| `dj` to 4,500, every 8th pixel | 15 of 15 | 180 of 180 |
| `tt`, every pixel, as far as the old host came in 1,650 s | 9 of 9 | 133 of 133 |
| `dj`, every pixel, as far as the old host came in 1,700 s | 9 of 9 | 156 of 156 |

With every pixel drawn, the items route now reaches its stop line (frame 8,600, 150 hashes, exit 0) in 1,161 s beside three other
hosts, and `tt` runs to 4,500 (45 hashes) in 370 s. The old host cannot do that in a useful time, so the whole routes are
compared on every 8th pixel only.

**The switch.** `KH1_HOST_GXM_TEXT=1` reads the text for every pixel, as before. `=2` runs both, compares every variable and prints
how many runs differ: 0 of 2,897,956 on the items route (use it with `KH1_HOST_GXM_SPARSE`). A shader with a line the decoder does
not know is run by its text, and the log says so. The line `a kept background rasterised in frame N` tells a slow frame from a hang.
