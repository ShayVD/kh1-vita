# The shadows' slot captures copied, so the 3D target is one scene (`shcopy=`)

2026-11-16, `feat/atlas-shadow`. config.txt `shcopy=` (0 the default since the 0.0.158 pair below, 1 on), host `KH1_HOST_SHCOPY`. It is the first
item of "Left" in [first-district-gpu.md](first-district-gpu.md): "the 3D scene's splits".

## Why

The game draws up to three projected shadows a picture (`decomp/src/gfx/shadow.c`). Each one is:

1. the off-screen pass: the 256 x 256 buffer at 0x3A00 cleared to 0 in the shadow's window (128, 196 or 256 wide,
   `D_002E27E0`), then the casters drawn into it;
2. the capture: one sprite into the slot at 0x3600 (FBP 0x1B0, 256 wide) that reads the off-screen buffer and blends it
   over what the slot holds (`ALPHA_1` 0x44: (Cs - Cd) x As + Cd, FBMSK 1);
3. the sprites: the ground under the caster drawn again on the 3D target in context 2, sampling the slot through a
   REGION_CLAMP window.

All three shadows use the same off-screen buffer and the same slot. `hoist` (cmdbuf.c, 2026-10-31) moves a group of
passes ahead of the 3D scene when the 3D pass does not sample anything the group draws. That works for the first
shadow only: once its sprites are in the 3D pass, the 3D pass samples the slot, which the next shadow's capture draws.
So each shadow after the first ends the 3D target's scene and begins it again. On a tile-based GPU that is a store and a
load of the 3D target's colour and depth, 260,352 pixels each way at 678 x 384, plus ~210 us of the GPU thread's CPU
for the scene's end and begin. On the Vita the First District has 3.3 scenes of the 3D target a picture with three
shadows (first-district-gpu.md, `pr93-tt-off1`).

PS Vita games of the time avoided render target switches for the same reason. SCE's Gravity Daze talk (CEDEC 2012)
calls them slow on the Vita's GPU and packs several small targets into one with viewports. Here the 3D target is the
expensive one, so the fix is to stop the small targets from interrupting it.

## What it does

`shcopy()` in host/port/cmdbuf.c runs in `kh1_cmd_frame` just before `hoist`. For every pass on the slot but the frame's
last one (at most four a frame):

- It looks at the commands between this capture and the next pass on the slot, and finds the draws that sample the slot
  (the sprites).
- If nothing in that stretch writes the slot before the last sprite (no upload or copy into it), it inserts, right after
  the capture, a pass with one draw. That draw copies the slot, whole, into a target of its own: a recorder index keyed
  (slot, k), the same size, no depth, `KH1_TFX_COPY` at one texel a pixel, every channel as stored (the shader `bgkeep`
  uses).
- The sprites in that stretch are bound to the copy instead of the slot.

The slot itself is drawn exactly as before, so whatever it holds at any point, and at the frame's end, is unchanged. The
captures still blend over the slot's earlier contents, in the game's order. The copies are new targets that only the
sprites read.

With every sprite but the last shadow's reading its own copy, the 3D pass no longer samples what the next shadow's
group draws. `hoist` then moves every shadow's passes ahead of the 3D scene, and the 3D target is one scene a picture.

| per picture, three shadows | before | with `shcopy=1` |
| --- | --- | --- |
| 3D target scenes | 3 (each split: a colour and depth store, then a load) | 1 |
| slot capture scenes | 3 | 3, plus 2 copy scenes of 256 x 192 (49,152 pixels each, opaque, no depth) |
| scene begins and ends on the GPU thread | 3 + 3 + 3 off-screen + display | the same count: 2 fewer 3D scenes, 2 more copy scenes |

So the GPU thread's CPU work stays about the same (two scene ends and begins swapped for two others, plus two copy
draws). The GPU's work falls: per shadow after the first, one store and one load of 260,352 pixels of colour and of
depth are replaced by 49,152 copied pixels.

The copy's target is marked `alias` in its BEGIN_SCENE (gxmrec.h). Both backends then hide it from the lookups by kind
(`kh1_vita_gxm_target`, the screenshots), which keep finding the slot itself.

Not copied (the shadow's passes stay where the game put them):

- a capture whose stretch has an upload or copy into the slot before its last sprite;
- a capture whose stretch has no sprite reading the slot as a target;
- a full command table (`KH1_CMD_MAX`) or pass table (`KH1_CMD_PASSES`);
- no room for six vertices or a uniform slot in the rings;
- all 32 recorder targets in use.

## Checked

- **Unit test** (`tests/host/cmdbuf_test.c` frame 7, in `tests/port_selftest.sh`): two shadows. With `shcopy` the first
  capture is copied, both shadows' passes go ahead of the 3D scene (2 hoists), the 3D target is one cleared pass, the
  copy pass is cleared and stored, the capture is stored, the first sprite samples the copy, the second the slot, and the
  GXM calls match the passes. With `shcopy=0` the 3D target is still two passes. The whole cmdbuf_test passes (135
  checks).
- **The host stand-in's pictures**: see "Host runs" below.

## Host runs

(filled in from the stand-in runs of this branch)

## On the Vita: 0.0.157, `shcopy=1` (2026-11-16, one run)

Destiny Islands (world 1) from the title, the owner's config plus `shcopy=1`, `kh1.log` read over FTP. The copies are
counted under `other` in the `gpu passes` line: their targets are hidden from the kinds (`alias`), so the slot capture's
count is the captures alone. Per picture (a window's scenes over its display scenes):

| stretch (frames) | slot captures | copies (`other`) | 3D target scenes |
| --- | --- | --- | --- |
| one shadow (3,180-3,420; 3,661-3,900) | 1.00 | 0.00 | 1.28-1.33 |
| two shadows (4,140-4,380; 15,064-16,625) | 2.00 | 1.00 | 1.28-1.38 |
| three shadows (12,902-14,103) | 3.00 | 2.00 | 1.29-1.40 |
| five shadows (4,499-10,266; 36 pictures a window) | 4.86-5.14 | 3.89-4.11 | 1.43-1.59 |

In every window the copies are the captures less one, and the 3D target's scenes stay at ~1.3-1.6 a picture whether
there are one or five shadows: the shadows no longer split it (the ~0.3-0.5 left over are other splits, present with one
shadow too). Before this change each capture after the first added one 3D scene, so five shadows were about 5.3 3D scenes
a picture (arith.: 1.3 + 4); that is an estimate from the rule, not a measurement: the `shcopy=0` run is still owed.
16 `skipped draw: texture` lines appear at frame ~9,907, when an event starts (di_006); not looked at, and not known to
be related until the `shcopy=0` run shows whether they appear without it.

## On the Vita: 0.0.157, `shcopy=1` against `shcopy=0` (2026-11-16, one run each)

The same build and route; the owner's config with only `shcopy` changed. Windows grouped by the captures a picture:

| shadows a picture | windows (on / off) | pictures/s (on / off) | 3D scenes a picture (on / off) | GPU thread ms a window (on / off) |
| --- | --- | --- | --- | --- |
| 1 | 7 / 2 | 28.3 / 20.2 | 1.32 / 1.34 | 1,258 / 788 |
| 2 | 20 / 2 | 27.3 / 29.9 | 1.32 / 2.31 | 1,446 / 1,177 |
| 3 | 16 / 2 | 26.2 / 23.9 | 1.36 / 3.40 | 1,619 / 1,368 |
| 5 | 50 / 137 | **18.1 / 18.7** | **1.50 / 5.48** | **1,892 / 1,727** |

Only the five-shadow stretch has enough windows on both sides to read. There `shcopy` does what it says (5.48 -> 1.50 3D
scenes a picture) and the picture rate is **0.6 lower**. The GPU thread's own split says why: the submit is the same
(818 against 821 ms a window) but the **recording is 965 against 751 ms a window** (+214, ~6 ms a picture). A KH1Cmd is
540 bytes; with five shadows `hoist` now makes four more rotations a frame, each moving the joined 3D pass (~450
commands, ~240 KB), and `shcopy`'s four insertions each move the commands after the capture: over 1 MB of memmove a
frame on the GPU thread, which is the limit in this stretch (1.9 s of 2). The GPU work saved (four colour and depth
stores and loads of the 3D target a picture) does not show, because the GPU is not what this stretch waits for.

Also: 16 `skipped draw: texture` lines at frame ~9,907 (the event di_006 starting) with `shcopy=1`, none with
`shcopy=0`. A textured draw found no texture bound; not traced. One candidate is memory: the copies' four 256 x 192
targets take ~1 MiB more.

**What it needs before it can be on by default**: the reorder done with each command moved once. Sink each shadow's
sprites (a few commands) past the later shadows' small passes, so the shadows' passes sit together between the 3D pass
and one tail, and let `hoist` move them in one rotation, the one it already makes for the first shadow. That leaves the
recording at `shcopy=0`'s cost plus the copies' few commands. Plus the cause of the skipped draws.

## Second form (2026-11-16, after the pair above; VPK 0.0.158)

`shcopy()` now plans first and moves each command once:

- It finds the 3D pass M before the first capture and the 3D pass after the last capture (the tail, which stays
  where it is).
- The stretch between them is rebuilt once, through `rot_tmp`. Its other commands come first, in their order: the
  off-screen passes, the captures, a copy right after each copied capture, and every transfer. Then come all its 3D
  draws, in their order, joined with the tail as one pass.
- The commands after the stretch move once by the number of copies.
- `hoist` then makes a single rotation of M, the one it already made at `shcopy=0` for the first shadow. The first
  form made one per shadow.

The 3D draws only move later. Moving them is allowed only when no command they pass writes their sampled target (a
copied shadow's sprites read their copy), their texture entry or their palette slot, and nothing in the stretch
samples, copies or uploads into the 3D target or uses its depth buffer. Otherwise nothing is done.

Every check that leaves a frame alone has a number (`kh1_cmd_shcopy_why`). The Vita's watchdog prints one line a
window: `shcopy=1: N captures copied in F frames; frames left alone by check: W xN ...`. Check 2 (fewer than two
captures) is the usual one: the frame has no work to do.

The 16 texture skips of the first pair now say why: `kh1-vgl: texture skip: <reason> (call N)`, one of a target with
no memory, no cache entry or loose texture, an entry with no GL texture, an entry holding another TEX0, a size that
differs, no tile texture, or no palette. (2026-11-17: since main's texmiss the line is
`kh1-vgl: draw with no texture (<reason>): slot, size, psm, tbp, frame`, which replaces this one.)

Checked: cmdbuf_test (frame 7 now expects one rotation; 135 checks pass); `-fsyntax-only` with the Vita's flags on
main.c, vitagl.c, cmdbuf.c and gxmrec.c. Not yet run on the host stand-in with several shadows: the host's Destiny
Islands route has one.

## On the Vita: 0.0.158, the second form (2026-11-16, one run)

The same route and config with `shcopy=1`. The watchdog's line: in every window with two or more shadows, every frame
copied (e.g. 144 captures copied in 36 frames); no frame left alone by any check but check 2 (fewer than two captures);
no texture skip at all (the 16 of the first form's run did not come back). Against the 0.0.157 pair, five shadows a
picture:

| run | windows | pictures/s | 3D scenes a picture | recording ms a window | submit ms a window | GPU thread ms a window |
| --- | --- | --- | --- | --- | --- | --- |
| 0.0.157 `shcopy=0` | 137 | **18.7** | 5.48 | **778** | 838 | 1,727 |
| 0.0.157 `shcopy=1`, first form | 50 | 18.1 | 1.50 | 980 | 826 | 1,892 |
| 0.0.158 `shcopy=1`, second form | 88 | 17.8 | 1.50 | 887 | 827 | 1,830 |

The second form takes 93 ms a window off the first form's recording. It is still 109 ms a window (~3 ms a picture)
over `shcopy=0`, and the picture rate is not higher: 17.8 against 18.7, one run each.

**Why it cannot win here.** This stretch is limited by the GPU thread's CPU work (1.8 s of each 2), not by the GPU: the
frame-start wait for the GPU is 0 in all three runs. `shcopy` takes away four splits of the 3D scene a picture and adds
four copy scenes, so the scene ends and begins the GPU thread pays for are the same. What it saves is the GPU's tile
loads and stores, which this stretch does not wait for. Anything it costs on the CPU (the stretch rebuilt, the tail
moved by the copies) then shows as pictures lost.

**Decision: off by default** (`shcopy=0`), the switch kept. It is for a stretch that waits for the GPU: the Dive's
finishers, or the First District if `framewait=1` comes back. A form that also takes the copies' scenes away would need
the captures drawn straight into regions of one target, which their blend over the slot's earlier contents does not
allow without a copy first.

## On the Vita (owed)

- `shcopy=1` against `shcopy=0`, two runs each, `tt_vita.txt frames=7000` (First District and the busier view) and a
  fight. Read: the `gpu passes` line (3D scenes a picture should fall from ~3.3 to ~1; slot capture scenes rise by the
  copies), the GPU thread's run clock, the wait for the GPU, and pictures/s.
- `shot=` pairs at a shadowed view: the pictures must be the same.
- `gputime=1` with and without, for what one split cost (first-district-gpu.md "Vita runs still owed" 3).

Since `framewait=0`, the First District is limited by the game thread (first-district-gpu.md), so the gain may show as
GPU headroom more than as pictures/s there. The busier view, the fights and the Dive's finishers, where the GPU waits
were measured, are where it should show.

## The Guard Armor fight (0.0.219, `shcopy=1`, 2026-11-24)

Traverse Town's Second District, where the GPU is busy the whole window (docs/gs-clut-readback.md). Windows by what
`shcopy` did in them:

| fight windows | pictures a window (of 60) | 3D scenes a picture |
| --- | --- | --- |
| every frame copied | ~60 | ~1.0 |
| left alone by check 3 (captures into two slots) | 42-50 | 5-6 |
| 0.0.218, `shcopy=0` (last 70 windows) | 51.2 | 4.4 |

Where it copies, the fight reaches the 30 fps cap. In the busiest stretches the frames capture into two slot targets,
and check 3 left every one of them alone (~43 frames a window). No `draw with no texture` line.

**shcopyone** (config `shcopyone=`, default 1; 0 is check 3 as before): a frame whose captures go to more than one slot
copies the slot with the most captures. The other slots' passes stay among the stretch's other commands, under the same
checks as any of them (9 to 13: nothing the moved 3D draws sample written later, nothing touching the 3D target or its
depth). The watchdog line adds `shcopyone=1: N frames capturing into more than one slot`.

0.0.220 (`shcopy=1`, the Guard Armor fight, 150 windows): no frame captured into more than one slot this run (the
`shcopyone` counter 0, no check 3), so the two-slot stretch of 0.0.219 was not reached and shcopyone is still untested on
the Vita. Windows where every frame copies run at the cap (~60 pictures, ~7 GPU scenes a picture); the slow ones (40-51
pictures, ~19 GPU scenes a picture, the GPU waited for) copy nothing and are all check 2. Their scene count says more
captures than `SHCOPY_MAX + 1` (5), not fewer than two; check 2 does not tell the two apart.

**2026-11-25 (0.0.221): `SHCOPY_MAX` 8** (was 4): a frame with up to 9 captures into one slot is copied. A frame with
more is now check 22, not 2 (2 is only fewer than two captures), and the watchdog line adds `at most N captures into
one slot in a frame`, the window's largest. The copy targets' keys hold k in bits 26-29 (bit 30 marks them), so 8 fits;
each copy target takes one of `KH1_CMD_TARGETS` (32), and a full table stops the frame at check 16 as before.

0.0.221 (`shcopy=1`, the fight, 120 windows; by the window's most captures in a frame):

| most captures | windows | pictures a window | GPU thread submitting, ms a window | its GPU waits, ms |
| --- | --- | --- | --- | --- |
| 2 | 13 | 60.2 | 561 | 10 |
| 4 | 6 | 60.2 | 734 | 18 |
| 5 | 7 | 59.7 | 917 | 76 |
| 6 | 51 | 53.2 | 1171 | 224 |
| 7 | 6 | 59.3 | 1080 | 140 |

The slow stretches of 0.0.220 were six-capture frames (check 2 then); they are now copied (copies ~ pictures) and
went from 40-51 to 47-57 pictures (53.2 on average). They still take ~19 GPU scenes a picture: each shadow keeps its
off-screen scene, its capture and now its copy, and the GPU thread's time grows ~250 ms a window per shadow. Going
further means fewer scenes a shadow (the capture drawn straight into its own target instead of the slot plus a copy);
left for later, the fight closed here (2026-11-25).

## The cloak's grabs (Stealth Sneak, 0.0.266; config `grabjoin=`, `grabcanvas=`, 2026-12-08)

Deep Jungle's chameleon (tz12, room 5:11) has a cloak phase. Each cloaked part sends mdlgs.c's `D_00351C40` (case 2,
`fl & 8`) before it draws. That packet grabs the whole 3D target into the slot (TEX0 `0x664021A00`, 512 x 384 at UV
0.5 .. 511.5 / 383.5 under a REGION_CLAMP, a sprite to slot pixels 0 .. 127). The part then draws with P19 / P20,
sampling the slot at its own screen position. Each grab samples the 3D target, so the 3D scene ends before every one.
In 0.0.266's cloak windows (frames 19,930 .. 22,682 of `logs/0.0.266/boss.log`) that is ~600 3D scenes a window,
28-47 pictures and the GPU thread ~1,460 ms of 2,000. shcopy left them all alone (check 22: at most 14 captures into
one slot, the grabs counted as captures).

**`grabjoin=1` (default; `cmdbuf.c grabjoin`, before shcopy).** A grab is a slot pass with one draw sampling a
`KH1_RT_MAIN` target. A grab is dropped when all of these hold:

- it is the same as the chain's first grab: draw state, key, vertices, slot and 3D target;
- between the two there are only draws on that 3D target (and grabs dropped already): no transfer, no other pass;
- 3D passes lie on its two sides.

Those two 3D passes are joined, and the commands are compacted in place. Every part then samples the frame's first
grab. What a later part misses is the earlier cloaked parts drawn over the background (the PS2 shows them through
it); the background itself is the same. shcopy leaves grabs out of its captures, so the shadows' captures are copied
as before. `grabjoin=2` counts only; `grabjoin=0` keeps the game's passes. Watchdog line, next to shcopy's:

    kh1-vita: grabjoin=1: G screen grabs into the slot, J joined (dropped) in F frames, at most M in a frame;
    grabcanvas=1: N draws read the canvas's columns

**`grabcanvas=1` (default).** Under the wide view the 3D target is 678 wide, and texel 0 is the view's left edge.
The grab's u (0 .. 512, no full-screen stretch in force) therefore took view columns 0 .. 511: canvas -82.8 .. 429.
The parts' S is taken from the canvas (`(x - 2048) / 512 + 0.5`), so the boss showed the scene 83 pixels to its left.
Now the margin is added for any draw that:

- samples a target with the margin (`wtex`),
- has a UV texture coordinate under a REGION_CLAMP inside TW,
- has no `ustr` stretch in force.

The draw's s and the shader's u region become `(s + margin / 2^TW) x sk` (`KH1Cmd.sof`). The full-screen packets
(`ustr`) and the depth blur and menu blur are unchanged. `grabcanvas=0` goes back to before.

**Host check** (the proxy: tz12 with Sora's parts forced to P19 by `fx parts`, `KH1_HOST_WIDE=1`, `KH1_HOST_SHCOPY=1`,
frame 3,303):

| | before | grabjoin=1 |
| --- | --- | --- |
| passes | 30 | 14 |
| 3D target passes | 14 | 4 |
| grab passes | 9 | 1 |

The 4 3D passes are: the scene up to the grab, the parts after it, and the two tail passes the frame had already.
shcopy now copies the shadows: one 3D scene before the grab, where there were 3. The gxmcheck picture's cloaked pixels
are against the scene behind them: mean difference 22.7 with grabcanvas=1 and 33.4 with grabcanvas=0. The island
route's 140 GSQ digests are the same with all three switches on and off, and port_selftest passes.

## Agrabah's room 8:19, eleven shadows (0.4.6, 2026-12-13; `shcopymax=`)

The owner's 0.4.6 log, standing 20 s in room 8:19 (Sora, Donald, Goofy, two characters and the pots, eleven shadows
a frame): 22-23.5 pictures a window, 11 3D scenes a picture (and 11 slot captures, 11 off-screen scenes), the GPU
thread waiting 600-690 ms a window for the GPU at the frame's start, cores at 70 / 46 / 73% (the owner's overlay).
The rest of Agrabah's rooms: 1-3 scenes a picture, 30 pictures. shcopy left every such frame alone: check 22,
"at most 11 captures into one slot in a frame (22: more than 9)".

`SHCOPY_MAX` is 15 now (the copy keys' bits 26-29 hold k, so 15 is the most), and config.txt `shcopymax=` (host
`KH1_HOST_SHCOPYMAX`) sets the cap at run time: 15 the default, 8 the cap before. cmdbuf_test's frame 7b: eleven
shadows, shcopymax=15 gives one 3D pass and ten copies; shcopymax=8 check 22 and eleven 3D passes. Owed: the same spot
with shcopymax=15 and 8 (pictures, 3D scenes a picture, the GPU wait, the GPU thread's run clock).

### 0.4.7 at 8:19: check 11, CLUT binds (fixed for 0.4.8)

0.4.7 raised the cap, and the heavy 8:19 frames still split: the `shcopy=` lines show "frames left alone by check: 11
x41-44" with 11-12 captures a frame. Check 11 refused the stretch when any CLUT command after a 3D draw named the
draw's palette slot, binds included. The game binds the shadows' CLUT again between shadows (no fill, no source: the
slot's entries do not change; the palette cache never refills a slot a draw of this frame read), and `slot_clash` and
the draw join already let such binds pass. Check 11 now counts only a fill or a CLUT read from a target.
`tests/host/cmdbuf_test.c` frame 7c: three shadows with the palette bound again between them are copied (1 pass of the
3D target, 2 copies); filled there, they are still left alone (check 11). Untested on the console: another check (12-17)
may stop the frame next, and its number is on the same line.

### 0.4.8 at 8:19: the copies work, then a crash (fixed for 0.4.9)

0.4.8 copied every capture there ("frames left alone by check: none", 14-15 captures a frame) and the room went from
20.5-22 pictures a window (0.4.7) to 22-27. Then vitaGL could not make the 15th copy's render target
("Failed to create a rendertarget of size 256x192 ... SCE_GXM_ERROR_OUT_OF_MEMORY") and the scene on it crashed the
game (psp2core of 2026-12-14 00:07). vitaGL makes an FBO's GXM render target at its first scene, for the scenes a
frame rtscenes= says (8, the port's default), out of the driver's own memory. A copy is drawn in one scene a frame:
host/vita/vitagl.c now sets vglSetupRenderTargetScenesNum's FBO count to 1 before a copy's scene (BEGIN_SCENE alias)
and back to rtscenes before any other, so the copies' render targets are made for one scene.

### 0.4.9 at 8:19: no crash, still 22-23 with 13 shadows (2026-12-14)

The copies' one-scene render targets held: no render target failed. 8:19's windows with 9-13 copies a frame ran
22-26.5 pictures; with 10 or fewer, 26-30. A 22.5 window (45 pictures): the GPU thread busy all 2,000 ms (recording
637, submit 1,363) and the GS worker waiting 1,224 ms for it; the GPU itself waited for 65 ms only. The submit's cost
is the scenes: 1,935 begins (208 ms) and ends (481 ms) a window, 43 scenes a picture: each shadow is still three
small scenes (its off-screen pass, its slot capture, its copy: 630 + 630 + 572), about 0.36 ms of the GPU thread
each. The thread ran 1,589 ms of CPU in those 2,000 (322 times preempted on core 2, which the sound threads share
without the fourth core). Next: the same spot with CapUnlocker (the sound off core 2); then, if still short, fewer
scenes per shadow (the shadows' off-screen passes and captures into regions of one target, one scene each).

**Where the frame goes (0.4.9's log, 8:19, by slot captures a frame; 156 windows):**

| captures a frame | windows | pictures a window / 2 | scenes a frame | GPU thread us per scene begin + end |
| --- | --- | --- | --- | --- |
| 0-3 | 20 | 28.6-29.9 | 3-11 | 327-399 |
| 4-7 | 64 | 27.8-29.8 | 14-22 | 265-308 |
| 8-10 | 23 | 26.3-28.8 | 25-31 | 246-266 |
| 11-13 | 41 | 23.1-25.1 | 34-40 | 225-262 |
| 14-15 | 8 | 20.0-22.0 | 43-46 | 234-329 |

A scene costs the GPU thread about the same at 3 or at 46 a frame (no step past rtscenes' 8 scenes a target): the cost
is per scene, the begin (vitaGL's scene reset) and above all the end (glFlush: sceGxmEndScene, a kernel call that
hands the scene to the GPU, ~0.25 ms). Each shadow is three scenes (off-screen pass 1 draw, slot capture 1 draw,
shcopy's copy 1 draw), ~0.8 ms of the GPU thread; 13 shadows ~11 ms of the 33 a picture, while the GPU itself waits
65 ms a window. The fix is fewer scenes per shadow, not faster ones: the off-screen passes into regions of one
target (one scene for all), the captures into regions of another (one scene for all, no copies), each sprite reading
its region. What each capture reads of the slot before it (blended over it: the captures before it, or a cleared
slot) decides whether the captures can go to separate regions; a host dump of an 8:19 frame shows it.

**With the fourth core (CapUnlocker, 0.4.9, 2026-12-14):** the sound threads ran on core 3 (`sndcore=3`, the mix's
234-410 ms a window there). 8:19 the same: 15 captures a frame, 16 windows at 21.2 pictures on average; 13 a frame
24.6; 6 or fewer 28-30. The GPU thread still 1,479-1,688 ms of CPU with recording 617-713 and submit 1,313-1,405 a
window. The owner's overlay at that spot: core 0 57%, core 1 37%, core 2 80%, core 3 50%, GPU 80%, 21 fps (Sora,
Donald, Goofy, Jafar, Jasmine and the pots). The fourth core does not lift it: the scenes do.

### Fewer scenes per shadow: what the passes allow (2026-12-14)

From the passes above: each shadow's off-screen pass is cleared in its window, so the off-screen passes do not depend on
one another; but each capture blends over the slot ((Cs - Cd) x As + Cd, the off-screen buffer's alpha 0 where no
caster was), so capture k's result is the slot after captures 1 .. k-1 with shadow k over it. The captures are a chain.
"All captures into regions of one target, no copies" therefore needs each region k to be drawn as the slot before the
frame's first capture plus captures 1 .. k (k + 1 sprites; 15 shadows: 135 sprites of at most 256 x 256, GPU fill the
Vita has room for), and every capture needs its own shadow's off-screen picture at that time: the off-screen passes into
targets (or regions) of their own, one each. The scenes a picture then: N off-screen + 1 (the regions) + 1 (the slot,
captures 1 .. N, as the game left it for what reads it later) against 3N now: 15 shadows 17 instead of 45, about
8 ms of the GPU thread. Its costs: N off-screen targets alive at once (256 x 256 RGBA each, 3.75 MiB of CDRAM for 15,
which has 5.8 MiB free at 8:19), the sprites' sampling moved to their regions (UV and the REGION_CLAMP window offset, or
a texture aliasing each region), and the capture sprites' positions into the regions.

The host route for this room: the owner's Agrabah card copy (`../al_mc13`, `../al_run.sh`) with
`KH1_HOST_GOTO=62@3400` reaches 8:19 at frame 3402 (entrance 62). The host build of this checkout's recorder never
ended a frame there (`KH1_HOST_CMDDUMP` printed frame 1 only, 256 passes and 4,096 commands, with and without
`KH1_HOST_GSQ` / `KH1_HOST_GPUQ` / `KH1_HOST_GSQ_CHECK`): a frame dump of 8:19 is still owed.

### The chain (`shchain=1`, 2026-12-14, for 0.4.10)

The host route above was fixed (`KH1_HOST_GSQ_CHECK=1` makes the recorder end every frame); frame 3,691 of 8:19 (7
shadows on the host at that time) has for each shadow: the off-screen pass (its clear sprite, then the casters, some
sampling the off-screen buffer itself), the capture (one sprite, 1 command, blended over the slot), then the shadow's
sprite on the 3D target. The game's own code (decomp/src/gfx/shadow.c `func_00128738`) puts every capture in the same
centred window of the slot (a = (256 - w) / 2), so the captures do accumulate: each sprite must see the chain up to its
own shadow, which the copies keep.

The atlas above needs, besides the colour regions, a depth buffer for the off-screen regions (the casters test depth;
vitaGL's shared depth group grows to the largest size bound): ~4.9 MB for 15 regions of 256 x 256, plus ~3.8 MB of
colour, where 8:19 has 5.8 MiB of CDRAM free. Not taken.

What is done instead needs no new target or memory: each capture is drawn straight into its copy, after a copy of the
chain so far (the slot as the frame found it for the first shadow, the copy before for the others); the last shadow's
capture goes into the slot after a copy of the one before. Every copy and the slot end with the same pixels as with
`shchain=0` (the capture blends over what the copy holds, which is what the slot held at that point), and the copy
pass and the capture pass are one scene: 2 scenes a shadow instead of 3 (15 shadows: 31 scenes instead of 46).
Frames where something else in the stretch reads or writes the slot keep the copies as before (`kh1-vita: shchain=1:
N frames chained, M copied the old way`).

Checked: `tests/host/cmdbuf_test.c` frame 7d (3 shadows: 7 passes against 9; each copy pass and the slot's pass is the
whole-target copy, of the slot for the first and of the copy before for the others, then the capture; the sprites read
copy 1, copy 2, the slot; the GXM calls match the passes). Frames 7b / 7c with it on: 11 shadows 23 passes. Not
checked: the pixels on the host's renderer or on the Vita; the fps at 8:19 (expected ~5 ms of the GPU thread a frame at
15 shadows, short of 30 fps on its own). `shchain=0` gives the copies as before.

**0.4.10 on the console:** `shchain=1: 0 frames chained, 47 copied the old way`: the first form required each capture
pass to be its one draw, and on the Vita those passes also hold transfers (the binds before the draw; the pass string
counts draws, so the host dump showed "1 cmds"). Now a capture pass needs one draw, its transfers stay with it, and the
log line counts each refusal (capture pass, slot sampled, another draw on the slot, a transfer on the slot). Host test
as above; Vita compile checked; for 0.4.11.

**0.4.11 on the console:** still `0 frames chained`, every refusal a transfer on the slot (1,664 so far). The game
stages its effect textures in the slot's GS memory between the shadows: the host's 8:19 frame has 152 uploads into the
slot, 66 T8 128 x 128 at 0x3600 and 66 CLUTs of 16 x 16 at 0x3700. Those land in the slot's rows 0-31 and its corner
at (0-15, 64-79); the captures' window is centred (a = (256 - w) / 2), so they miss it but for rows 30-31 of a 196-wide
window. Uploads into the slot are now let through (they stay in place; the copies hold the chain without them, so those
two rows can differ there); a transfer that reads the slot still refuses the chain. Host test and Vita compile pass;
for 0.4.12.

### The GPU's time by pass kind (0.4.15, `gputime=1`, 2026-12-15) and the atlas re-costed

Median GPU time a 2 s window: 8:19 (24 fps) busy 2,007 ms: off-screen 547 ms (714 scenes), other (the chained
captures) 463 ms (663), 3D target 462 ms (51), unattributed 421 ms (510; with this many scenes the poll's ring loses
them, mostly shadows), display 79, slot capture 28. 8:5 (29 fps) busy 1,594 ms: 3D target 852 ms. DI horizon 1:0
(29 fps) busy 1,688 ms: 3D target 903 ms. So the shadows are ~70% of the GPU at 8:19 and the 3D target is half of it
everywhere else.

Per scene: a 256 x 256 slot capture ~0.53 ms, a 960 x 544 display scene ~2.0 ms; a line through the two gives ~0.3 ms
fixed a scene and ~0.2 ms for a 256 x 256 scene's tiles and fill.

GXM's valid region (`sceGxmBeginScene`) has only a max corner in the SDK (`SceGxmValidRegion { xMax, yMax }`), and the
shadows' windows are centred, so it would not trim their tiles; GXM has no colour load control. Not taken.

The atlas re-costed with those numbers: it keeps the N off-screen scenes and turns the N capture scenes into 2, saving
~(N - 2) x 0.5 ms (13 shadows: ~5.5 ms), but its region scene draws region k as the slot plus captures 1 .. k
(N (N + 1) / 2 + N sprites: 104 for 13) and loads and stores N regions: ~4 ms back. Net ~1-2 ms a frame for the
largest change the shadows have had. Not started.

## The atlas (`shatlas=1`, 2026-12-15, for 0.4.16)

Asked for by the owner after the costing above. After a chained frame (`cmdbuf.c shatlas`, run at the end of
`shcopy`): each shadow's off-screen pass but the last is drawn into the copy target the chain had made for it (its
picture kept, the pass marked `nolook` so a lookup by kind still finds the game's buffer), the last into the buffer
itself; every capture is taken out of its pass (its transfers join the off-screen pass before it). Where the last
capture was: the atlas pass, one target W x H(N - 1) whose region k is the slot as the frame found it (the copy sprite,
scissored to the region) then captures 0 .. k moved down k regions, each sampling its shadow's own picture; then the
slot's pass, captures 0 .. N - 1 over the slot. The 3D target's sprites that read copy k read the atlas's region k
(`KH1Cmd.sreg`, `KH1GxmCall.sreg`). Each region holds what copy k held and the slot what it held, so the pixels are the
chain's. Scenes for N shadows: N + 2 against 2N (11 shadows: 13 against 22).

The backend (`vitagl.c target_atlas`, BEGIN_SCENE `alias` 2 with `dy` the region height) makes the atlas a linear
texture in main RAM (`vglAlloc(VGL_MEM_RAM)`, `vglSetupTexture`), up to 4096 tall; region k is sampled through a
texture over its rows (`atlas_view`, the atlas's memory with vitaGL told not to free it). The copy targets are reused
for the off-screen pictures, so CDRAM use does not grow; the atlas is the one new allocation (256 x 3,584 x 4: 3.5 MiB
of main RAM at 15 shadows).

Left to the chain (counted in `kh1-vita: shatlas=1: ... (so far not: ...)`): fewer than 3 shadows, a capture pass
not exactly the chain's copy then one capture, a capture with a palette, a native or a scaled draw, the off-screen
buffer or a copy read or written by anything else in the stretch, no room for the commands or records.

Checked: `tests/host/cmdbuf_test.c` frame 7e (3 shadows: 6 passes against the chain's 7; 11 shadows: 14 against
23; each region's copy and captures, the slot's captures from each shadow's own picture, the sprites' regions, one
atlas scene in the GXM calls). The test's software renderer draws by target kind, not index, so the atlas's pixels
are not compared there. Not checked: the pixels on the Vita, its fps and GPU% at 8:19.

### 0.4.16 on the Vita, and the fix (0.4.17)

0.4.16 at 8:19: the atlas refused every frame on check 1 (capture pass), so the chain drew them (right pictures, 25.5
fps as 0.4.15); 8:18 took it on every frame. The host route showed the same refusal (84 frames), and the dump
(`kh1-host: shatlas check 1:` / the Vita's `shatlas first refused frame:`) showed why: the chain's rebuild keeps a
pass's old command count, so an off-screen pass that gained transfers (uploads into the slot and plain memory) ends
before them, and they sit between it and the capture's pass in no pass. Check 1 wanted the two passes touching. It now
takes a gap of transfers alone (a draw there is still refused); the rebuild keeps them in place. Host route after:
327 of 328 chained frames take the atlas (the other has fewer than 3 shadows), 9,591 scenes against the chain's 10,216,
at most 11 a frame against 16. The Vita log adds `shatlas check 1 (capture pass): order, layout, draws, copy, length,
overlap` and the first refused frame's passes, once.

### 0.4.17's crash, and the fix (0.4.18)

0.4.17 took the atlas at Agrabah's 8:19 on every frame (no refusals), then crashed starting the scene. The log
ends with `gxm.c:749 Failed to create a rendertarget of size 256x256 ... (SCE_GXM_ERROR_OUT_OF_RENDER_TARGETS)`
and the scene on that framebuffer failing to begin. The atlas was N - 1 regions tall, so the backend
(`target_atlas`) made a new atlas each time the number of shadows changed: 102 times in the log (256 x 384 up to
256 x 1344), each a new vitaGL framebuffer whose GXM render target is freed only 4 frames later, plus a GPU wait
(`finish_at`). With the shadows changing count frame to frame GXM ran out of render targets.

The recorder now keeps the atlas as tall as the most regions it has held at that region height (`shatlas()`,
`hreg`): it grows at most 15 times a session and is never made again for fewer shadows. The regions past this
frame's are neither drawn nor sampled. `cmdbuf_test` frame 7e runs 3, 11, then 3 shadows and checks the third
keeps the 11-shadow height (199 checks pass). Cost: on frames with fewer shadows the scene's store covers the
unused regions (at most ~0.2 ms of GPU per 256 x 192 region, by the 0.4.15 `gputime` numbers).

### 0.4.18's crash, and the fix (0.4.19)

With the atlas grow-only, 0.4.18 grew it to 12 regions (256 x 2304) at 8:19 and then froze: vitaGL failed to
allocate 6,488,064 bytes of CDRAM (`gpu_alloc_mapped_aligned_for_gpu`). That is a depth + stencil surface of
256 x 2304: the backend bound the atlas to the shared depth group `KH1_DS_NONE` like any target, and
`vglBindSharedDepthBuffer` grows a group to the largest framebuffer bound to it. The atlas draws no depth.

Fix: a vitaGL fork call, `vglNoDepthBufferKH1(fbo)` (gxm.c, vitaGL.h, `VGL_KH1_NODEPTH`), gives a framebuffer no
depth / stencil surface (`sceGxmBeginScene` gets NULL). The backend uses it for the atlas scene (alias 2) instead of
the shared group, and skips the depth load / store request for it (that request is for the group's next scene and
would otherwise be left to another target). The atlas costs only its color, in main RAM (2.9 MB at most, 15
regions). Needs `make deps` before the VPK.

### 0.4.19: crashed again, and slower. The atlas is off by default (0.4.20)

0.4.19 (atlas without depth) crashed at 8:19 when an event started, again with
`SCE_GXM_ERROR_OUT_OF_RENDER_TARGETS` on a 256 x 256 framebuffer: the atlas gives each shadow's off-screen pass a
target of its own (up to 14 of them, each a GXM render target), on top of the targets the chain already keeps.
And before the crash 8:19 ran at **18.5-21.5 fps against the chain's 25.5** (0.4.16), with the GPU wait up from
~510 to ~850 ms a 2 s window: the tall atlas in main RAM costs the GPU more than the scenes it saves.

The host could check only the recorder (pass layout, commands, scene counts); the GPU side (render targets, depth,
main-RAM speed) runs only on the Vita, and each build found a new limit there. With the gain estimated at 1-2 ms at
best and measured negative, `shatlas` is now 0 by default; the code stays behind `shatlas=1`.
