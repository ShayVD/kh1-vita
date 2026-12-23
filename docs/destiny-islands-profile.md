# Destiny Islands: where the time goes, room by room

This note profiles the Destiny Islands rooms where the owner's console runs fall under 30 pictures/s. Each room
has its own section: room 5 (#436), bound by the game thread, and room 8 (#437), where core 1 (the GS worker's) is the
fullest and the game waits for the worker.

All figures are ms of a 2 s watchdog window (2,005 ms) unless a line says otherwise. Several of the log's timers
sample 1 call in 8 and multiply by 8, so the parts of a window can add up to more than the window. Vita3K timing is
not console timing (targets/vita/docs/gotchas.md 24). Vita3K and host figures are used here only for counts and
shares. Every millisecond claim below comes from the console log unless it says otherwise.

## Room 5 (world 1 room 5, `di06`): the storm night's event (#436)

### Evidence

- The owner's play of 0.8.303 (`08aa3eff`) on the Vita: `runtime/hw-0.8.303/play-2158/kh1.log` and `windows.txt` in
  the main checkout (not in Git). Config: `renderer=native wide=1 skipscenes=1 fps=0`, no profiling switches.
- Room 5 is entered at frame 15,844 by entrance 14 (`kh1-host: room change`). Its loads place the stretch in the
  story: `di06_n011.evm` at 16,248 (the arrival event), then `di06_n021.evm`, `di06_n022.evm` and the event effects
  `eveffect/di/di_000.dpp` at 18,367-18,383, once the player has walked from the beach to the islet's bridge (view
  lines, 17,180-18,623). The next rooms are 7 (`di08`, 26,189) and 8, then Traverse Town. This is the storm night.
- The slow stretch is #436's windows.txt rows 185-192 (frames 21,243-22,085). The scene column reads 2038 there. The
  player stands still at (3896, -219, 271) from frame 18,623 to 22,085 while the camera cuts, zooms and rolls: the
  whole stretch is the `n021` / `n022` event, not gameplay.
- Tables: `runtime/autopilot/runs/issue-436-1/hw-windows.txt` (one row a window, made by `win.py` in that folder).

### The bound: core 0

`hw_log.py summary --frames 21240-22090`: 8 windows, 27.0 pictures/s, the worst window 23.9. Mean ms a window: game
thread 1,378, GPU thread 1,207, GS worker 704, sound mix 422, sound ticks 164.

| windows.txt row | frame | pictures/s | game | GPU thread | GS worker | core 0 | core 1 | core 2 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 180 (before the effects) | 20,664 | 29.9 | 37 % | 39 % | 20 % | 39 % | 47 % | 39 % |
| 185 | 21,243 | 27.4 | 71 % | 70 % | 52 % | 92 % | 63 % | 70 % |
| 186 | 21,362 | **23.9** | 73 % | 56 % | 38 % | 94 % | 48 % | 57 % |
| 187 | 21,483 | 25.9 | **84 %** | 61 % | 33 % | 86 % | 60 % | 61 % |
| 188 | 21,603 | 26.9 | 71 % | 59 % | 31 % | 94 % | 39 % | 59 % |
| 189 | 21,725 | 29.9 | 57 % | 56 % | 31 % | 77 % | 42 % | 56 % |
| 190 | 21,845 | 29.9 | 57 % | 52 % | 31 % | 78 % | 41 % | 52 % |
| 191 | 21,964 | 25.9 | 60 % | 61 % | 30 % | 83 % | 41 % | 61 % |
| 192 | 22,085 | 25.9 | 75 % | 68 % | 35 % | 86 % | 58 % | 68 % |

The game thread's share stays below 100 %, but core 0 is 83-94 % busy. The sound mixer floats over cores 0-2
(`sndcore=-1`, the default) and ran on core 0 in these windows (`threads:` line: `sound mix 389-424 ms (core 0, mask
70000, prio 9c)`). Its priority is higher than the game thread's (`a0`), and the game thread is preempted 206-312 times
a window. The rest of the game thread's window is waiting (below).

### The game thread's window, split

The `split:` line divides the game thread's window into the DMA walks, the vblank wait, the wait for the GS worker
and "the rest (the game's code)". The PPP draw is timed on every call (`pppgame:` line, host/port/ppp.c). Medians:

| | 6 windows before the effects (20,063-20,664) | 8 slow windows (21,243-22,085) | change |
| --- | --- | --- | --- |
| the game's code (`split:` the rest) | 816 | **1,512** | +696 |
| of it: the PPP draw (`pppgame:`) | 39 | **589** | +550 |
| of it: everything else | 777 | 913 | +136 |
| DMA walks | 34 | 42 | +8 |
| waiting for the GS worker | 0 | 130 (0-429) | +130 |
| vblank wait | 1,151 (spare) | 7-729 | |
| b3870 calls / vertices | 0 / 0 | 4,602 / 429,946 | |

Per window:

| frame | the game's code | PPP draw (calls) | rest less PPP | GS worker wait | b3870 calls | b3870 vertices | b3870 meshes made | b8198 calls | PPP particles (perfcount, 300 frames) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 20,664 | 763 | 38 (61) | 725 | 0 | 0 | 0 | 0 | 0 | 150 |
| 21,243 | 1,561 | 600 (56) | 961 | 109 | 4,660 | 416,966 | 822 | 6,544 | 16,364 |
| 21,362 | 1,533 | 675 (50) | 858 | 429 | 4,543 | 448,281 | 1,098 | 8,721 | |
| 21,483 | 1,842 | **900** (53) | 942 | 114 | 5,756 | 529,405 | 1,692 | 8,875 | 23,714 |
| 21,603 | 1,491 | 614 (50) | 877 | 327 | 4,836 | 474,987 | 1,097 | 5,539 | |
| 21,725 | 1,237 | 316 (61) | 921 | 0 | 3,429 | 342,109 | 510 | 155 | |
| 21,845 | 1,239 | 354 (60) | 885 | 0 | 3,835 | 319,120 | 1,061 | 0 | 16,428 |
| 21,964 | 1,306 | 401 (55) | 905 | 145 | 3,464 | 296,858 | 679 | 2,797 | |
| 22,085 | 1,593 | 577 (51) | 1,016 | 340 | 4,944 | 442,926 | 820 | 5,635 | 20,082 |

**Cost 1: the PPP draw, 316-900 ms a window (median 589), 79 % of what the event adds to the game thread.** In
the same room before the effects start it is 38-39 ms. The PPP draw is `func_00181b30`: it walks every live effect
and runs its builders. Here the builders are `func_001b3870` (b3870) and `func_001b8198` (b8198):

- b3870 runs 3,429-5,756 times a window, 80-110 calls a picture. Every call is one type-6 command (lit, textured
  quads) of ~90 vertices and ~62 quads. All of them take the GPU path (`b3870gpu=1: 4660 calls on the GPU`), so
  the projection is already on the GPU. What stays on the game thread for each call is its key (`gm_key`: the model's
  vertex halfwords and command words hashed, host/port/b3870mesh.c), its uniform rows, and a mesh build when the key
  changed: 510-1,692 meshes a window (11-29 % of the calls), each ~90 vertices and 62 quads into natvb's reserve.
- b8198 (sprites and trails) runs 0-8,875 times a window, 0-3,132 primitives through `pppnat`.
- The effect programs themselves (`pppKe*`: the per-particle matrices, `sceVu0MulMatrix` / `ApplyMatrix`) run inside
  the draw too. 16,000-24,000 particles a 300-frame window are live here, against 150 before.

A least-squares fit of the PPP draw's ms over all 389 windows of the log with at least 40 PPP calls (R² 0.92;
`runs/issue-436-1/reg.py`) prices its parts on the console:

| term | ms each | in window 21,243 |
| --- | --- | --- |
| the window's base | 44 | 44 |
| a b3870 call | 0.015 | 70 |
| 1,000 b3870 vertices | 0.93 | 386 |
| a b3870 mesh made | ~0 (-0.012) | 0 |
| a b8198 call | 0.004 | 26 |
| a `pppnat` packet | 0.016 | 92 |

The PPP draw's time follows b3870's vertices, about 0.9 us a vertex (~400 cycles at 444 MHz). Mesh builds do not
add measurable time. The vertex term is collinear with everything that scales with the effect's size (the calls'
keys, the particles' own code), so this fit says what grows, not which function pays. The Vita3K section
below looks inside it.

**Cost 2: the rest of the game's code, +136 ms (777 to 913).** The counters that grow with the event, from the 6
windows before it to the 8 slow ones: `natch`'s builders 78-81 to 78-98 and its P0 / P3 tasks 13-16 / 64-87 to
17-95 / 61-151, `natmap` 42-60 to 60-159, small loads kept on the game thread (`ldgen`) 38-39 to 43-84, model draws
(`rbprof`) 14-26 to 32-78. These are the room's own camera cuts (more of the map and more models in view), each
tens of ms.
The effect stepper (`func_00181738`, outside the draw) steps 100 times more particles; the log has no timer for it.

**Cost 3: waits for the GS worker, 0-429 ms a window (5 of 8 windows).** These are not the worker's own work (its
CPU is 30-52 %). In the four worst windows the chain is:

| frame | GPU thread: waits for the GPU (count) | of them: uploads into targets / frame start | blits (count) | GS worker waits for the GPU thread | game waits for the GS worker |
| --- | --- | --- | --- | --- | --- |
| 21,362 | 702 (33) | 521 / 181 | 334 (35) | 988 | 429 |
| 21,483 | 647 (30) | 548 / 98 | 1,209 (38) | 1,181 | 114 |
| 21,603 | 539 (27) | 483 / 56 | 785 (43) | 1,067 | 327 |
| 22,085 | 471 (26) | 417 / 54 | 1,127 (37) | 1,093 | 340 |
| 21,725 (fast) | 0 | 0 / 0 | 121 (35) | 0 | 0 |

The GPU itself is behind there (`framewait=0: 48 frames submitted, 46 of them with the frame before still drawing`).
The GPU thread waits for it before the CPU writes into a target the GPU still reads. #443 found that every one of
those waits is for the slot capture, most likely from the blits' whole flush: see "The GPU thread's waits in the
event, named" below. The GS worker waits for the GPU thread, and the game waits for the worker. The GPU's load in
those windows grows with the effect (291,000-363,000 b3870 quads a window, blended, on top of the room's
10,000-11,000 native draws). The log has no GPU time by pass to say how much of it is b3870's.

### Vita3K: the event reproduced

The route: `tests/host/pads/di3_scene_vita.txt` (the card's newest save) with `goto=1,5,14`, then the owner's walk
from the beach to the islet's bridge, steered by the pad's `goto X Z` lines through the view lines' points (frames
17,180-18,623), with CROSS (jump) pressed every 30 frames on the way. Without the jumps Sora walks off the beach into
the sea and the game plays `ex00_o011` (a fall) instead. The pad is `runs/issue-436-1/di5_storm_hop_vita.txt` (not
committed). Config: `awake=1 goto=1,5,14 mc=ux0:data/kh1/mc-autopilot skipscenes=1 cdasync=0 snd=0 scenelog=1
b3870why=1 vu0rtime=1 frames=10500`; develop's VPK `08aa3eff`; run `runs/issue-436-1/v3k-c/` (exit 0, 194 s).

On Vita3K `di06_n011` plays at 2,858-4,148, the walk reaches the bridge at ~6,480, `di06_n021` / `n022` and
`di_000.dpp` load at 6,572, and the heavy stretch is frames 9,234-10,353. That matches the console: 2,633 frames
after `n021` against the console's 2,876. Counts there, per window, against the console's slow windows:

| | Vita3K, 12 windows 9,234-10,353 | console, 8 windows 21,243-22,085 |
| --- | --- | --- |
| b3870 calls | 2,625-5,582 | 3,429-5,756 |
| b3870 vertices | 236,119-524,704 | 296,858-529,405 |
| b3870 meshes made | 441-1,559 (22 % of calls over the stretch) | 510-1,692 (11-29 %) |
| PPP particles a 300-frame window | 18,325-21,295 | 16,364-23,714 |

So the route reproduces the event's work. Vita3K's times are not the console's; only their shares are used here.
Over the 12 windows, with `b3870why=1` (each b3870 call timed whole) and `vu0rtime=1` (each builder timed):

| part of the PPP draw (Vita3K) | ms over 12 windows | share |
| --- | --- | --- |
| b3870's calls (all on the GPU path) | 3,652 | **64 %** |
| b8198's calls | 455 | 8 % |
| the rest: the effects' own code, the traversal, PPP's batches | 1,602 | 28 % |
| the PPP draw (`pppgame:`) | 5,709 | 41 % of "the rest (the game's code)" |

b3870 is 76.5 us a call on Vita3K. On the console the fit above gives ~0.9 us a vertex, ~80 us for a call of 90
vertices. Both point at the b3870 GPU-path calls as the largest single part of the PPP draw.

### What a b3870 GPU-path call does on the game thread

Every call (`kh1_vu0rn_func_001b3870` with `b3870gpu=1`, host/port/vu0r_native.c and b3870mesh.c), with no
projection on the CPU:

1. **The key** (`gm_key`): walks the command headers and hashes every vertex halfword and every command-list word
   through guest memory reads, FNV-1a, one serial multiply a word. A 90-vertex, 62-quad call hashes ~270 halfwords
   and ~620 words, every picture, although 71-89 % of the calls find their mesh unchanged.
2. **The cache** (`gm_tab`): 128 entries, direct-mapped by model and vertex-list address. 80-110 calls a picture
   share them. The 822 meshes made in window 21,243 are 18 % of its calls (`b3870room`: 814 of them replaced a mesh
   in their slot). With ~90 distinct models a picture in 128 slots, ~25 of them are expected to share a slot with
   another, so part of the rebuilding is two live effects evicting each other, not changed vertices. The log does
   not tell the two apart. A rebuild redoes the mesh (`kh1_b3870_mesh`, `kh1_b3870_gpu_verts`: 248 vertices of 64
   bytes) and a room in natobj's reserve.
3. **The header**: the per-call and per-command GS state (TEX0, ALPHA, TEST) is built and sent on channel 2 as
   before, captured into PPP's batch.
4. **The hand-over** (`kh1_b3870_gpu_cmd`): the uniform rows (`gm_rows`), then `kh1_ppp_barrier()` and
   `kh1_walk_sync()`, then the payload through `kh1_vu1_draw`. The barrier hands PPP's batch so far to the GS worker
   before every b3870 command, so the draw's batches go from 60 a window (one a picture) before the event to
   4,348-5,813 a window in it (`pppnative=1: 7482 sends in 4755 batches` at 21,243), about one per b3870 call.

Which of 1, 2 and 4 is the largest is not measured. A timer split of the path (`runs/issue-436-1/b3870-parts-instr.patch`:
key, build, rows, barrier and sync, hand-over, and rebuilds by reason, in the `b3870why` line under `b3870why=1`)
was written and compiled. It was not run: the relink against batch `636b4bd3` refused its vitaGL, and a full VPK
build was not made for it. The first fix issue below starts with that split.

### The GPU thread's waits in the event, named (#443)

Sources: the owner's 0.8.303 log (as above), and the two 0.8.304 storm runs of 2026-12-17
(`runtime/hw-0.8.304/di5-why/` with `b3870key=1`, `di5-why-key0/` with `b3870key=0`; config `awake=1 goto=1,5,14
skipscenes=1 scenelog=1 frames=10600 b3870why=1`, the #436 pad). Per-window tables: `runs/issue-443-1/303.tsv`,
`di5-why.tsv`, `di5-why-key0.tsv`, made by `runs/issue-443-1/gw.py` (not committed).

**The 0.8.304 runs did not reach the event.** Neither loaded `di06_n021.evm`. The `b3870key=1` run loaded
`ex00_o011.evm` at frame ~8,731: Sora fell into the sea, as on Vita3K without the jumps. The `b3870key=0` run kept
walking. Up to there both show the room's storm before the event: 1,300-1,700 b3870 calls, 51,000-75,000 quads a
window, 29.9 pictures/s, 0-2 of 60 frames submitted while the frame before was still drawing, and 0-11 ms of upload
waits a window. The steered pad that reaches the event on Vita3K does not reach it on the console. (#455: the console's save is
past the island, see "A route into the storm event for the console".) So the only console
data on the event is the owner's 0.8.303 play, which ran with no GPU timers (`gputime`, `passinfo`, `fillstat` and
`subtime` all off).

The event's windows in the 0.8.303 log (`gw.py`):

| frame | pictures/s | frames submitted / with the one before still drawing | frame-start waits ms (n) | upload waits ms (n), all slot capture | CPU upload flushes: waited + not | blits (ms, sampled 1 in 8) | b3870 quads | GS worker waits for GPU thread | game waits for GS worker |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 20,664 | 29.9 | 60 / 0 | 0 (0) | 0 (0) | 0 + 20 | 40 (123) | 0 | 0 | 0 |
| 20,768 | 23.4 | 47 / 13 | 4 (2) | 21 (4) | 4 + 14 | 33 (138) | 18,114 | 309 | 547 |
| 20,886 | 29.4 | 59 / 0 | 0 (0) | 0 (0) | 0 + 19 | 36 (53) | 52,640 | 0 | 0 |
| 21,007 | 28.9 | 59 / 35 | 171 (14) | 300 (12) | 12 + 8 | 39 (611) | 145,054 | 119 | 32 |
| 21,127 | 30.9 | 61 / 23 | 5 (1) | 65 (6) | 6 + 14 | 37 (221) | 250,606 | 0 | 0 |
| 21,243 | 27.4 | 56 / 20 | 5 (3) | 2 (2) | 2 + 17 | 38 (50) | 291,276 | 166 | 109 |
| 21,362 | 23.9 | 48 / 46 | 181 (16) | **521 (17)** | 17 + 2 | 35 (334) | 314,370 | 988 | 429 |
| 21,483 | 25.9 | 52 / 52 | 98 (10) | **548 (20)** | 20 + 0 | 38 (1,209) | 363,134 | 1,181 | 114 |
| 21,603 | 26.9 | 53 / 41 | 56 (9) | **483 (18)** | 18 + 4 | 43 (785) | 328,876 | 1,067 | 327 |
| 21,725 | 29.9 | 60 / 0 | 0 (0) | 0 (0) | 0 + 19 | 35 (121) | 235,889 | 0 | 0 |
| 21,845 | 29.9 | 61 / 0 | 0 (0) | 0 (0) | 0 + 21 | 40 (88) | 213,091 | 0 | 0 |
| 21,964 | 25.9 | 52 / 12 | 9 (2) | 85 (5) | 5 + 13 | 35 (81) | 199,295 | 380 | 145 |
| 22,085 | 25.9 | 51 / 51 | 54 (7) | **417 (19)** | 19 + 1 | 37 (1,127) | 306,624 | 1,093 | 340 |
| 22,206 | 30.9 | 62 / 22 | 0 (0) | 28 (4) | 4 + 17 | 42 (327) | 342,332 | 250 | 21 |

Columns: `framewait=0:` (frames), `gpu waits:` (frame start, uploads into targets), `the CPU's waits by the target
waited for:` (every upload wait of the event is for the slot capture's last scene, to the ms), `uploads into targets:`
(`N writes with no wait` plus the waited ones: the flushes the CPU wrote), `gpu ops:` (blits), `b3870why:`,
`recording:` and `gs worker:`.

**What waits: the CPU's writes of the slot capture's pending uploads, about 20 a window.** In every room-5 window,
before the event, in it, and in both 0.8.304 runs, the CPU writes the pending uploads of some target about 20 times a
window (17-22). The slot capture gets 1,450-2,450 uploads a window (25-40 a picture) throughout. When the GPU keeps
up, the target's last scene is done and none of those writes waits (20,664, 21,725, 21,845: 0 ms). When the GPU is
behind, nearly all of them wait: 17 of 19 at 21,362, 20 of 20 at 21,483, 18 of 22 at 21,603, 19 of 20 at 22,085.
Each wait is 22-31 ms (417-548 ms over 17-20), nearly a whole picture, so the GPU thread drains the GPU and then
records while the GPU stands idle. The GS worker waits 988-1,181 ms for the GPU thread in those 4 windows, and the
game 114-429 ms for the worker. Slot-capture waits appear in no other part of the log: 22 windows with any, all in
room 5 (frames 16,340-26,041), and only these 4 above 300 ms. Room 8's fight runs with the
GPU behind in many windows (31-100 % of frames) and has no slot-capture waits.

**Which writes: not the ones that already avoid the wait.** At 21,362 the flushes of a scene's own target wrote 41,228
blocks, all of them through `pendkeep` (40,676 drawn from kept copies, 552 written into copies, 0 refused). Flushes of
targets a scene samples at its begin wrote 0 blocks. The frame start, CLUT readbacks and stores wrote 0 blocks. That
leaves two callers in vitagl.c that write a target's blocks by the CPU, after `pend_flush_sel`'s wait for the target's
last scene. One is a bind of a target inside an open scene (`KH1_GXM_SET_TEXTURE`, `pend_site = 3`). The other is a
blit (`KH1_GXM_BLIT`), which calls `pend_flush(0)`. That writes the pending blocks of every target, not only the blit's
source and destination, after a wait for the newest scene among them. The log puts all 23,786 CPU-written blocks
under "texture bind in a scene", but that label cannot tell the two apart. Under `pendskip`, `pend_flush_sel` returns
early with nothing pending and leaves `pend_site` unchanged. The blit never sets `pend_site`. So a blit after a target
bind with nothing pending counts as a bind.

**The blits are the likely callers.** The log does not prove it:

- Room 5 runs 33-43 blits a window (`gpu ops: blit`), in every window, the fast ones too. Room 8's fight has no blits
  and no slot-capture waits, although its GPU is behind.
- A blit's own wait (`wait_scene(..., 3)`) counts 0 in every event window (`0 for blits`). That is what follows if
  its `pend_flush(0)` has already waited for a later scene.
- The blits' sampled time follows the slot-capture waits. Over the 13 event windows the Pearson r is 0.83. The blits
  take 50-138 ms where the waits are 0-21 ms, and 334-1,209 ms in the 4 slow windows. The blits are small: the GS
  model's local copies are 57-63 a window, 313,000 pixels at 21,362 (about 5,500 pixels a copy). Their `memmove`
  cannot take the 9-32 ms a timed blit shows in the slow windows. In room 3 (frames 9,000-9,237) the 18-24 blits a
  window sample 0 ms.
- `opsample=8` times 1 op in 8 and multiplies by 8, so 4-5 timed blits make each window's figure. The 13 windows'
  blits sum to 5,145 ms, against 2,470 ms of slot-capture waits plus ~1,200 ms of base. That is within the sampling's
  spread (about ±700 ms), not a match.

**Is the GPU's load b3870's quads?** It is consistent with them but not measured. Over the 13 event windows, the
share of frames submitted with the frame before still drawing follows b3870's quads (Spearman 0.64). It also follows
the draws (0.57), the slot-capture scenes (0.51) and the off-screen draws (0.48), which all grow with the event. In 5
windows at 306,000-363,000 quads the GPU is behind in 35-100 % of frames. In the two 29.9 windows at 213,000-236,000
quads it is behind in none. 22,206 (342,000 quads, 35 %) and 21,007 (145,000 quads, 59 %) break the order. Fill
depends on how much of the screen the quads cover, which the camera's cuts change. The log has no counter for that:
`fillstat` counts the GS path's draws, not b3870's GPU path. The frame-start waits (54-181 ms in the slow windows) wait
for the frame before last. So the GPU is also behind on its own, by up to two frames. Without the slot-capture waits
the GPU thread would record ahead, but the GPU would still cap the pictures. How many pictures that gives back is not
known without the GPU's time per pass.

**Vita3K was not run for this.** Its GPU timing is not the console's (targets/vita/docs/gotchas.md 24), and these
waits come only from the GPU falling behind. On the host (`KH1_HOST_PENDLOG=1`) every scene is done at once, so
nothing waits. Neither can name the caller with the counters that exist.

### Blits flush only their own targets (#454)

**The counters confirm the caller, and correct the picture.** Since #454 the log names who asked for each upload wait
(`by caller:` at the end of the `CPU's waits by the target` line), and a `blits:` line gives each blit's source and
destination kinds, pixels, and unsampled flush, wait and copy times. On the room-5 route in Vita3K, with the code as it
was, every slot-capture wait was a blit's (17 of 17, 240 ms; a rerun 1 of 1). The other upload waits were 2 CLUT
readbacks of the off-screen target, 0 ms. But the target waited for was the blit's **own destination**: all 1,187 blits
of the route go into the slot capture (556 from the slot capture itself, 631 from the off-screen target), and its whole
256 x 192 (768 blocks) is pending at each one sampled. With the finer counter all 103 waits of four runs
were for the destination's scene, none for the source's or another target's. So flushing fewer targets cannot remove these waits.

Two switches, both on by default; the code as it was is `blitsel=0 blitgpu=0`:

- **`blitsel=1`**: a blit writes only its source's and destination's pending blocks. In this room it leaves the
  off-screen target's blocks pending at the 556 slot-to-slot blits. It does not remove the waits: `blitsel=2 blitgpu=0`
  still had 8 (339 ms) for the slot capture.
- **`blitgpu=1`**: while the GPU still has a scene of either target, the two targets' whole pending blocks go in by
  `pendgpu`'s copy scene and the blit is a scene of its own, ordered after the scenes before it; no CPU wait. A blit
  inside one target goes over a third target. With no such scene in flight the CPU copies as before. A partial pending
  block, or a rectangle copied over itself, still takes the CPU's way.

Vita3K, the room-5 route, one build, the slot-capture waits by the blits a run (its times are not the console's, but
the counts show the waits going):

| setting | blits' waits for the slot capture | blits made by the GPU |
| --- | --- | --- |
| `blitsel=0 blitgpu=0` (3 runs) | 7 (153 ms), 11 (250 ms), 84 (1,899 ms) | 0 |
| `blitsel=2 blitgpu=0` | 8 (339 ms) | 0 |
| the default (3 runs) | 0, 0, 0 | 1, 27, 64 |

**What else could see a target that a blit no longer flushes.** Its pixels are used in these places, and each writes
the target's pending blocks first:

| use | where the blocks are written |
| --- | --- |
| a scene that draws into it | the scene's begin (`need`: its own target), before its first draw |
| a scene that samples it | the same begin (`need`: every target the scene binds); again at the bind for a later upload |
| a CLUT readback, by the CPU or the GPU (`rbgpu`) | at the readback; the GPU's early draw refuses a target with blocks pending |
| another blit, as source or destination | that blit's own flush |
| a store to GS memory, a read of the target (`kh1_vita_gxm_target`) | at the store / read |
| the present | the frame's end, for the display target |
| `shot=` (a diagnostic) | not written, as under `pendlazy` before |

The words are read from GS memory's frame copy whenever they are written, so within a frame the moment does not matter.
Blits are never inside a scene (the recorder ends it). Three cases would still end otherwise than the whole flush, and
are brought back to it: a new upload that shares a held block's one mask and format with another owner (the older one is
written first), a target made again at another size (what was held is dropped, as the old memory was), and a target index
given to another buffer (written at the old place first). None of the three happened on the routes run.

**Checks.** `blitsel=2` compares each held block's words at the blit with those it is written with, and looks at every
use in the table (but `shot=`) for a held block not written. Room 5 on Vita3K: 144,743 uses looked at, 0 missed; 77,848
blocks compared, 0 differed. A build that skips the flush at a scene's begin is caught (118 misses). Fixed-frame
pictures are the same bytes with both switches 0 and at their defaults: room 5 at 9,301, 9,601 and 9,901, and `di3scene`
(`natvbjoin=0`) at 3,581, 3,600, 5,000 and 6,600. They prove less than they seem to: `di3scene` and Traverse Town make
no blits at all, and in room 5 the blits' result was never seen to reach the picture. `blitgpu=2` takes the GPU's way for every blit and compares both
targets, whole, with the CPU's result. **On Vita3K that check says nothing:** the CPU does not see the GPU's pixels there
(its control pattern reads back 4,096 of 4,096 wrong, with `disable-surface-sync: false`, with the memory mapping off
and with the OpenGL backend too), so it is owed on the console. In its place a diagnostic build
(`runs/issue-454-1/diag454.patch`) drew the slot capture after a blit on the screen, the GPU's and the CPU's in turn
(colour only, not alpha). A slot-to-slot and an off-screen-to-slot blit were identical over the whole target. Another
off-screen-to-slot blit had every uploaded texel in place and differed only where the GPU had drawn into the source,
black in the CPU's result because Vita3K's CPU cannot see it.

**The blits copy the wrong pixels, before and after #454.** The four sampled fields say PSMT4: a 128 x 64 rectangle of
4-bit texels, 16 blocks of the target. The recorder passes the rectangle on in texels, and the backend copies 128 x 64
**pixels** at the same numbers. The game is moving an animated texture's frame, not a picture; GS memory's own copy is
right, and the target's blocks are all uploaded again before each blit, so no wrong picture was seen from it. For such a
copy the destination's blocks could be pended from GS memory, as for a copy whose source is no target. That needs no
flush, wait or copy at all, and would replace `blitgpu` here. It must first be shown that the source holds no pixels the
GPU drew.

**Owed on the console:** the storm event with `blitsel=0 blitgpu=0` against the default (the `by caller:` and `blits:`
lines; the slot capture's 417-548 ms a slow window should be near 0), and once `blitgpu=2` (0 differed).

**Missing counters:**

1. The waits by caller: in `pend_flush_sel` (host/vita/vitagl.c), next to `pend_wait_note`, the waits and their
   µs by caller (frame start, scene begin, bind in a scene, blit, CLUT readback, store, target read). Every caller
   sets `pend_site`, and the `pendskip` early return restores it. Print them in the line `the CPU's waits by the
   target waited for` (host/vita/main.c).
2. The blits: in `case KH1_GXM_BLIT`, the count by source and destination kind, the pixels copied, and µs timed on
   every blit (not `opsample`'s 1 in 8), split into flush, wait and copy. Print them with the `gpu waits` line
   (host/vita/keys/keys_gpu.c, case 9).
3. The GPU's time by pass in the event: `gputime=1 passinfo=1` exist (opt-in), but they need a console route that
   reaches `di06_n021`.

### Room 5's blits are texture animation (#481)

The storm event's 1,187 local-to-local transfers are texture animation (`texanim.c`, `func_001019c8`): a 128x64 PSMT4
cell copied within the 512x256 room texture at BP 0x3500 (pages 0x1a8-0x1af), read by the 3D target's draws. They lie
just below the slot capture (page 0x1b0) and were taken for copies into it because the recorder counts pages as CT32.
With `blitmap=1` (default) none reaches the GPU as a blit, and GS memory reads fall from 18.0 to 2.2 a frame (Vita3K,
frames 6600-10400); pictures are byte-identical. `blitmap=0` restores the old path; `blitmap=2` checks. Console times
are still owed.

### Room 5's small scenes (#485)

Every GPU scene of 1 or 2 draws in the event, a picture, plus the shadows' off-screen scenes they depend on. The counts
are from the storm route on Vita3K (develop 255891b1, `passinfo=1 gputime=1 fdump=`). The times are the console's:
0.8.310, fitted from `gpu time:` over its windows, so they are estimates, and a scene's fixed cost is not measured apart
from its one draw.

| scene | a picture | console, each | why it is its own scene |
| --- | --- | --- | --- |
| display (678 x 448, 1 draw) | 1 | ~1.8 ms | the game's copy of the 3D picture, 384 lines to 448, filtered |
| 3D target, 1 draw (678 x 384) | 1 | 0.72-1.2 ms | the event's cinematic bars, see below |
| off-screen (256 x 256, 3-4 draws) | up to 3 | 0.8-1.1 ms | a shadow's silhouette; the capture samples it |
| slot capture (256 x 192, 1 draw) | up to 3 | ~0.72 ms | samples the off-screen target just drawn |
| other (256 x 192, 1 draw) | up to 2 | ~0.47 ms | `shring`'s copy of the slot, which the next capture overwrites |
| `?`: the present (960 x 544) | 1 | ~1.96 ms | the default framebuffer; samples the display target |
| `?`: display CLUTs (16 x 17) | 2 | ~0.35 ms | `rbgpu`: one target for each palette |

**The `?` scenes.** `gt_tag` names only the scenes END_SCENE ends, so those begun outside the game's list are `?`. On
develop they are exactly 3 a picture: the present and two CLUTs. 0.8.310 also had ~0.5 `pendgpu` copies and ~0.35
blits a picture. #481 removed them; the fit puts 0.8.310's 208 ms window at ~165 ms without them (not measured).

**The bars.** Only in a letterboxed event: the frame's list begins with one draw of 12 vertices on the 3D target, two
black rectangles (lines 0-33 and 350-383) over the picture finished the frame before. The scene loads and stores the
whole target for them; the display's copy then samples it.

**The valid region.** vitaGL passes no valid region to `sceGxmBeginScene` and exposes no call for one, so using it
needs a change in the fork. `SceGxmValidRegion` has only a far corner (`xMax`, `yMax`): it could cut neither the bars
(top and bottom) nor much of the centred shadow window (30..226 of 256).

**What could be saved, and why nothing was built.** The issue's limit was ~1 ms a picture for a safe change.

| change | estimate | state |
| --- | --- | --- |
| both CLUTs in one scene | ~0.3 ms | tried: `?` fell from 180 to 120 scenes in 60 pictures; four held event pictures byte-identical on Vita3K |
| the bars drawn in the display's scene | ~0.75 ms in the heavy windows, up to ~1.1 | not safe: the copy is filtered, so one display line at each bar's edge mixes bar and picture. Those lines would have to repeat the GPU filter's rounding, which only the console can check |
| the slot copy as a swap of storage | ~0.7 ms with 3 shadows | design only: the copies' render targets are made for 1 scene a frame, the slot's for `rtscenes` |
| the display's copy and the present as one | ~1.8 ms | not the same picture: two filtered scalings become one |

The one change shown to be safe is worth ~0.3 ms, so the code is unchanged.

### A transfer's targets by its own format (#486)

`tgt_at()` (host/port/cmdbuf.c) names the target a transfer touches. It took every buffer for CT32 (64 x 32 a page) and
every page between the rectangle's first and last for touched. With `tgtpsm=1` (default) the pages come from the
transfer's own format, block offset included, for uploads, copies and CLUT loads. `tgtpsm=0` restores the old rule;
`tgtpsm=2` checks each answer against `kh1_gsmem_addr` texel by texel and counts what the old rule named otherwise.

Counts of whole runs on Vita3K (`tgtpsm=2`; 0 of 1,209,745 answers differed from the check):

| route | uploads | put in a target, lie in none | in a target, none named | in another target than named | copies' sources / destinations put in a target, lie in none | scenes not ended |
| --- | --- | --- | --- | --- | --- | --- |
| storm (room 5) | 245,786 | 4,370 | 0 | 514 | 1,824 / 957 of 2,871 | 958 |
| di3scene | 184,808 | 7 | 0 | 0 | 875 / 0 of 2,203 | 652 |
| tt | 207,901 | 6 | 0 | 1,039 | 65 / 0 of 110 | 34 |
| dj | 100,306 | 350 | 0 | 135 | no copies | 0 |
| gummi | 284,729 | 1,214 | 36 | 0 | no copies | 0 |

No CLUT load changed (175,850 on the five routes), and no scene is ended that was not before.

**The targets that were missed** are all the slot capture's (page 0x1b0): textures, nearly all PSMT8, streamed into its
last pages. No wrong picture came from it: a draw that samples the slot looks for such uploads with `cpu_pages`, which
already used the format's page size, and then reads GS memory.

**What it saves.** In the storm and in di3scene the texture animation's copies each ended the 3D target's scene, one
scene in 6 frames (50 in a window of 300). `tgtpsm=0` against 1, whole runs: scenes 29,026 to 28,064 in the storm and
18,201 to 17,537 in di3scene. Held pictures are byte-identical on all five routes. The console's time is not measured.

### A route into the storm event for the console (#455)

**The old pad failed on the console because of the save, not the timing.** The #436 pad loads the card's newest save
and jumps with `goto=1,5,14`. Vita3K's card (`mc-autopilot`) has a Destiny Islands save there, the console's card a
Traverse Town one (world 3 room 10, entrance 51). A save past the island gets a different room 5: the arrival event
`di06_n011` does not play, Sora stays at the entrance (1980, 1590) instead of at the beach (-490, -1315) where the pad's
walk begins, and nothing waits for him at the bridge.

| run | save | arrival event | place at the pad's first line | `di06_n021` |
| --- | --- | --- | --- | --- |
| Vita3K, #436 (`v3k-c`) | Destiny Islands | `di06_n011`, 1,290 frames | -490.9, -100.9, -1315.3 | 6,572 |
| console 0.8.304, both runs | Traverse Town | no scene file, 374 / 376 frames | 1980.2, -400.9, 1590.4 | never |
| Vita3K, the same pad, save 06 (`x4`) | Agrabah | no scene file, 384 frames | 1980.2, -400.9, 1590.4 | never |
| Vita3K, save 06, Sora put on the bridge (`x3`) | Agrabah | the same | - | never |

`x4` repeats the console's failure in Vita3K down to the coordinates, and `x3` shows that no walk could have worked with
such a save. Neither tried the console's own save. The pad's clock is not to blame:

- A pad's frames are vblanks given to the game. Under a script `gametime` is off, so each hook gives one vblank and a
  late picture slows the game instead of skipping steps.
- Loads only shift the script (`waitplayer` holds it). The two console runs differ by 2-3 frames at the walk's start.
- The two console runs walk the same path to 0.1 unit for the first ~440 frames. They part at ~5,460, among the
  Heartless. From there the fight's randomness decides where Sora goes: one run fell into the sea (`ex00_o011`).

**The new route: `tests/host/pads/di5_storm_vita.txt`, which needs no save and no walk.** Whatever is
on the console's card does not matter.

1. A New Game (as `dc_scene_en.txt`), then `goto=1,5,14` out of the Dive. A new game's story flags give the storm night
   as the story does: `di06_n011` plays, and the bridge's event waits. Sora carries the Dive's weapon (`xw_ex_5010`),
   not the wooden sword.
2. `waitplayer` lines over the load, then `waitword` until the event buffer holds `di06_n011.evm`.
3. After `n011`, `fx place` stands Sora on the sand before the bridge and two `goto` lines walk him onto it. `n021`
   starts ~60 frames later.
4. Every 600 frames the place and walk are repeated (up to six tries), but only while the buffer still holds `n011`.
   Once `n021` has loaded, that `waitword` holds the script to the run's end, so the event is never disturbed.

Vita3K, develop's VPK `9e8fd64d`, every run to its last frame (`runs/issue-455-1/`; the summary is `heavy.py`'s):

| run | timing | goto | `n011` ends | place | `n021` starts | windows over 200,000 b3870 quads |
| --- | --- | --- | --- | --- | --- | --- |
| `r1`, `r2` | `realtime=0 cdasync=0 snd=0`, twice | 3,371 | 4,705 | 5,735 | 5,795 both | 8,400-9,300 |
| `rt` | real time, sound on, the disc read a sector at a time (`cdbulk=0`), another card | 3,389 | 4,733 | 5,755 | 5,815 | 8,400-9,600 |
| `gt2` | `gametime=2 vbpat=1,3` from 3,000: steps of 1 and 3 vblanks | 3,490 | 5,585 | 5,810 | 5,872 | 8,400-9,600 |
| `vb` | `vbpat=2,3` from the boot: 2.5 vblanks a step | 5,350 | 8,282 | 7,657, again 8,257 | 8,320 | 10,800-12,600 |

`vb` is far from anything the console does under a script, and it is why the route retries: the scene lasts 2.5 times as
many frames there, the first place fell inside `n011`, and the second worked. The pad's first version, with one place at a
fixed frame, missed the event in that run (`v1-vb`). A place inside `n011` did no harm. The event is as heavy as on the
old route (at most ~419,000 quads a window in `r1`, `r2` and `rt`, against 364,000-426,000). **The route has not run on the console.** Its first half has:
`dc_scene_en.txt`'s New Game and `goto=2,0,2` ran on 0.8.284 and 0.8.292.

Vita3K's frame 10,201 of the *old* route differs from run to run, so fixed-frame pictures on this route also need two runs
a side before a difference means anything.

#### The console plan

One command a run, each with a build that holds batch 112 (develop `9e8fd64d` or later); `S4` and `S5` also need #476
(`b3870pos`):

    PAD=tests/host/pads/di5_storm_vita.txt VPK=... tools/vita/hw_run.sh OUT/NAME 1500 CONFIG

The common CONFIG, on one line, is

    awake=1 goto=1,5,14 skipscenes=1 scenelog=1 frames=10000

| run | added config | answers |
| --- | --- | --- |
| `S1`, and `S1b` last | `b3870why=1` | the new side of #454, #441 and #476; #443-G's counters (always printed). Twice, for the spread |
| `S2` | `b3870why=1 blitsel=0 blitgpu=0 b3870tab=0` | the old side of #454 and #441, and of #443-G |
| `S3` | `gputime=1 passinfo=1` | the GPU's time by pass |
| `S4` | `b3870why=1 b3870pos=0` | the old side of #476 |
| `S5` | `blitgpu=2 b3870pos=2` | correctness only: the two check modes |

First check each log: `loaded di06_n021.evm`, and `kh1-skip: frame N: event starts` just before it. **N is the origin:
the heavy stretch is N + 2,600 to N + 3,800**; compare the same offsets, not the same frames. If `n021` is missing,
`pad waits for the word` with no `di06_n011.evm` before it means the story flags were wrong, and six `fx place` lines mean
Sora never got onto the bridge.

What to read there, a watchdog window at a time:

- **#454 and #443-G (`S1` against `S2`)**: `the CPU's waits by the target waited for ... by caller:` (the blits' waits for
  the slot capture; 417-548 ms a slow window in 0.8.303, near 0 expected with the defaults); the `blits:` line (flush,
  wait and copy times by kind; whose scene the flush waited for); `blitgpu=1: N blits made by the GPU`; `gs worker:` (the
  game's waits, 114-429 ms before); pictures/s. Watch CDRAM's free space, which the GPU's copies use.
- **#441 (`S1` against `S2`)**: `b3870why:` `made N: ... another model N` (near 0 against hundreds), the key's and the
  mesh-making times, and `[O4] b3870room`'s reserve peak. #441 works on the game thread and #454 on the GPU thread, so
  these lines separate them. Pictures/s and the game's total time do not: if they move and the split matters, run `S2`
  again with `b3870tab=0` alone.
- **#476 (`S1` against `S4`)**: `b3870pos=P: N made by the positions`, the time to make meshes over the meshes made, and
  the reserve peak.
- **The GPU's time (`S3`)**: `gpu time: N ms busy;` by target kind with each kind's longest scene, and the `passinfo=1`
  lines (3D target: blended draws, discards, CDRAM or main memory). The poll slows the run, so take no picture rate from
  it. b3870's own fill has no counter: compare the 3D target's ms in windows with many and few quads (`b3870why:`' quads
  are printed without the key too).
- **`S5`**: `blitgpu check: control: ... 0 of 4096 pixels differ` first, else the check says nothing; then `blitgpu=2 ...
  0 differed` and `b3870pos=2 ... 0 differ`. No times from this run.

### Ranked

| # | cost | console ms a window (slow windows) | thread | fix issue |
| --- | --- | --- | --- | --- |
| 1 | the PPP draw: b3870 GPU-path calls | ~64 % of the PPP draw's 316-900 (Vita3K share): ~200-580 | game | A, B |
| 2 | the PPP draw: the effects' own code and b8198 | ~36 %: ~110-320 | game | C (after A, B) |
| 3 | waits for the GS worker, caused by the GPU thread's waits for the slot capture (#443) | 0-429 (median 130) | game (waiting), GPU thread | G, H |
| 4 | the room's own map and model work at the event's cuts | +136 over the room's base 777 | game | none (spread over many counters) |
| 5 | the sound mixer on core 0, preempting the game | 389-424 of core 0 | core 0 | a console A/B of `sndcore=12` |

`sndcore=12` (the sound on cores 1-2) is an existing switch. #218's console A/B of it in the room-3 cutscene showed
no gain (28.2-28.3 pictures/s either way), so it is a console A/B candidate for this scene, not an issue.

### Proposed fix issues

**A. b3870's GPU path: split its game-thread time, then make the key cheap.** Why: the b3870 GPU-path calls are
~64 % of the PPP draw in the room-5 event (316-900 ms a window on the console). Every call hashes its whole model
(~890 words) though 71-89 % of the calls find the mesh unchanged. Do: add the timer split of the path (the patch above:
key, build, rows, barrier and sync, hand-over; rebuilds by reason) under `b3870why=1`, and run the room-5 route.
Then make the cheapest key that still sees a change (for example hash a sample of the vertices and the command
headers every picture and the whole model every N pictures, as `ldtrust` / `imgtrust` do, or a check of the guest
pages' write stamps), with a check mode that hashes in full and counts the misses. Files: host/port/b3870mesh.c,
host/vita/keys/keys_vu.c (the switch), docs/native-b3870.md. Done when: the room-5 route on Vita3K shows the split,
the new key's check mode counts 0 misses over the route and over `di3scene`, `tt`, `dj`, and fixed-frame pictures
in the room-5 event are byte-identical with the switch off (kb gpu-path-can-drop-effects-while-counters-trade).

**B. b3870's mesh cache: no slot fights.** Why: 11-29 % of b3870's calls rebuild their mesh in the room-5 event
(510-1,692 a window). `gm_tab` is 128 direct-mapped entries for 80-110 calls a picture, so live effects evict each
other. Do: count rebuilds by reason (empty slot, another model in the slot, the same model's words changed, room
gone), then make the table set-associative or larger (for example 512 entries, 4-way, least recently used), keeping
`b3870room`'s rooms freed as now. Switch with an off value. Files: host/port/b3870mesh.c, host/vita/keys/keys_vu.c,
docs/native-b3870.md. Done when: on the room-5 route the "another model" rebuilds are near 0 and meshes made fall
by that amount, natobj's reserve peak stays under its 8 MiB, and pictures as in A.

**C. b3870's payload in PPP's batch: no barrier a command.** Why: each b3870 command calls `kh1_ppp_barrier()` and
`kh1_walk_sync()` before its payload, so PPP's batches go from 60 to 4,348-5,813 a window in the room-5 event, each a
hand-over to the GS worker on the game thread. Do: put the payload into PPP's batch as an ordered record (as
`pppnat`'s native packets are), so it reaches the GS worker after the header in the same batch, and hand the batch
over once as before the event. Keep the old order behind an off switch, and a check mode. Files: host/port/ppp.c,
host/port/ppp_batch.c, host/port/b3870mesh.c, host/null/dmawalk.c, host/vita/keys/keys_ppp.c, docs/ppp-natively.md.
Done when: `pppnative`'s batches a window in the room-5 event fall to about the pictures', the GS digests on the
host and the event's fixed-frame pictures are unchanged, and A's split shows the barrier and hand-over time gone.
(Order after A's split: if the barrier is small, drop C.)

**D. The storm event's GPU waits (investigated: #443).** The section "The GPU thread's waits in the event, named"
above names them. Every upload wait is for the slot capture: 417-548 ms in 17-20 waits in the slow windows. They are
the CPU's ~20 writes a window of pending uploads that `pendkeep` does not cover, most likely made by the blits' whole
flush. Fix issues G and H follow from it. G is done (#454, "Blits flush only
their own targets" above): the blits are the callers, but the slot capture is their own destination, so it took the
blit on the GPU as well.

**G. Blits flush only their own targets; the GPU thread's waits counted by caller.** Why: in the room-5 event the GPU
thread waits 417-548 ms a window (17-20 waits of 22-31 ms) before CPU writes into the slot capture. The GS worker
then waits 988-1,181 ms for it, and the game 114-429 ms for the worker. The waits follow the blits (r 0.83), and a
blit calls `pend_flush(0)`, which writes every target's pending blocks after a wait for the newest scene among them.
Do: (1) add missing counters 1 and 2 above: waits by caller, with `pend_site` set at every caller and restored on
`pendskip`'s early return, and the blits by source and destination kind, pixels, and unsampled µs split into
flush, wait and copy. (2) Add `blitsel=1`, on by default (0 = the whole flush, as before): a blit writes only its
source's and destination's pending blocks (`pend_flush_sel(1 << src | 1 << dst, 1)`). It then waits only for their
scenes. The other targets' blocks stay pending for `pendkeep` and `pendgpu` at their next scene. (3) If counter 2
shows the blits' own targets waiting (the slot capture as source or destination), do those blits on the GPU, as
`pend_gpu_target`'s copy scene does: a copy ordered after the source's scene, with no CPU wait. Put this behind its
own switch, with a check mode that compares against the CPU copy. Files: host/vita/vitagl.c, host/vita/main.c,
host/vita/keys/keys_gpu.c, docs/destiny-islands-profile.md. Done when: the counters name the caller of the event's
slot-capture waits on Vita3K (counts) and on the console. With `blitsel=1` the console's slot-capture waits in the
event fall to about 0 (H's route, or the owner's next play). Vita3K's fixed-frame pictures of the room-5 route and
`di3scene` match with `blitsel=0` and `1`, and the host's GS digests do not change.

**H. A console route into the storm event, and its GPU time by pass.** (The route is made: #455, "A route into the
storm event for the console" above. The console runs are owed.) Why: the 0.8.304 storm runs never reached
`di06_n021`: the `b3870key=1` run fell into the sea (`ex00_o011` at ~8,731), and the `b3870key=0` run never got
there. So the only console data on the event is the owner's 0.8.303 play, which ran no GPU timers. Whether b3870's
291,000-363,000 quads a window are what makes the GPU fall behind is not measured. Do: make a route that reaches
`n021` on the console every time: an entrance of room 5 nearer the islet's bridge for `goto=`, a steered walk that
does not depend on timing, or a card save at the bridge. Then run it once with `gputime=1 passinfo=1` (opt-in) for the
GPU's time by pass in the slow windows, and once with G's counters. If b3870's scenes are the GPU's load, file their
fill as a follow-up (#436's A-C cut only the game thread's time). Files: tests/host/pads/ (the route),
docs/destiny-islands-profile.md. Done when: two console runs reach `n021` within a few frames of each other, and the
event's GPU time by pass and its b3870 share are in this file.

## Room 8 (world 1 room 8, `di09`): the Darkside fight, core 1 (#437)

### Evidence

- The same console play of 0.8.303 (`08aa3eff`): `runtime/hw-0.8.303/play-2158/kh1.log` and `windows.txt` rows 263-323
  (frames 30,276-37,468, 61 windows). Room 8 is entered at frame 27,874 by entrance 20. Its loads (`di09.ard`,
  `xa_di_3000.mdls` / `.mset`, the boss, `di09_n011.evm`, `amusic/music145.bgm`, `xl_limit.x`) make the stretch the
  Darkside fight, up to the room change to Traverse Town at 38,748.
- 0.8.303's ELF was not kept (`build/symbols/` stops at 0.8.302), so the `gs worker ops:` line's addresses were named
  by hand: 0.8.302's `w_*` handlers in their link order at a shift that grows from +0 to +0x930, checked by counts
  (`w_ppp_ref`'s calls are `pppnative`'s batches, `w_load_gen`'s are the small uploads, `w_nmap`'s are `natmapop`'s ops)
  and by the Vita3K run below, whose ELF names every handler. The table: `runs/issue-437-1/r8.py` (`NAMES`).
- Tables: `runtime/autopilot/runs/issue-437-1/r8-console.txt` (a row a window), `r8b-console.txt` (`w_load_gen`'s parts),
  made by `r8.py`, `r8b.py` and `share.py` in that folder.

### Core 1, window by window

Means over the 61 windows: 29.2 pictures/s (median 29.9; 16 windows under 29, the worst 21.9, 24.9 and 24.9 at the
fight's end, 37,246-37,468). Cores: 0 75 %, 1 71 % (47-107 %), 2 77 %. Threads: game 60 %, GPU thread 76 % (core 2),
GS worker 54 % (40-83 %, core 1), sound mix 21 %, sound ticks 9 %.

Core 1 holds the GS worker and, in some windows, the sound. The sound's tick thread and mixer float over cores 0-2
(`sndcore` is unset and the system refuses core 3; the `threads:` line shows `mask 70000`). The mixer (412 ms a window)
ran on core 1 in 34 of the 61 windows, and the tick thread (170 ms) and the output (45 ms) ran there in 30. In the
worst window (37,354) core 1 was 107 %: the worker 1,657 ms and the mixer 496 ms.

What follows pictures/s, as a correlation over the 61 windows:

| per window | mean | r with pictures/s |
| --- | --- | --- |
| the game's waits for the GS worker (`split:`) | 95 ms (0-678) | **-0.93** |
| `w_load_gen` (the small uploads) on the worker | 173 ms (72-686) | **-0.86** |
| the GS worker's run time (`threads:`) | 1,088 ms | -0.72 |
| core 1 (the worker plus the sound threads on it) | 1,430 ms | -0.51 |
| `w_grec` | 199 ms | -0.50 |
| the sound threads' time on core 1 | 342 ms | -0.13 |
| `w_ppp_ref`, `w_native_dir` | 175, 322 ms | -0.13, +0.13 |
| the game thread, the GPU thread | 1,210, 1,530 ms | +0.18, +0.22 |

The slow windows are the ones where the game waits for the worker, and the worker's op that grows in them is
`w_load_gen`. The sound on core 1 matters less:

| | windows | pictures/s | the worker's preemptions | the worker off its CPU inside ops | `w_load_gen` | the game's waits |
| --- | --- | --- | --- | --- | --- | --- |
| the mixer on core 1 | 34 | 29.06 | 310 | 69 ms | 179 ms | 113 ms |
| the mixer on core 0 | 27 | 29.44 | 273 | 50 ms | 167 ms | 73 ms |

(Off its CPU: the worker's `busy` less its run time and its frame op's wait for the GPU thread.) The sound threads'
priority is above the worker's (`9c` and `90` against `a0`), so a sound thread on core 1 preempts the worker inside an
op. With the mixer there the game waits ~40 ms a window longer. That is about 0.4 pictures/s here, not the 22-25 of the
worst windows. The `sndmask=` switch below lets the next console play measure it.

### What the GS worker does in room 8

The worker's ops over the 61 windows, as shares of the ops' time (74.9 s in all; the times are wall clock, so they
include preemption), with their calls a frame. The Vita3K run below reached the same fight and its counts a frame are
in the last column:

| op | share (console) | calls a frame (console) | us a call (console) | calls a frame (Vita3K) |
| --- | --- | --- | --- | --- |
| `w_native_dir` (natobj's and the other native payloads) | 26.3 % | 20.3 | 132 | 18.4 |
| `w_grec` (the GS path's recorded primitives) | 16.3 % | 15.3 | 109 | 14.7 |
| `w_ppp_ref` (PPP's batches, the fight's effects) | 14.3 % | 16.1 | 91 | 13.8 |
| `w_load_gen` (the small uploads kept on the game thread) | 14.2 % | 31.9 | 46 | 30.8 |
| `w_gpu_frame` (the frame op; most of it waiting for the GPU thread) | 12.8 % | 0.9 | 1,390 | 1.0 |
| `w_nmap` (the map) | 4.4 % | 1.0 | 460 | 1.0 |
| `w_load_big` (the large uploads) | 4.3 % | 0.6 | 714 | 0.6 |
| `w_big_drop` (a replaced small or large copy given up) | 3.6 % | 1.1 | 321 | ~0 |
| `w_qwords_p2ref` (PATH2 pixels by reference) | 2.5 % | 2.9 | 87 | 3.0 |

In the three worst windows (37,246-37,468, the fight's end) the order changes: `w_load_gen` 30.9 % (36.6 calls a frame,
129 us a call), `w_grec` 20.2 %, `w_native_dir` 17.3 %, `w_ppp_ref` 10.9 %, `w_big_drop` 7.6 % (4.5 a frame). The
small uploads go from 32 to 55 a frame, and 12 % of them carry new bytes (594 in window 37,354, against a median of 69).

**Cost 1: the small uploads, `w_load_gen`, 127 ms a window (median), 355-686 ms in the worst windows.** 3,824 small
loads a window (32 a frame, 22 MiB), 96.4 % of them unchanged (`ldgen=1: ... 3222 unchanged (3049 by a sample, 684
compared whole), 594 new bytes` in window 37,354). With `smlsrc=1` each one is bound to its kept copy on the worker
(`smlsrc=1: 3761 small loads bound to their own copy`). `texsrc=1` counts 4,609-5,810 bindings a window, and only
1,689-2,371 of them are the same binding again: most loads rebind because another load has reached the same GS
rectangle since. The fight's effects load their textures and CLUTs piece by piece into shared slots every picture (the
PPP reloads `docs/gs-worker-ops.md` describes for Traverse Town), so GS memory's contents there change though no
source does. A second Vita3K run with `gsprov=1` (`runs/issue-437-1/v3k-b/`, the same route, `tmsmp=0
frames=7000`) names them: of the 13,040 blocks the GPU thread read from the frame copy over the fight (frames
3,400-7,200), 98 % were last written by `w_load_gen` for `pppsys.c`'s `func_00180ab8` (the effects' textures, 9,016
blocks) and `func_00180b40` (their CLUTs, 3,702 blocks). What grows in the slow windows is the new bytes (`smlsrc`'s copies given up, r -0.50 with pictures/s), the
copies dropped after them (`w_big_drop`, r -0.37) and the texture lookups that decode (`texskip`'s `decoded`, 0-32 a
window, r -0.69; their ms r -0.65). The binding time itself (`texsrc=1: ... in N ms`) is 46-209 ms. The game thread
also spends 50-125 ms a window keeping the loads (`ldgen`'s time).

**Cost 2: the native payloads, `w_native_dir`, 322 ms a window.** Steady (204-423), not tied to the slow windows (r
+0.13). natobj's parts (`[RB] rbprof=1`: natobj payloads 105 ms, the other native payloads 115 ms, `w_objtex` 99 ms,
1 in 8 timed, in window 37,354).

**Cost 3: the GS path's primitives, `w_grec`, 199 ms a window (128-453).** It grows at the fight's end with the
loads (r -0.50). Its CLUT loads (`CLUT loads by op: w_grec 4791 loads, 2023 left out`) and lookups (`lkop=1 w_grec`
on Vita3K: every lookup keyed by a target, `no entry`, its palette read from the buffer).

**Cost 4: the effects, `w_ppp_ref`, 175 ms a window.** 1,935 batches a window. Steady (r -0.13).

**Cost 5: the frame op's wait for the GPU thread, 109 ms a window (0-471).** The GPU thread is 76 % busy on core 2.

### Vita3K: the fight reproduced

Route: `tests/host/pads/di3_scene_vita.txt` (the card's newest save) with `goto=1,8,20`, no input after the load.
Config: `awake=1 goto=1,8,20 mc=ux0:data/kh1/mc-autopilot skipscenes=1 cdasync=0 snd=0 scenelog=1 lkop=1 rbprof=1
frames=9000`; the batch build of develop `0e79707c` (`$MAIN/build/work`, its ELF names the ops); run
`runs/issue-437-1/v3k-a/` (exit 0, 172 s). The room is entered at frame 2,838, `di09_n011` plays from 2,872 and
the boss music loads at 3,334. Sora stands still and is beaten at ~7,246 (`ex00_o011.evm`). Frames 3,424-7,112 (34
windows) are the fight. The counts a frame match the console's (the table above: the small uploads 31.7 a frame,
99.9 % unchanged, against 32.4 and 96.4 %). Shares on Vita3K: `w_nmap` 28.7 %, `w_native_dir` 26.5 %, `w_ppp_ref`
15.3 %, `w_grec` 12.4 %, `w_load_gen` 6.2 %. Vita3K's `w_nmap` is out of line with the console's (1,970 against 460 us
a call), and its `w_load_gen` is cheap (13 us a call against 46). Its new bytes are almost none (103 of 117,003 loads): the fight's end, where the
console's loads change, is not reached when Sora stands still. Vita3K's times are not the console's; the shares above
are the console's.

### Ranked

| # | cost | console ms a window | where | fix issue |
| --- | --- | --- | --- | --- |
| 1 | the small uploads' binding and new bytes on the worker (`w_load_gen`, `w_big_drop`, decoding lookups) | 127 median, 355-686 in the worst windows | GS worker (core 1) | E |
| 2 | the native payloads | 322, steady | GS worker | none here (#401 / natobj's line of work) |
| 3 | the GS path's primitives | 199, more at the fight's end | GS worker | F |
| 4 | the sound on core 1 (preempting the worker) | ~40 more game waits a window in the 34 windows with the mixer there | core 1 | the `sndmask=50000` console A/B |
| 5 | the frame op's waits for the GPU thread | 109 | GS worker waiting, core 2 | none (core 2's load) |

### The switch for the console's A/B: `sndmask=`

`sndmask=HEX` (host/vita/main.c `snd_mask_apply`, the key in host/vita/keys/keys_audio.c; 0, the default, changes
nothing) sets the CPU mask of the three sound threads (ticks, mix, out) as each is started, over audio.c's. `sndmask=50000`
keeps them on cores 0 and 2. The log says what it did (`kh1-vita: sndmask=0x50000: sound mix mask 0x70000 -> 0x50000`)
and the `threads:` line shows each window's mask and core. It leaves a thread on the system's core 3 alone and does
nothing with `sndcore=-2`, which moves the threads itself. The A/B to run: the room 8 fight with and without
`sndmask=50000`, compared on the game's waits for the worker, core 1 and pictures/s. Core 0 has room for the sound
(the game thread is 60 %). Core 2 has less (the GPU thread is 76 %).

### Proposed fix issues

**E. The small uploads into the effects' shared slots: no binding again when only the slot's order changed.** Why: in
the Darkside fight the worker's `w_load_gen` is the op that follows the slow windows (r -0.86 with pictures/s; 127 ms a
window median, 355-686 ms in the three worst). 96 % of its ~3,800 loads a window are unchanged bytes, but 60 % of the
bindings they make are new because other loads reached the same GS rectangle since. Do: split `w_load_gen`'s time
(the binding, `sb_repeat` misses by reason, the stores of new bytes, `w_big_drop`) under a profiling switch and run
the room 8 fight on Vita3K. Then key a slot's loads by their source (the copy and its generation) so that a load
which puts back a rectangle's earlier binding takes it again without a new binding: either keep a few bindings for
each rectangle (srcrect's table by rectangle, a binding taken again when its blocks have not been stored since) or use
#423's send-side block map (`smap=`) to answer the effects' lookups and drop the worker's binding for them. Keep the
old path behind an off switch, with a check mode. Files: host/null/gsimage.c, host/null/gsmem.c, host/null/gsmem.h,
host/vita/keys/keys_gs.c, docs/gs-worker-ops.md. Done when: on the Vita3K room 8 route the new bindings a window fall
by most of their number and `w_load_gen`'s share falls, the GS digests on the host and fixed-frame pictures in the
fight are unchanged with the switch off and on, and the check mode counts 0 differences.

**F. The Darkside fight's end: the new bytes and decoding lookups, measured.** Why: the three worst windows (21.9-24.9
pictures/s) are at the fight's end, where the small uploads rise from 32 to 55 a frame and 12 % carry new bytes; the
worker's `w_load_gen`, `w_grec` and `w_big_drop` grow and the game waits 347-678 ms a window. Vita3K's still Sora does
not reach it. Do: a pad route for the room 8 fight that wins it (or a save at its end), then measure which loads carry
new bytes (`gsprov`'s senders), which lookups decode, and why `w_grec`'s lookups find no entry (`lkop=1`: keyed by a
target). Files: tests/host/pads/ (the route), docs/destiny-islands-profile.md. Done when: the route reaches the fight's
end on Vita3K and the doc names the senders of the new bytes and the decoding lookups with counts.

## Room 8: the fight's end on Vita3K (#449)

### The route

`tests/host/pads/di8_darkside_win_vita.txt` wins the Darkside fight on Vita3K and runs past its end. It loads the
card's save 06 (Agrabah: Storage, as `dj_fight_vita.txt` does), and `goto=1,8,20` jumps into room 8. From frame 3,440
it locks on (R1 every 400 frames) and attacks (CIRCLE every 20 frames). On Vita3K (`d216ae3a`, `cdasync=0 snd=0`) the
fight's opening event `di09_n011` plays from 2,864 to 3,994. Darkside is beaten and `di09_n021` (the end event, as
at the console's 37,468) loads at 5,308. The room changes to Traverse Town (world 3) at 6,564, as at the console's
38,748. Runs: `runtime/autopilot/runs/issue-449-1/r4/` (default counters) and `r5/` (`gsprov=1 lkop=1 tmsmp=0
frames=7000`); per-window table: `r9.py` in that folder, output in `r4-windows.txt` / `r5-windows.txt`.

The island's own save (`di3_scene_vita.txt`'s load, #437's route) loses this fight. Sora standing still is beaten at
~7,250 (`ex00_o011`). Attacking (R1 every 400 frames, CIRCLE every 20) he lasts to 13,890 (`r2/`). Attacking while
walking at the lock, he lasts to 9,690 (`r3/`). Save 06's Sora is stronger, so his own attacks' effects may differ
from the console player's. Darkside, its effects and the end event are the same.

### What changes at the fight's end

The window table (`r5`; a window is ~120 frames) splits into three phases. The fight before its end runs
4,026-4,500 (5 windows). The end runs 4,586-5,390 (8 windows: Darkside's last phase and defeat, up to the start of
`di09_n021`). After it, 5,510-6,465 (9 windows), the event plays.

| per phase | before (5) | **end (8)** | after (9) |
| --- | --- | --- | --- |
| small loads (`ldgen`), a frame | 29.8 | **37.2** (peak 48 at 5,150) | 28.7 |
| of them new bytes | 37 | **3,697** (462 a window, peak 858) | 23 |
| `smlsrc` own copies given up | 37 | **3,697** (every new-byte load) | 23 |
| `texsrc` bindings / the same binding again | 23,984 / 9,897 | 44,435 / 17,198 | 40,069 / 17,099 |
| texture lookups (`texskip`) | 32,020 | 56,346 | 30,881 |
| of them decoded | 29 | **50** | 5 |

This matches the console's three worst windows (37,246-37,468: 55 small uploads a frame, 594 with new bytes in window
37,354). #437's standing-still run had 103 new bytes in 117,003 loads.

**The senders of the new bytes.** `gsprov=1` counts the blocks the GPU thread reads from the frame copy, by each
block's last writer (`op / sender / store`). Over the end's 8 windows that was 3,792 blocks. 98 % came from the
worker op `810faf1d` (the small uploads' op) for two senders:

| sender (d216ae3a) | blocks at the end | before (5 windows) | after (9 windows) |
| --- | --- | --- | --- |
| `810a6da5` (stores: 1,556 at a take, 950 for a signature, 268 for a binding) | 2,774 | 1,955 | 133 |
| `810a6e05` (415 at a take, 390 pixel stores, 136 for a binding) | 941 | 489 | 457 |
| `810f2bf1` / `81046803` (another op's upload) | 45 | 11 | 0 |

The two senders are 0x60 apart, as `810a6cf5` / `810a6d55` were in #437's build. That run's ELF named those as
`pppsys.c` `func_00180ab8` (the effects' textures) and `func_00180b40` (their CLUTs). d216ae3a's ELF was not kept, so
these two are named by that offset; a build of that commit's tree would confirm it. The new bytes are therefore the
PPP effects' texture pieces, reloaded into the shared slots. The rise is in the textures' sender (+819 blocks), more
than in the CLUTs' (+452). `gsprov` counts the blocks read from the copy, not loads, so the 3,697 new-byte loads are
not split by sender here. `ldgen`'s line has no sender, and a measurement build (a per-sender count of
`load_kept`'s new-byte loads under `gsprov=1`, `runs/issue-449-1/ns449-measure.patch`) was written but not run. That
is the follow-up below.

**The lookups that decode.** Few: 50 over the end's 8 windows (6 a window), against 29 in the 5 windows before.
`lkop=1` splits them by op:

| op (end, 8 windows) | lookups | the last one's | stamp | source key | GS contents | decoded (source / GS) | no entry |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `w_grec` | 28,681 | 17,273 | 6,267 | 807 | 3,316 | 3 / 1 | 1,014 |
| `w_ppp` | 11,370 | 4,131 | 4,160 | 1,831 | 8 | 21 / 0 | 1,219 |
| other (`w_native_dir`, `w_objtex`) | 16,295 | 871 | 7,489 | 7,044 | 224 | 22 / 3 | 601 |

`w_ppp`'s lookups grow fivefold at the end (2,154 before, 11,370), and `w_ppp`'s 120,581 CLUT loads there are all
answered by their source key. The decodes are 21 of `w_ppp`'s (from a source) and 25 of the other ops'. So the
console's decode times at the fight's end (r -0.69 with pictures/s) come from the effects' textures. Each new-byte
upload changes the source key, and the next lookup decodes once. The count is small, but each decode is a whole
texture.

**Why `w_grec`'s lookups find no entry.** All 1,014 of `w_grec`'s `no entry` lookups at the end are keyed by a render
target (2,134 target-keyed lookups; the rest were answered as the last one's texture). `texcache.h`'s rule (session
118) is that a texture in a target's pages is the GPU target's own. The cache never keeps it: `kh1_texcache_get`
returns 0 at once, and the GPU samples the target. So `no entry` here is the designed path, not a miss. It runs ~1 a
frame before and after the end (120 a window; 1,041 over the 9 windows after) and ~2 a frame at the end. The
palette half of those lookups reads the CLUT buffer: 20,606 `buffer read` and 17,571 `put` for `w_grec` at the end.
That palette work is #437's Cost 3, and it has nothing to do with the texture cache. `w_grec`'s other lookups are
keyed by GS memory only (18,387: no binding or view names them), which is why `source key` answers only 807. `w_ppp`'s
1,219 `no entry` are different. They are keyed by one binding each (the 1,219 `one binding`) and are loose textures:
not kept (too large, or refused), read from the frame copy's pages.

### Proposed fix issues (#449)

**G. The new-byte small loads by sender, counted.** Why: the 3,697 new-byte loads at the fight's end are named only
through `gsprov`'s frame-copy blocks (two `pppsys.c` senders, by offset). Do: under `gsprov=1`, count `ldgen`'s small
loads by the game's caller (`a[8]`): all, new bytes, KiB. Print a line a window and name the senders with the build's
ELF. The patch `runs/issue-449-1/ns449-measure.patch` is a start. Files: host/null/gsimage.c, host/vita/main.c,
host/vita/keys/keys_gs.c, docs/gs-worker-ops.md. Done when: the room 8 route (`di8_darkside_win_vita.txt`) on Vita3K
names the senders of 90 % of the new-byte loads, with counts.

**H. `w_grec`'s target-keyed lookups: the palette without the CLUT buffer read.** Why: at the fight's end `w_grec`
reads the CLUT buffer 20,606 times and puts 17,571 palettes in 8 windows, for lookups that are mostly keyed by GS
memory only or by a target. Do: profile the palette half of `w_grec`'s lookups (target vs GS-memory keyed) on the
room 8 route, then key the palette by the CLUT load's source (as `w_ppp`'s CLUT loads already are, 100 % by source)
so a repeat takes the kept palette. Keep the old path behind an off switch, with a check mode. Files: host/null/pipes.c,
host/vita/keys/keys_gs.c, docs/emulation-map.md. Done when: on the room 8 route `w_grec`'s `buffer read` and `put` fall
by most of their number, the host's GS digests are unchanged, and the check counts 0 differences.

(#437's E, the effects' slots rebound, stays the main fix for `w_load_gen`. This route is the one to measure it on.)
