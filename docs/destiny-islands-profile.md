# Destiny Islands: where the game thread's time goes, room by room

This note profiles the Destiny Islands rooms where the owner's console runs are bound by the game thread. Each room
has its own section. Room 5 comes first (#436); room 8 follows later (#437).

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
The GPU thread waits for it before the CPU writes into a target the GPU still reads (pending uploads into the slot
capture and off-screen targets) and in its blits. The GS worker waits for the GPU thread, and the game waits for the
worker. The GPU's load in those windows is the effect: 291,000-363,000 b3870 quads a window, blended, on top of
the room's 10,000-11,000 native draws. That cost is the GPU's (fill and the target syncs), not the game thread's.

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

### Ranked

| # | cost | console ms a window (slow windows) | thread | fix issue |
| --- | --- | --- | --- | --- |
| 1 | the PPP draw: b3870 GPU-path calls | ~64 % of the PPP draw's 316-900 (Vita3K share): ~200-580 | game | A, B |
| 2 | the PPP draw: the effects' own code and b8198 | ~36 %: ~110-320 | game | C (after A, B) |
| 3 | waits for the GS worker, caused by the GPU's waits | 0-429 (median 130) | game (waiting), GPU thread | D |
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

**D. The storm event's GPU waits.** Why: in 4 of the 8 slow windows the GPU thread waits 471-702 ms for the GPU (417-548
of it before CPU writes into targets the GPU still reads, the slot capture and off-screen targets) and its blits take
334-1,209 ms; the GS worker then waits 988-1,181 ms for the GPU thread and the game 114-429 ms for the worker. The
fast windows of the same event have none of it. Do: find which targets' pending uploads wait (the `uploads into
targets` and `pendkeep` lines by window, `subtime=1` / `gputime=1` on Vita3K counts) and whether the event's
291,000-363,000 b3870 quads a window are the GPU's load there; propose the fix. Files:
docs/destiny-islands-profile.md. Done when: the cause of the waits is named with numbers from the console log and a
fix issue is proposed.
