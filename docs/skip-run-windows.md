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

## A skip that a room load ends (#463, `skipchain=`)

2026-12-18, branch `fix/463-skip-load-event-bit`.

### What the log showed

The owner's Vita play of 0.8.306 (`runtime/hw-0.8.306-play/kh1.log`, `skipscenes=1 scenepause=1`): Traverse Town's event
in world 3 room 0 (`tw01_t021.evm`, from frame 10,992) was skipped from the pause menu at 12,338. Its script changed the
room to world 15 room 0 (12,418), and at that room's script load the skip run was over (12,475), with no `event ends`.
The event bit stayed set and the HUD's gauge was not drawn until a second skip ended an event at 18,544. It looked like a
stale bit.

### The cause: the bit was never stale

A room's script load (`script_vm.c`'s `func_001c2ec8(p, 0)`) clears the skip run's bit 0 *and* the event bit 1
(`func_001c29d8`). It then runs the room script's first instructions in the same call. A story scene that goes on in the
next room starts there at once (`func_001cd748` raises bit 1 again). So the pad read after the load sees bit 0 clear and
bit 1 set, and there is no `event ends` edge.

The log shows that the rest of the scene played, not the field:

- world 15 room 0 loaded `pc01_o041.evm`;
- world 3 room 4 (15,897) loaded `tw05_t011.evm` and voice set `tw_008`;
- world 3 room 5 (17,449) loaded `tw06_t011.evm`, `tw06_t012.evm` and `tw_009`;
- the player's position stayed still in each room while the camera moved and its field of view changed;
- `kh1-scene: event 10992-18544` counted 10 voice clips.

The gauge was hidden because three more parts of the scene played in full. The owner's second START skipped the last
part. The game itself treats such a scene as one event: the `dcscene` route's event runs from 3,063 to 12,125 across
world 2 rooms 0 and 3 and world 1 room 0, with no edge at its loads.

### The fix: the skip goes on into the next room (`skipchain=1`)

`host/port/sceneskip.c`: when a skip run's bit 0 is found clear, the run checks how it ended. If a room change has
happened since the skip started (`kh1_room_changes`, `host/null/room.c`) and the guard did not lift it, it ended at a
load. If the new room's script has raised the event bit and `event_skippable()` holds (in the field, no menu or pause, no
choice waiting, not the name entry), the skip run is started again there. The windows' bookkeeping is reset first, as
at every skip run's end. One START now skips the whole scene, up to where the player plays. The log has one line a
room:

```
kh1-skip: frame N: skipchain: the skip run ended at a room load (world W room R) and that room's script runs the scene on: the skip goes on (K so far)
```

If the new room's event cannot be skipped at that read, the skip ends there and the log says so (`skipchain: the next
room's event (bits X) cannot be skipped now: the skip ends`). These cases are not carried on:

- a skip the script ended itself (library 477);
- a skip run the guard lifted;
- a load into a room with no event.

The switch is config.txt `skipchain=` (host `KH1_HOST_SKIPCHAIN`), default 1. `skipchain=0` is the old behaviour: the
skip ends at the load and the next room's part plays.

### Tests

- `tests/host/skipguard_test.c` (26 checks). With skipchain=1, a skip run is carried over a load whose room raised the
  event bit, carried over a second load, and ended when the scene's last part ends. With skipchain=0 the skip ends at
  the load. Five cases are not carried: no room load (library 477), a lifted run, a room with no event, an event out of
  the field, and skipchain=0.
- Vita3K, VPK `build/VPK/KH-Vita-0.4.0.vpk` from this branch, route `di3skip` (`di3_skip_vita.txt`, `goto=1,3,10`,
  `skipscenes=1 scenelog=1 frames=9000`). This is Destiny Islands' first day's end, skipped at 4,000; its script loads
  Disney Castle. Runs are in `runtime/autopilot/runs/issue-463-1/` (not in Git).

| run | after the skip | `event ends` | gauge arcs (`hudnat=1`) |
| --- | --- | --- | --- |
| `di3chain` (skipchain=1) | carried at world 2 room 0 (4,414), world 2 room 3 (4,798), world 1 room 0 (5,020); `the event ended in its skip run` at 5,120 | 5,120 | 0 in the skip, then 215-305 a window from 5,220 to 9,000 |
| `di3nochain` (skipchain=0) | skip run over at 4,414; Disney Castle's scene plays; world 2 room 3 at 8,640 | none by 9,000 | 0 from the skip to 9,000 (bits 2) |

`di3nochain` repeats the owner's case: the skip run ended at a load with no `event ends`, and the bit stayed set
through the scene's later parts.

The other routes, from the same VPK:

- `dc2skip` (`frames=7000`; the regression route above).
  - Its expected lines are all still there: START 3,330, window 0 (template 1) freed at 3,332, world 2 room 4 at
    3,476, skip run over at 3,490.
  - The skip is now carried on through Disney Castle rooms 4, 5 and 8 and Destiny Islands rooms 9 and 5 (3,490 to
    3,974).
  - At 4,250 the guard lifted the skip run in Destiny Islands room 5 (no script moved for 120 frames). The rest of that
    event played, `event ends` came at 5,264, and the gauge was back at 270-306 arcs a window.
  - The `dc_hangar_skip_vita.txt` pad's later STARTs (3,660 and 5,700) were timed for one skip a room. With
    skipchain=1 the first START already skips those rooms.
- `tt` (`goto=3,0,0`, `frames=7000`): its `kh1-skip` lines are the same as `runs/vita/batch-110/tt/run.log`, line for
  line. The event is skipped at 5,700, held by a voice at 5,968 (not lifted), and ends in its skip run at 6,066. No room
  load happens in that skip.

## No speech window after a chained skip: not the skip (#466)

2026-12-18, branch `fix/466-chain-windows`.

### What was reported

After a chained skip (`skipchain=1`) of Traverse Town's `tw01_t021` scene, an NPC talk in the hotel (world 3 room 5,
Yuffie) showed no speech window or text, and the skip itself took about 20 s.

### What the runs showed

The routes use the owner's card, as its own Vita3K card folder (`ux0:data/kh1/mc-owner466`). The pads are
`tests/host/pads/tt_hotel_talk_vita.txt` (chained skip), `tt_hotel_talk_nochain_vita.txt` (`skipchain=0`, a second
START in the next room) and `tt_hotel_talk_noskip_vita.txt` (the scene played in full). Grabs use `CAPTURE=1 hold=`.
Runs are in `runtime/autopilot/runs/issue-466-1/` (not in Git).

- **The talk was missing in all three routes**, chained, not chained and not skipped. So the skip is not the cause.
- **The game's window state was right.** The `scenelog=1` window dumps (below) showed the talk's window held, open and
  placed (`kind 2`, a bubble, `anim 13`, scale 1). The fields matched Riku's window on Destiny Islands
  (`di_chain_talk_vita.txt`), which is drawn.
- **Switching the port's keys off one at a time:** only `srcop=0` brought the window back. `srctex=0`, `clutsrc=0`,
  `clutnostore=0` and `imgtrust=1 ldsrc=0 texsrc=0` did not.
- **The cause was the palette slots.** With srcop on, the GS worker's palette cache ran full in that room. Its `srcop=`
  line showed `palette caches full: worker N` in the thousands. A CLUT load with no slot is drawn with no palette.
  The fix is in docs/emulation-map.md, "The consumer's slots: 32, not 96": `srcopn=` is now 32 by default, so the
  worker's cache has 224 slots instead of 160.
- **The HP gauge had the same cause.** It was also not drawn in that room after the scene. With `srcopn=32` it is
  drawn again (grabs at 7,290).

The 20 s is the game's own skip time, not a fault. A chained room's skip run takes about as long as the same room's
skip without the chain (about 425 frames against 420). Each room of the scene still runs its script in skip mode, and
the port does not change the game's skip timing.

### The window dumps (`scenelog=1`, off by default)

`host/port/sceneskip.c` prints the four message-window slots, around each skip run and every 30 frames while a window is
held:

- the bookkeeping (`wst`, template, state, callback, text, buffer);
- for a held window, its draw fields (`f6`, `anim`, `kind`, `f1c`, position, size, scale).

With `scenelog=0` nothing is printed.

## A skip that passed a question (#536)

2026-12-28, branch `fix/536-skipping-the-weapon-choice-cutscenes`.

### What was reported

A player on a release build: skipping the scene around "are you sure of your choice", after picking up the sword, the
shield or the staff in the Dive, crashes the game.

### The cause

A script asks with library 88 (`msgwin.c`'s `func_001cac98`). It looks for the open window of a template, puts the
choices in it and raises the "a choice waits" bit (`D_00389C90.f3070` bit 32). Library 89 waits for that bit, and the
answer (1 for the first choice, 2 for the second) goes to a script variable.

START was already not taken while that bit is up. But a START before it, in the lines or while the question is still
being typed, started a skip run, and in a skip run no window opens (libraries 0 and 177 return at once). Library 88
then found no window and returned without asking. The variable kept what it held, and the scripts of the Dive's
pedestals (`dh01.ard`) set it to 0 first, which is no answer:

- **Take a weapon** (script 4): neither the "yes" nor the "no" branch ran. The event ended with the weapon neither kept
  nor put back, and Sora still on the pedestal with it in his hands.
- **Give one up** (script 5, which also asks the last question, "is this the form you choose?"): the script went past
  both branches to its last instruction, without its own end of the event (library 512).

Either way the pedestal, with Sora still on it, starts its event again (40 frames later in the first case). The second
event loads its scene file `dh01_t011.evm`, and on that frame the game steps an object's motion whose data pointer is no
pointer (0, or 0x9e70 in the give-up round): `func_00164f18` reads through it, called by `func_00130c28` from the
object's motion step `func_00130f18` (`decomp/src/obj/objmotion*.c`). On the console such a read is a data abort, which
fits the crash the player reported.

### Reproduced in Vita3K

New Game, `tests/host/pads/di_start.txt`'s start of the Dive (the sword taken, the shield given up), `skipscenes=1
cdasync=0 snd=0 scenelog=2`. Runs are in `runtime/autopilot/runs/issue-536-1/` (not in Git).

| build | START | what followed |
| --- | --- | --- |
| develop 1142e955 | 6,801, the sword's first line | event over 6,817, started again 6,857, `dh01_t011.evm` and the fault at 6,861 |
| develop 1142e955 | 7,061, the question being typed (twice, the same) | over 7,075, again 7,115, the fault at 7,119 |
| develop 1142e955 | 9,101, the shield's first line | no end of the event; the file loaded again and the fault at 9,121 |
| release v0.3 (720b7c2c, the oldest with the pause menu) | 7,061 | over 7,075, again 7,115, then the same fault |

The fault is at the same place in every develop run (PC `81081514`, LR `81080dd9`). Vita3K does not stop at it: it
logs it again for ever, 10 GB in five minutes, so such a run needs a limit on `vita3k.txt`.

### The fix: the skip ends at the question

The answer is the player's, so a skip run now ends where the script puts a question up (`host/port/sceneskip.c`,
"The questions"):

- **Seen before it is reached.** When a skip run comes to a window's open or a message, the script's code is read on
  from there. If it reaches a choice with that window still up, the skip run is lifted, as at the name entry. A close of
  that window (library 2, or 107 for one that closes by itself) or a wait for all windows (33) before the choice means
  that the line is not the question's, and it stays skipped.
- **Put up whole.** The script waits at that instruction until the skip run is over: its windows taken down, their
  bookkeeping reset, and `D_002BC740` (the frame's copy of the skip bit, which the window tasks read) at 0. Then the
  question's text and its choices come up as in a full play.
- **A window that an earlier part opened.** Where the question's text goes into a window that an earlier label opened
  (Traverse Town's `tw06`, the Dive's islanders in `dh06`), that window was never opened in the skip run. It is opened
  at the message, as library 177 would.
- **START while the question comes up** skips nothing: it is the game's, as START at the question already was.
- **START after the answer** skips the rest of the scene, up to the next question. The answer is kept.

This is part of `skipguard=` (host `KH1_HOST_SKIPGUARD`), on by default. `skipguard=0` passes the question as before.

All 141 choices in the disc's room scripts were checked against this rule offline: 140 come after such an open in the
same label, the last one (`tw06`) after its message only. None is in a label that the script's load runs, where a wait
would never end. Limit: in `tw06` a second window, opened in another label, is not put back after a skip, so its text
is missing; the question and its choices are there.

The log has these lines (the last two only with `scenelog=1`):

```
kh1-skip: frame N: skipguard: a question for the player: skip run lifted (K so far), the event goes on as played
kh1-skip: frame N: the question comes up (template T; K so far)
kh1-skip: frame N: START while a question comes up (template T): nothing is skipped
kh1-skip: frame N: a choice: template T, variable V (it holds H)
kh1-skip: frame N: the choice answered: A
```

With `scenelog=2` each event's start and end, and each room change, also lists the bytes of the save image
(`func_00232cc0`'s blocks 0-3) that changed, to compare a skipped event with the same event played.

### The Dive with the fix

Vita3K, batch 135's build (611b658f) relinked with this branch's `sceneskip.c`. One route walks each of the three
questions with yes and no: the sword no, the sword yes, the shield given up no, yes and then "maybe not", the staff
yes, the shield given up yes and "yes". `all-skip` presses START in the first line of every event and again after each
"yes" to giving a weapon up; `all-ref2` is the same walk with no START.

- In `all-skip` all eight questions came up, 44 to 64 frames after the START, and took the answers given. Pictures of
  the first seven show their text and choices; the last one is in the log only. The skip run was lifted 2 to 4 frames
  after each START.
- The save image's changes at each event's end are the same in both runs, line for line: the weapon kept (`d00`, the
  script's byte 256) and the progress (`1501`, its byte 2817).
- The last "yes" sets the stats, the weapon given up (`d01`, byte 257) and the items, logged at the room change after
  it. Sword kept and shield given up: the same bytes with STARTs (`fix-at`) and with none (`yes-ref`). Staff kept and
  shield given up: the same with STARTs (`all-skip`) and with none (`all-ref2`). All 21 lines of these two runs
  (questions, answers, saved bytes) are the same.
- START at each moment (`fix-at`): while the question was being typed (7,061) and at the question (7,200, 9,320, 9,420)
  it skipped nothing. It is the game's own pause there: the picture stands still, with nothing written on it, until the
  next START. After the sword's "yes" (7,351) it skipped to the event's end (7,371), with the sword kept. After the
  shield's "yes" (9,561) it stopped at "is this the form you choose?" (9,607).
- `dc2skip` (above; a skip chained from room to room, with no question on the way) gives the same skip lines as batch
  134's run, 41 of 41, the window dumps left out.

`tests/host/skipguard_test.c` plays small scripts with a question, with a START at every frame in turn, both answers and
three orders of the pad's read, the scripts and the window tasks in a frame, and does the same through the pause menu's
"skip".

From the pause menu (2026-12-28, the 0.4.6 release build of 1adc9af9 in Vita3K, `runtime/release-next/pausemenu/`):
the pad file ends as the scene starts, and real button presses choose "Skip scene".

- The sword's scene: START at 6,845, the question at 6,851, its choices at 6,911, answered with circle at 6,997; the
  scene plays on to its end at 7,405. The shield's: START at 9,001, the question at 9,007, its choices at 9,047.
- START after the shield's "yes": skipped at 9,885, "is this the form you choose?" at 9,889, its choices at 9,929,
  answered with circle at 10,059.
- The sword's scene with `skipguard=0`: `a choice: ... NO WINDOW, passed with no answer` at 6,847, the next event starts
  at 6,899, and the game crashes. This is the crash of #536, by the report's own steps.
- A run by keys can miss presses in Vita3K: none arrived while the game's own pause was up (it draws nothing), and in
  one run none after the first START. Pad files do not: `fix-at` pauses and resumes at a question with STARTs at 7,200
  and 7,220 and answers at 7,300.

On the console (0.8.324, `choice`, a pad file's STARTs, which skip without opening the menu) all eight questions came up
and the nine save values were as expected.

Not run, covered by the host test only: a question whose text goes into an earlier part's window (`dh06`, `tw06`), START
after a "no", and START at the last question. No run with a skip kept the shield, or gave up the sword or the staff.
