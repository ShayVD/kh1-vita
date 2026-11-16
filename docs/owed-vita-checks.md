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

**From the owner's 0.8.0 play run** (`build/hw/run-2026-11-16/kh1.log`: about 17 minutes of play from End of the
World to Traverse Town, all three defaults on):

- Step 1: `sound: core 3 refused (0x80028025), the sound on core 1 (the default; ...)`. Over the log's 254 sound
  lines, 253 report 0 short buffers; one reports 3, in the window of the room change into the First District at frame
  24,762 (a load). The sound kept up under real play with the default. The comparison with `sndcore=-1` is not in
  that log.
- Steps 3 and 6: the owner reported nothing visibly broken, but was not looking for these faults (the triage's words).

**Vita3K** (VPK 0.8.180, this branch's runs; `build/v3k/0.8.180-*` in the worktree): see below.

**What only the console can show.** A race of `framewait=0` (a texture, palette or model from the wrong frame, one
wrong picture), the GPU's rounding in `regmap`'s direct reads, and the decal fans: Vita3K drew natp23eye's fans
right where the console drew them wrong (di-decal-lift.md "Not known"), so no emulator picture can clear step 6.
Pictures/s and the threads' ms are the console's only.

## Vita3K (VPK 0.8.180)

VITA3K_RESULTS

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
Every run is the owner's config plus `renderer=native fps=1 wide=1 skipscenes=0` and:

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
