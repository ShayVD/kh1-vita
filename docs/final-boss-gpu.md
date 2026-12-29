# World 16, the final boss and the ending: what the GPU is full of (#334)

2026-12-26. An investigation; nothing in the port changed.

The owner's final-boss run on 0.8.282 drops to 15-20 pictures/s in several stretches of 2-6 s. This note names what
the GPU draws there, what develop has removed since, and what is left.

## Result

- **Rooms 36, 37 and 38: it is the explosion of the room's core.** The slow stretch starts when the core blows up and
  ends when the room is left. Counted in room 36, a picture has **10.4 million blended pixels**, 40 times the 3D
  target. One smoke texture (128 x 128) makes 8.6 million of them, in about 125 quads. Rooms 37 and 38 were not
  counted; their logs show the same number of effect strips and the same course.
- **The GPU is full, the threads are not.** Every picture is submitted with the one before still drawing. The GPU
  thread's own work is 15-18 ms a picture, less than in the same rooms at 30 pictures/s.
- **Submit is 51-53 ms a picture, not 27.** The issue divided by recorded frames, and in these windows two are
  recorded for each picture. Of it, 41-44 ms is one wait for a CLUT readback: a symptom of the full GPU, not a cost of
  its own.
- **The first two stretches are not in room 33.** They are in rooms 36 and 37; the issue names the room entered next.
- **Room 32, the ending, is only half explained.** Its flash of light has 4.1 million blended pixels, about 20 of the
  50 ms a picture. Its shots with a blurred background draw nine full-screen layers at twice the smoke's price a pixel
  or more.
- **Develop has removed the wait and the CPU writes, not the pixels.** By calculation the explosion would still run at
  about 16 pictures/s today. This is not measured on the console.

## Sources

| Name here | Build | Where | What |
|---|---|---|---|
| log | 0.8.282 | console | `hw-logs/endgame-20261124/kh1.log`: all times and pictures/s below |
| prices | 0.8.310, 0.8.312 | console | `hw-0.8.310/s3`, `hw-0.8.312/st-1`, `st-2`, `st-join0` (`gputime=1 passinfo=1`), 340 windows |
| counts | develop c4539799 + diagnostics | Vita3K, **counts only** | save slot 4, `goto=16,36,67`, then `16,32,62` |

The logs are in `runtime/`, outside Git. The counting build adds two diagnostics that are not in the port: `gsfill=`
on the Vita with the area of each triangle inside the target, and `killat=`, which gives the enemies the game's own
death event, because no pad script wins this fight. The explosion after it is the game's.

## Which stretches

| Frames | Room | Pictures/s | On screen | Limit |
|---|---|---|---|---|
| 49,240-49,602 | 36 | 16.5 | the core explodes, then the closing event | GPU |
| 57,506-57,830 | 37 | 16.5 | the same, by its counts | GPU |
| 64,331-64,713 | 38 | 16.0 | the same, by its counts | GPU |
| 79,530-79,889 | 32 | 19.5-27 | the ending event's flash of light | GPU |
| 76,045-76,405 and 77,845-78,089 | 32 | 23-28 | shots with a blurred background | GPU |
| 60,859-61,209 | 33 | 21-23 | the fight | GPU, not counted |
| 51,749-51,989, 59,540-60,859, 71,897-73,693 | 33 | 23-28 | the fight | the CPU threads (game and GS worker 25-36 ms) |

The explosion starts 150-250 frames before the closing event. In Vita3K the fill rises from 1.8 to 8.5 million pixels
within 120 frames, stays at 10.3-10.5 million, and stops with the room change 150 frames after the event's start.

## The costs, a picture (0.8.282, console)

| | 36, end | 37, end | 38, end | 36, play | 37, play | 38, play | 32, flash |
|---|---|---|---|---|---|---|---|
| frames | 49,478-49,596 | 57,625-57,745 | 64,570-64,687 | 47,600-49,118 | 55,000-57,300 | 62,700-64,200 | 79,769-79,889 |
| pictures/s | 16.5 | 16.5 | 16.0 | 30.0 | 30.0 | 29.7 | 19.5-20.4 |
| submitted with the one before still drawing | 100 % | 100 % | 100 % | 7 % | 2 % | 20 % | 100 % |
| GPU thread, CPU ms | 14.7 | 17.4 | 17.9 | 20.5 | 19.6 | 23.4 | ~19 |
| recording, ms | 6.6 | 8.3 | 9.7 | 5.9 | 5.7 | 7.8 | 10.7 |
| submit, ms | 52.5 | 51.2 | 52.6 | 9.7 | 8.7 | 11.6 | 38-41 |
| **of it waiting for the GPU** | **44.3** | **41.0** | **43.1** | 0.5 | 0.07 | 1.0 | 30-33 |
| draws | 78 | 101 | 114 | 145 | 110 | 143 | ~150 in the 3D target |
| triangles | 5,258 | 9,938 | 12,290 | 8,829 | 10,119 | 17,683 | ~20,700 |
| effect strips (`pppquad`) | 259-286 | 277-283 | 268-322 | 17-189 | 2-136 | 9-212 | 104-149 |

The explosion's windows have fewer draws than the same room's play, and in rooms 36 and 38 fewer triangles too. Only
the effect strips go up.

## The explosion's pixels (develop, room 36)

A picture in frames 5,160-5,220 of the counting run, 10.7 million pixels in the 3D target:

| What | Blend | Pixels | Triangles |
|---|---|---|---|
| **smoke, texture at 3940** | **subtracts** | **5.28 M** | 119 |
| **the same texture** | **adds** | **2.77 M** | 112 |
| the same texture | over | 0.55 M | 18 |
| the other effects, the models, the HUD | mostly adds | 1.6 M | |
| the previous picture laid over this one, alpha 115 of 128 | over | 0.25 M | 2 |
| the clear | opaque | 0.25 M | |

- **The price fits.** A 3D scene costs 0.7 ms plus 4.95 ms a million blended pixels (fitted on the 124 windows with no
  native draws, up to 1.3 M pixels). The smoke is then ~43 ms, the rest of the 3D target ~12, the display copy,
  present, captures and off-screen passes ~6.5. That gives ~61 ms; the log's period is 60.7 ms. It is a calculation
  far beyond the fitted range, but the pixel count was made after the estimate and met it.
- **Trimming would not help.** Only 4-5 % of the samples are transparent. Another 14 % are hidden by later layers.
- **The shader is already the short one.** By the code, the palette is read by the hardware and the blend is the GPU's
  own; the counts show no discard in these draws.
- **Fine detail in it is hardly visible.** While it burns, the game lays the previous picture over the new one with
  alpha 115 of 128, so about a tenth of a new picture shows.

## Room 32

**The flash** (4.1 M blended pixels): one light texture that adds makes 2.1 M in 465 triangles; a third of its samples
change nothing. At the price above all of it is ~20 ms, with the other passes ~27 of the ~50 ms the log shows. The
remaining ~20 ms are not named. These counters do not see the pixels of the native draws (about 44 a picture).

**The blurred background** (2.2 M): nine full-screen sprites of a 256 x 192 copy, as in the pause menu
([gpu-fill-2.md](gpu-fill-2.md)). These windows cost 10-14 ms a million pixels with everything in the 3D target
counted, against 5 for the smoke; the shots were matched by their time after the room change. In the first shot the
copy is read as CT24, and `kh1_shader_fast` gives such draws the long exact shader. In the second it is read as CT32,
which does not have that problem, and is just as slow. So the shader is at most part of the answer.

## What develop removed, and what is left

| | 0.8.282 | develop (counts) |
|---|---|---|
| Wait for the CLUT readback | 41-44 ms, once a picture | **gone**: 0 waits, 1,154 readbacks a window from the GPU's buffer (`rbgpu`) |
| CPU writes into targets | 1.2 ms | **gone**: 0 blocks, all drawn from a kept copy (`pendkeep`) |
| Effect strips in the explosion | 259-286 | 294-312: **the same or more** |
| Blended pixels in the explosion | not counted | **10.4 M: left** |

The GPU stays as full as before, so the wait should only move to another place. No commit since 0.8.282 was found that
draws fewer effect pixels.

## The stock counters mislead here

For one and the same scene the explosion has 10.4 M blended pixels, `fillstat=1` says 55-68 M and `passinfo=1` 3 M.
`fillstat` counts each primitive's box, also outside the screen. `passinfo` counts one box a draw, so quads joined in
one draw count once. The waterfall's pixel numbers in [waterfall-fill.md](waterfall-fill.md) are `fillstat`'s.

## Worth fixing

| Proposal | Gain | How sure |
|---|---|---|
| Draw long runs of adding or subtracting effect quads at half size, then lay them over the scene once | explosion: ~28 of 61 ms, so 16 to 28-30 pictures/s. Flash: ~6 of 50 ms | Sure of the cost. The gain is calculated. The waterfall's half-size test was withdrawn because its views differed |
| Find why the full-screen blur layers cost twice the price; then the short shader or fewer passes | 10-15 ms of 35-43 if they cost what the smoke does: 23-28 to 30 pictures/s | Sure of the cost, not of the cause |
| `fillstat`: count each triangle's area inside the target | none by itself; right numbers for #434's events and the waterfall | Sure; written as a diagnostic |

Adding and subtracting layers can be summed first and applied once with the same result but for rounding, which is why
they suit a half-size target. `rscale=0.75` would give ~26 pictures/s by the same calculation, but makes the whole
picture softer and is set at boot.

Not looked into: whether the smoke that subtracts falls on pixels that are already black. If much of it does, some of
the 5.3 M pixels change nothing.

## Owed on the console

1. **Room 32**, needs no player, only a pad script that loads the save: `saveslot=4 goto=16,32,62 awake=1 gputime=1
   passinfo=1 frames=7400`, then the same with `skipblend=1`. In Vita3K the room was entered from room 33; straight
   from the save is not tried. Read the windows 200-560, 2,000-2,250 and 3,690-4,050 frames after the room change.
2. **The explosion**, needs the counting build's `killat=3400,20,5300` or a player who wins the fight: `saveslot=4
   goto=16,36,67 awake=1 gputime=1`, as it is, with `skipblend=1` (the most any fix can give) and with `rscale=0.75`.
   Read the last 390 frames before the change to room 33: pictures/s and the 3D target's ms.
