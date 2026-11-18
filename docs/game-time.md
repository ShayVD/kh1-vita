# Game speed when pictures are late (`gametime=`)

Moved out of `docs/native-plan.md`, which had reached the repository's 512 KiB limit for one file
(`tools/check_no_assets.sh`). 2026-11-14/15, `feat/frame-skip`, VPK 0.6.61; config.txt `gametime=`, `gametimecap=`,
`vbpat=`; host `KH1_HOST_VBPAT`, `KH1_HOST_POSLOG`.

The task was frame skip: when the Vita cannot make 30 pictures a second, run a game step without drawing it, so the
game keeps its speed and only pictures are lost. **What was built is not a skipped draw.** The game already has the
PS2's answer to a late step, and the port had switched it off without meaning to; turning it back on keeps the speed
and loses fewer pictures than any skip could. Every step is still drawn.

**What the game does on the PS2** (src/screen/display.c). The vblank interrupt's handler (func_00110218) counts
vblanks into D_004D90F4. At a step's end (func_001104e0) the game waits for a vblank, and if fewer than the room's
number have passed (D_002BBE0C + 1: two in a 30 pictures/s room) it waits for the rest. Then the step scale is the
count: `D_002BBDFC = D_004D90F4 * D_002BBDEC`, clamped to 5, and the count is cleared. 337 places in 99 files of the
game's code multiply by D_002BBDFC (movement, timers, animation, the camera, the effects). A step that took three
vblanks moves the game three vblanks. The play timer and the event clock (D_002BBDF0 / F4 / F8) are the handler's
too, so they run on vblanks, not steps.

**What the port did.** The handler ran once for each call of the frame hook (`kh1_host_vblank`, one call a wait), so
the count was always exactly what the game waited for: 1, or 2 in a 30 pictures/s room. A step that took 45 ms was
two vblanks of game time. `latewait=0`'s catch-up (sessions 145 / 149) only removed the waits after a late step; it
cannot give back time when the step itself is the slow part. So the game slowed down with the picture rate, the play
timer with it, and a cutscene's pictures fell behind its sound.

**Measured: the game's speed today** (step 1; the `watchdog` lines of the Vita logs, hooks a second / 59.94 is the
game's speed; 0.5.0, `build/hw/main-0.5.0-tt` and `main-0.5.0-di`; scratch `build/fs/speed.py`):

| stretch | pictures/s | ms a picture | vblanks a picture | hooks a picture | the game's speed |
| --- | --- | --- | --- | --- | --- |
| Traverse Town, the save's room (3,030-4,070) | 28.9 | 34.6 | 2.07 | 2 | 96 % |
| the First District, walking (4,450-5,700) | 22.1 | 45.3 | 2.71 | 2 | **74 %** |
| the pause menu over it (5,745-6,095; a 60 pictures/s screen) | 21.6 | 46.3 | 2.77 | 1 | **36 %** |
| the First District, the busier view (6,560-6,950) | 16.0 | 62.6 | 3.75 | 2 | **53 %** |
| Destiny Islands' start, its slowest stretch (`distart=1`, 4,500-5,000) | 22.0 | 45.5 | 2.73 | 2 | 73 % |
| Destiny Islands, the rest of that run (5,000-12,000) | 30.0 | 33.4 | 2.00 | 2 | 100 % |

With `zstore=1` and the later sessions the First District is at ~24.2 pictures/s (81 %) and the busier view at ~16.6
(55 %); 0.6.0's own numbers are the vita-0-6-0-measure session's.

**Expected with `gametime=1`** (the vblanks of each step given to the handler; the game's clamp is 5 vblanks a step):

| stretch | pictures/s (unchanged) | vblanks a step | the game's speed |
| --- | --- | --- | --- |
| the save's room | 28.9 | 2 (now and then 3) | 100 % |
| the First District | 22-24 | 2 and 3 by turns | 100 % |
| the pause menu | 21.6 | 2 and 3 (the menu waits for 1) | 100 % |
| the busier view | 16-17 | 3 and 4 | 100 % |
| anything from 12 pictures/s up | | up to 5 | 100 % |
| under 12 pictures/s (a step over 83 ms) | | 5, the cap | pictures/s / 12: 10 pictures/s is 83 % |

The picture rate does not change: the same steps are drawn, each covers more game time. There is no stretch of
Traverse Town where the game thread alone keeps it under full speed, because no step is added.

**Against a skipped draw** (estimates from 0.5.0's `split:` lines, not measured: no skip was built). A step whose
picture is dropped at the DMA walk still runs the game's code, which builds the packets as it goes: of the First
District's 38 ms of game-thread work a picture, 12-14 are the walks; the rest is the game's code with the effect
builders and the kept loads inside it. So a skipped step costs about 24 ms there and about 30 in the busier view,
where it is 22 walks + 30.5 rest.

| | a skipped draw: pictures/s for full speed | gametime: pictures/s at full speed |
| --- | --- | --- |
| the First District (a drawn step 41-45 ms) | ~15 (one drawn, one skipped: 65-69 ms for two steps) | 22-24 |
| the busier view (a drawn step 60-63 ms) | ~10 at 70-75 % speed; full speed not reached (a skipped step is ~30 of the 33.3 ms) | 16-17 |

A skip also has to keep what the next drawn picture depends on alive through the pictures it drops: the kept
textures and CLUT loads, the off-screen targets (the shadow's, the pause menu's capture), the feedback effects, the
double-buffered packet lists, the lens flares' depth answers. The count needs none of that: nothing about a picture
changes except how far the game moved before it.

**The change** (host/vita/main.c `kh1_host_vblank`, `vblank_tick`; host/null/main.c for the host runner;
host/null/threads.c `kh1_null_threads_run`; host/null/pad.c):

- A hook now stands for one *or more* vblanks. For each one `vblank_tick` runs what the hook ran once: the frame
  count, the null IOP's frame, the game's handler. Between two vblanks of one hook the worker thread is signalled and
  run, as the main thread's next wait would have done (the disc loader's callbacks run once a vblank). So n vblanks
  in one hook are the same events, in the same order, as n hooks; only the returns to the game's wait loop are gone.
  The frame op (the picture's hand-over) is put once a hook.
- `gametime=1`, the default: at each hook, the vblanks that have begun on the Vita's display since the last one
  given (`sceDisplayGetVcount`) are all given, up to `gametimecap` (5). None begun (the step was in time): one is
  given and waited for, as before. A late step does not wait. The rest of a long stall (a load) is dropped, as
  CATCH_UP did. The mod menu's pause is not made up. `latewait=1` still waits for a vblank after every hook; that
  vblank is counted like any other.
- `gametime=0`: the code before, one vblank a hook, with `latewait`'s catch-up.
- **Off while a pad script plays** (`pad=`, and `distart=1` until the script's end line), unless `gametime=2`. A
  script's lines are timed in the steps of the run that wrote it, and the scripted hardware routes (`tt_vita.txt`,
  `frames=7000`) are how the sessions compare builds: with the count on, a slower build would walk a different route.
  This is the rule `movies=` already follows. So **every scripted measurement run is unchanged**, and the count is on
  for a player.
- `frames` counts vblanks given, on the Vita and the host: `frames=`, `hold=`, a script's line numbers and the
  log's `frame N` are game time. With the count off that is the old number.
- `vbpat=A,B,...` (host `KH1_HOST_VBPAT`): a test pattern in place of the clock. The first hook of each step gives A
  vblanks, the next step's B, and so on; 0 means "as many as the game waits for" (D_002BBE0C + 1). `vbpat=0` is the
  neutral pattern: the same game as before in fewer hooks. `vbpat=3` is a 30 pictures/s room at 20 pictures/s.
- The pad script reader moves on at most one line a step after a jump larger than the room's own (a press two frames
  long would otherwise never be read under a pattern or `gametime=2`). The rule is only on under a pattern or `gametime=2`, and only for jumps of up
  to 8 frames: every other run reads its script as before.
- The watchdog's line: `gametime=1: 120 vblanks given to the game in 53 hooks (2.26 a hook, the most 3), 0 over the
  cap of 5 dropped`. A window is 120 vblanks of the clock, so the first number / 120 is the game's speed.

**What it changes for the player.** The game's speed, the play timer and the cutscenes' timing against their sound
are the PS2's. At 16 pictures/s a step is 3-4 vblanks, which the PS2 game also ran when it was late, but rarely for
long: the larger steps are the game's own code, not tested by the port's runs before today. The risks are the
original's (a fast object crossing more ground a step). `gametimecap=2` or `3` bounds the step at the cost of speed
under 30 / 20 pictures/s; `gametime=0` is the old behaviour.

**Checked** (host: the ARM build under qemu with `KH1_HOST_VITALIKE=1`; Vita3K: VPK 0.6.61):

| check | result |
| --- | --- |
| the neutral pattern is the old game: `dive_en.txt`, 7,600 frames, `KH1_HOST_VBPAT=0` against no pattern | 152 / 152 state and memory digests the same (one every 50 frames); 7,601 vblanks in 5,318 hooks |
| the same on Traverse Town (`tt2_en.txt`, `KH1_HOST_GOTO=3,0,0`, 5,600 frames), with the GXM mock's picture hashes | 112 / 112 digests and 11 / 11 hashed pictures the same; 5,600 vblanks in 4,098 hooks. Run twice (the build before and after the pad reader's rule) |
| late patterns run clean: Traverse Town with `3`, `2,3`, `4,3,4`, `5`; the dive with `3` and `2,3` | all six reach their last frame, rc 0, no bad DMA send, no crash; `5` is 5,600 vblanks in 1,120 hooks |
| the player's ground speed a vblank, walking in Traverse Town (position logged every 4 frames; median of the moving samples) | no pattern 2.58; `2,3` 2.58; `4,3,4` 2.58; `3` 1.96 (its samples are 12 frames apart, so they mix more starts and stops; its fastest samples are not slower than the others') |
| the event clocks (D_002BBDF0 / F8) | one a vblank under every pattern |
| `pad_test` (host unit test, with 12 new checks of the reader's one-line-a-step rule) | 43 / 43 |
| Vita3K, Traverse Town (`pad=tt2_en.txt frames=5600 goto=3,0,0`): default, `gametime=2`, `vbpat=3` | all three stop at their last frame, 0 bad DMA sends. Default prints `gametime=1 (off: a pad script plays)`, 1.00 a hook. `gametime=2`: 5,594 vblanks in 5,420 hooks, the most 5, 49 over the cap dropped (the emulator's stalls) |
| Vita3K, Destiny Islands (`distart=1 frames=7000`): default, `gametime=2`, `vbpat=2,3` | all three stop at their last frame, 0 bad DMA sends. `gametime=2`: 6,930 vblanks in 4,260 hooks (1.63 a hook, the most 5), 725 dropped |

A late pattern cannot give the same digests as the baseline: the steps are different steps. What the host runs show
is that the game's own code takes steps of 2 to 5 vblanks through the boot, the dive's start and Traverse Town
without a fault, and that a walk covers the same ground a vblank.

**Not checked, and what the host runs do not show.**

- Under a pattern the scripted lead-in takes more vblanks: the player is first in the room at frame 2,600 without a
  pattern, 4,512 with `2,3`, 5,192 with `3`, 6,080 with `4,3,4`. Part of that is the pad reader's rule (one script
  line a step) and part may be screens that count steps rather than vblanks (the boot, the title, the loads). Which
  screens was not separated. On the Vita those screens are not late, so the clock gives them one or two vblanks a
  step as before; but a screen that counts steps and is late would still run slow.
- No picture of a late step was compared with anything: the hashes are of the neutral pattern only. The Vita3K runs
  were not looked at frame by frame.
- Vita3K's timing is not the Vita's. Its `gametime=2` numbers show the clock path works, not what the Vita will give.
- Fights, the Gummi ship, movies with the count on, a save and load, and the pause menu were not played.

**On the Vita** (2026-11-15, VPK 0.6.61 through `tools/vita/hw_run.sh`; logs `build/hw/0.6.61-*` in the main
checkout; the owner's config plus `renderer=native fps=1 wide=1 skipscenes=0`, as 0.6.0's baseline runs; means of
the watchdog's 2 s windows in a stretch, scratch `build/fs/speed.py`). The game's speed / pictures a second:

| Traverse Town (`tt_vita.txt`, `frames=7000`) | 0.6.0 (`0.6.0-tt-base-1`) | 0.6.61, count off (the default under a script) | `gametime=2`, run 1 | `gametime=2`, run 2 | `gametime=2 gametimecap=3` |
| --- | --- | --- | --- | --- | --- |
| the save's room (3,030-4,070) | 100 % / 29.8 | 100 % / 29.9 | 100 % / 29.9 | 100 % / 29.8 | 100 % / 29.7 |
| First District, walking (4,450-5,700) | 84 % / 25.1 | 84 % / 25.2 | **98 %** / 24.5 | **98 %** / 24.5 | 100 % / 25.0 |
| the pause menu (5,745-6,095) | 40 % / 24.0 | 40 % / 24.0 | **100 %** / 24.0 | **101 %** / 24.0 | 101 % / 24.0 |
| the busier view (6,560-6,950) | 62 % / 18.7 | 62 % / 18.8 | **99 %** / 17.5 | **99 %** / 17.7 | 92 % / 18.5 |

| Destiny Islands (`distart=1`, `frames=12000`) | 0.6.0 | 0.6.61 default | `gametime=2` |
| --- | --- | --- | --- |
| the slowest stretch (4,500-5,000) | 74 % / 22.0 | 81 % / 22.2 | 85 % / 24.0 |
| the rest (6,000-12,000) | 100 % / 30.0 | 100 % / 30.0 | 100 % / 30.0 |

- **The game runs at full speed** where it ran at 84 %, 62 % and 40 %. All six runs reached their last frame with 0
  bad DMA sends.
- **The scripted default is unchanged**: 25.2 / 24.0 / 18.8 against 0.6.0's 25.1 / 24.0 / 18.7 is within the 0.1 the
  runs repeat to. Its log says `(off: a pad script plays)`.
- **The picture rate is a little lower with the count on**: 0.7 pictures/s in the First District, the same in both
  runs, so real. About 1.1 in the busier view, but that stretch is two windows a run with the count on (it passes
  in fewer seconds) and the player has walked further than in the baseline, so the view may not be the same one:
  weak. The pause menu and the save's room do not move. The cause was not looked for. With `gametimecap=3` (one run)
  the First District reads 25.0 and the busier view 18.5 at 92 %; one run does not say whether the cap is what
  brought the rate back.
- With the count on the stretches' frame ranges are game time, so the pause menu's stretch lasts 2 windows, not 7.
- Destiny Islands' slow stretch (the room's load: [di-slow-stretch.md](di-slow-stretch.md)) is not at 100 % with the count on: it has stalls longer than the cap, and the
  vblanks over it are dropped (239 in the run). In the default run the count comes on at the script's end line,
  which is why that column moves too.
- `hw_run.sh` installed the whole app on the first run (0.6.61's `sce_sys/` differed), so the console has 0.6.61
  now. The Vita left the network during the fifth run's wait; the run had ended, its log was fetched afterwards and
  the owner's files were put back (config.txt 147 bytes, the same sha1 as before).

**Still owed on the Vita** (by hand; nothing below was done): walking and the camera at full speed, a fight, a room
change and a save, the play timer against a watch, Destiny Islands' opening cutscene against its sound, the opening
movie with the count on; and why the First District loses 0.7 pictures/s with the count on.


## The First District's 0.7 with the count on

2026-11-16, `feat/gametime-first-district`, VPK 0.8.200; road-to-30.md step 12, ticket 10 of the 0.8.0 run's triage
(`docs/vita-run-2026-11-16.md` on `feat/run-triage`). New: `tools/vita/stretch.py`, and the watchdog's `gametime`
line says how many of the vblanks it dropped were in a load. The clock itself is not changed.

**The 0.7 is the way the stretch was read, not a cost of the count.** Every stretch above is a range of game frames
(`frame N` counts the vblanks given), read over the watchdog windows that fall inside it. With the count on a load's
stalls are game time: a step of a load gives up to 5 vblanks where the count-off run gave one a hook. So the room's
load into the First District ends 80 to 95 game frames later (its last disc read is at frame 4,515 and 4,529 in the
two `gametime=2` runs, 4,436 in the default), and so does everything on the route after it: the renderer B draws a
picture, which follow the view, line up best at +75 and +110 frames. Frames 4,450-5,700 are therefore a different
stretch in the two runs. In the default run they start 14 frames after the load; in the `gametime=2` runs they hold
the load's last 65-80 frames (4 disc reads, 72-77 vblanks dropped over the cap in their windows), and their first
window, 4,488-4,588, is at 18.5 pictures/s.

Read from the load's end instead (`stretch.py --anchor-reads 4000-5000`, 300 to 1,100 frames after the load's last
read, the walk through the district; ends interpolated between windows, so a stretch is not rounded out to whole
windows; 0.6.61's logs `build/hw/0.6.61-*` and 0.6.0's `0.6.0-tt-base-*` in the main checkout):

| run | `gametime` | load's last read | pictures/s, frames 4,450-5,700 | pictures/s, load + 300 to + 1,100 | the game's speed there | vblanks dropped there |
| --- | --- | --- | --- | --- | --- | --- |
| 0.6.0 base 1 / 2 / 3 / 4 | off (a script) | 4,435-4,437 | 24.95 / 24.91 / 24.94 / 24.95 | 25.45 / 25.39 / 25.42 / 25.42 | 85 % | 0 |
| 0.6.61 default | off (a script) | 4,436 | 24.95 | 25.44 | 85 % | 0 |
| 0.6.61 `gametime=2`, run 1 / 2 | on | 4,529 / 4,515 | 23.77 / 23.92 | **25.43 / 25.31** | 100 % | 2 / 2 |
| 0.6.61 `gametime=2 gametimecap=3` | on | 4,476 | 24.49 | 25.29 | 100 % | 6 |

(The first numeric column is the same frames read by interpolation; the table above, read by whole windows, has 25.2
against 24.5.) Over the walk the count-on runs read 25.31-25.43 against the default's 25.39-25.45: within 0.1, at
100 % of the game's speed against 85 %.

What is left is within what the alignment can resolve. The route under a script is not the same with the count
on: the script's lines are timed in game frames, and with steps of 2 and 3 vblanks (and the reader's one line a
step after a larger jump) the player does not walk exactly the same path. Lined up by the renderer B draws instead
of the load's end, the gap reads 0.2-0.4 (frames 4,700-5,700: 25.54 against 25.09-25.23), and the profiles still
differ by 2.3-3.0 draws a picture rms after the best shift, where the five count-off runs differ by 0.2-0.6. Per
picture, in 4,700-5,700, the walks and the game's own code are the same with the count on (35.2-35.3 ms a picture of
the game thread's wall time; the split's two parts trade between runs as they do between the count-off runs); the
GS worker has 2.5 % more ops and 4 % more bytes, the extra in renderer B's model draws and object textures (+10 %),
which are what the view holds; and the game waits 0.5 ms more a picture for the GS worker. None of the clock's own
work grows: a hook of n vblanks runs the vblank handler, the null IOP's frame and the worker thread n times, as n
hooks did (all three a few counter updates; the worker thread's only callbacks are the disc loader's), and with the
count on a late step is one hook and one frame op where the default made two.

So nothing in the count costs pictures that a fix could give back, and there is no switch beyond the ones that
exist: `gametime=0` is the old clock, and `gametime=2 gametimecap=2` runs the count's path with the default's steps
(the neutral pattern's 152 / 152 digests above), which is the control for a hardware pair.

**The vblanks dropped in the 0.8.0 run** (the owner's hand play, `gametime=1`; `build/hw/run-2026-11-16/kh1.log`;
`stretch.py --anchor-room 3,0`, the load's last read at frame 24,987):

| stretch | frames | pictures/s | the game's speed | disc reads | vblanks dropped, by window |
| --- | --- | --- | --- | --- | --- |
| the room's load (from the room change) | 24,762-24,987 | 18.4 | 75 % | 41 | 65, 19, 26, and 7 in the window the load ends in |
| after the load | 24,987-25,207 | 20.1 | 94 % | 1 (the load's last) | 9 in the next window (no disc read: first-use stalls) |
| play | 25,207-27,601 | 23.6 | 100 % | 2 | 6 in the one window with those 2 reads, 1 in the other 19 |

The 133 are a load and the stalls of the first pictures after it. In 40 s of play the count dropped one vblank
outside a window with a disc read. The player saw the load's hitch, which the count drops by design (the PS2's clamp
of 5 does the same), not slowdown in play. The First District's 22.5 under play against the scripted 25-28 is the
rest of the triage's tickets (the arena, CDRAM, the readbacks), not the clock.

**The change.** The watchdog's `gametime` line ends `N over the cap of 5 dropped (M of them in a load)`: M are the
vblanks dropped within 120 game frames of a disc read (`kh1_host_cd_reads` moved), so a log tells a load from
slowdown in play without reading the disc reads beside it. The window is wide on purpose: a load's stalls are mostly
the steps after its reads, not the steps the reads are in. A first count of only the steps with a read in them gave 0
of the 27 vblanks Vita3K dropped in the load into Traverse Town. First-use stalls more than 120 frames after the last
read (shader programs, texture decodes, the readbacks) still count as play.
Since 2026-11-17 (VPK 0.8.202) the window runs both ways: a drop with no read in the 120 frames before it is held,
and counted as a load's if a read comes within 120 frames after it. On the Vita pair below, two stalls of 18-21
vblanks came 10-30 frames *before* a group of reads, and the first count missed them. Such a drop is counted when
the read comes, so one watchdog window's "in a load" can include drops from the window before. Checked: Vita3K
(0.8.202, the route above, no crash, 0 bad DMA sends) and one `gametime=2` run on the Vita (0.8.202, the pair's
route): 268 vblanks dropped, 227 counted as a load's, both stalls before reads among them. 41 count as play: 40 in
one window of the route's heavy stretch (no read within 500 frames) and 1 more. The steady walk read 29.81 pictures/s
with none dropped.
`tools/vita/stretch.py LOG [--anchor-room W,R | --anchor-reads LO-HI] LO-HI[:name] ...` reads stretches as above;
`tests/host/stretch_test.py` checks it.

**Checked.** `tests/host/stretch_test.py`, 6 / 6. In Vita3K (VPK 0.8.201, `tt2_en.txt`, `goto=3,0,0`,
`gametime=2`, 5,600 frames, no crash, 0 bad DMA sends) the two loads' drops count as a load: 19 of 19 at the start,
10 of 10 into Traverse Town. Vita3K's own First District drops, 1,000 frames after the last read, count as play.

**On the Vita** (2026-11-17, VPK 0.8.201, `tests/host/pads/tt_vita.txt`, `renderer=native fps=1 wide=1
frames=7000 goto=3,0,0`, one key a line; runs alternated; `stretch.py --anchor-room 3,0`, frames from the load's
last disc read):

| run | `gametime` | load's last read | walk-b +700 to +1,450 (steady walk, no reads) | +300 to +1,100 | all, +300 to +2,600 | the game's speed, all | dropped in all (in a load) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | off (a script) | 2,957 | 29.68 | 28.63 | 25.03 | 84 % | 0 |
| 2 | `gametime=2` | 3,078 | 29.59 | 28.33 | 25.43 | 94 % | 147 (59) |
| 3 | off (a script) | 2,955 | 29.61 | 28.59 | 25.17 | 84 % | 0 |
| 4 | `gametime=2` | 3,076 | 29.59 | 28.44 | 25.36 | 93 % | 168 (59) |
| 5 | `gametime=2 gametimecap=2` | 3,001 | 29.15 | 28.42 | 25.10 | 84 % | 460 |

In the steady walk the count reads within 0.1 of the default (29.59 / 29.59 against 29.68 / 29.61) and drops no
vblanks; over the whole route after the load it reads 0.2-0.4 more, at 94 % of the game's speed against 84 %. The
+300 to +1,100 stretch still reads 0.15-0.30 lower: a stall of 21 vblanks just before a group of disc reads (frame
~3,630 with the count on; the same reads are at 3,535-3,551 off) falls inside it with the count on and before it
with the count off, the route drift above. The drops with the count on are all in three places: the loads (59 in
a load), that stall and one like it before the load into the district (18-21 each; they come before the reads, which
0.8.201's count missed: 0.8.202 counts them), and the route's heavy stretch at +1,500 to +2,100, where the
default runs at 19.5 pictures/s and 65 % of the game's speed (67-88 dropped in two windows, no read in 500 frames).
That stretch is slow with the count off too; with steps of up to 5 vblanks the count keeps the game at 80-86 %
there. `gametimecap=2` drops far more (460), as it must: its steps are the default's, so every late step over 2
is dropped.


## Event scenes (`scenetime=`)

2026-11-15, `feat/scene-time`, VPK 0.7.92; config.txt `scenetime=`, `scenelog=`, `vbpatfrom=`; host
`KH1_HOST_SCENETIME`, `KH1_HOST_SCENELOG`, `KH1_HOST_VBPAT_FROM`; host/ovr/scenetime.c.

The owner played 0.7.0 on the Vita from a save (`wide=1 fps=0 renderer=native skipscenes=1`, no pad script, so
`gametime=1` was on; log `build/hw/main-0.7.0-user/kh1.log` in the main checkout) and found the cutscenes "a bit
laggy and weird". What the log holds, by the `kh1-skip` lines and the room changes:

| frames | what | pictures/s | vblanks dropped over the cap |
| --- | --- | --- | --- |
| 8,173-11,222 | an event on Destiny Islands (world 1, rooms 0 and 3), watched for 50 s, then skipped with START | 19.6 (16.5-25.5 a window) after the room's load | 21 in 21 windows (hitches of 128-168 ms) |
| 11,222-11,632 | that event's skip run (the black screen while the script runs to its end) | 7.4 | 250 |
| 11,632-11,898 | Disney Castle, world 2 room 0: watched for 4.4 s of game time, skipped | 9-37 a window, then a 60 pictures/s still | 140 |
| 12,104-12,269 | Disney Castle, world 2 room 3: watched for 2.8 s, skipped | 14-16 | 102 |
| 12,784-13,316 | Destiny Islands again (world 1 room 0), watched | 9.5-41 | 146 |

So the one scene that was watched for long ran at 3 to 4 vblanks a step with hardly a vblank dropped, and the
Disney Castle scenes were skipped a few seconds in, most of that time inside their first stalls.

**How a scene advances.** An event scene is the script VM's event (`D_0037A378` bit 1), and the script VM runs on
the game's step time like everything else: there is no frame counter of its own and nothing tied to the sound
stream. Its drivers (script_vm.c `func_001c1f80` for the room's script, `func_001c3408` for the second set) are
tasks run once a step; a timed wait is `x2f4 -= D_002BBDFC`. A voice is a clip the script starts
(voice.nofill.c `func_001e0338`); the sound driver then plays it against the clock, and the script goes on by its
own waits or, where the script says so, when the clip has ended (`func_001e0528`). Message windows, the camera and
the animations are the engine's, scaled by `D_002BBDFC`.

**What goes wrong at 3 to 5 vblanks a step.** The PS2 game ran these scenes at a steady 2. The engine's side takes
a larger step well; the script VM's side does not:

- **A timed wait ends at the first step after its time, and what ran over is lost.** At 2 vblanks a step a wait of
  4 takes 4. At 4 vblanks a step a wait of 2 takes 4, a wait of 6 takes 8. A script is a chain of short waits (a
  voice clip's own wait is 4), so it runs later and later against the voices it started and against the music.
- **The scripted moves lose speed.** vm_lib.c `func_001dcea8` steps them `(int)(D_002BBDFC / 2)` times a step: once
  for a step of 3 (two thirds of the speed), twice for 5 (four fifths).
- **The script's colour and fade tweens count steps** (`func_001cebe8`, `func_001cff28`, `func_001cfff8`).
- **A scripted jump's arc is worked out from the step it starts in** (vm_lib.c line 1813 on: the wait it sets is
  `r * (2 - D_002BBDFC + 2)`, which is 0 for a step of 4).
- **Vblanks over the cap are dropped** (`gametimecap`, and the game's own clamp of 5): a stall inside a scene moves
  the whole script later against a voice that plays on.

So giving a scene several vblanks a step is right for the engine and wrong for the script: its timing depends on
the step being the room's.

**The change** (`scenetime=1`, the default; host/ovr/scenetime.c, through the port's override table). While an
event runs, and not in its skip run, the script steps at the room's own rate whatever the pictures do: steps are
not merged for the script, pictures are.

- A driver's call stands for the vblanks since its last call. For every `D_002BBE0C + 1` of them (2 in a
  30 pictures/s room) the script gets one pass with `D_002BBDFC` set to that step's time; the remainder (one
  vblank) is carried to the next call.
- The first pass is the game's driver. The others are catch-up passes: the moves and tweens step, the timed waits
  count down, and a VM whose wait ends runs on until it yields. A VM that is not in a timed wait is left for the
  next step's driver: it waits on the engine (a move's end, a load, a one-step yield) and the engine has not run in
  between. The driver's own start of a step (the messages from the game, the reaction table's reset, the camera
  tweens' tasks) is not repeated.
- The vblanks over the cap are given to the script as passes, at most 8 a step, the rest owed to the next steps (at
  most 120 vblanks): the music and the voices play on through a hitch, and the script is what starts the next line
  and the next cut. A stall with a disc read in it is a load and is dropped as before (the PS2's loads were clamped
  the same way, and there is nothing to keep in time with), as is one longer than 120 vblanks. The engine's own
  step stays clamped at the cap, so the animation and the camera still lose a hitch's time over it.
- A step in time is one pass with the game's own `D_002BBDFC`: the game's code, unchanged. So a scene at 30
  pictures/s, every scripted run (the count is off under a pad script) and the x86 host build (no override table)
  are as before.
- `scenetime=0`: the game's drivers as they are. `scenelog=1` prints each event's start and end and each voice
  clip the script plays, with their frames. The watchdog's line: `scenetime=1: 71 script passes in 37 steps of
  events (1.91 a step, the most 3; 121 vblanks); over the cap: 0 vblanks made up, 0 left out (a load)`.

The engine still takes the larger step: the animation, the camera and the effects move 3 to 5 vblanks a picture, as
in the field. What a scene looks like at 17 pictures/s is not changed by this; when things happen in it is.

**Checked on the host** (the ARM build under qemu; scratch `build/sc/` in the worktree). The route is the scene the
owner skipped: `tests/host/pads/dc_scene_en.txt` starts a new game and `KH1_HOST_GOTO=2,0,2` leaves the Dive for
Disney Castle, where the room's script plays Donald's walk (world 2 room 0, 71 s, four voice clips, music
throughout) and changes to the library (room 3) by itself. `KH1_HOST_SCENELOG=1` prints the frame of each voice
clip the script starts and the log has the room changes; a frame is a vblank of the clock here, which is also what
the sound driver plays against, so a mark's frame is its place against the audio. The run in time is the PS2's
timing. `KH1_HOST_VBPAT_FROM=4000` starts the late pattern 627 vblanks into the scene, after the room's load (under
a pattern from the boot the title and the load, which count steps, take longer and the comparison says nothing).

How late each mark is against the run in time, in vblanks (60 a second), fix off / on:

| vblanks a step | pictures/s it stands for | clip 0 (1,528) | clip 1 (2,208) | clip 2 (2,796) | clip 3 (4,008) | room change (4,252) |
| --- | --- | --- | --- | --- | --- | --- |
| 2 (in time) | 30 | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| 3 | 20 | 3 / 0 | 10 / 1 | 19 / 10 | 25 / 10 | 33 / 15 |
| 3, 4 | 17 | 3 / 3 | 12 / 2 | 30 / 12 | 43 / 11 | 54 / 16 |
| 5 | 12 | 10 / 5 | 20 / 0 | 37 / 22 | 45 / 20 | 66 / 31 |
| 2, 2, 2, 8 (a hitch of 3 vblanks over the cap every fourth step) | 17 | 252 / 10 | 450 / 16 | 620 / 16 | 960 / 14 | 988 / 18 |
| 8 (every step over the cap) | 7.5 | 556 / 20 | 980 / 20 | 1,360 / 48 | 2,100 / 52 | 2,232 / 72 |

- **In time the fix does nothing**: with and without it the marks are on the same frames, and a run with the chain
  walk and the GS worker (`KH1_HOST_VITALIKE=1 KH1_HOST_GSQ_CHECK=50`, 9,000 frames) gives 180 / 180 identical state
  and memory digests. A second pad script that goes on pressing CIRCLE through the scene gives the same frames too.
- **Late but under the cap** the scene was 0.5 to 1.1 s long by its end with the fix off (33 to 66 vblanks in 71 s)
  and is 0.25 to 0.5 s with it on. What is left is not the script's waits: it comes in steps of about 10 at two
  places (before clip 2 and at the room change), where the script waits on the engine (a move's or an animation's
  end is seen at a step's end, and the VM goes on at the next step's driver).
- **With vblanks over the cap** the scene ran 16 s late (a hitch every fourth step) and 37 s late (7.5 pictures/s)
  with the fix off: every vblank over the cap is lost to the script while the music plays on. With it on, 0.3 s
  and 1.2 s: 2,547 and 4,389 vblanks made up, 133 and 100 left out as loads.
- After the room change every late run is later again (39 to 234 more vblanks with the fix on, as many with it off): the
  library's load under a pattern, which counts steps. That is the test's, not the scene's: on the Vita a load takes
  the time it takes whatever the pattern.
- All ten late runs reach their last frame, rc 0. No picture of a late scene was compared with anything.

**Why those scenes were slow** (the owner's 0.7.0 log; means of the watchdog's 2 s windows, scratch
`build/sc/win.py`; a thread's ms are its CPU time from the `threads:` line).

The watched Destiny Islands scene, frames 8,820-11,200 (21 windows), 19.6 pictures/s, 51 ms a picture:

| thread | ms a picture | of 2,002 ms a window | what |
| --- | --- | --- | --- |
| game | 47.2 | 1,853 (93 %: **the limit**) | the DMA walks 20.5, the game's own code 30.2 (the `split:` line; no vblank wait at all) |
| GPU | 36.1 | 1,419 | recording 16.7, submit 19.9 |
| GS worker | 22.4 | 880 | |
| sound mix / ticks / out | 8.7 / 3.6 / 1.3 | 342 / 143 / 52 | 17-21 voices on |

The walks' 20.5 ms: renderer B's mesh sends 10.3 (6.1 of it VU1's P13 hand-off: 675 runs a picture, all from
cached entries), the map's grid P3 3.3 and P0 2.1, GIF 1.9, other VIF1 1.2, renderer B's program and header sends
1.1 and 0.65. The picture is 27,500 triangles in 886 draws: the island's whole map and its characters, the same
load as the field there. Nothing in it is small: the largest part, the game's own code at 30 ms a step, is over
90 % of a 30 pictures/s step by itself, and the rest is the walk and hand-over work that docs/road-to-30.md's steps
are about. **Nothing was cut here.**

The skip run after START, frames 11,285-11,545: 7.4 pictures/s with the game thread at 1,856 ms a window, 117 ms a
step of it the game's own code. A skip run's step is 128 vblanks of game time (display.c), so everything that
steps by time does 128 vblanks' work a step; which code takes the 117 ms was not separated (no profile in the log).
It lasted about 12 s on a black screen for 410 vblanks of game time.

The Disney Castle scenes, frames 11,608-12,289: not steadily slow. Between stalls the game thread is at 590 ms of a
window and the hooks are in time; the slowest frames are 172 to 709 ms, at each scene's start and each first use:

- shader programs made on first use: 276, 562 and 282 ms in three windows (the log's `Shader Compiler` lines are
  at the second),
- textures decoded on the GS worker: 125 and 341 ms (19 and 37 textures), with the game waiting for the worker
  93 to 1,342 ms a window,
- large uploads compared and kept on the game thread: 151 and 336 ms in the windows after each room change,
- CLUT readbacks: 110 to 130 ms a window of GPU waits while the 60 pictures/s still is up.

343 vblanks were dropped over the cap in these nine windows (5.7 s). With the fix the script is given those that
have no disc read in their step; the first-use stalls themselves are the cost to cut (made-ahead shader programs
would be the largest single one), and that is not small either.

**Checked in Vita3K** (VPK 0.7.92, `renderer=native fps=1 wide=1 pad=ux0:data/kh1/dc_scene_en.txt goto=2,0,2
scenelog=1 frames=9000`; vblanks after the room change to world 2 room 0; every run reaches its 9,000 frames with
0 bad DMA sends):

| run | clip 0 | clip 1 | clip 2 | clip 3 | room 2,3 |
| --- | --- | --- | --- | --- | --- |
| in time, `scenetime=0` | 1,534 | 2,214 | 2,802 | 4,014 | 4,262 |
| in time, `scenetime=1` (two runs) | 1,528 / 1,532 | 2,208 / 2,212 | 2,796 / 2,800 | 4,008 / 4,012 | 4,258 / 4,262 |
| `vbpat=2,2,2,8 vbpatfrom=4000`, `scenetime=1` | 1,540 | 2,224 | 2,812 | 4,022 | 4,746 |
| the same, `scenetime=0` | 1,780 | 2,658 | 3,416 | 4,968 | 5,478 |

- In time the fix changes nothing: one pass a step (the `scenetime=` line: 1.00 a step, the most 1), the marks
  within the 2 to 6 vblanks two runs of one configuration differ by, and the host's own numbers (1,528 / 2,208 /
  2,796 / 4,008).
- With the hitch pattern the fourth clip starts 8 vblanks late with the fix on and 954 (16 s) with it off; 2,754
  script passes in 1,750 steps.
- The room change of the pattern runs is not a measure here. On the Vita build the pattern's vblanks are not waited
  for (a step of 8 takes the time of one), so the count runs about three times faster than the sound's clock, and
  the script's last wait before the room change is for the voice clip's end, which is by that clock: 724 counted
  vblanks from clip 3 to the room change with the fix on, 510 with it off, 248 in time. The host has no clock of its
  own for the sound, so its pattern runs do not show this. Only the console, late by itself, shows the scene's
  length against the sound.
- One more run (in time, `scenetime=1`) never left the boot: 7 disc reads, no title, frames counting to 9,000 with
  no event ever started, so no script pass was made by the fix. The same package and configuration then ran twice
  to the end. Not explained; not seen in any other run of this branch or on the host.

**On the Vita** (2026-11-16, VPK 0.7.92 through `tools/vita/hw_run.sh`; the owner's config plus `skipscenes=0
goto=2,0,2 scenelog=1 gametime=2 frames=9000` and the pad script; 390 s a run, both to their 9,000 frames with 0 bad
DMA sends; vblanks after the room change to world 2 room 0):

| run | clip 0 | clip 1 | clip 2 | clip 3 | room 2,3 | the second room's clips |
| --- | --- | --- | --- | --- | --- | --- |
| `scenetime=1` | 1,554 | 2,203 | 2,796 | 3,988 | 4,240 | 4,879 / 5,011 |
| `scenetime=0` | 1,583 | 2,266 | 2,859 | 4,073 | 4,328 | 5,006 / 5,138 |
| the host in time | 1,528 | 2,208 | 2,796 | 4,008 | 4,252 | |

- The scene is only a little late on the console: 1.32 vblanks a hook in both runs, steps of 2 to 4 vblanks, and no
  vblank over the cap inside an event in either run (so nothing was made up).
- With the fix the scene reaches its room change 12 vblanks before the host's run in time; without it 88 vblanks
  (1.5 s) after the run with it, and 127 (2.1 s) by the second room's clips. 2,868 script passes in 2,483 steps of
  events, for 5,738 vblanks: two a pass exactly.
- The hitch pattern was not run on the console (the batch was kept to two runs), and no scene with vblanks over the
  cap was measured there: that case rests on the host's and Vita3K's pattern runs.
- These runs are of the branch before main was merged into it (one conflict in host/null/main.c, both lines kept);
  the merged tree was not rebuilt or run again.

Still owed, by hand, which no log shows: whether a scene at 17 pictures/s looks right with the script in time (lips against
the voice, a walk's end against its cut), on the Destiny Islands scene the owner watched.
