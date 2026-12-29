# Black picture after the Destiny Islands' day-end scenes

2026-11-15, `feat/black-after-scenes`, VPK 0.7.80. Kept out of `docs/native-plan.md` (near the 512 KiB limit of
`tools/check_no_assets.sh`).

## Seen

The owner played 0.7.0 on the Vita from a normal start (`wide=1 fps=0 renderer=native skipscenes=1`, no pad script,
so `gametime=1` was on; log and config in the main checkout, `build/hw/main-0.7.0-user/`): the card's save in the
Seaside Shack, the beach, Kairi, the day's end. START skipped the scenes three times (frames 11,222, 11,898 and
12,269); the rooms changed at 11,587 (world 2 room 0), 12,075 (world 2 room 3) and 12,734 (back to world 1 room 0),
the event ended at frame 13,316, and from then to the quit at 15,300 the picture was black with the HUD over it,
at about 10 pictures/s:

- `natp23=1: P2 0 batches drawn, 1260 handed back (a vertex outside the z planes); P3 0 drawn, 12616 handed back`,
  `natp23eye`: 1,140 and 9,603 of them, `natgrid=2`: 10,635 cells walked, 0 kept;
- the game thread full (about 1,890 ms of each 2 s window, 1,790 of it DMA walks, grid P3 alone 1,130 ms);
- before the scenes the same room drew its P3 batches natively with none handed back.

The owner's 0.2.0 run (`build/hw/user-run-0.2.0`, 2026-11-11) shows the same thing at the same place: the event of
that morning ends at frame 35,889 and every P2 / P3 batch is handed back from there to the log's end
(docs/native-plan.md "P2 / P3 on the beach after frame 35,889", then read as a far-plane question). That run is
older than `gametime=` (PR #92).

## Cause

**The player's position is a NaN from the second morning's first event on, and the field camera, which follows the
player, makes the view's eye and target NaN when the event ends.** Every vertex then fails every comparison of the
native path's z-plane test, so every P2 / P3 batch goes back to the VU1 program (the slow path, hence 10
pictures/s), and what the GPU is given cannot be drawn: black.

The NaN is made by one call of the game's script library, `func_001d2c68` (src/vm/vm_lib.c: "jump to a point with a
height"). The event puts Sora at (-414, -200, -1336), a hundred units above the beach's wooden deck, and has him
jump down. The jump's time is the mean of two roots:

```c
r = PlatSqrtf(a * t / 0.48469386f);                                   /* a: the jump's height, t: the step */
r = (r + PlatSqrtf((a + (pos.y - target.y)) * t / 0.48469386f)) * 0.5f;
s = PlatSqrtf(dx * dx + dz * dz) / r;                                 /* the ground speed */
```

y grows downwards, so for a landing point below the start `pos.y - target.y` is negative, and with a jump lower
than the drop the second root's operand is negative. On the PS2 that is harmless: the EE's `sqrt.s` has no NaN and
returns the root of the operand's magnitude (it only raises the invalid flag). The port's `PlatSqrtf`
(include/platform/math.h) was `__builtin_sqrtf`, the IEEE root: NaN. `r`, the speed `s`, the jump message's vector
and, one step later, the player's position are NaN, and stay NaN to the end of every run below.

None of the three suspects is the cause:

| suspect | finding |
| --- | --- |
| `gametime=1` (PR #92) | not involved: the 0.2.0 run predates it, and every reproduction below ran under a pad script, where it is off |
| `skipscenes=1`, a scene-end hand-over | not involved: the same NaN with no scene skipped (22,400 frames of scenes played). A skip only moves it: a START pressed in the *last* part of the event makes the game's skip run place Sora instead of jumping him (`func_001d2c68`'s message 3), and that run comes out whole |
| the native path reading a stale or wrong matrix | no: the matrix it reads is the game's own, made from a NaN eye and target (the host run with no 3D at all has the same NaN). `renderer=` on the GS path was not run: it is given the same matrices |
| a fade or overlay left opaque | no: the HUD draws over the black; the map's draws are what is missing |

## Reproduced

The route: the owner's card as it was on the Vita on 2026-11-15 (save 01, the Seaside Shack, the raft's items all
collected; fetched read-only, never committed), `goto=1,0,0` to the beach, a walk planned over the room's collision
(`tools/host/collmap.py path`) to Kairi beside the shack's pier, CIRCLE (Talk), the default answer. That is
`tests/host/pads/di_day2_vita.txt`. The host runs are the ARM Linux build under qemu with no 3D (the null
platform: ~60 frames a second); Vita3K runs the VPK.

| run | scenes | result |
| --- | --- | --- |
| host, 0.7.0's code, STARTs at 5,800 / 6,160 / 7,000 (the owner's three skips) | rooms at 5,724 / 5,982 / 6,380 / 7,128, event ends 7,664 | player at (-443.0, -100.9, -1253.0) to frame 7,536, at (-414, -200, -1336) at 7,537, **NaN from 7,539**; eye and target NaN from the event's end |
| host, 0.7.0's code, no skip | rooms at 5,724 / 13,778 / 18,030 / 21,994, event ends 22,530 | **NaN from ~22,400**, eye and target NaN from 22,530 |
| Vita3K, VPK 0.7.0, the three skips | event ends 7,666 | **P2 0 drawn, ~2,000 handed back; P3 0 drawn, ~20,000 handed back** a window to the run's end; the window black with the HUD and a few stray slivers, 17 pictures/s |
| Vita3K, VPK 0.7.0, no skip | event ends 22,630 | the same: P3 0 drawn, ~27,000 handed back |
| Vita3K, VPK 0.7.0, a fourth START in the event's last part | event ends in its skip run, 7,430 | whole: P3 2,400-5,200 drawn, 0 handed back (the jump was a placement) |

## Fix

`PlatSqrtf` off the PS2 is now the EE's root: `__builtin_sqrtf(__builtin_fabsf(x))`, as `platform/vu.h`'s
`PlatVu0Sqrt` already was for the VU's. It is in kh1-decomp (include/platform/math.h; the submodule's pin moves
with this branch). It changes a result only where the operand is negative, that is where the port had a NaN: 51
uses in the game's code. The PS2 build is untouched (its `PlatSqrtf` is the instruction itself).

Not changed: the 4 `sqrtf` calls of src/util/vmath.c, which on the PS2 are the game's own libm function, not the
instruction.

## Checked

| check | result |
| --- | --- |
| host (ARM Linux under qemu, no 3D), the fix, the three skips, 9,500 frames | the same rooms and frames as before (event ends 7,664); **0 frames with a NaN position** (0.7.0's code: every frame from 7,539); at the end the player at (-443.0, -100.9, -1253.0), the eye at (-329.3, -250.9, -1584.0) |
| host, the fix, `di_day2_vita.txt` (no skip), 25,000 frames | event ends 22,530 as before; **0 NaN frames**; the stick of 23,600-24,400 walks him to (140.5, 0.0, 237.2) and the camera follows |
| Vita3K, VPK 0.7.80, the three skips, 10,000 frames | event ends 7,666; after it **P2 384-448 drawn, 0 handed back; P3 7,700-9,000 drawn, 0 handed back** a window; the second morning's beach on the screen, 28 pictures/s |
| Vita3K, VPK 0.7.80, `di_day2_vita.txt`, 25,000 frames | event ends 22,524; after it P3 5,600-9,700 drawn, 0 handed back, to the last window |
| `tests/host/eesqrt_test.c` | 6 checks, 0 failed (compiled on the Mac; it is in `tests/port_selftest.sh`, which was not run whole) |

Vita3K after the event's end, the three skips: 0.7.0 and 0.7.80.

![0.7.0](img/black-after-scenes-0.7.0.jpg)
![0.7.80](img/black-after-scenes-0.7.80.jpg)

Not checked: the rest of `tests/port_selftest.sh`, the x86 host build, the picture hashes of other routes (a root
of a negative number was a NaN before, so a route that never made one is unchanged, but none was compared), the PS2
build of kh1-decomp.

## Tools left in

- `tests/host/pads/di_day2_vita.txt`: the route, with no scene skipped (25,000 frames).
- `KH1_HOST_POSLOG=N` also prints the view's eye, target, field of view and roll, and the script's event bits.
- `KH1_HOST_NANTRACE=FRAME` with a `KH1_FNPROF=1` ARM Linux build: at every instrumented function's exit from that
  frame on, the words of the player's actor that have become NaNs, with the function and its call site. Not what
  found this one: that build stops with a segmentation fault at the route's first jump (not looked into; the crash
  handler now prints pc / lr / sp on the ARM Linux runner for the next time), and reading `func_001d2c68` after
  the position log had named the step was quicker.
- `tests/host/eesqrt_test.c` (in `tests/port_selftest.sh`): the root's rule and the jump's arithmetic.

## On the Vita

2026-11-16, VPK 0.7.80 through `tools/vita/hw_run.sh` (the owner's go-ahead for the upload; log in the main checkout,
`build/hw/0.7.80-day2-1`): one run of `tests/host/pads/di_day2_vita.txt`, `renderer=native fps=1 wide=1
skipscenes=1 goto=1,0,0 frames=25000`, the card's save 01, no scene skipped.

- The rooms changed at 5,727 / 13,443 / 17,673 / 21,637 and the event ended at frame 22,187.
- From there to the run's end (26 windows): **P3 205,559 batches drawn, 0 handed back; P2 0 handed back**
  (0.7.0: 0 drawn, ~12,600 P3 and ~1,260 P2 handed back a window).
- **26.2 pictures/s** on average after the event (24-28 by window; 0.7.0: about 10), 0 bad DMA sends.
- The owner's files were put back (config.txt 147 bytes, the same sha1 as before). The console's eboot is 0.7.80
  now.

No picture was fetched from the console (no `shot=` in the run): that the beach is on the screen is read from the
draws and the rate, and from Vita3K's window above. The owner's own look is the last word.

## Still open

Why the grid's P3 walk costs ~1,000 ms a window in the scene's last part before the event's end (frames
12,984-13,311 of the 0.7.0 log: 10 pictures/s with every batch drawn natively); it was not looked at here. A run
with START skips on the hardware was not made (Vita3K's is whole).

## Wonderland, 0.0.237 (2026-11-30)

The owner's log (`kh1.log.1` of 0.0.237, Wonderland from the card's save 08): the event `aw05_r011.evm` in room 4:4
(entrance 13) ran from frame 25,530 to 27,128. Then `xl_limit.dat` / `.x` loaded and the player stood at (-3, 0, -2800),
and the next window's `view:` line (frame ~27,268) had the player NaN (61 NaN words, then 86) and the eye's y and the
target NaN to the log's end. The owner saw Sora fall into a void, a black picture, and on START a model with parts
missing. No GPU memory failure, texture OOM or bad DMA send in that log.

The host did not reproduce it: save 08, `KH1_HOST_GOTO=4,4,13`, the same event (it ends at host frame 4,270 with the
player at (-77, 0, -2974), as on the Vita), then ~7,000 frames walking and jumping in 8 directions (four pads
`aw_nan_w0-3.txt`, and two of them again with `KH1_HOST_VITALIKE=1 NATIVE=1 VU0RNAT=0x151`, the Vita's set-up): 0
NaN frames. What the owner did between the event's end and the NaN is not known.

`nanwatch=` (keys_game.c, called from main.c's `vblank_tick`) looks at the player's actor and the camera every game
frame. On the first NaN frame it prints the words that became NaNs with their last good values, so the next run
names the fields (and from them the code). With `nanwatch=2` (the default) it puts those words, the eye and the
target back, so the game goes on.

## Wonderland, 0.0.245 (2026-12-02)

The owner's log (`build/hw/0.0.245-wl-nan/kh1.log`) shows the same thing in room 4:8 (entrance 30). At frame 11,737
the player stood still at (1101, -451, -946), and the camera's eye sat at x/z (614, -875) while its y rose from -392 to
-620. Then the player's place, its velocity-like words (20 / 28 / 30 / 38, the copies at 50 / 100 / 260 / 2e0 / 320,
then 44 words in all) and the eye went NaN in the same frame. `nanwatch=2` put the player and the eye back, but the NaN
came back every other frame to the log's end (13-60 frames a window), so the source is state nanwatch does not
restore: most likely the field camera's.

On the host, 0.0.245's code did not reproduce it:
- Standing at that exact place (`fx place`, below) for 3,000 frames: no NaN.
- Walking routes `aw_nan_w0-3` in 4:4.
- The island route.
- With flush-to-zero (`KH1_HOST_FTZ=1`, as the Vita and the EE) and the invalid-operation trap
  (`KH1_HOST_FPTRAP=1`): not one NaN made in those six runs.

What was added:
- **`eemath=1`** (config, host `KH1_HOST_EEMATH`; tools/host/census.py `EE_MATH`, host/port/sdk_host.c): the game's
  `acosf` / `asinf` out of [-1, 1] answer +FLT_MAX, as the SDK's fdlibm did on the EE, where its `(x - x) / (x - x)`
  is a 0 / 0 that the EE's FPU (no NaN) makes +FLT_MAX. The port's libm gave a NaN. lookat.nostrict.c's
  `func_0014fe48` (`acosf` of two unit vectors' dot product, then `if (lim < a) a = lim`) and vmath.c's slerp
  `func_001bf710` rely on it. 0 such calls in the six host runs, and the island's 140 digests are the same with
  `eemath` 0 and 1. The watchdog's `eemath:` line counts the calls on the Vita. Since #565 it also gives `acosf(0)` and
  `acosf(-1)` as the PS2 does, one step below the libm's (docs/ee-rounding.md).
- **The camera's NaN words**: nanwatch's first line is followed by `nanwatch: the camera's NaN words:`, the PS2
  addresses of the NaN words in the field camera's state (D_00362400-D_0036273F, D_00575810-D_00575A0F). They name the
  variable, and from it the code.
- **Host tools**: `fx place X Y Z` in a pad script (host/null/pad.c) puts the player there. `KH1_HOST_FTZ=1` and
  `KH1_HOST_FPTRAP=1|2` (host/null/main.c) set MXCSR's flush-to-zero and unmask the invalid (2: and divide-by-zero)
  exception, so SIGFPE's backtrace names the line that made the first NaN.

## Wonderland, 0.0.247 (2026-12-03)

The owner's 0.0.247 log (room 4:4): at frame 9,243 the player at (-540, 0, -826), standing, went NaN again. This time
nanwatch's new line named the camera's state: of D_00362400-D_0036273F and D_00575810-D_00575A0F, one word was NaN,
**0x362684: D_00362680.y, the field camera's yaw**. The player's move and facing read the yaw (fieldcam.c's
`D_00575894->x3c + pi - D_00362680.y`, word 3c among the player's NaNs). nanwatch put the player and the eye back but
not the yaw, so every frame made them NaN again.

The same log's `eemath:` lines counted 44-195 `acosf` calls a window out of [-1, 1] in Wonderland, against 0 on the
island. They are NaN inputs: vecutil.c's `func_00121748` (the cosine between two vectors, clamped to [-1, 1] for
`func_00121840`'s `acosf`) divides by `|a| |b|`, so a zero vector is a 0 / 0. On the EE that is +FLT_MAX: the clamp
returns 1 and the angle is 0. On the ARM it is a NaN that passes both compares. `eemath` then gave +FLT_MAX for the
angle, and before 0.0.246 the libm gave a NaN, both unlike the PS2's 0. The field camera's `func_00179d30` (its pull
toward the player) reads that angle.

0.0.248:

- **`PlatDivf`** (include/platform/math.h): the EE's `div.s`. A quotient by 0 (or a denormal) is the largest float
  with the XOR of the operands' signs, and an overflow is the largest float. vecutil.c's `func_00121748` divides with
  it, so a zero vector gives 1 and an angle of 0, as on the PS2. In the PS2 build it is a plain `/`.
- **nanwatch=2 puts the camera's NaN words back**: those two ranges are kept on each good frame, and each NaN word is
  put back with the player and the eye. The `nanwatch=2:` line now counts the camera words too.

The yaw's first NaN is still not named; the next run's first `camera's NaN words` line, and whether it recurs with
`func_00121748` fixed, will say.

## Wonderland, 0.0.249 (2026-12-03): the yaw kept from a NaN

0.0.249 (room 4:8, frame 13,444, the player at (151, 0, 685)): the camera's NaN word was again only `0x362684`. The
field camera's internal eye and target (D_005758D0 / D_005758E0) were finite in the same dump. With nanwatch putting
the camera back too, the yaw went NaN again 24-61 frames a window (up to 360 camera words put back a window): one of
its stores makes a NaN from finite inputs, every few frames.

The EE has no NaN, so a NaN in the yaw is always a port divergence. Every store of the yaw (26 of them, in
camctl.c, fieldcam.c, fieldcam.nostrict.c and campath.c) now goes through `PlatKeepf(id, old, x)`
(include/platform/math.h): a NaN keeps the yaw it had and counts `kh1_nan_kept[id]`. The PS2 build keeps the plain
expression. The watchdog's `nankeep:` line names the stores that were kept, by id, in source order: camctl.c 1-6,
fieldcam.c 7-24, fieldcam.nostrict.c 25, campath.c 26.

## Deep Jungle, 0.0.259 (2026-12-07): a NaN outside the player

0.0.259, room 5:0 (tz00), frame 11,571, the player at (-716, -22, -1388) after a walk down from (-2627, 686, 1159),
event bits 0: the player's place went NaN every game frame for ~160 frames (44-48 words, `put back` each time), the
eye with it; the camera's two ranges had no NaN; `nankeep` kept yaw store #20 51-61 times a window. In the same
windows, and only in that room, `eemath` counted 4-257 out-of-range `asinf` calls a window. 0.0.258 never entered
5:0, so natra-6 (the map's draws) is not involved: it changes no game state.

The host (`KH1_HOST_GOTO=5,0,0`, the card mc-aw08, `fx place -716 -22 -1388`, walks through the water to the spot
and round it, `KH1_HOST_FTZ=1`, and `KH1_HOST_FPTRAP=1` in a second run) made no NaN and no out-of-range call. The
host's five NaN words at +0x2cc..+0x314 are there on the Vita too, from the start, and are harmless.

With the player and the camera put back, the NaN came back the next game frame, so its source is state nanwatch did
not cover. Two additions, Vita only (the game's state is unchanged when nothing is a NaN):
- **nanwatch scans every live actor** (D_002C64A0, 96 records of 0x4B0, live as func_001230a0 tests): each is kept
  on a frame its place is finite; one with a NaN place is logged (`nanwatch: frame F actor N (...) has a NaN place`,
  the first 8, with the words gone NaN) and, with nanwatch=2, gets those words back. The window line
  `nanwatch=2: other actors: ...` counts them and names the first.
- **eemath names its callers**: `eemath callers` lists the first 8 return addresses (address minus the log's code
  base plus the ELF's link address, then addr2line), each with its count and how many had a NaN argument (a NaN
  made before the call) rather than a finite one past 1 (the call's own 0 / 0).
