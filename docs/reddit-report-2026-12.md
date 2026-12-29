# A player's report from Reddit (2026-12-12): triage against the code and the owner's logs

A player posted notes after ~10 hours on Proud mode. They have no GitHub account, so this file stands in for the
issue. Their build was most likely the public **v0.3** pre-release, in English. No log of theirs was available. The
owner could not measure on the Vita for this pass. Everything below comes from the code and the owner's own logs in
`logs/` (builds 0.0.258-0.0.266 and 0.3.1-0.3.9). Those logs cover these worlds by number (decomp
`roomload.c`'s prefix table `D_002BCC28`):

- 0 dh, Dive to the Heart;
- 1 di, Destiny Islands;
- 3 tw, Traverse Town;
- 5 tz, Deep Jungle;
- 8 al, Agrabah;
- 11 he, Olympus Coliseum.

There is no log of 4 (aw, Wonderland) or 12 (pi, Monstro).

Each item says what the code and the logs show, what changed, and what is still owed.

## Fixed in this pass

### "Skip cutscene ... the Now Loading will freeze, but the game can still be heard" / Olympus "stuck on Now Loading after Hades' scene"

**What the screen means.** The "Now Loading" line appears only during the game's skip run.

- `game/field.c` `func_00100448` copies the skip run's bit (`D_0037A378` bit 0) into `D_002BC740` every field frame.
- `screen/brightfade.c` `func_00106000` then draws the screen black. After 120 frames it adds system message 0xF
  (`func_00105fc8`).

So a "frozen Now Loading" with the sound playing is a skip run that has not ended. The skip run is the port's skip
(`host/port/sceneskip.c`, [skip-run-stalls.md](skip-run-stalls.md)). It is not a load.

**Why it lasted.** Since 2dbd1b09 (in v0.3), `skipguard` lifts a skip run in which no script moves. It used to wait
300 game frames.

- The skip run's scripted waits end in the frame they start, at 128 vblanks a frame. So a still skip run is waiting
  for the player: a race, a fight, a choice.
- But 300 game frames are 10-20 s of black at the 15-30 pictures a second of the heavy rooms.
- The owner's 0.3.7 log has one such case. Dive to the Heart, `dh01_t011.evm`: START at frame 9,840, lifted at
  10,916. That is 1,076 frames of black, 300 of them standing still, and then the event went on.
- The 24 other skips in the logs ended by themselves within 24-482 frames: Traverse Town, Agrabah, Dive.

**What changed.** The guard's window is now `skipstall=` frames, **default 120** (config.txt `skipstall=`, host
`KH1_HOST_SKIPSTALL`).

- A skip run lifted too early only plays the rest of its event, with its messages.
- `tests/host/skipguard_test.c` checks 120 by default and 300 with `skipstall=300`. It passes 11 of 11.
- The guard-off mutant still fails it.

**"It thinks you're in a cutscene" / "it skipped the race with Riku".** This is what a lift does by design. The event
goes on as played, from where its scripts wait. The race is the player's again, but its start was already run in the
black. See skip-run-stalls.md, run `g3`: positions as the unskipped event's.

Nothing in Final Mix's own code ever sets the skip bit (sceneskip.c's header). So events that wait for the player
cannot be skipped whole. Only lifted. Shortening the black is the part the port controls.

### "Shortcuts button mapping doesn't change on-screen prompts when you switch to the western X / O"

**How swapping works.** `swapox=1` (port menu "Confirm button") swaps circle and cross before the game reads the pad
(`host/vita/pad.c`).

**Why the prompt was wrong.** The game's pad table `D_002C5990` gives L1's three shortcuts to circle (0x80000),
triangle (0x100000) and square (0x200000). Cross is the jump. The shortcut frame (`hud/cmdmenu.nostrict_nofill.c`
`func_0023a490`, sprites `D_0064FD60` parts 1-4) only has the circle, triangle and square glyphs. So with the swap,
the frame said circle while physical cross cast it, and there is no cross glyph to draw instead.

**What changed.** New `swapoxl1=` (default 1, only with `swapox=1`).

- A circle or cross **pressed while L1 is held in the field** (game state 3, field menu closed) is left unswapped. The
  circle the frame shows is then the circle that casts, and cross jumps, as in the Japanese layout.
- Each button keeps the mapping it was pressed with until it is let go. So an attack (cross) held before L1 does not
  turn into a jump.
- Menus and every other mode swap as before. `swapoxl1=0` is the old behaviour.

Checked on the Mac with `swap_ox` alone: 15 cases, including the held-before-L1 case, the field menu, a non-field
state and the switch off. `pad.c` / `menu.c` compile with the vitasdk. Not seen on the console.

Not changed: the customize menu's shortcut page and the tutorials' text still show the Japanese layout's glyphs.

**2026-12-13, after the owner's test:** the owner wants cross to cast, with the icon changed instead. So
`swapoxl1` is now 0 by default (cross casts under L1 too), and `swapicons=1` (new, default on) draws the HUD's circle
icon from the cross's cell of the HUD atlas, and the cross from the circle's (host/ovr/hudicons.c; atlas
`command2/uitex.bin` image 1, circle at texels 56-71, cross at 74-89, row 110-125). Host check with `KH1_HOST_SWAPOX=1`,
the owner's Agrabah save and L1 held: the shortcuts' frame sprites came through, and the one at u 56-72 (the circle)
was swapped, while triangle (92-108) and square (110-126) were left as they are. Not seen on the console.

## Fixed since

### Monstro: "aside from the initial shipwreck area, every other area is completely black, with heavy FPS drops"

**Cause found and fixed on 2026-12-28 (#413, config `clutcpu=1`).** It is the renderer, and only rooms whose map
animates palettes have it. All six chambers share one such map; the Mouth's map has none. The passes that cross-fade the
palettes gave the pages of *all* the room's palettes to a render target that had just been made. The palettes beside the
animated ones were then read back as zeros, so the walls and floors were black. The drops were the waits for those
readbacks, 820 ms in every 2 s window on the console. See [gs-clut-readback.md](gs-clut-readback.md) "The palette
animations on the CPU".

**This section was wrong before.** It took Monstro for world 15 and said that its state and its draw stream were sound:

- Monstro is world **12** (pi). World 15 (pc) is Hollow Bastion.
- The host run of 2026-12-12 used `KH1_HOST_GOTO=15,1,0` and loaded `pc00_02.bin` and `pc02.ard`, so it was in Hollow
  Bastion. What it found there (no NaN, `nankeep` 0, every overlay as native C, no invalid access in 2,350 frames) says
  nothing about Monstro.
- The two causes it guessed at, a NaN in the player or the camera ([black-after-scenes.md](black-after-scenes.md)) and
  an overlay that is not pinned, were not the cause.

## Explained, not fixed (need a log or a route)

### No EXP counter when killing Heartless; the munny counter does not show

The two parts are:

- `hud/counter.nostrict.c`: a five-digit counter at (25, 238), set by `obj/prize.nostrict.c` `func_00244a10`. Most
  likely munny.
- `hud/lblnum*.c`: labelled numbers over an actor, most likely the EXP.

Both send their own drawing environments (`D_0065FB30`, `D_00668E20`), and both are in the HUD anchor / marker
tables (`host/port/hudanchor.c`). No log line counts them. The host's shots do not draw the HUD's textured sprites
(command-triangle.md "Host"), so the host cannot settle it.

**The owner (2026-12-12):** neither has ever shown on the Vita, in any build.

**Host, 2026-12-12.** What was ruled out:

- **The game side.** `func_00244a10` / `func_00244f28` / `func_00244be0` built alone in 32 bits (stubbed actor checks)
  give 4 sprites, 101 qwords, every frame once started. The prize table (`D_00304DB0`, read from the ELF) gives
  munny 1 / 5 / 20 to the counter. A host run (DJ fight route, the counter started at frame 2950 and a label at
  2960 by a temporary host hook, since reverted) sends both: the counter's staging 75 / 125 qwords for 75 frames,
  the label's 100 qwords for 42.
- **The recorder** (pipes.c, the code the Vita runs): `KH1_HOST_CMDDUMP` of frame 2978 has the two parts' draws in
  passes 5 and 6 of the 3D target (1a00), with the key `tri add/1/1 mask f z always/w | p4 mod uv pre 1,0 floor`.
  Texture entry 21 with palette 26 is also drawn, in pass 7, by HUD parts that do show; those draws differ only by
  their blend (`add/1/1-sa`, `pre 1,0`).
- **The fragment shader** for that key (shadergen.c, exact, fast and fast-direct forms) run on the CPU
  (`kh1_shader_run`): 0.8 / 0.6 / 0.2 at As 0x80 comes out unchanged, nothing discarded.

So the parts are made and recorded right. What is left is the Vita's GPU side for one blend: the GS's
Cs x As + Cd (ALPHA 0x48), which vitagl.c sends as GL ONE / ONE. The only other HUD users of ALPHA 0x48 are
`dmgnum` and `oneshot`.

**Diagnostic in the next VPK** (`hudadd=`, on by default; `hudadd=0` turns it off). vitagl.c counts the additive
draws with no depth test (`ONE / ONE`, Z always). main.c's window line is
`kh1-vita: hudadd=1: additive HUD draws (munny counter, EXP labels) N: N drawn, N left out`. The first 24 such draws
are each logged as `kh1-vgl: hudadd: frame N: drawn | <skip reason>; ...`, with the target, scissor, texture,
program form, colour mask and pipeline key.

**Owed:** a log where the owner picks up munny and kills a Heartless. The log settles which of these it is:

- No `hudadd` line: the draws never reach the GPU thread. The cause is before vitagl.c (the GS worker or the
  natrec path on the Vita).
- `left out`: the logged reason names the step.
- `drawn`: the draw is sent with a bad scissor, colour mask or target, or vitaGL's ONE / ONE blend draws nothing.

**The owner's 0.4.2 log (2026-12-13).** The additive draws were all drawn and none was left out: 120 a window, up to
363 while munny was picked up. They went to the 3D target (rt 3, 678 x 384) with a full colour mask, so the numbers
are drawn but come out invisible. The 24 lines logged were a title-screen glow, drawn once a frame with texture 19.
The log now keeps 4 lines of that first texture, then 24 lines of any other additive draw. Each line has the first
vertex's position and its RGBA as sent. An alpha of 0 there would make the additive term Cs x As vanish. Owed: those
lines from the next log.

**The owner's 0.4.3 log (2026-12-13).** The owner: the "munny" and EXP words show, their numbers do not. The 24
lines again went to the title (GL textures 19 and 21, first vertices with alpha 00 to 55 as the logo fades in). The
host's frame 2978 dump (`KH1_HOST_CMDDUMP`, munny counter up) splits the counter's draws by texture:

- entry 21, palette 26 (TEX0 `de409500`, CLUT 3fd8 CSA 2): uitex image 1, where "munny" is. It shows.
- entry 61, palette 64 (TEX0 `de409700`, CLUT 3fd8 CSA 6): the digits (`func_00244be0` draws them from
  `D_00426820`, uitex image 0, whose last two rows are 0-9). They do not show.

Both have the same blend (`add/1/1`, `pre 1,0 floor`, Z always), so vitaGL's ONE / ONE is not the cause. What is
left is the digits' texture or palette on the Vita: the texture cache's copy at TBP 0x1700, or CSA 6 of the CLUT at
3fd8 (no other HUD draw reads CSA 6). An override of `func_00244a10` (host/ovr/hudicons.c) now counts the counter's
starts, and each of the first 3 makes vitagl.c log the next 24 additive draws of any texture, each with a second
line: `tex0 <TEX0> slot N palette N texmiss N, first vertex uv U V`. A texmiss above 0 names a texture not bound;
otherwise the slot and palette say what the GPU read.

**The cause (2026-12-28, #538).** The digits' texture was right and their palette was empty: in the Vita's own
`hudadd_0.bin` all 256 palette words are 0. The HUD's palettes are one 16 x 16 CT32 image of 1,024 bytes on the PS2.
`hud.c` `func_00239368` uploads it from `D_00648230`, but the decompilation has it as two variables, `D_00648230`
(0x180 bytes, CSA 0-5) and `D_006483B0` right behind it (CSA 6 and 7). A port's linker does not keep them together: in
batch 135's build they are 200 KiB apart, so the rows for CSA 6 and 7 went up as another variable's zeros. An additive
sprite with a zero palette adds nothing. That is why the blend, the shader and the draws all checked out.

The same two rows belong to more than the numbers. uitex image 0 (CSA 6) is also `dmgnum`'s, three pieces of each
lock-on mark (`marker`) and the first piece of the shortcut menu (`cmdmenu` `func_0023a490`); image 4 (CSA 7) is the
action marks' (`actmark`) and the party marks' (`partymark`). None of them can have shown in a build before the fix.

**Fix:** `host/ovr/hudicons.c` overrides `func_00239368` and puts the image together from the two variables first.
`tests/host/hudclut_test.c` keeps the two apart and checks what goes up.

### Dialogue boxes and the Gummi ship slow the game

This is known cost, not a bug. A message window's font is read on the GPU thread only while text is shown (natrec
track: "3:24's font only when text is shown"), and the GS worker work it causes is on the open list
(native-status.md, the natrec / GS worker retirement steps). No change here.

### Traverse Town: Leon's "Look, a star's going out" prompt does not advance (buttons dead, skip works)

The owner played Traverse Town's first visit several times on 0.3.x (PT-BR), with 25 skips in the logs, and did not
see this. Candidates:

- an English-patch-only difference in that message;
- a window waiting on a voice's end.

**Owed:** the player's log around that event. With `scenelog=1` it names the event, its voice clips and the frames.

**2026-12-29, v0.4.6's code in Vita3K (English patch, sound on), nothing skipped:** the scene with that line
(`tw01_t011`, Donald and Goofy arriving in the First District) plays to its end by itself. Event at frames 2,879-8,733,
18 voice clips, none cut off, no message window left up; then Sora can walk. Not run on a console. So the report is not
reproduced, and only a player's log can take it further.

### Wonderland: the "drink" prompt and the doorknob talk, lock-on jumping to other characters

There is no Wonderland log from 0.3.x. The port's `trictx=1` moves the command menu's 4th entry (Examine, the
objects' commands) to triangle ([command-triangle.md](command-triangle.md)). Wonderland's bottle and doorknob
commands are such entries, so `trictx=0` is the first A/B for "dialogue box error".

### Deep Jungle: tree slide and vine textures not loading; FPS drops at Jane's rescue

The owner's Deep Jungle logs (0.0.265, 0.0.266, 0.3.1, 0.3.2) show no texture-cache failures in any room:

- `texrefuse` "no memory" 0;
- `texoom` 0 (13 entries once, in 5:0);
- GPU creations failed 0.

So the owner's Vita did not lose textures there. The lowest windows are 5:14 (9 pictures in 2 s), 5:2 and 5:11 (19).
The player's missing textures fit a memory shortfall on their console (other plugins, another model), but only their
log's `port's GPU memory` / `texrefuse` / `heapinfo` lines can show it.

### Agrabah: cutscene audio cut or captions left on screen; the 4:3 picture in the Genie Jafar fight; carpet FPS

- **Audio and captions.** The owner's 0.4.0 log (`kh1.log`, the Agrabah session) covers the scenes. Not reproduced
  on the host, so the cause is not proved. What the log shows:
  - The long Genie scene (frames 15300-22313, `al01_a011`/`a012`/`a013`/`a014`, voice sets `al_013`-`al_016`)
    ran at 20-30 pictures/s. There were hitches of 31, 25, 9 and 8 vblanks over the cap. `scenetime=1` made all of
    them up for the script, but the engine's own step dropped them. The only time left out was the 83 vblanks of the
    `al_013.vset` read.
  - Sound output was healthy: 0 short buffers, 0 FIFO full, sound transfers left 0.
  - 811 vblanks were left out as loads over 10 windows in Agrabah. The other worlds' logs had 91-208.
  - One later scene (frame 27139) was skipped from the pause menu. Its two caption windows were taken down and freed
    by the skip run.

  The mechanism found in the code (voice.nofill.c), and the change made for it:
  1. A script line plays a clip: `func_001e0338` puts it in the sound queue and waits 4.
  2. It then waits while the clip plays: `func_001e0528`. That call reads the clip slot's guard (2 steps) and then
     the IOP's stream status.
  3. Then it stops the clip, plays the next one or closes the caption.

  On the Vita, the queue goes to the driver's tick thread, and scenetime's catch-up passes can end the wait of 4 in
  the same step as the play. The first look at the IOP's status can then come before the stream has started. The
  wait ends at once, and the next line cuts a clip that was never heard. If the window close goes the same way, the
  caption is left on the screen.

  **`voicehold=1`** (new; default on, `voicehold=0` / `KH1_HOST_VOICEHOLD=0` to compare) holds such a wait, in
  host/ovr/scenetime.c. The hold applies when the wait ends in a clip's first 30 vblanks, before the clip's length,
  and the IOP has not yet reported the clip playing. The wait then runs again the next step, until the IOP reports
  the clip or 30 vblanks pass. A clip's length comes from its set's table: bytes/16·28 samples at 44.1 kHz.

  The same code prints these lines, whatever the setting:
  - `kh1-scene: ... voice clip K ended after E vblanks of its L (cut | never reported playing)`;
  - `... stopped by the script after E of L`;
  - at each event's end, `kh1-scene: event A-B: N voice clips, ... ended early, ... held for the IOP ..., M message
    windows still up`, then a line for each window left up.

  Host check: the room-1 Agrabah event (`al_106`, from the owner's save with `KH1_HOST_GOTO=0@3400`) ran in time,
  under a Vita-like pattern and under one with 30-vblank hitches. The real driver (`KH1_HOST_SND=iop`) ran too. All
  three gave 1 clip, 0 early, 0 held and 0 windows left: no false alarms. The hold itself has not run on the host.
  Owed: a Vita log of any voiced scene in 0.4.1. A `held for the IOP` count above 0 confirms this cause. Clips
  `ended early` with 0 held, or windows still up, point elsewhere.

  **The owner's 0.4.2 log (2026-12-13) ruled that out, and found the cause.** The Genie scene (frames 34484-41519)
  played 21 clips with 0 ended early and 0 held. It ended with 2 caption windows still up, and the scene before it
  ended with 1. The voices were in time and the captions were not.

  The cause is in fldtext.nogcse_nosib.c `func_0010cf38`, the clock of a text object (a caption window). It moves
  2 vblanks a step, and once a page's time is reached it counts the page's hold down 1 a step. Those are the PS2's
  30-pictures/s steps. Under `gametime=1` a late step stands for 3 to 5 vblanks, but the text still moved one step's
  worth. At 20 pictures/s each page stayed about 1.5 times its voice, and the captions fell further behind with
  every line.

  Host measurement (`dc_scene_en.txt`, Disney Castle, `KH1_HOST_SCENELOG=1`, which now also prints the windows'
  states and the page changes):

  | Page | In time | `vbpat 3,3,4,...`, `texttime=0` | Same pattern, `texttime=1` |
  |---|---|---|---|
  | 1st line | 148 | 250 | 149 |
  | 2nd line | 168 | 284 | 169 |
  | 3rd | 72 | 122 | 74 |
  | last | 220 | — | 219 |

  **`texttime=1`** (new, default on; `texttime=0` / `KH1_HOST_TEXTTIME=0` gives the game's own function) moves both
  the clock and the holds by the step's own time. That is D_002BBDFC against the room's step in time. In an event,
  as scenetime gives its script, it also counts a hitch's vblanks over the cap, but not a load's (host/ovr/scenetime.c).
  It covers every caption and timed text of the game, not only Agrabah's.

  `voicehold=1` stays: it found nothing to hold in 21 clips, and it costs nothing.

- **Aspect ratio.** The wide view stretches only the full-screen packets listed in `host/port/fullscreen.c`. A screen
  effect of that fight that is not in the list draws at 4:3.

  **Found with #414 (2026-12-28): the underwater sway.** Agrabah's room 17, Jafar's chamber, is the only room outside
  Atlantica that has it. Its copy of the picture is queued by reference, so it was not in the list and stayed 4:3
  ([vita-build.md](vita-build.md), "#414"). It is in the list now, and `tools/host/fscheck.py` checks such packets.
  In Vita3K the room had the bars and the shift before, and fills the screen now. Still owed: a look at the fight
  itself. The room was entered by a debug jump, not played.
- **Carpet.** Rate only, as reported ("manageable").

### Gummi ship editing "does not work well"

Too vague to act on. gb.x runs as native C (native-overlays.md "The route into gb.x").

## What to ask the player for

- `ux0:data/kh1/kh1.log` and `kh1.log.1`-`.3` right after the problem (each launch rotates them), and their
  `ux0:data/kh1/config.txt`.
- The bubble's version.
- The disc's language.
- For Monstro: nothing more (#413). If a chamber is still black, the `kh1.log` of that run with its `clutcpu=` lines.
