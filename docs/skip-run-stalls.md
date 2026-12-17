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
