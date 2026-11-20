# A skipped cutscene that never ended: message windows in the skip run (#243)

2026-11-20, branch `auto/243-1`.

## What the owner saw

Owner's Vita run on build 0.8.241 (`runtime/hw-manual-20261120-di/kh1.log`, `skipscenes=1`). Disney Castle's courtyard
at the end of the second day was skipped at frame 61,388. That is world 2 room 1 entrance 1, loading
`eventse/dc_002.dat` and `dc02_a011.evm`. The picture then froze for ~80 s:

- each 2 s window had `scenetime=1: 0 script passes`, which is normal in a skip run;
- each window also had `pppffwd=1: 60 effects fast-forwarded`, which is one effect, stepped once in each of the
  skip run's 128-vblank steps.

After that the screen went black for good. No `kh1-skip: ... skip run is over` line appeared, and no room changed.
The day's other skips worked: the first Disney Castle visit, and Destiny Islands at 49,254.

## Reproduced on the host

ARM Linux build (kh1-armx, qemu-arm-static), a copy of Vita3K's `mc-autopilot` card, and the route
`tests/host/pads/dc2_skip_vita.txt`. The route loads the card's newest save, a first-day save. `goto=2,1,1` then asks
for the courtyard as its door does. The event starts at once (frame 2,864) and loads the same files as the owner's
run (`eventse/dc_002.dat`, `dc02_a011.evm`, `xa_dc_1020` / `1030`, `xa_ex_7080`, `xa_dc_1010`). START comes at
3,330, about as far into the event as the owner's (~455 frames).

```
KH1_HOST_ISO=out/en.iso KH1_HOST_MC=<card copy> KH1_HOST_GOTO=2,1,1 KH1_HOST_SKIPSCENES=1 KH1_HOST_SCENELOG=1
KH1_HOST_VITALIKE=1 KH1_HOST_PAD=tests/host/pads/dc2_skip_vita.txt KH1_HOST_FRAMES=4500
```

Before the fix, the skip run had not ended by frame 8,000. Bisecting the suspects changed nothing:

| run | skip run over? |
| --- | --- |
| defaults (`pppffwd=1`, `scenetime=1`) | no (to 8,000) |
| `KH1_HOST_PPPFFWD=0` | no (to 6,000) |
| `KH1_HOST_SCENETIME=0` | no (to 6,000) |

So neither #186/#200's effect fast-forward nor the scene timing is the cause. The hang belongs to the skip itself.

## The cause

A dump of the script VMs during the skip run showed the room script's VM 13 stuck on one instruction: `pc 73`,
instruction 24 (a script library call), library entry **107** (`func_001cc508`, `src/msgwin/msgwin.c`), with
template **1** on its stack. Entry 107 waits until a message-window template is closed: its `tst` must be 0 or 4.

The template's window was up when START was pressed. In a skip run, a window's task (`objwin.c`'s `func_0010ba98`)
takes the window down at its next step. Under `D_002BC740 == 1` it sets `Win.state` to 0 and ends **without calling
the close callback**. That callback is `msgwin.c`'s `func_001cae20`, the one that frees the window's slot (`wst`) and
its template (`tst`, `cnt`). So `tst[1]` stayed set, the script waited on it for ever, and the skip run never reached
the script's end (library 477) that turns it off. `host/port/sceneskip.c` already resets the window bookkeeping at the
skip run's end, for the next event's sake (the Dive's sword pedestal, Vita3K). In this event the end never came.

The other window waits are safe. Library entry `func_001cc470` (wait for the windows) returns at once in a skip run,
and the opens (`func_001cbbd0`, `func_001cbfc0`) and the message queues return at once too. Entry 107 has no such
check, so only an event that waits for one template to close, with that template's window up at the START, hangs.
The earlier skips in the owner's run had no window up when START was pressed.

What the owner saw fits this. The script made no progress. The one effect alive at the skip (a looping one, data
key `0044e680` on the host, no end time) was fast-forwarded every step until its clock ran out (~80 s). After that
only the skip run's black remained.

## The fix

`host/port/sceneskip.c`, `free_taken_down()`: while a skip run lasts, a window slot that is still held (`wst[i]`)
whose window the skip run has taken down (`Win.state`, `+0x18`, is 0) is freed as `func_001cae20` would free it:
`wst[i]`, then `tst` and `cnt` of its template (`ids[i]`). Each slot freed gets a line:

```
kh1-skip: frame 3332: window 0 (template 1) taken down by the skip run: its slot freed
```

No window opens during a skip run, so a freed slot is not taken again before the skip run's end, where the existing
`func_001caae0` reset runs as before. Outside a skip run nothing changes, and with `skipscenes=0` nothing changes
either (no skip run starts). It is a bug fix, not a performance change, so it has no switch.

The same file also gained a `scenelog=1` trace (off by default) for a skip run that does not end. Every 300 frames of
the skip run it prints the event bits, the four window slots, the slots freed so far, and each script VM that is not
idle (instruction 9) with its pc, instruction, argument (for 24, the library entry) and stack top:

```
kh1-skip: frame 3332: in the skip run: event bits 3, windows 0 0 0 0, 1 slots freed so far
kh1-skip: frame 3332: room VM 13: pc 73 instruction 24 argument 107, stack top 1, flags 00000000
```

## Measured on the host

ARM Linux build of this branch, the route above to 6,500 (logs under the worktree's `build/r243/`, not kept in Git).
Both runs give the same lines:

| run | window freed | next room | skip run over | after it |
| --- | --- | --- | --- | --- |
| `pppffwd=1` | 3,332 (window 0, template 1) | world 2 room 4 at 3,476 | 3,490 | the next event plays; world 2 room 5 at 6,280 |
| `pppffwd=0` | 3,332 | 3,476 | 3,490 | the same |

The `kh1-ppp` census matches between the two at the skip run's start, its end, and 30 and 150 frames later.

## Vita3K

VPK `build/VPK/KH-Vita-0.0.68.vpk` from this branch, with runs in `runtime/autopilot/runs/auto-243-1/` (not in Git):

| route | result | lines |
| --- | --- | --- |
| `dc2skip` | stop at 4,500 after 96 s (exit 0) | the host's lines frame for frame: START 3,330, window 0 (template 1) freed 3,332, world 2 room 4 at 3,476, skip run over 3,490 |
| `di3skip` | stop at 5,000 (exit 0) | START 4,000, window 0 (template 0) freed 4,002, Disney Castle 4,388, skip run over 4,414: the frames #186 / #201 recorded |
| `di` | stop at 17,000 (exit 0) | no skip and no window freed; room 1 of the Dive at 11,413 |

`di3skip` also had a window up at its START. That skip still ended, because that script never waits for its window's
template to close, and its frames are unchanged.

## Regression route

`autopilot/config.json` route `dc2skip`: `tests/host/pads/dc2_skip_vita.txt`, `goto=2,1,1`,
`mc=ux0:data/kh1/mc-autopilot`, `skipscenes=1`, `cdasync=0`, `snd=0`, `scenelog=1`, `frames=4500`. Expected in
`kh1.log`:

- `kh1-skip: frame 3330: event skipped`;
- `window 0 (template 1) taken down by the skip run`;
- a room change to world 2 room 4;
- `kh1-skip: ... the event's skip run is over`.

Before the fix the run stops at 4,500 still in the skip run, with no room change after the courtyard.

## On the console

The owner's check, on the card the owner played: skip the courtyard cutscene after the second day's end, or any
cutscene while a message window is on screen. The skip should reach the next scene after a short black screen. The
log should show the `taken down by the skip run` line and then `the event's skip run is over`.

## The first-day Kairi-event skip (#246)

2026-11-20, branch `auto/246-1`. #200's notes (`docs/di-room3-game-stall.md`) had a first-day skip whose skip run
never ended: `di_day2_vita.txt`'s walk to Kairi by the Seaside Shack's pier, CIRCLE at her, START at 5,900 in the
event that starts at 5,444; no room change by 9,000, the same with `pppffwd=0` and `=1`. That try was made before
the fix above and its pad was not kept. It is now `tests/host/pads/di_kairi_skip_vita.txt`: `di_day2_vita.txt`'s
frames to 5,742, then START at 5,900.

**It now ends, and the cause was the same.** Re-run on the autopilot head (batch 31, with `free_taken_down()`) with
`scenelog=1`, on a copy of the `mc-autopilot` card (`goto=1,0,0`, `skipscenes=1`, `frames=9000`):

```
kh1-skip: frame 5444: event starts
kh1-skip: frame 5900: event skipped (the script runs to its end in the game's skip run)
kh1-skip: frame 5902: window 0 (template 0) taken down by the skip run: its slot freed
kh1-skip: frame 5902: room VM 21: pc 85 instruction 24 argument 107, stack top 0, flags 00000000
kh1-skip: frame 5908: the event ended in its skip run: skip run off
kh1-skip: frame 5908: event ends
```

Room VM 21 waits in library entry 107 for template 0, whose window was up at the START: the courtyard's hang with
another template. With the slot freed the skip run is over 8 frames after the START. No room change follows, as
#200 found for this card (there this talk is not the day's end: the event stays in world 1 room 0, skipped or not),
and the run plays on to 9,000 with no other event.

| run | window freed | skip run over | after it |
| --- | --- | --- | --- |
| host (ARM Linux, qemu-arm), `pppffwd=1` | 5,902 (window 0, template 0) | 5,908 | no event to 9,000 |
| host, `pppffwd=0` | 5,902 | 5,908 | the same |
| Vita3K, VPK `batch-31-99e91907` (the head's code), `pppffwd=1` | 5,902 | 5,908 | stop at 9,000 after 164 s (exit 0) |

The `kh1-ppp` census (3 effects live, 3 sound slots) is the same with `pppffwd=0` and `=1` at the skip run's start,
its end and 30 and 150 frames later. Host logs are in the worktree's `build/r246/`, the Vita3K run in
`runtime/autopilot/runs/auto-246-1/kairiskip-head/` (neither in Git).

No route was added: `di3skip` already covers a first-day skip (the day's end on the islet, a window up at its START),
and `dc2skip` covers a library-107 wait on a window the skip run took down. The pad stays for a by-hand check:

```
KH1_HOST_MC=<a copy of the card> KH1_HOST_GOTO=1,0,0 KH1_HOST_SKIPSCENES=1 KH1_HOST_SCENELOG=1 KH1_HOST_VITALIKE=1
KH1_HOST_PAD=tests/host/pads/di_kairi_skip_vita.txt KH1_HOST_FRAMES=9000
```
