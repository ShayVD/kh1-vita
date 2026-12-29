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
  effect plays until something stops it. Script library 409 (`func_001e9048`, wait until the event's sounds have
  ended) is the Disney Castle room 4 stall the guard lifted on the console (0.3.0 at 46,864, `hw-1e666b2e/hangar` at
  4,342). Since 2026-12-26 a skip run no longer waits there for the event's own sounds (`skipsnd=`, below).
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

## 2026-12-26: the end of the event's sounds, script library 409 (`skipsnd=`, issue 521)

Two skips in Disney Castle stood still under the black screen on the console until the guard lifted them, both with
the room's event script in script library 409:

| | room 4 (`hw-1e666b2e/hangar`) | room 5 (`hw-0.8.303/play-2158`) |
| --- | --- | --- |
| room entered | 3,510 | 11,246 |
| START | 3,682 | 11,648 |
| lifted (`skipstall=300` then) | 4,342 | 12,446 |
| left | 4,366 | 12,527 |

### What library 409 waits for

`func_001e9048` (`decomp/src/event/sound.c`) returns "wait" until both of these are true. Then it releases the event's
sound bank and loads the objects' banks back.

- `func_0011e340(0)` is 0: no object sound is queued or playing (`func_00157090`), no voice request counts down
  (`D_004E3A18`), and no stream plays (a voice clip or an object's sound).
- `func_0011e368(-1, -1)` is 0: no event sound was just asked for (`D_004E3A1C`), and no sound-effect slot of the
  driver holds a sound of **bank -8**, the event's own bank (`eventse/*.dat`).

Music is not part of it, nor are the sound effects of any other bank.

### What held it

**One long sound effect of the event's bank, started before the START.** It is not a loop, and it is not a count that
never falls: it ends by itself, in the sound driver's own time.

- The event starts one such sound at each camera cut (script library 353). A skip run starts none, but it does not end
  the one already playing. In neither room does the script contain a line that stops or fades one (191, 659, 730), so
  the skip run does not miss a line that would have.
- A played event waits in 409 for its last sound. A skip run arrives there within a second or two and waits for
  whatever is left of the sound the START interrupted.
- The lengths, measured by playing the bank through the disc's own `LIBSSL.IRX` on the port's IOP and SPU2 code
  (240 ticks a second, until the driver frees the slot):

| Sound (bank -8) | Started | Holds its slot |
| --- | --- | --- |
| room 4, 18135:0 | first cut, before the START | 12.5 s, 752 vblanks |
| room 5, 18142:0 | first cut, before the START | 17.9 s, 1,075 vblanks |
| room 5, 18143:1 | with 18142 | 7.1 s, 427 vblanks |

- These lengths fit the console's logs. In room 4 the wait was over within 11 vblanks of the lift (the objects' banks
  are being loaded at 4,353), so 18135 started at 3,590-3,601. The log has the event's bank loaded by 3,552 and its
  voices on by 3,650. In room 5 the same sum puts 18142's start at 11,371-11,452, and the log has the bank loaded by
  11,326 and the voices on by 11,446.
- They also explain the skip that did not stall: `hw-1e666b2e/hangar`'s START in room 5 came 1,356 vblanks after the
  room change, when 18142 had ended.
- No voice clip was playing at either START. In room 4 the script reaches its first clip at 3,684, inside the skip
  run. Room 5's log has no clip lines, but in Vita3K the event, played, reaches its first clip 1,586 vblanks after the
  room change, and the START came after 402.

How sure this is: the two console builds are older than the `sound:` line, so no console log names the holder.

- **Room 4 is shown in Vita3K** (below). With `skipsnd=0 skipguard=0` the skip run stands in 409, `-8/18135:0` is in
  use in every dump, and the room is left when that sound's length is over.
- **Room 5 is inferred from the length.** Vita3K has `-8/18142:0` and `-8/18143:1` in use at the START there (3,240),
  but the room was left at 3,466, and at 3,386 in an earlier run (#438). So 18142 ended far short of its 1,075
  vblanks in Vita3K. Why is not known; the driver giving its voice to another sound would do it. If room 5's holder on
  the console was an object's sound instead, `skipsnd=` does not cover it, and the `sound:` line will say so.

**A voice clip can be a second one.** That Vita3K run's START came 18 frames after the event's first clip had started,
and the clip's stream was still in use 300 frames later. 409 waits for it as well.

This is not special to Disney Castle. Of the disc's room scripts, 168 (in 110 rooms) call 409, and 152 of those start
event sounds without a single stop or fade.

### The change (`host/port/sceneskip.c`)

- **`skipsnd=`** (config.txt; host `KH1_HOST_SKIPSND`), default **1**. When a skip run calls library 409 while the
  event's own sounds play, the port stops them:
  - the sound effects of bank -8, with one stop for the bank (`func_0011c850(-8, -1, -1)`: any id, any sub);
  - a voice clip, by its address (`func_001ed6b0`, the stop that script library 125 uses).

  The driver frees them at its next tick, and the game's own test passes at the script's next step.
- The game's test still decides. 409 is not made to return early, because it releases the bank those sounds play from.
- Nothing the player still hears is cut off. 409 is over only when these sounds are, so nothing after it can be using
  one. The room's and the world's sounds (banks -1, -6, 2), the objects' sounds and the music are left alone.
- Nothing dropped stays on: the driver ends the sounds, the port does not just forget them.
- An event that is played is unchanged (the rule needs the skip run's bit).
- The stop is sent again every 8 frames while one is still in use, in case a sound asked for just before the START
  reaches the driver after the stop.
- `skipsnd=0`: as before, the skip run waits, and `skipguard` lifts it after `skipstall=` frames.
- Log: `kh1-skip: frame N: skipsnd: script library 409 waits for the event's sounds: stopped 1 effects: -8/18135:0,
  1 voice clips`.
- The `sound:` line of the skip-run dumps now names each sound-effect slot in use as `bank/id:sub`. It also prints the
  four object sounds' states and the two request flags, so one line shows everything 409 waits for.

### The other sound waits of a skip run

Read from the code; the counts are calls in the disc's room scripts.

| Library | Calls | Waits for | In a skip run |
| --- | --- | --- | --- |
| 409 | 258 | the event's sounds, a voice clip, an object's sound | the event's sounds and a clip: stopped (`skipsnd=`); an object's sound: waits, `skipstall=` |
| 250, 406, 410 | 245 | music loaded or faded; the load first waits for every stream (`func_0011e340(0)`) | the line of the START was stopped there (below), so the load goes on at once |
| 651, 726 | 7 | every stream, then a music change | the same |
| 443 | 282 | a voice clip (or all) | the same; later clips are never started |
| 580 | 11 | every stream, then the objects' banks | the same as 250 |
| 461 | not counted | every stream, then `func_00131f40` | the same as 250 |
| 512, the event's end (`func_001cd7e8`) | - | every stream | the same as 250 |
| 257, 385 | 465 | the voice set and the event bank loaded | passes: 256 and 384 load nothing in a skip run; a load begun before the START ends by itself |
| 579 | 21 | the sound transfers sent | ends by itself |
| 505 | 8 | a music track plays: the driver starts the section asked for with 504 at the end of a bar of the one before it | the driver's bars run no faster, and nothing makes the event's end wait for the script that stands in it: the hand-over is made at once and the end waits (`skipmusic=`, last section) |
| 575 | 0 | one sound of the event's bank | not handled; no room script calls it |

Until 2026-12-27 a voice clip playing at the START held every one of them but 409 until it had ended, and the guard did
not lift the skip run meanwhile (`skipvoice=`). The next section is about that.

### Checks

- `tests/host/skipguard_test.c`: 39 of 39 checks. The new ones give the test a stand-in sound driver with two sounds
  of the event's bank, one of the world's, one of the common bank and a voice clip:
  - in a skip run 409 passes at the script's next step, with one stop each, and the other banks' sounds play on;
  - an object's sound is left alone and still waited for;
  - a played event, another library and `skipsnd=0` stop nothing, and `skipsnd=0` is still lifted by the guard;
  - a lost stop is sent again every 8 frames.

  Four mutants fail it: the rule off by default, used in a played event, stopping every bank, and not stopping the
  clip.
- The disc's `LIBSSL.IRX` on the port's IOP code: the stop `(-8, -1, -1)` frees three playing sounds of the event's
  bank within one tick (1/240 s), and a sound of bank -1 played beside them goes on.
- Vita3K, sound on, guard off (`goto=2,1,1 skipscenes=1 skipchain=0 skipguard=0 scenelog=2`, the first two STARTs of
  `tests/host/pads/dc_hangar_skip_vita.txt`), room 4 entered at 3,476 and skipped at 3,660:

| | `skipsnd=0` | `skipsnd=1` |
| --- | --- | --- |
| 409 waits for | `-8/18135:0` and a voice clip | the same |
| stopped | - | 3,716 |
| room 5 | 4,330 | 3,732 |

  That is 598 vblanks (10 s) less black screen. The wait of the first run ends 752 vblanks after 3,578, which fits
  the length measured for 18135.
- Vita3K, the ordinary skip routes (`tt`, `di3skip`, `dc2skip`; `snd=0`) against batch 130's runs without the change:
  the same skip, room and `lifted` lines at the same frames, and `tools/vita/scene_facts.py` says "same scene" for each.
  409 never had to stop a sound in them, so they show that nothing else moved, not that the rule works.
- Not run: the console. Owed there, with sound on and `scenelog=2`: Disney Castle room 4 (`goto=2,1,1 skipchain=0`,
  `tests/host/pads/dc_hangar_skip_vita.txt`) and room 5 (`goto=2,5,6`, START 402 frames after the room change).
  Without `skipchain=0` the courtyard's skip runs on through room 4 before its first sound starts. Expected: a
  `skipsnd:` line, no `lifted` line, and the next room within a second or two of the START.

## 2026-12-27: the line spoken at the START (`skipsnd=`, issue 524)

### What was left

A START in the middle of a voice line kept the black "Now Loading..." screen until the line had ended, whenever the script
reached one of the other waits of the table above before library 409. The `tt` route shows it with the sound on (Vita3K):
START at 5,700, 44 frames into clip 7, and the event over at 6,072. The `sound:` line at 5,968 names the clip as the only
stream in use, with music load bit 51 set (library 250).

### Stopped once, at the START

`skipsnd=1` (the default) now also stops the voice that plays at the START, there and then. The other choice was #521's
way, a stop at each wait. The START is the right place:

- **The line belongs to the scene the player just skipped.** Stopped at the waits, it would go on over the black screen
  until the script came to one of them.
- **The waits have no single place.** Libraries 443, 461, 512 and 580 wait themselves, but the music changes wait in the
  load's callback and in a polled task (`func_001e8388`, `func_001e8338`, ...), whether or not the script stands in 250.
  461 was missing from this list until now. One rule at the START covers them all.
- **Nothing later is cut.** The stop is a command in the sound queue: it ends what was asked for before it. A stop at a
  wait can meet a voice that started in the skip run.

What happens to the rest:

| | In a skip run with the line stopped |
| --- | --- |
| a clip the script would start next (library 124) | not played: `func_001e0338` leaves it out in a skip run, as before |
| a clip the script waits for next (443) | passes: it asks whether that clip's stream is in use, and it is not |
| the line's message window | not tied to the voice (`msgwin.c` never asks for a stream). The skip run takes it down at its next step and the port frees its slot, as before |
| a clip asked for just before the START | the driver reports it a few frames later. A script clip (a stream of kind 1 that no object's sound slot names) is looked for in every frame of the skip run, so it is stopped then |
| an object's voice that plays as a stream of kind 1 (`func_001577a0`, an object with its own voice set) | in use at the START: part of the scene, stopped. Its slot of `D_00551670` frees itself once the stream has ended (`func_00157c60`) |
| an object's voice that starts in the skip run | left alone and waited for, as before: the skip can end in the field, where it is heard. Library 409 stops it, as since #521 |
| an object's sound (kind 0) | left alone; it ends by itself |
| the effects of the event's bank | left to library 409's rule |
| the next room's, the next event's or the field's voice | never reached: nothing is sent once the skip run is over or lifted. When a room load carries the skip on (`skipchain=`), only script clips are looked for |

- The stop is sent again every 8 frames while such a voice is still in use. `skipvoice=` stays as the net under it (a
  stop the driver never takes) and as the rule for `skipsnd=0`.
- `skipsnd=0`: as before #521, no sound is stopped anywhere.
- Log: `kh1-skip: frame 5700: skipsnd: the skipped scene's voice stopped: 1 clips: 856e3ac0`, with `(an object's)` after
  the address of an object's voice; at most four such lines a skip.

### Checks

- `tests/host/skipguard_test.c`: 57 of 57 checks (39 before). The stand-in driver now also has the objects' sound slots,
  and libraries 250, 443 and 512 as waits for every stream. The new checks cover the voices of the table above, with 409's
  own stop of a voice that starts in the skip run. Five new mutants fail it: no stop at the START, none after it,
  objects' new voices cut too, objects' voices of the START left, and voices still stopped after the skip run.
- Vita3K, sound on, the `tt` route with a second jump into Disney Castle's courtyard (`goto=3,0,0;2,1,1@7000`,
  `scenelog=1`), batch 132's build against this one:

| | batch 132 | `skipsnd=1` | `skipsnd=0` |
| --- | --- | --- | --- |
| START, in clip 7 | 5,700 | 5,700 | 5,700 |
| the voice stopped | - | 5,700 | - |
| the event over | 6,072 | **5,802** | 6,072 |
| the courtyard entered, its event started | 7,240, 7,266 | the same | 7,240, 7,268 |
| its message windows open and close | 7,418 to 8,590 | the same frames | each 2 frames later |

  - That is 270 vblanks (4.5 s) less black screen.
  - Pictures (`skipsnd=1` against batch 132): in the field (6,400 and 6,900) only the command menu differs. The route's
    DOWN at 5,900 now reaches the field, because the skip is over by then, so its cursor is one row lower. At 6,200
    Sora's idle pose differs a little too. In the courtyard, with the letter's text up (7,450 and 8,200), not one pixel
    differs. `skipsnd=0` against batch 132: not one pixel differs up to 7,250. After that the courtyard's event runs
    2 frames later, so its pictures show another moment; I take that as the room load's timing.
  - Music: with `sndrec=1` both builds sent the sound driver the same commands from the START to the last bank load, but
    for the new build's one `voice-stop`. The sequence load, music 0 and 1 stopped and started and the bank loads come in
    the same order, 4.5 s earlier.
- The voices after a skip (`goto=3,0,0;2,0,2@6500`): the Disney Castle library's event plays its first three clips at
  8,268, 8,948 and 9,536, the same distances as in batch 132's `dcscene` run, where nothing is skipped. No line says a
  clip ended early.
- `dc2skip`: the same `kh1-skip` and `kh1-scene` lines as batch 132's run, at the same frames. No voice plays at its START.
- **`di3skip` is not unchanged: it was held by a voice too.** Its START at 4,000 falls in a line. The same rooms, files
  and player positions come in the same order, with each `skipchain` as before, but sooner: with the route's `snd=0`
  Disney Castle is entered at 4,152 instead of 4,388. With the sound on and `frames=6000` the whole chain ends on
  Destiny Islands' beach at 4,884 instead of 5,126. There the HUD, the command menu and Sora are the same (5,400,
  5,600, 5,900); the palms, the water and the clouds are at another moment.
- The routes `tt` and `di3skip` therefore change after their START (`tt` with its own `snd=0`: over at 5,802 instead of
  6,066). Their counters after it (`tt`'s window 6,000-6,900) compare with a build before this one only with `skipsnd=0`.
- Not run: the console. Owed with #521's: the `tt` route with the sound on (`goto=3,0,0 skipscenes=1 scenelog=1`, START at
  5,700). Expected: the `voice stopped` line at the START, no `while a voice clip plays: not lifted` line, the field
  within two or three seconds, its music, HUD and command menu there, and the next line of speech heard in full.

## 2026-12-29: the music of a skipped scene (`skipmusic=`, `sndnext=`, issue 562)

### What was wrong

A player's report: no music in the fight with the first Darkside (the Dive to the Heart, world 0 room 4).

The scene before that fight changes its music section by section. Its script 5 has a VM of its own for that (VM 8):

| Step | What the VM does |
| --- | --- |
| 1 | polls a script variable, in a loop, until the scene's own VM has asked for piece 137 (library 504, "next") |
| 2 | waits until 137 plays (505), loads 138 on the other track, asks for it with 504 |
| 3 | waits until 138 plays, loads 139, asks for it |
| 4 | waits until 139 plays, clears the variable and polls again |

137 and 138 play once (6 and 12 s). 139 is the fight's music, a loop. "Next" is a mark: at the end of a bar the driver
stops the playing track and starts the marked one at that track's volume.

- **The skipped scene.** A skip run runs the script's timed waits at 128 vblanks a frame, but the driver's bars take
  their time. The scene was over in about 80 frames, while VM 8 still stood in its first 505. When the scene's own program
  ends the game drops all the script's VMs (`func_001c1f80`), VM 8 with them. 138 and 139 were never asked for, and the
  music stopped when the section then playing had ended. Any START before 139 was asked for did it: in the first 6 to
  19 s of the scene.
- **The port's own menu.** It holds the game's thread but not the sound. Open for 8 s or more in the first seconds of the
  scene, 137 started and ended behind it. VM 8's 505 then asked for a track that never plays again. The PS2 has no such
  case: its pause in an event freezes the music's tracks too (RPC 0xF with 2), and the port's pause menu for a scene stops
  the sound.

### The change

**`skipmusic=`** (config.txt; host `KH1_HOST_SKIPMUSIC`; default **1**; `host/port/sceneskip.c`), in a skip run:

- A 505 that waits for a section asked for with 504 makes the driver's hand-over there and then: one stop for the other
  track and one start for this one, at the volume the driver would have given it. That volume is the other track's
  own at that moment, also after a fade that was sent since (`kh1_snd_next_owed`, `host/port/snd.c`). Both commands go in
  one queue, so the driver does both in its next tick.
- The event's end (library 512) waits while another VM of the script goes on to a 505. So the scene leaves the music that a
  full play leaves. In the Darkside's scene that takes the time of two loads.
- What "goes on to a 505" means: the VM's way is followed on a copy of it, with the variables as they are, through what
  only reads (constants, variables, tests, jumps, timed waits). From the first other instruction on, its code is read to
  the label's end. VM 8 stands in its poll loop before the chain and again after it, with the 505s right behind the
  poll. A plain search of its code finds one there for ever: it held the event's end until the guard lifted the skip run,
  so every skip of this scene took 120 frames more.
- It is only done while `skipguard=1`: a VM that has a 505 ahead but waits for something that never comes holds the end for
  `skipstall=` frames (120) at most. Then the skip run is lifted and the scene ends as played.

**`sndnext=`** (host `KH1_HOST_SNDNEXT`; default **1**; `host/port/snd.c`): while a section asked for with 504 has not been
heard, the port looks at its track 15 times a second. When the script then asks about a section that has played and ended,
the answer is "plays", once. A look is about 110 instructions of the driver, once in 16 ticks; a tick of the played scene
is about 26,500 (Vita3K, frames 3,700 to 6,200: 26,482 in the released build, 26,463 now). So the state may last (a
section asked for and then never started stays asked for until the track's next load, start or stop) without costing
anything that shows.

Both leave everything else alone. A played scene sends no command of the port's and its waits get the driver's own answers,
but for the section that ended unseen. `0` is as before for each. Log:

- `kh1-skip: frame N: skipmusic: the next music section started now on track 1, not at the end of a bar (volume 3000)`;
- `kh1-skip: frame N: skipmusic: the event's end waits for VM 8, which has a music section to wait for`;
- `kh1-snd: frame N: sndnext: a music section had played and ended before the game looked: answered "plays" (1 so far)`.

### Every other skipped scene

Of the disc's 2,646 room scripts, six call 505, all in the Dive to the Heart. Nothing else is touched: no other script gets a
command, and `music_ahead` finds nothing in it.

| Room (world 0), script | 505 in | The event's end (512) | In a skip run now |
| --- | --- | --- | --- |
| room 1, 1 | VM 1 | none in this script | the hand-over at once |
| room 2, 1 | VM 0, its own scene's | after it, in the same VM | the hand-over at once |
| room 4, 1 (the arrival) | VM 1 | VM 0, after it has waited for VM 1 (`waitvm`) | the hand-over at once; the end needs no wait |
| room 4, 5 (the Darkside) | VM 8, three times | VM 1, which knows nothing of VM 8 | the end waits for the chain |
| room 4, 7 (after the fight) | VM 1 | VM 0, after `waitvm` | the hand-over at once, then the script's own fade |
| room 5, 0 | VM 0 | VM 0 later, and VMs 2 to 4, whose 512s come when VM 0's 505 is behind it | the hand-over at once |

- A skip run that a room load ends, with a section asked for and not yet waited for: the driver keeps the mark. When the
  skip goes on in the next room (`skipchain=`) its 505 is hurried there; else the script waits for the bar as played.
- A skip the guard has lifted: nothing is hurried and nothing is held any more.
- `snd=0`, or a disc without the driver: every 505 is answered "plays" at once. Nothing is sent and nothing is held.
- A 505 for a track that was started with 251 and not asked for with 504 is left alone: it plays at the driver's next tick.
- The music from before the scene is the track that the first hand-over stops, as the driver does at the end of its bar.

### Checks

- `tests/host/skipmusic_test.c`: 55 of 55 checks. `sceneskip.c` and `snd.c` as they are, over a stand-in for the script
  VMs and one for the driver's two tracks, which acts as the disc's driver was measured to. The Darkside's scene in the
  shape of its scripts, skipped at nine moments at two volumes, from the pause menu, and with a START inside a piece's
  load; a script that idles, one that waits for ever, no guard, a started track, a fade, a room change, no driver, a
  driver that starts nothing, and `skipmusic=0`. Eleven mutants fail it.
- `tests/host/sndnext_test.c`: 55 of 55 checks of `snd.c` alone, with every call at once and in the Vita's threaded order:
  the answers, the calls the driver does not take, what the looks cost, the volumes, and the lock. Thirteen mutants fail
  it.
- The disc's own `LIBSSL.IRX` with the disc's pieces 136 to 139 and 142 (not in Git), the threads' order, the same scene:
  - 28 skips (START at seven moments; loads of 6, 60 and 150 frames; volume 100 and 50 %), and 8 with the port's menu held
    for 20 s before the START: 139 plays 15 to 35 s after the scene in every one, at the volume 136 had, and 142 after
    the fight.
  - 40 played scenes with the port's menu held for 5 to 40 s at ten moments: with `sndnext=1` all play on; with
    `sndnext=0` 17 end silent.
- The game in Vita3K, its sound recorded (`sndrec=1`) and the recording replayed through the driver:

  | Run | Released build | With this change |
  | --- | --- | --- |
  | The scene skipped | 137 ends 6 s after it began, then silence to the run's end (22 s) | 137, 138 and 139 begin 0.2 s apart; 139 plays to the run's end (32 s). The skip takes 76 frames (before: 80) |
  | Played, a frame of the first seconds held for 22 s (`hold=`, as the port's menu holds the game) | 137 ends in the hold, then silence to the run's end (75 s) | the game goes on to 138 after the hold, 139 follows and plays to the run's end (43 s) |
  | Played, nothing pressed | 136, 137 (12.3 s later), 138 (6.2 s), 139 (12.3 s) | the same 42 music calls in the same order, the same times apart |

  The same with START 22 frames into the scene. In neither did the scene's end have to wait for VM 8: a section loads in
  about 12 frames there. That wait is covered by `skipmusic_test.c` and the driver's 28 skips above.
- Not run: the console.

## 2026-12-29: the first blow after a skipped scene (`skipai=`, issue 565)

### What was wrong

With the first Darkside facing Sora (issue 565's own fix), a player who skipped the scene before the fight was hit within 8
frames of its end. After the scene played in full the first blow comes about 380 frames after it.

A scene that moves an enemy holds it: message 14 to the object (script libraries 55, 151, 347, 378) sets bit 32 of its
`x440`. When it is done it hands the enemy back with message 13 (54, 150, 346, 377). From then on the enemies' update
(`func_0013a0f0`) runs the enemy's own script, once a frame. The waits of such a script subtract the frame's length
`D_002BBDFC`, and that is 128 vblanks in a skip run, as for the scene's own waits.

| Frame (E: the scene's end, library 512) | The Darkside's scene, script 5 (world 0 room 4) | The Darkside's own script |
| --- | --- | --- |
| E - 2 | VM 5's label 16 hands it back (54); the scene's VM 1 waits for that label | first step: 128 vblanks |
| E - 1 | VM 2's label 19 hands Sora back; VM 1 waits for it | 256 |
| E | VM 1: 112, 114, 512 | 384 |
| E + 1 | the pad's read clears the skip bit, but this frame's length was set at the end of the last one | 512 |

(These are the game's own frames. The frame numbers in the log and in this text count vblanks, two to such a frame here.)

Its script plays an animation (0xDC), waits 384 vblanks and strikes. In a played scene those 384 vblanks pass after the
scene; in a skipped one they were over when the player got the controls. Every frame that `skipmusic=` holds the scene's end
(above) adds 128 more.

### The change

**`skipai=`** (config.txt; host `KH1_HOST_SKIPAI`; default **1**; `host/port/sceneskip.c`): an enemy that a scene hands back
in a skip run stays held until the frames have their normal length again, two frames after the scene's end. Its message 13
is taken out of the queue when the script sends it (`hand_over`) and sent then, at the pad's read (`ai_release`).

- **Only the hand-back waits; what the scene does to the enemy is not touched.** The scene moves its actors by messages from
  its own script while it holds them, and those go through at once, held or not. An enemy's own script is another thing: an
  object script (`x144`), which the enemies' update runs only when nobody holds the object. So flags, items, party and
  positions are the ones the scene leaves, and the scene ends in the same frame as before.
- **An enemy** is an object with a script of its own (bit 48 of its `x370`) that the enemies' update runs (`x408`): the
  Heartless, the bosses and those Sora duels on the islands. Sora, the party and the people of a room are handed back at
  once, as before.
- An enemy that the scene holds again before its end is forgotten. One that is removed gets nothing. A new room drops them
  all. Before a script clears the field (libraries 470 and 471: every enemy that is not held is removed) they are handed
  back, so the same ones go as in a played scene.
- It works only with `skipguard=1`: a scene that waited for something an enemy's own script does would stand still, and the
  guard would lift the skip run and with that hand the enemy back.
- `skipai=0`: as before. A played scene is the same with both values: in frames of normal length nothing is kept.
- Log: `kh1-skip: frame N: skipai: 1 enemies handed back to their own scripts now (the last 30000): the scene asked for it
  from frame M on, in the skip run`.

### Every other skipped scene

Read from the disc's room scripts and object tables: 1,170 different scripts; 103 of them have a VM for an object with a
script of its own, and 98 of those have an event end.

| Where they hand it back | Places | What the scene waits for between that and its end |
| --- | --- | --- |
| before the end, in the same label | 239 | in 181 only other VMs of the script; in the rest timed waits (91 vblanks at most), the end of its sounds, music loads, a camera path, message windows |
| before the end, in a label that the scene's own VM starts and waits for | 12 | the same |
| after the end (five of them in the islands' three-on-one: one VM's 512, then a variable the other two wait for) | 148 | - |

The places are counted in the code as it is written. With its jumps followed, seven of the 239 have no event end after them:
in five of the islands' duels (`di01`) the label they call has run 512 just before, and in two Colosseum matches (`he07`,
areas 5 and 6) the script's opening has already ended the event. The longest timed wait on a real way to the end is 91
vblanks (`ew31`, script 4).

No scene waits for something that an enemy's own script does, so none of them can hang on an enemy that is still held.

**What it does not cover:** an enemy that no scene held, one that the scene creates, and one that was handed back before
the START. Their scripts still run at 128 vblanks a frame until the skip run is over. In the first Darkside's scene that
is a START in its last two frames: the first blow then comes 128 or 255 frames after the end, not about 382 (the test).

### Checks

- `tests/host/skipai_test.c`: 102 of 102 checks. `sceneskip.c` as it is, over a stand-in for the script VMs, their messages
  and the length of a frame, in the game's order. The Darkside's scene and five other ways to hand enemies back, each played
  and skipped at six moments: the blow comes no sooner after a skipped scene than after the played one, and at most 40 frames
  later. START in every frame around the hand-back; the message queue's end inside each of the calls in turn. The scene's own
  length, Sora, the order of the other messages, an enemy held again (also under its other id, with every enemy, by its own
  VM), a scene that waits for the enemy, a cleared field, a removed enemy, another room, a full queue, no guard, and
  `skipai=0` (the blow a frame after the scene). Twenty-three mutants fail it.
- The game in Vita3K, the boss facing Sora, nothing pressed after the scene. Sora's place is logged every 16 frames; the
  first blow moves Sora:

  | Run | The scene's end | First blow, frames after it |
  | --- | --- | --- |
  | played | 6,156 | 372 to 388 |
  | skipped, `skipai=0` | 3,604 | at most 12 |
  | skipped, `skipai=1` | 3,604 | 380 to 396 |
  | skipped 22 frames into the scene, `skipai=1` | 3,434 | 374 to 390 |

- The played scene is the released one but for the boss's heading: of eight pictures from the scene and the fight, seven are
  pixel for pixel those of the released build with issue 565's constant put in its memory. The eighth differs by 1 in the
  window's top row.
- Not run: the console.
