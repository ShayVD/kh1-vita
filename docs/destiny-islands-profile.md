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

The game thread's share looks below 100 %, but core 0 is full: the sound mixer ran on core 0 in these windows
(`threads:` line: `sound mix 407 ms (core 0, mask 70000, prio 9c)`), at a higher priority than the game (`a0`), which
it preempts 206-312 times a window. Game plus mixer is 1,835-1,880 ms of core 0 in the worst windows. The rest of
core 0's window is the game's waits (below).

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
keys, the particles' own code), so this fit says what grows, not which function pays. The Vita3K and host sections
below look inside it.

**Cost 2: the rest of the game's code, +136 ms (777 to 913).** The counters that grow with the event: `natch`'s
builders 78-80 to 78-98 and its P0 / P3 tasks 13-16 / 64-87 to 17-95 / 61-151, `natmap` 42-60 to 60-159, small loads
kept on the game thread (`ldgen`) 38-39 to 43-84, model draws (`rbprof`) 18-23 to 27-78 (562 model draws a window).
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
