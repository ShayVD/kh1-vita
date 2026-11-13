# origin/main merged into feat-vitaGL (2026-11-13), and the plan reviewed

## The merge

origin/main at `9961219` (#67–#75, 46 commits past `3b6b76a`) merged into
`feat-vitaGL` **without a commit** (the user commits): the index holds the
merge alone (58 files), the working tree adds this branch's uncommitted work
(natmap M1–M3b, natobj O1–O4, drawsplit, item B step 1, the diagnostics). The
pre-merge work is also kept as `stash@{0}` ("wip-pre-merge 2026-11-13") and
`build/wip-pre-merge.patch`; the decomp submodule's uncommitted O4 hook in
`mdlgs.nostrict.c` as `build/decomp-wip.patch`.

Conflicts and how they were resolved:

| file | both sides | kept |
| --- | --- | --- |
| `docs/README.md`, `docs/cached-matrix-overlap-0.0.97.md` | index rows / a build section | this branch's (a superset) |
| `host/vita/main.c` (watchdog) | natjcplan's line / main's `drawstat` line | both |
| `host/port/vu1_draw.h`, `host/null/main.c`, `host/vita/main.c` (config) | this branch's `natp23eye` / main's (#74, with the far plane and the eye counters) | **main's**; this branch's natp23eye code, config key, log line and vu1rest test dropped |
| `host/vita/main.c` (config list) | the new keys here / main's `goto=` (one parser for both forms) | both |
| `decomp` (submodule) | pinned to kh1-decomp #251 (`08d8895`) | moved there, the O4 hook carried (the file is the same in both commits) |

## What main brought (#67–#75)

- **Stage 6 finished** (#70): P2 / P3 batches past the far plane drawn
  natively (`natp23far`), P13's five-bone GPU form (`natvb13b5`).
- **P2 / P3 behind the eye** drawn natively, clipped as the program's clipper
  (`natp23eye`, #74; supersedes this branch's version).
- **Stage 1 again** (#69): fewer, bigger draws (`xjoin`: GS path primitives
  across harmless transfers; `drawstat`: why neighbouring draws stay apart).
- **Stage 7** (#68): the GS ops on the game thread measured (`gsworker=2`); the
  worker stays (retiring it cost ~3 pictures/s in Traverse Town).
- **Busier scenes** (#72): Traverse Town and the fights profiled on the host;
  `vu0inl`, `vu0rflags`, `vu0rclip` (the translated VU0 builders).
- **Gummi** (#71): batches cached on the GPU, lit by the vertex shader.
- **Stage 8 closed on the Vita** (#75): the sound (sndab).
- **Overlay / ELF drafts verified** against the originals in PCSX2 (#67, #73).
- `native-plan.md` split (stages 0–5 into `native-plan-stages-0-5.md`).

Main's own numbers (0.5.0, the collaborator's Vita): 21.9 pictures/s in
Traverse Town, 29.3 on Destiny Islands; thread time down, Traverse Town's rate
unchanged. This branch's horizon numbers (0.0.118–0.0.125: ~15) were taken at
the heavy waterfall / horizon view, before this merge: they need re-measuring
on the merged build.

## The plan reviewed: renderer B or the map

What the measurements here say (`native-map-renderer.md`,
`native-objects-renderer.md`, `destiny-islands-live-views-0.0.107.md`):

- **Map (natmap):** a room built once from the map files, every cell of all
  180 maps read and checked; P0's chain drawn from it (`natmap=2`) took
  4.7 ms a game frame off the game thread, but the graphics thread did not
  move, because natgrid + natjc already grouped P0's draws. Not done: M4 (the
  P2 / P3 translucent chains, still walked every frame), M3b step 3 (one draw
  per material straight from the room's index buffer), M5.
- **Objects (natobj):** O1–O3 measured (every natone chain at the horizon is a
  model part; 96 % P18; ~3.2× fewer matrices if folded per part), O4 built up
  to the hand-over (0.0.126, `natobj=2`), not yet run on the Vita. It works
  inside renderer B's natone / natvb / natbjoin paths, which main's sessions
  keep changing (mesh caching, five bones, joins).

**Recommendation: go back to the map, and park renderer B after one Vita
run.**

1. The collaborator asks for exactly this: the native map from the map files
   is the piece main does not have (main caches the map on the GPU but still
   walks it every frame), and main's sessions will stay out of natgrid. The
   objects are main's active area: continuing O4 there risks colliding with
   their renderer B work.
2. The map is the cleanest fit for "native": static data, read once, the same
   in every room and validated on all 180 maps. M4 removes the remaining
   per-frame walk (the translucent layer, the waterfall's), M3b step 3 cuts
   the graphics thread's map ops, M5 measures it on the merged build.
3. O4 is one Vita run away from an answer: run 0.0.126's `natobj=2` once
   (image and `[O4]` / `[O5]`), keep the code off by default (`natobj=0`),
   and hand the design and the numbers to main's renderer B sessions.

**Order:** (a) build the merged tree and re-measure the horizon (`natmap=2`,
`natobj=0`) so every later number is against main's code; (b) natmap M4 (P2 /
P3 chains from the room, translucent order kept); (c) M3b step 3; (d) M5
(horizon, waterfall, a Traverse Town room). Effects stay last, as agreed.

## The merged build at the horizon (0.0.127 = `a409b16`, `natmap=2 natobj=0`)

Same view, per 2 s window, against 0.0.122 (before the merge):

| | 0.0.122 | 0.0.127 (merged) |
| --- | --- | --- |
| pictures a second | 15 | **14.5–15** |
| graphics thread | 1,993 ms | 1,992 ms (still 100 %) |
| game thread / GS worker | 1,632 / 1,179 ms | 1,668 / 1,265 ms |
| draws: map / other native / GS path | 4,929 / 12,338 / 2,851 | 4,650 / 11,145 / **1,602** (main's `xjoin`) |
| grid chains on the game thread: P0 / P3 | 11 / 163 ms | 25 / **248 ms** (8,610 P3 cells) |
| natmap=2 | 30 P0 chains, all cells native | the same (4,980 cells) |

Main's code keeps the picture rate at this view where it was: the graphics
thread is still the limit (recording ~1,000 + submission ~1,000 ms a window).
Main's draw reductions show (GS-path draws −44 %) but the window's total
barely moves. The P3 chains are now the map's largest cost on the game thread
(248 ms a window), and the map's ~4,650 draws a window (~155 a picture) are
the graphics thread's share M4 and M3b step 3 go after.
