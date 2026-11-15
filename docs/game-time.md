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

