# A skipped cutscene that never ended: the raft's name entry and race (skipguard)

2026-12-01, branch `feat/skipguard-di-raft`. Follows #243 (`docs/skip-run-windows.md`).

## What the owner saw

The owner played Vita build 0.8.295 (develop `b0b4fe41`) with `skipscenes=1`. The log is
`runtime/hw-crash-di-0.8.295/kh1.log` (not in Git).

- Destiny Islands' second day: the owner entered the Cove (world 1 room 2, entrance 7) at frame 16,425, walked to Riku
  and talked to him. The raft's event started at 16,801.
- The owner read its messages and named the raft. Then `di04_n031.evm` (17,460) and voice `di_013` (17,880) loaded.
- At 19,385 the owner pressed START: `event skipped`, and window 0 (template 1) was freed as #243 does.
- The skip run then never ended. The event bits stayed at 3 to the log's end, and no `skip run is over` line
  appeared. `pppffwd` fast-forwarded the event's two effects each step for ~1,400 frames. When their clocks ran out
  (~20,750), the black skip-run screen stopped changing and `shown` stayed at 9,964. After that the game thread ran
  ~18 ms of every 2 s, with no script passes and no loads, while the sound played on. This was a soft lock, not a
  crash: no kh1 dump.

## Reproduced on the host

ARM Linux build (kh1-armx, qemu-arm-static) and a copy of Vita3K's `mc-autopilot` card. The route is
`tests/host/pads/di_raft_skip_vita.txt`:

- load the card's newest save (the first day's Seaside Shack);
- `goto=1,3,10` starts the first day's end, and START skips it and Disney Castle's two scenes;
- the second day's beach comes at ~5,430;
- `goto`'s new second jump (`1,2,7@6600`, below) enters the Cove by entrance 7 at 6,840, where Sora stands where the
  Vita's log has him (-3244, 1754);
- the stick takes Sora to Riku (script VM 1) and CIRCLE starts the event (7,206).

```
KH1_HOST_ISO=out/en.iso KH1_HOST_MC=<card copy> KH1_HOST_GOTO='1,3,10;1,2,7@6600' KH1_HOST_SKIPSCENES=1
KH1_HOST_SCENELOG=2 KH1_HOST_VITALIKE=1 KH1_HOST_PAD=tests/host/pads/di_raft_skip_vita.txt KH1_HOST_FRAMES=12500
```

The event plays on the host as on the Vita:

| | Vita 0.8.295 | host |
| --- | --- | --- |
| Cove, entrance 7 | 16,425 | 6,840 |
| event starts (CIRCLE at Riku) | 16,801 | 7,206 |
| `di04_n031.evm` (after the name entry) | 17,460 | 8,798 |
| voice `di_013` | 17,880 | 9,130 |
| START | 19,385 (+1,925 after the evm) | 10,723 (+1,925) |
| `di04_n031.evm` again | 19,463 (in the skip run) | 10,808 (in the skip run) |
| Sora placed at | -3400, 1550 | -3400, 1550 |
| skip run over | never | never (`skipguard=0`, to 11,800) |

With `scenelog=2` (new, below), the skip run's VM dump shows what it waits for:

```
kh1-skip: frame 11026: room VM 0: pc 628 instruction 16 argument 2348, stack top -1, flags 00000000
kh1-skip: frame 11026: room VM 1: pc 18 instruction 16 argument 2348, stack top -1, flags 00000000
kh1-skip: frame 11026: room VM 1 code from 18: 18:16/2348 19:9/3 20:1/9 21:3/118
kh1-skip: frame 11026: variable 2348 written by room VM 7 at pc 65 (it is at pc 1, instruction 9)
kh1-skip: frame 11026: variable 2348 written by room VM 8 at pc 29 (it is at pc 3, instruction 9)
```

Room VMs 0 and 1 loop until script variable 2348 reaches 3 (VM 1: `push32 2348; push 3; lt; jz 118`). That is room variable 44
(`D_0038ACC4[44]`), and only scripts write it. Its writers, room VMs 7 and 8, are idle: they wait to be started.
The event has reached the race between Sora and Riku. The race's result is variable 2348, and only a race run by the
player sets it. A skip run cannot play the race, so it never reaches the script's end of the skip (library 477).

Skipped earlier, before the name entry (the same route with no CIRCLE after 7,232 and START at 9,840), the skip run
waits elsewhere:

```
kh1-skip: frame 10142: room VM 8: pc 202 instruction 24 argument 497, stack top -1, flags 00000000
```

Library 497 (`func_001d6628`) waits for `func_0024d490`, the name entry's closed flag. Library 392 (`func_001d6600` ->
nameentry.c's `func_0024d418`) opened the name entry in the skip run, behind the skip run's black screen. A third
hazard follows from the same screen: START in the open name entry is its "end" shortcut. With `skipscenes=1`, the
port's skip took that START (the name entry is inside an event), started a skip run, and hung the same way.

None of this is the port's performance work. In #243, `pppffwd=0` and `scenetime=0` changed nothing. Here the waits
are script waits for player input, which no switch provides. The skip itself is the cause: Final Mix's code still
honours the skip run (`D_0037A378` bit 0), but Final Mix no longer sets it, so no shipped game path skips an event
that holds a name entry or a race. The pictures stop at ~20,750 for the reason #243 recorded: the last effect
fast-forwarded by the skip run runs out, and nothing else is drawn.

## The fix: skipguard (config `skipguard=`, default 1; `KH1_HOST_SKIPGUARD`)

`host/port/sceneskip.c`. A skip run that reaches something only the player can answer is lifted, so the player can
answer it. Lifting clears the bit the script's own end of a skip clears (`D_0037A378` bit 0). The pad's read then ends
the skip run as before (`the event's skip run is over`, the windows' bookkeeping reset). The event goes on as played
from where its scripts wait, and START can skip the rest again.

- **The name entry.** `lib_call` (already the port's dispatcher for opcode 24, #332) sees library 392. In a skip run
  it lifts the skip run at once. While the name entry is open (until `func_0024d490`), the skip's START test
  (`event_skippable`) refuses, so START reaches the name entry.
- **A stalled skip run.** Once a frame during a skip run, a hash is taken of both VM tables' code, pc and stack
  depth, the event bits and the disc reads. If the hash stays the same for 300 frames (5 s), the skip run is lifted
  and the waiting VMs are logged. A working skip run moves its scripts every frame: its time is 128 vblanks a frame,
  so every scripted wait ends at once. A skip run that is loading a file is not counted as stalled.

With `skipguard=0` neither part runs, and the skip behaves as in 0.8.295.

`scenelog=2` (Vita `config.txt`, host `KH1_HOST_SCENELOG=2`) adds each waiting VM's code from its label to its pc to
the skip-run dumps (`scenelog=1`'s lines). When a VM waits on a variable, it also lists the VMs whose code writes that
variable. `scenelog=` now keeps its number (it was read as 0 / 1).

`goto=` (host `KH1_HOST_GOTO`) takes jumps joined by `;`. Each `W,R,E[@F]` is armed once the one before has been
made. The route above uses this to play the first day's end and then enter the Cove.

## Measured on the host

ARM Linux build of this branch. Logs are in the worktree's `build/r-diskip/` (not in Git).

| run | pad | skipguard | result |
| --- | --- | --- | --- |
| `g0` | `di_raft_skip_vita.txt` | 0 | START 10,724; VMs 0 / 1 on variable 2348 from 11,026 to the run's end (11,800); never over |
| `g1` | `di_raft_skip_vita.txt` | 1 | START 10,724; `skipguard: no script moved for 300 frames: skip run lifted` 11,594 (an idle VM still moved until ~11,294); `skip run is over` 11,594 |
| `g2` | START at 9,840, before the name entry | 1 | `skipguard: the name entry (script library 392): skip run lifted` 9,842; over 9,844 |
| `r1` (before the fix) | the same | (none) | VM 8 on library 497 from 10,142 to the run's end (12,500) |

After the lift the race is the player's. `g3` is `g1` with the stick pushed toward (-2400, 1200) from 11,700, and
`n3` is the same with no skip (the event played through, `noskip2`'s CIRCLEs). Both runs give the same positions every
60 frames: -3355 / 1535 at 11,724, -2747 / 1466 at 12,024, and -2404 / 1214 from 12,204 on.

In `g1`, the route's three earlier skips (the first day's end at 4,000 and Disney Castle's two scenes) end as before:
over at 4,414, 4,836 and 5,456, with no `skipguard` line. Their skip runs moved every frame.

`tests/host/skipguard_test.c` (in `make test`) runs `sceneskip.c` alone with stand-ins for the game. It checks the name
entry's lift, START in the open name entry, the stall's lift after about 300 frames, a moving skip run kept, and
`skipguard=0`. A copy of sceneskip.c with the guard off by default must fail it.

## Vita3K

VPK `KH-Vita-pr374-2dbd1b09.vpk`, built from this branch. The runs went through vita-port-kit's `v3k_run.sh` under the
autopilot's test lock, using the Vita3K card `mc-autopilot`, with `cdasync=0 snd=0`. The logs are in the worktree's
`build/r-diskip/v3k/` (not in Git).

| run | config | result |
| --- | --- | --- |
| `raft1` | `di_raft_skip_vita.txt`, `skipguard=1`, `frames=12500` | stop line after 220 s. Matches the host frame for frame: Cove 6,840, event 7,206, START 10,724, VMs 0 / 1 on variable 2348 from 11,026, `skipguard: ... lifted` and `skip run is over` 11,594, event bits back to 2. The watchdog's `shown` grows by 60 every 120 frames to the end (7,539 at 12,500) |
| `raft0` | the same, `skipguard=0`, `frames=12000` | the stall: no `skip run is over` after the START at 10,724; VMs 0 / 1 still on variable 2348 at 11,926 |
| `gummi1` / `gummi0` | `gummi_vita.txt` (no skip), `skipguard=1` / `0` | both stop at 9,000, with the same room changes and no `skipguard` line |

From frame 2,701 on (the field and the Gummi flight), the two `gummi` runs' 21 `vpk-perfcount` windows differ only in
`gs.stores` / `gs.store.qw` (6 windows) and `vtx.kib` (1). A second `skipguard=1` run (`gummi1b`) differs from `gummi1`
in more counters (draws, vertices, scenes and others in 2 windows, the GS stores in 8). So the differences are
run-to-run noise, not the guard. The title and load screen's windows (900-2,700) vary between any two runs.

## Vita

Not run on the console yet. The run to ask the owner for: this branch's VPK, `skipscenes=1`, the owner's card, the
Cove on the second day, and START during the raft's event after the name entry, as on 0.8.295. Expected in `kh1.log`:

- `kh1-skip: frame N: skipguard: no script moved for 300 frames: skip run lifted`, about 15 s after the START (870
  frames on the host);
- then `the event's skip run is over`;
- then the race on screen, Sora under the player's control.

START in the name entry should move the cursor to "end" and log no `event skipped`.

## 2026-12-12: 120 frames (`skipstall=`)

A player's report (v0.3: "Now Loading" frozen with the sound on after a skip, Olympus after Hades' scene) and the
owner's 0.3.7 Dive skip (`dh01_t011.evm`, START at 9,840, lifted at 10,916) showed that 300 game frames is 10-20 s of
the skip run's black "Now Loading" in the heavy rooms. The guard's window is now config.txt `skipstall=` (host
`KH1_HOST_SKIPSTALL`), 120 frames by default. A skip run's scripted waits end in the frame they start, so a skip run
standing still for 120 frames waits for the player. One lifted too early only plays the rest of its event.
`tests/host/skipguard_test.c` checks 120 by default and 300 with `skipstall=300`. See
[reddit-report-2026-12.md](reddit-report-2026-12.md).

## 2026-12-17: a voice clip is not the player (`skipvoice=`, issue 457)

Batch 109's Vita3K `tt` route (`goto=3,0,0 skipscenes=1`, `tests/host/pads/tt_vita.txt`, `snd=0`) skips Traverse
Town's first event at frame 5,700. With `skipstall=300` (batch 108) its skip run ended by itself: `the event ended
in its skip run: skip run off` at 6,066. With 120 (batch 109, two runs) the guard lifted it at 5,968, and the rest of
the event played (a close-up at 6,200). The lift's dump:

```
kh1-skip: frame 5968: room VM 1: pc 354 instruction 24 argument 250, stack top -1, flags 00000000
kh1-skip: frame 5968: second VM 0: pc 115 instruction 5 argument 16, stack top -1, flags 00000028
```

What the skip run waits on, read from the code:

- Script library 250 is `event/sound.c`'s `func_001e8608`. It waits while bit 51 of the script manager's sound bits
  (`D_00389C90 + 0x3070`, `D_0038CD00`) is set.
- Libraries 249 (`func_001e83f8`) and `func_001e8560` set the bit when the script changes the music. They load
  `amusic/musicNNN.bgm` (`music109.bgm`, frame 5,718 in both logs). The load's callback (`func_001e8388` /
  `func_001e84f0`) then waits, through a polled task (`func_001e8338` / `func_001e84a0`), until `func_0011e340(0)`
  returns 0. Only then does it hand the music to the sound driver (`func_0011eb88`), whose end clears bit 51
  (`func_001e8308`).
- `func_0011e340(0)` (`sndctl.c`'s `func_0011e248`) is busy while an object's sound is queued (`func_00157090`), a
  sound request counts down (`D_004E3A18`), or any stream plays (`snd_rpc.c`'s `func_001ecd08(-1, -1, 0)`).
- The skip run leaves out new voices, but a voice clip already playing at the START plays to its end. Its stream
  (kind 1) keeps `func_0011e340(0)` busy, so the music change, and the script with it, waits for the clip.
- The wait is in the sound driver's time, not the skip run's 128 vblanks a frame. Nothing in the guard's signature
  moves (no VM, no event bit, no disc read: the `.bgm` was read at 5,718), so 120 frames of it read as a wait for the
  player. In the batch-108 log, `scenetime=1` counts 0 script passes in every window from 5,820 to 6,060.

The voice clip is the likely holder (an event line was being spoken at the START, window 0 was up and is freed at
5,702). The other two holders are short in the null server (`snd=0`: an object's sound lasts 60 frames) or count
down. The new dumps (below) name it on the next run.

### The change (`host/port/sceneskip.c`)

- **`skipvoice=`** (config.txt; host `KH1_HOST_SKIPVOICE`), default **1200**. A frame in which the skip run's scripts
  stand still while a voice clip plays (a stream of kind 1 in use in the sound driver's status block `D_0063D640`,
  at +0x1800, as `func_001ecd08` counts them) is not counted toward `skipstall=`. The stall window starts again when
  the clip ends, so a skip run still waiting after its clip is lifted 120 frames later, as before.
- The cap: one still stretch is held by voice clips for at most `skipvoice=` frames. A clip that never ends (a stuck
  stream on the console) cannot keep a skip run black for ever.
- `skipvoice=0`: the guard as before (every still frame counted).
- Only voice clips hold the guard. Object sounds (kind 0) and sound effects do not: on the console a looping sound
  effect plays until something stops it. Script library 409 (`func_001e9048`, wait until every sound has ended) is
  the Disney Castle room 4 stall the guard lifted on the console (0.3.0 at 46,864, `hw-1e666b2e/hangar` at 4,342). It
  is still lifted after 120 frames unless a voice clip is what it waits for.
- `skipstall=` and its default of 120 are unchanged.
- Diagnostics: every skip-run dump (the lift, `scenelog=1`'s 300-frame lines) ends with a `sound:` line. It lists
  the streams in use (kind, address), the sound-effect slots in use, the bank transfers pending and the manager's
  sound-load bits 51-57. A still stretch that a voice holds past the window is logged once: `skipguard: no script
  moved for N frames while a voice clip plays: not lifted (skipvoice=1200)`.

### Checks

- `tests/host/skipguard_test.c`: 17 of 17 checks (11 before). The new cases use a stand-in status block:
  - the TT shape (still 220 frames while a clip plays, then the script moves on) is not lifted;
  - a still run whose clip ends at 300 is lifted at 420;
  - an object's sound (kind 0) holds nothing (120);
  - a clip that never ends holds it 1,200 frames at most (1,320);
  - `skipvoice=0` lifts the TT shape at 120.

  A copy of sceneskip.c with `skipvoice` 0 by default fails 4 of them. `lib763_test` and `scenepause_test` still
  pass (the status block is a weak reference, so those tests need no stand-in).
- Vita3K: **not run.** The VPK build was queued behind two other builds and did not start before this branch was
  wrapped up. Still to do:
  - the `tt` route with this branch's VPK. Expected: no `lifted`, `skip run off` near 6,066, and the
    `... while a voice clip plays: not lifted` line near 5,968 whose `sound:` line shows a kind-1 stream. The grabs at
    hold=5800,6200,6500 (`CAPTURE=1`) should match batch 108's;
  - the same with `skipvoice=0`. Expected: lifted at 5,968, and its `sound:` line confirms the clip;
  - the raft route (`di_raft_skip_vita.txt`), still lifted (no voice plays at its race wait).
- The Olympus and 0.3.7 Dive stalls from 2026-12-12 have no route and no log here, so what they waited on is not
  known. They stay lifted unless a voice clip played through their whole still stretch. In that case the lift comes
  when the clip ends plus 120 frames, at the latest 1,320 frames after the stall began.
