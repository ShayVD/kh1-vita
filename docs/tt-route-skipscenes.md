# The First District's stop at frame ~5,700: the route's START and the card's skipscenes=

Issue: ShayVD/kh1-vita#131. Found by the game-thread batch (docs/game-thread-tables.md, ShayVD/kh1-vita#125).

## What was seen

On the Vita, `tests/host/pads/tt_vita.txt` with `frames=7000 renderer=native fps=1 wide=1 goto=3,0,0`:

| run | build | card's `skipscenes` | pictures |
| --- | --- | --- | --- |
| `pr99-ttg-on` | 0.7.110 | 1 | to 6,960 (the run's end) |
| `pr99-ttg3-on` | 0.7.112 | 1 | to 6,961 (the shot's stall, then the end) |
| `gt-tt-time` | 0.8.170 | 0 | stop at the 4,140th, frame ~5,700 |
| `gt-tt-prof` | 0.8.171 | 0 | stop at the 4,140th, frame ~5,700 |

After the stop, the frame count ran on at 60 a second with the vblank wait at ~1,990 ms a 2 s window, ~6 sends a
frame, no disc reads (69 to the end; 0.7.112 went on to 82) and the game thread at ~15 ms a window. The island run
without `goto` was fine.

## Cause: the route, not the port

`goto=3,0,0` puts the route in Traverse Town's First District at frame ~2,840, and on the Vita's card an event
scene starts there at 2,868 and is still running at 5,700. That is when the pad presses START: tt_vita.txt was
written for the card's Accessory Shop save, where START at 5,700 opens the field menu and DOWN, CROSS close it.

- With `skipscenes=1` (0.7.110 and 0.7.112's card config), START in an event is the port's scene skip
  (host/port/sceneskip.c). Their logs: `kh1-skip: frame 5700: event skipped`, then `the event ended in its skip
  run` at 6,056, and the disc reads that follow are the field's.
- With `skipscenes=0` (the card's config by the 0.8.170 / 0.8.171 batch), START goes to the game: pause.c's
  `func_001140a0` opens the **event pause** (`D_004D9340`), which tints the last picture over 5 frames, then
  waits in its own loop for the next START (`D_002C5AD0[2] & 8`). It does no drawing, so no new picture is shown. The
  pad presses no START again, so the game stays in the pause to the run's end.

No game code changed between 0.7.112 and main: both builds pin the same decomp commit (`bf2bf0cd`).
Between them, this repository changed only GPU-side code (#101 upload stamps, #107 precomputed draws, the vitaGL
pin, the vendored kit). The two kinds of run differ only in the card's `config.txt`, whose first lines `hw_run.sh`
copied as they were (the batch's own lines set no `skipscenes`). Every recorded `goto=3,0,0` tt_vita.txt run
follows the setting: two with 1 that kept drawing, two with 0 that stopped.

## Host reproduction (ARM stand-in, `KH1_HOST_VITALIKE=1 KH1_HOST_GOTO=3,0,0 KH1_HOST_SCENELOG=1`)

The host's card differs (its save is world 8 room 7): its Traverse Town event runs 2,864-3,004, so tt_vita.txt's
START at 5,700 opens the field menu there and the route plays on (`KH1_HOST_SKIPSCENES=0`, frames to 6,100).
To reach the same state, a pad of tt_vita.txt's lines to 2,802 and `2900 START` (frames=3,600):

| `KH1_HOST_SKIPSCENES` | event | frames 3,300 and 3,600 (primprep / GIF sends a window) |
| --- | --- | --- |
| 0 | starts 2,864, never ends | 0 primitives, 0 GIF sends: the event pause, nothing drawn |
| 1 | `event skipped` at 2,900, ends 2,986 | the field's draws go on |

## Fix

`tools/vita/hw.game` now has vita-port-kit's `hw_config_base` hook. A run's config.txt is the owner's lines but
`pad=`, as before. For a pad run it then adds `skipscenes=1`, so a route plays the same whatever the owner last chose in
the mod menu. Of the menu's keys, only this one reaches a pad script: a script's reads leave out `swapox` and `rcam`,
`distart` only acts with no `pad=`, and movies are off under a script. A route that presses no START in an event plays
the same with either value.

- The run's own arguments come after the hook's lines, so `skipscenes=0` on the command line still wins (the island
  comparisons in docs/first-district-gpu.md and docs/gpu-fill-2.md pass it).
- `HW_OWNER_MENU=1` keeps the owner's setting.
- A run with no `PAD` is the owner's config as it was.

Test: `tests/vita/hw_game_test.sh` (in `make test`). It runs the kit's `hw_run.sh` against its pretend Vita
(`hw_mock.py`) with this repository's real `hw.game`, from an owner config holding `skipscenes=0`. Without the hook,
its two pad-run checks fail.

To check on the Vita: the batch's `tt-time` line (`PART=time`, 0.8.170) again. It should now draw on past 5,700, and
the log should show `kh1-skip: frame 5700: event skipped`.
