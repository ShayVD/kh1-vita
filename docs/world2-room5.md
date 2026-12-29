# World 2 room 5 (Disney Castle's hangar): the GPU thread's costs (#438)

2026-12-26. An investigation; nothing in the port changed.

The owner's 0.8.303 play log shows 26-28 pictures/s in this room with the GPU thread at 91-95 %. This note names what
the thread did there, what develop has removed since, and what is left.

## Result

- **It is one shot.** The slow windows all draw the last shot of the room's event: the Gummi Ship drops through the
  launch shaft and the camera, below it, looks back up the shaft. About 71 of the room's 96 map cells are in view,
  against 13-30 in the event's other shots. The rest of the event holds 30 pictures/s on the same console.
- **The thread is short of CPU time, it does not wait for the GPU.** In the six slow windows: 0 ms in 0 waits, 0 frames
  submitted with the one before still drawing, 37.1 ms of work a picture.
- **The shot is slow through count, not through a dearer path.** Against room 4 of the same log it has 1.5 times
  the 3D draws, 1.7 times the map ops, 4.7 times the model parts and 800 effect primitives instead of 8, and each costs
  about what it costs elsewhere.
- **The log shows it for 12 seconds because a cutscene skip stood still there.** The skip run waited for a sound (script
  library 409) from about frame 11,786 to 12,446. When the event is played to its end, the shot is on screen for about
  220 vblanks (3.7 s), seen and counted in Vita3K on develop.
- **Develop has not removed this shot's cost.** Its counts there are as high as on 0.8.303, and one cost that develop
  removed in other scenes, CPU writes into the off-screen targets, is still paid here.

## Sources

| Name here | Build | Where | What |
|---|---|---|---|
| last shot | 0.8.303 (develop 08aa3eff) | console | `hw-0.8.303/play-2158/kh1.log`, windows 11,905-12,508 |
| event | 0.8.303 | console | same log, the event before START |
| dc room 4 | 0.8.303 | console | same log, 30 pictures/s |
| hangar | 0.8.300 (1e666b2e) | console | `hw-1e666b2e/hangar/kh1.log` |
| tt, di3 | 0.8.312 (develop b693bb0a) | console | `hw-0.8.312/tt-2`, `hw-0.8.312/di3` |
| develop | b693bb0a | Vita3K, **counts only** | the event played to its end from `goto=2,5,6` |

The logs are in `runtime/`, outside Git. All times are the console's.

## The costs, a picture

Milliseconds a submitted picture, counts in brackets.

| | last shot | event | dc room 4 | tt 0.8.312 | di3 0.8.312 |
|---|---|---|---|---|---|
| pictures/s | 27.5 | 30.2 | 31.7 | 28.9 | 29.4 |
| GPU thread, CPU time | 33.6 | 18.4 | 18.9 | 21.2 | 18.6 |
| recording + submit | **37.1** | 15.1 | 16.5 | 18.7 | 16.2 |
| **recording** | **16.5** | 7.1 | 6.5 | 7.5 | 6.5 |
| map ops | 6.06 (153) | 3.83 (104) | 3.48 (92) | 2.85 (63) | 1.93 (56) |
| model parts (natobj ops) | 2.41 (85) | 0.67 (27) | 0.52 (18) | 1.04 (47) | 1.00 (43) |
| effect primitives | 3.0 (804) | 0.31 (14) | 0.47 (8) | 0.89 (149) | 1.09 (57) |
| **submit** | **20.6** | 8.0 | 10.0 | 11.2 | 9.6 |
| draws (3D draws) | 10.5 (268) | 4.2 (142) | 6.2 (173) | 4.4 (128) | 4.3 (187) |
| scenes, begin and end | 5.9 (16) | 2.3 | 1.7 | 3.1 | 2.7 |
| of it, CPU writes into targets | 2.35 | 0-0.4 | - | 0.56 | 0.57 |
| calls from the commands | 1.7 | 0.7 | 0.6 | 0.7 | 0.65 |
| transfers | 1.0 | 0.7 | 0.65 | 1.65 | 1.6 |

Unit costs: 39.6 us a map op (35-45 in the other runs), 28 us a model part (22-27), 39 us a 3D draw (23-34, so
somewhat dearer here), about 400 us a scene (375-460).

The top costs of the shot are therefore the draws' submission (10.5 ms), the map's recording (6.1), the scenes (5.9, of
them 2.35 of CPU writes), the effects' primitives (3.0) and the model parts' recording (2.4).

### The CPU writes: three partial blocks send 200 to the CPU

`pendkeep=1` draws a target's pending upload blocks from a kept copy on the GPU. `pend_keep_target` in
`host/vita/vitagl.c` gives the whole target back to the CPU path when one of its blocks is not whole or lies outside.
In this shot that happens once a picture (`55 with a block not whole or outside` in 55 pictures). About 3 blocks a
picture are partial (53,146 written, 52,981 whole), and all of the off-screen target's ~198 go through the CPU: 131 ms
of a 2 s window. Windows of the same log with no such flush spend 0 ms.

Develop still does this: 59 flushes in 60 pictures and 226 blocks a picture in the same shot (Vita3K, a count), and
60 in 60 pictures in di3 on the 0.8.312 console, 34-58 ms a window. Which upload leaves the partial blocks is not traced.

## What develop removed, and what is left

| | 0.8.303 | now |
|---|---|---|
| Recording on the GPU thread | yes | **Still yes on this console.** The 0.8.305-0.8.312 logs say `the fourth core refused a thread, recthread=0`. Moving it to core 3 needs the CapUnlocker plugin |
| CPU writes into targets | 2.35 ms in this shot | gone in the storm event (2.72 to 0 ms, console), **left here** (see above) |
| Waits and transfers for uploads | 0 waits in this shot | the storm event's transfers fell from 9.35 to 1.9 ms; nothing to gain here |
| Counts in the event | 142 3D draws, 104 map ops, 27.5 parts | 135-140, 100-101, 24.5-29.7: the same |
| Counts in the last shot | 268 3D draws, 153 map ops, 85 parts, 804 effect primitives, 47,500 triangles | 295, 153, 98, 998, 50,300: the same or more |
| Scenes in the last shot | 16 | 8 in the shot's first window as played, more in its last (slot captures 2.0, then 2.4 a picture). Why the stalled shot had 16 is not traced, so this is not counted as a gain |

An estimate for develop on the console, **not measured**: the shot's develop counts times the unit costs above give
33-38 ms a picture, so 26-30 pictures/s for the event's last 3.7 s. The rest of the event should hold 30, as it did.

## The skip run

START at 11,648 and "skip the scene" began a skip run at 11,650. The scripts stood still from about 11,786 (worked back
from the guard's 300 steps); `skipguard` lifted the run at 12,446 with room VM 1 waiting in library 409, which returns
when every sound has ended. A skip run's screen is black with "Now Loading...", so for most of that time the thread
drew the dearest shot of the room under a black picture. After the lift the shot was visible for 1.3 s more.
The camera stood at (-1131, 7049, -276), which is where the shot's path ends when the event is played (worked out from
the camera's speed). There too the room is left only some 50 vblanks after the path's end.

`skipstall` is 120 steps since 2026-12-12; by calculation the same stall would now last about 4.4 s, or longer if a
voice clip is what holds it (`skipvoice=1200`, see [skip-run-stalls.md](skip-run-stalls.md)). It did not come back in
Vita3K (develop, sound on, `skipstall=300`): the room was left 146 vblanks after START. 0.8.300 had the same stall in
room 4 on the console, so it is not this room's alone.

## Reading a log for the GPU thread (for #334 and the like)

1. Take the windows by their header. The lines after `watchdog ... frame F` describe the window that **ends** at F
   (checked on 415 windows of the 0.8.303 log: `frames submitted` follows the header's own step of `shown`).
2. Read what was on screen first: `view:` (`event bits` 0 play, 2 event, 3 skip run; the camera) and the `kh1-skip`
   lines. A camera that does not move over several windows is a stall, not play.
3. CPU or GPU: `gpu waits`, `framewait ... still drawing` and `the CPU's waits by the target waited for`. Near 0 with
   the thread above 90 % means its own work; otherwise look at the GPU's side first.
4. Split the work with `rec/submit`. With `recthread=0` both halves run on this thread.
5. Submit: `gpu parts`, `gpu ops`, `gpu passes`, `uploads into targets written by the CPU`, `pendkeep`. Recording:
   `recording ops`, `recording's GS ops`, `natra: the map form's ops`, `natobj ops recorded`. Ops timed 1 in 8 are
   already scaled up.
6. Divide by `frames submitted`, not by the header's frame number, which counts vblanks.
7. Do the same for a 30 pictures/s room, then divide each time by its count. Equal unit costs mean there is too much of
   something; an unequal one names a dear path.

## Worth fixing

| Proposal | Gain | How sure |
|---|---|---|
| `pendkeep`: draw a target's whole blocks from the copy and write only the partial ones with the CPU | ~2 ms of 37 here, 1.3 in the event's busy windows (0.8.300), ~0.5 in tt and di3 | Sure of the cost (measured); fairly sure of the gain; not built |
| Library 409 in a skip run: do not wait for sounds the skip has cut off | up to ~4 s of black screen in a skip | Seen twice on the console; the sound that holds it is not known |
| Skip runs: do not draw the 3D scene under the black screen | most of 37 ms a picture, only while skipping | Sure of the cost; the place in the code and what reads the picture later are not studied |

CapUnlocker on the console would take the recording (16.5 ms here) off this thread; that is the owner's choice, not code.
The draws, the map ops and the effects are larger, but this log names no waste in them: they follow the shot's content.

## Owed on the console

A develop build, the event played to its end with no START, sound on:
`goto=2,5,6 skipscenes=1 scenelog=2 awake=1 frames=8000`. Read the two windows before the change to room 8 (in Vita3K
7,547 and 7,667): pictures/s, `rec/submit`, `pendkeep`, `uploads into targets written by the CPU`, and the `recthread`
line at the start. Then once more with START about 400 vblanks after the room change, for `kh1-skip`, library 409 and
the `sound:` line.
