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
