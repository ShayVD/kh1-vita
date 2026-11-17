# The owed Vita checks of road steps 1, 3 and 6, in one batch (2026-11-16, VPK 0.8.180)

Ticket 8 of the triage of the owner's 0.8.0 play run (`docs/vita-run-2026-11-16.md`, branch `feat/run-triage`). Three merged steps of
[road-to-30.md](road-to-30.md) left console checks undone:

| step | default | its doc's owed section | what was owed |
| --- | --- | --- | --- |
| 1 | `sndcore=1` (the sound's threads on core 1) | [sndcore-default.md](sndcore-default.md) "Vita runs: owed" | the default against `sndcore=-1` in Traverse Town (2 runs each), Destiny Islands and a fight: pictures/s, the threads, short buffers |
| 3 | `framewait=0`, `regmap=1` | [first-district-gpu.md](first-district-gpu.md) "Vita runs still owed" | `shot=` pictures with the defaults and with `regmap=0` compared by `ppmcmp.py`; play by eye; a second run of each setting and Destiny Islands; `gputime=1` |
| 6 | `natp23eye=0` (decal fans near the camera through the GS path) | [di-decal-lift.md](di-decal-lift.md), the last section | the decal route on a build with the default (0.7.51 / 0.7.53 never ran on the console) |

This note says what the host, Vita3K and the logs already on the Mac settle, and turns the rest into one batch on
one VPK built from current main. The batch is [tools/vita/owed_checks.sh](../tools/vita/owed_checks.sh); its tables
come from [tools/vita/runstat.py](../tools/vita/runstat.py) and its picture comparisons from
[tools/vita/ppmcmp.py](../tools/vita/ppmcmp.py) (first-district-gpu's `build/ff/ffstat.py` and `ppmcmp.py`,
moved into the tree, with the sound's lines added and an `--over N` count).

## A correction first: step 3's console numbers are Destiny Islands, not the First District

first-district-gpu.md's four console runs (VPK 0.7.33, `build/hw/0.7.33-tt-*` in the main checkout) used
`tt_vita.txt` without `goto=3,0,0`. That pad loads the card's newest save, which is Destiny Islands' Seaside Shack
(pr99-review-fixes.md "The route"). Their logs confirm it: `room change 3 at frame 2535: world 1 room 1`, then
`frame 4285: world 1 room 0`, and no world 3. The rows the doc calls "First District 4,450-5,700", "the save's
room", "the pause menu" and "the busier view" are the island's walk, the shack, the pause menu on the island and the
island's horizon. So **"25.8 -> 28.2 pictures/s in the First District" was measured on the island**, and the A/B
of `framewait` and `regmap` in Traverse Town has never been run on the console. road-to-30.md's step-3 row and the
triage note repeat the figure. This batch runs Traverse Town with `goto=3,0,0`.

What the console has shown of the First District with these defaults is pr99-review-fixes.md's runs (0.7.110 and
0.7.112, `goto=3,0,0`, defaults only): 28.8-28.9 pictures/s over 3,200-4,450, 23.8 over 4,650-5,400, 27.3-27.4 over
5,400-6,950, and the First District's `shot=` pictures whole. There is no "off" run to compare those with.

## What is settled without the console

**From the owner's 0.8.0 play run** (`build/hw/run-2026-11-16/kh1.log`: about 8.5 minutes of play (512 s of watchdog time, 29,367 frames) from End of the
World to Traverse Town, all three defaults on):

- Step 1: `sound: core 3 refused (0x80028025), the sound on core 1 (the default; ...)`. Over the log's 254 sound
  lines, 253 report 0 short buffers; one reports 3, in the window of the room change into the First District at frame
  24,762 (a load). The sound kept up under real play with the default. The comparison with `sndcore=-1` is not in
  that log.
- Steps 3 and 6: the owner reported nothing visibly broken, but was not looking for these faults (the triage's words).

**Vita3K** (VPK 0.8.180): the switches are on and harmless there, the pairs' pictures differ only where two equal
runs do, and the sound takes core 1 with 0 short buffers. It cannot judge any of the three faults (below).

**What only the console can show.** A race of `framewait=0` (a texture, palette or model from the wrong frame, one
wrong picture), the GPU's rounding in `regmap`'s direct reads, and the decal fans: Vita3K drew natp23eye's fans
right where the console drew them wrong (di-decal-lift.md "Not known"), so no emulator picture can clear step 6.
Pictures/s and the threads' ms are the console's only.

## Vita3K (VPK 0.8.180)

Twelve runs of VPK 0.8.180, logs and pictures in `build/v3k/0.8.180-*` of the worktree (out of git).

**`shot=` gives nothing in Vita3K.** Every `vgl-shot-*.ppm` it wrote (display and 3D target, 48 files over six
runs) is all zeros: the emulator does not give the GPU's memory back to the CPU. Their "identical" comparisons say
nothing. The pictures below are window captures taken 3 s into each `hold=` frame (the game thread stops 8 s there),
compared with the title bar and the fps counter masked; 1920 x 1144 each.

**Traverse Town** (`tt_vita.txt goto=3,0,0 frames=7000`, holds at 4,800 (the First District by the café), 5,900 and
6,960 (a room off the district); Vita3K's card loads End of the World, the jump lands at frame 2,838-2,839):

| against the defaults' first run | 4,800 | 5,900 | 6,960 |
| --- | --- | --- | --- |
| the defaults again | identical | 91,112 pixels (the room's load landed one frame later) | identical |
| `regmap=0` | identical | the same 91,112 as the second default run (the same one-frame-later load); identical to that run | identical |
| `framewait=1` | 12,722 pixels in the district's top-right quarter, 460 over 32 levels: the same picture by eye, the moving NPC and lamp's phase | identical | identical |

So the pairs differ only where two runs of the same setting also differ (the load's frame, a moving part's phase).
`regmap=0` against the defaults is identical in all three; Vita3K's sampling of a copy and of the shader's own
window is the same here, so it cannot show the GPU rounding first-district-gpu.md expects on the console. Every run
reached `7000 frames: stop` with 0 bad DMA sends and no draw skipped. `regmap=1` bound 1,740 clamp windows and 360
tiles a window from 89 copies (5.6 MiB of 8), 0 without room; `framewait=0` submitted 1-3 of 60 frames with the
frame before still drawing (Vita3K's GPU is not the console's: the console's 0.7.33 runs had 40-44). Sound: core 1
taken, 376-377 buffers a window, 0 short, in all runs. Vita3K's thread clocks read 0 and its pictures/s are its
JIT's (27-30 in the district): neither is read here.

**The decal route** (`di_decal_vita.txt goto=1,0,1`, holds at 3,300, 3,900, 4,500; `natp23eye=0` against `=1`):
from Vita3K's card the jump to Destiny Islands plays the island's story scene on the beach (the bridge, the wet
sand, then Riku by the waterfall), not the console's walk to the ledge. Both settings draw it whole. With
`natp23eye=1` 60 batches a window are drawn natively with a vertex behind the eye (360 vertices); with the default
the same 60 are handed back to the GS path. The pictures: 3,300 differs in 216 pixels by at most 2 levels, 3,900 (the
beach and the bridge) in 42,884 by at most 4, 4,500 in 177,296 (11,260 over 32) in the waterfall and the sea, which
move. As di-decal-lift.md found, Vita3K draws natp23eye's fans right; only the console's pictures can close step 6.

Also learned: `frames=` stops the game (`N frames: stop`) but Vita3K stays open, so a runner that waits for the
emulator to exit holds the shared Vita3K lock until its timeout (the side-session note `vita3k-runs-idle-after-stop.md`).

## On the Vita (2026-11-16/17, VPK 0.8.180)

The batch ran on the console from the Mac (`owed_checks.sh`, logs in the main checkout's `build/hw/0.8.180-*`). Each
run installed and checked 0.8.180's eboot.bin (SHA-1 `fe30a568…`) itself. Every run reached its `frames=` stop with
0 bad DMA sends, and every Traverse Town run logged `kh1-skip: frame 5700: event skipped` (the route played to its
end; docs/tt-route-skipscenes.md). The owner's `config.txt` was put back after each run.

**Step 6, decals (`dd-def`)**: the 20 pictures of the ledge by the Seaside Shack's upper door, the bridge and the wet
sand are whole. There is no white triangle and no pale wedge, at 4,658, 5,708 and 5,858 (the frames where 0.7.50's
`natp23eye=1` drew them) or anywhere else. The planned pixel count against 0.7.50's pictures does not apply: the
route now plays a few frames apart from 0.7.50's (Sora's pose, the camera and the sea differ in every picture), and
`report` finds 54,000-297,000 pixels different against **both** of 0.7.50's runs, nearly the same against each. So the
check was made by eye, picture by picture: **step 6 is closed**.

**Step 3, pictures (`tt-def-1`, `tt-regmap0`, `tt-def-2`)**: `regmap=0` against the defaults is **identical**, pixel
for pixel, in all four pictures (the pause menu at 5,901 and the First District at 6,960, the display and the 3D
target). The two default runs are identical at the pause menu; at the First District they landed a frame apart (6,960
and 6,961) and differ in 72,271 pixels, only 30 of them by more than 32 levels (things that move). So `regmap=1` draws
exactly what `regmap=0` draws.

**Pictures/s, Traverse Town (`tt_vita.txt goto=3,0,0`)**, means over 2 s windows; the shots' windows are left out:

| stretch | defaults (2 runs) | `framewait=1 regmap=0` (2 runs) | `regmap=0` (1 run) | `sndcore=-1` (2 runs) |
| --- | --- | --- | --- | --- |
| First District 3,200-4,450 | 28.8 / 28.9 | 28.3 / 28.3 | 28.4 | 28.2 / 28.2 |
| First District 4,450-5,700 | 22.6 / 22.7 | 20.2 / 20.1 | 22.8 | 22.6 / 22.6 |
| the busier view 6,560-6,950 | 28.4 / 28.4 | 28.2 / 28.2 | 28.2 | 27.7 / 27.7 |

The repeat runs agree to 0.1. In the First District's heavier stretch (4,450-5,700) step 3 is worth **+2.5
pictures/s (20.15 → 22.65, +12 %)**, all of it from `framewait=0`: `regmap=0` alone stays at 22.8. With both off,
the GPU thread waits 555 ms in every 2 s window at the frame's start; with the defaults, 2-3 ms. In the lighter
stretch the pair is worth +0.55, most of it from `regmap` (`regmap=0` alone: 28.4). The pause menu gets 0-3 windows a
run, too few to count, so it is left out.

**Step 1, sound**: in every run, of either setting, every window played 376 buffers with **0 short**. `sndcore=1`
against `sndcore=-1`: +0.65 in the First District's lighter stretch, the same in the heavier one, +0.7 in the busier
view. With the sound floating, the GS worker waits 391-408 ms a window for the GPU thread, against 48-54 ms with the
defaults. The default stays.

**Destiny Islands (`distart=1 frames=12000`, no pad), one run each**:

| stretch | defaults | `framewait=1 regmap=0` | `sndcore=-1` |
| --- | --- | --- | --- |
| 4,500-5,000 (5 windows, loads) | 21.4 | 22.1 | 24.8 |
| 4,000-12,000 | 28.9 | 29.3 | 29.4 |
| 6,000-12,000 | 29.9 | 29.9 | 29.9 |

On the island the frame is already held at 30 pictures/s, and none of the settings changes that. The short 4,500-5,000
stretch (loads) has one run each and swings by 3; it decides nothing. 0 short buffers in every window.

**The Second District's fight (`tt2_vita.txt goto=3,1,0`, frames 4,200-6,600, 20 windows a run)**: the defaults 29.5
pictures/s, `sndcore=-1` 28.6, so **+0.9 for `sndcore=1`**, with 0 short buffers either way. With the sound floating,
the GS worker waits 484 ms a window for the GPU thread, against 200 ms with the defaults.

**`gputime=1` (Traverse Town, one run each; the timing costs ~0.3-0.8 pictures/s against the runs above)**. Means of the
GPU's busy ms a 2 s window, by target kind:

| stretch | run | pictures/s | display | 3D target | slot capture | off-screen | ? |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 3,200-4,450 | defaults | 28.6 | 94 | 1,025 | 74 | 98 | 220 |
| | both off | 27.9 | 94 | 1,045 | 78 | 99 | 205 |
| | both off, `hoist=0` | 28.3 | 92 | 1,094 | 53 | 84 | 222 |
| 4,450-5,700 | defaults | 21.8 | 71 | 1,181 | 80 | 80 | 313 |
| | both off | 20.3 | 68 | 1,169 | 86 | 80 | 227 |
| | both off, `hoist=0` | 20.4 | 67 | 1,238 | 66 | 66 | 263 |

The 3D target is 70-75 % of the GPU's busy time in the First District, and step 3 does not change it (1,181 against
1,169 ms in the heavier stretch): its gain is the GPU thread no longer waiting at the frame's start, not less GPU work.
`hoist=0` (one more split of the 3D scene) adds about 50-70 ms of 3D target a window, takes 20 ms off the slot
captures, and leaves pictures/s where it was (20.4 against 20.3). So the split costs the GPU little, and nothing on the
screen.

**All 16 runs**: each installed and checked 0.8.180's eboot.bin, reached its `frames=` stop with 0 bad DMA sends,
and left the owner's `config.txt` as it was (both of the batch's closing compares). Other sessions' runs took the
Vita between some of these runs (the kit's lock is per run); that cost time, not results.

## The batch (the owner's turn)

**The VPK**: `build/VPK/KH-Vita-0.8.180.vpk` in the main checkout, built from main at `363cdf24` (#108), decomp
`bf2bf0cd`, vitaGL fork `2b5f738`. All three defaults are on in it (`sndcore=1`, `framewait=0`, `regmap=1`,
`natp23eye=0`); nothing in it is new.

**Run it** after installing that VPK, from the repository's root on the Mac, with the Vita on the Wi-Fi and
vitacompanion running (each run puts the owner's `config.txt` aside, writes the run's, launches, stops at `frames=`,
fetches the log and pictures, and puts `config.txt` back; the batch ends by comparing it with the copy taken first):

```bash
tools/vita/owed_checks.sh pictures 192.168.1.4
tools/vita/owed_checks.sh speed 192.168.1.4
tools/vita/owed_checks.sh gputime 192.168.1.4
```

`pictures` comes first and is the one that clears correctness; `speed` and `gputime` can wait for another turn.
Every run is the owner's config plus `renderer=native fps=1 wide=1` (and, for a pad run, the `skipscenes=1` that `tools/vita/hw.game` adds: docs/tt-route-skipscenes.md) and:

| part | run | pad | lines | for |
| --- | --- | --- | --- | --- |
| pictures (~30 min) | `dd-def` | `di_decal_vita.txt` | `frames=9300 goto=1,0,1 shot=3007,150,20` | step 6: 20 pictures of the ledge and the beach with `natp23eye=0`, compared with 0.7.50's `natp23eye=0` (whole) and `=1` (the triangle, the wedge) pictures at the same frames |
| | `tt-def-1` | `tt_vita.txt` | `frames=7000 goto=3,0,0 shot=5900,1060,2` | steps 1 and 3, defaults; pictures of the pause menu (5,900) and the First District (6,960) |
| | `tt-regmap0` | `tt_vita.txt` | the same + `regmap=0` | step 3: `regmap`'s pictures |
| | `tt-def-2` | `tt_vita.txt` | the same as `tt-def-1` | the floor: two equal runs' pictures and pictures/s |
| speed (~65 min) | `tt-off-1`, `tt-off-2` | `tt_vita.txt` | `frames=7000 goto=3,0,0 framewait=1 regmap=0` | step 3: both off, in the real First District |
| | `tt-snd-1`, `tt-snd-2` | `tt_vita.txt` | `frames=7000 goto=3,0,0 sndcore=-1` | step 1: the sound floating |
| | `di-def`, `di-off`, `di-snd` | none | `distart=1 frames=12000`, + `framewait=1 regmap=0`, + `sndcore=-1` | steps 1 and 3 on Destiny Islands |
| | `fight-def`, `fight-snd` | `tt2_vita.txt` | `frames=6800 goto=3,1,0`, + `sndcore=-1` | step 1: the Second District's fight |
| gputime (~22 min, optional) | `gt-def`, `gt-off`, `gt-hoist0` | `tt_vita.txt` | `frames=7000 goto=3,0,0 gputime=1`, + `framewait=1 regmap=0`, + `hoist=0` | step 3's "Left": the GPU's ms by target kind and the price of one more split of the 3D scene |

Sixteen runs where the three docs asked for about thirty: the defaults' runs serve all three steps, the pictures
ride on the defaults' timing runs (`runstat.py` leaves out the windows a `shot=` stalls), and `framewait=1` alone is
dropped (it was measured, on the island, at 0.7.33; the question left is the pair in Traverse Town).

**By eye** (any play session on 0.8.180 with the defaults, the owner's own config): Traverse Town (the First and
Second Districts, a door, the pause menu), Destiny Islands (the ledge by the Seaside Shack's upper door, the bridge,
the wet sand along the water), a fight. Look for one picture with something from the wrong place or frame (a
texture on the wrong model, a flash of the previous room, a character in last frame's pose), and for white or pale
triangles, wedges or smeared streaks on the ground on Destiny Islands. If a frame looks wrong, `framewait=1` is the
switch to try; for the ground, `natp23eye=1` brings 0.7.50's faults back for comparison.

**By eye, scripted (2026-11-17, 0.8.240, #146):** a Vita run on main e16fb238 took `shot=` pictures at every
place above. The results are in the #146 comment. The pictures are kept out of Git, in the checking worktree's
`build/hw/0.8.240-146/`.

| Place | Route (config after the pad) | Result |
|---|---|---|
| First District | `tt_vita.txt goto=3,0,0`, frames 2,851-4,651 and 5,603-6,903 | OK |
| Second District, a fight | `tt2_vita.txt goto=3,1,0`, 3,001-6,001 | **#149**: the plaza floor is a navy void, Sora has no shadow, and no Heartless are seen. The same on 0.8.210 and with `natmap=0` |
| A door (the Seaside Shack to the island) | `beach_vita.txt`, 2,901-3,125 and 3,384-3,456 | OK: a clean fade to black |
| Field menu (Items, Equipment, Status) | `synth_vita.txt goto=3,11,52` | OK |
| DI ledge, bridge, wet sand | `di_decal_vita.txt goto=1,0,1 shot=3007,150,20` | OK: matches 0.8.180-dd-def picture for picture, with no pale triangles |
| #142 clamped textures (room 11, the synthesis menu) | `synth_vita.txt`, 3,601-10,601 | OK |
| #128 synthesis list names | `synth_vita.txt`, 10,101 | OK |

Still open: a fight on visible ground, which depends on #149. `tt_vita.txt`'s START at 5,700 skips the arrival event
(skipscenes=1), so it never opens the menu; take the menu from `synth_vita.txt`.

**Then** `tools/vita/owed_checks.sh report` prints every table and comparison; the logs are in `build/hw/0.8.180-*`.

### What each result decides

- **Step 1**: the default stays if, in every stretch, `sndcore=1` has no more short buffers than `sndcore=-1` and
  pictures/s is not lower (sndcore-default.md's rule). The 0.6.0-era gain (+0.7 / +1.0) should show again in
  Traverse Town.
- **Step 3**: `tt-def-1` against `tt-regmap0` within what `tt-def-1` against `tt-def-2` differs, or only on the seams
  of tiles (first-district-gpu.md's 495 host pixels, one step of 255 on the GPU's rounding), keeps `regmap=1`; a
  wrong texel block is a fault. Pictures/s of the defaults against both off in the First District gives the step's
  real gain there (the 25.8 -> 28.2 so far is the island's).
- **Step 6**: `dd-def`'s 20 pictures within a few pixels of 0.7.50's `natp23eye=0` run, and none over 32 levels in
  the triangle's and the wedge's places, closes the step. (`ppmcmp.py --over 32` gives di-decal-lift.md's counts for
  0.7.50's two runs exactly: 3,072 / 3,487 / 2,391 at 4,658 / 5,708 / 5,858.)
