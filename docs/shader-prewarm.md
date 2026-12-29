# Building the GPU programs before the first frame (progwarm, #152)

## The hitch

The owner's 0.0.169 play run (main 8131f447, vitaGL 0ea872a) hitched for 400–750 ms when a new kind of enemy first
appeared and on entering the 100 Acre Wood. In those 2 s windows the GPU thread's `programs` step (the
`KH1_GXM_SET_PROGRAMS` op) took 290–466 ms, against 2–20 ms normally.

## Cause

`host/vita/vitagl.c` built a GPU program only on its first draw. `program_of` takes the draw's pipeline key and vertex
variant, and on a new pair it:

1. writes the fragment shader's Cg (`kh1_shader_frag_cg`) and compiles it (`compile_shader`: `glCompileShader`), unless
   another program already has that fragment shader;
2. links it with the vertex shader (`glCreateProgram`, `glLinkProgram`).

The vertex shaders (49 variants) are compiled at start-up, but fragment shaders and links were not.

vitaGL's shader cache (`ux0:data/kh1/shaders-vitagl`, keyed by a hash of the source) decides what a compile costs:

| where the shader comes from | cost a fragment shader (Vita) | seen in |
| --- | --- | --- |
| the cache (the gxp file read back) | 2–9 ms | `shaderlog=1` on 0.0.169, both runs below |
| the runtime compiler (libshacccg; its `Shader Compiler: W]` warnings in the log) | ~150–200 ms | the owner's run: 356 ms for 2 new programs at frame 11,052 |

The owner's hitches were compiles. Those keys had never been built on this Vita, because the owner played rooms the
test routes do not reach (3,24, 3,19, 6,10), and recent shader generator changes give the same draws new sources. So
the cost is one-time per key and shader source, but every room the owner reaches first, and every change to the
fragment generator, brings it back. With a warm cache, building a room's set of programs still costs tens of ms.

### Is it one-time? 0.0.169 twice on the same route

`tt2_vita.txt` with `goto=3,1,0` (the card's newest save, the room jump to Traverse Town's Second District, a fight),
`frames=9000 renderer=native fps=1 shaderlog=1`, two runs in a row on the Vita (`build/hw/v169-a`, `v169-b`). The
windows with `programs` over 10 ms or a frame over 100 ms before the fight, from `tools/vita/progwin.py`:

| frame (a / b) | room | `programs` ms (a / b) | slowest frame ms (a / b) | shaders built (a / b) |
| --- | --- | --- | --- | --- |
| 1,885 / 1,849 | 0,0 title | 29 / 28 | 66 / 64 | 3 / 3 |
| 2,746 / 2,709 | 1,1 load, island | 75 / 72 | 430 / 430 | 15 / 15 |
| 3,110 / 3,071 | 3,1 load, Second District | 34 / 35 | 870 / 869 | 3 / 5 |

Both runs had a warm cache (every shader 2–9 ms; this route's shaders were already in the cache from earlier runs).
The second run is the same as the first: with a warm cache this route's program cost lands in its load windows. The
fight itself (frames 3,470–9,000) has `programs` 6–18 ms in every window and no frame over 56 ms. That is the
steady cost of the `SET_PROGRAMS` ops, with no new programs. Every frame over 100 ms is in a load (start-up, title,
the save's load, the room jump).

## The change: progwarm=1

- Each program `program_key` builds (the fragment shader's key with its fast form chosen, and the vertex variant) is
  added to a list, kept in `ux0:data/kh1/progkeys.bin` (`host/vita/progkeys.h`). The GPU thread hands the list to a
  low-priority thread (`kh1_progkeys`) at most once a second while it grows, so the file write never runs on the
  GPU thread.
- `kh1_vita_gxm_init` (before the game's first frame) reads the file and builds every program in it. With a warm
  cache that is a file read and a link each. With a cold cache (after a fragment-generator change) the compiles
  move to start-up instead of the first fight.
- A file of another key size or variant count (the key's struct changed), or with a wrong checksum (a cut-off write),
  is ignored as a whole. A key that no longer builds is left out of the next write.
- `progwarm=0` (config.txt) neither reads nor writes the file, so programs are built on first draw as before. Each
  window that built programs on a draw logs `kh1-vita: progwarm=N: K programs built on their first draw this window`.
- `shadercache=DIR` (a test switch, `host/vita/vgl_ui.c`) points vitaGL's shader cache at another folder. A new
  folder gives a cold-cache run without touching the shared one.

vitagl.c is not in the host builds (the Linux ARM build leaves it out), so there is no host switch: config.txt's
`progwarm=` is the off switch.

Keys never seen on this Vita are still built on their first draw (the first time the owner reaches a new room). The
list then has them, so it happens once per key, not once per run.

## Results on the Vita (0.9.1520)

The route as above (`tt2_vita.txt`, `goto=3,1,0`, `frames=9000 renderer=native fps=1 shaderlog=1`) on 192.168.1.4,
run in this order. A cold cache is a new `shadercache=` folder; the warm runs reuse the folder an earlier run filled.
`build/hw/1520-*` holds the logs; `tools/vita/progwin.py LOG` gives the rows.

| run | cache | progwarm | built before the first frame | `programs` max ms (frame) | windows over 30 ms | built on a draw | shader ms in play | slowest frame in the fight |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| cold-off | cold (c1) | 0 | none | 1,810 (2,662, the island's load) | 10 | 34 | 8,462 | 23 ms |
| warm-rec | warm (c1) | 1, no list yet | none (writes the list) | 71 (2,685, load) | 2 | 34 | 123 | 28 ms |
| warm-on | warm (c1) | 1 | 34 programs in 301 ms | 374 (8,991, the fight) | 1 | 1 | 368 | 327 ms |
| cold-on | cold (c2) | 1 | 35 programs in 10,533 ms | 25 | 0 | 0 | 0 | 28 ms |
| warm-on2 | warm (c1) | 1 | 35 programs in 331 ms | 18 | 0 | 0 | 0 | 24 ms |

- **Cold cache, programs built on first draw** (`progwarm=0`): each fragment shader is a compile of ~300 ms (max
  391 ms). 32 of them add up to 9.5 s, landing on the title, the save's load and the room jump in windows of up to
  1.8 s. The same compiles hit the owner mid-fight.
- **Cold cache with the list**: the 35 programs compile at start-up (10.5 s, on top of the 19.6 s the 49 vertex
  shaders already take there on a cold cache). Play has no window over 25 ms and no compile.
- **Warm cache with the list**: start-up spends ~0.3 s on the 35 programs. Play has no window over 18 ms.
- **warm-on's 374 ms window** is a key no run had built before: a CIRCLE at frame ~8,945 drew an effect whose fragment
  shader the cache did not have (368 ms compile, the compiler's warning in the log). It went into the list, and
  cold-on and warm-on2 built it at start-up. That is the case progwarm leaves: **a key's first draw ever on a
  console** still compiles once.
- No hitch over 100 ms outside a load in cold-on and warm-on2. Their frames over 100 ms are the start-up, the title,
  the save's load and the room jump (8 windows each, the same as 0.0.169's runs).
- The fight's steady `programs` time (no new programs) depends on how many enemies the fight has, not on progwarm. The
  `progwarm=1` runs warm-rec and warm-on had 2.4x the `SET_PROGRAMS` ops and 1.7x the draws of cold-off (about 9,300
  against 3,900 a window), at 2.7 µs an op against 2.3. warm-on2's fight is the smaller one again: 11.4 ms a window,
  as 0.0.169's 11.4–11.7.

## Vita3K (0.9.1520)

`tt2_en.txt` with `goto=3,1,0 frames=5000`, four runs in a row (`build/v3k/{rec,warm,cold,off}`; Vita3K's timings
are not the Vita's, so this checks the behaviour):

| run | progwarm | cache | before the first frame | built on a draw | `programs` max ms |
| --- | --- | --- | --- | --- | --- |
| rec | 1, no list | new (v1) | none, list written (36 keys, 1,024 bytes) | 36 | 4,763 |
| warm | 1 | v1 | 36 programs in 58 ms | 0 | 37 |
| cold | 1 | new (v2) | 36 programs in 18,212 ms | 0 | 24 |
| off | 0 | v1 | no prewarm line; the list's file left as it was | 34 | 34 |

## A key's first draw ever: progasync=1 (#164)

progwarm builds the programs of earlier runs, but a key this console has never built (the first time the owner reaches a
room or meets an enemy, or after a change to the fragment generator) still compiled its fragment shader on the GPU
thread at its first draw: ~300 ms on the Vita (warm-on's 374 ms window above).

### The change

- **vitaGL fork** (branch `kh1-async-shader` of ggdrn/vitaGL-KH1): `vglCompileShaderCacheKH1(type, source, length,
  &binary, &len)` compiles a Cg source into the same cache file `glCompileShader` would read for it (the XXH3 name,
  `serialize_shader`'s layout; written under a temporary name and renamed), touching no GL object, so it can run on
  any thread. With `binary` set it also hands back the file's bytes for `glShaderBinary`. vitaShaRK keeps its last
  compile in globals, so every compile in vitaGL now holds one lightweight mutex (`vgl_shark_lock`). The heap is
  already thread-safe (`HAVE_CUSTOM_HEAP` without `HAVE_SINGLE_THREADED_GC`).
- **Port** (`host/vita/vitagl.c`): after the start, `program_key` hands a fragment shader it has not built to a
  low-priority thread (`kh1_progasync`, any of cores 0-2, 1 MiB stack) and returns no program, so the draws that need
  it are skipped. When the worker is done, the GPU thread loads the bytes with `glShaderBinary` (no compile and no
  file read there) and links the program. The start (vertex shaders, progwarm's list) still builds in place.
- `progasync=0` (config.txt) compiles on the GPU thread at the first draw, as before. Each window that waited logs
  `kh1-vita: progasync=1: N fragment shaders compiled off the GPU thread ...`; `tools/vita/progwin.py` shows them.
- `progfresh=F` (a test switch, off by default): at frame F the programs built so far are left behind and every
  fragment source gets a comment naming F, so its cache hash is new. Every program drawn after F is then a key never
  built: the mid-fight case on demand.
- `third_party/vitaGL` is at aebf01b (the fork's merge of ggdrn/vitaGL-KH1#6); `make deps` refuses a vitaGL without
  `vglCompileShaderCacheKH1`.

The cost: while a new shader compiles, what uses it (an enemy, an effect) is not drawn: 0.3-1 s on the Vita.

### A picture that is read back (2026-12-29, #564)

A draw that waits is usually missing for a moment. A **GS store** (`main.c` `gs_store`) is the exception: it reads a frame's
picture back once and the game shows that copy for as long as it likes. The field menu's background is one (`capture.c`
`func_0010a3e8`: the display drawn into the slot, 256 x 192, stored, loaded back every menu frame), a room change's fade
another. With the capture's draw skipped, the first field menu on a console that has never built that shader showed whatever
the slot held before (a shadow on black, streamed texels) until it was closed. #564 made that case common: it renamed the
draw's shader, so every console would have met it once after the update.

Since then `kh1_vita_prog_now` is 1 from the store's frame op until the GPU thread is done with it, and `pa_ready` builds the
shaders those frames lack in place (or waits for the worker, when it has the same one). The cost is one compile, ~0.3-1 s,
at the first such picture, under a fade or a menu that is opening. The log says `kh1-vita: a GS store of bp 3600 keeps this
frame's picture: N fragment shaders new to this console built before its draws`.

To see it: `menus_wide_vita.txt` with `progfresh=3595` (every shader new just before START at 3600), a grab at 3900.

### Results on the Vita (0.9.1640, 0.9.1641)

The route of the runs above (`tt2_vita.txt`, `goto=3,1,0`, `frames=9000 renderer=native fps=1 shaderlog=1`), all with
`progwarm=0`, on 192.168.1.4; logs in `build/hw/164x-*`. The fight runs from frame ~3,470 to 9,000.

| run | build | cache | progasync | `programs` max ms | windows over 30 ms | slowest frame in the fight |
| --- | --- | --- | --- | --- | --- | --- |
| sync-cold | 0.9.1640 | cold | 0 | 1,806 (2,661, the island's load) | 10 | 27 ms |
| async-cold | 0.9.1640 | cold | 1 | 89 (1,150, title) | 2 (title, room jump) | 21 ms |
| async-warm | 0.9.1640 | warm | 1 | 158 (2,741, island's load: 15 cache reads) | 3 | 29 ms |
| fresh-sync | 0.9.1641 | warm, progfresh=6001 | 0 | 1,821 (6,034, mid-fight) | 8 | 5,313 ms |
| fresh-async | 0.9.1641 | warm, progfresh=6000 | 1 | 84 (6,591, mid-fight) | 12 | 30 ms |

- **Mid-fight new keys** (progfresh): compiled on the GPU thread, 17 new shaders froze the fight for 5.3 s
  (`programs` 1.75-1.82 s in three windows). With progasync the fight's slowest frame stayed at 24-30 ms, 60 pictures
  each window.
- 0.9.1641 still had `programs` windows of 36-84 ms in that stretch (the fight's own steady cost is ~24 ms). Two causes:
  the worker sat on the GPU thread's core (affinity 0), so a compile took 0.5-1.2 s instead of ~0.3 s; and each cache
  read on the GPU thread took 2-50 ms while the worker compiled. 0.9.1642 runs the worker on any user core and hands
  the compiled bytes over (`glShaderBinary`): below.
- In the cold-cache pair, new keys arrive in loads (title, island, room jump), not in this route's fight, so the
  fight itself is quiet in both. async-cold's two windows over 30 ms are loads.

Vita3K (0.9.1640, `tt2_en.txt`, `frames=5000`, cold caches): `programs` max 13 ms with progasync=1 (34 shaders off the
GPU thread, 37-468 ms each), 1,208 ms with progasync=0.

### 0.9.1642 (worker on any core, bytes handed over)

The same route and settings; progfresh 6,002 (async) and 6,003 (sync). Logs in `build/hw/1642-*`.

| run | cache | progasync | `programs` max ms | windows over 30 ms | after F: `programs` max / slowest frame | compiles on the worker |
| --- | --- | --- | --- | --- | --- | --- |
| fresh-async | warm, progfresh=6002 | 1 | 19 | 0 | 17 ms / 21.8 ms | 23, median 461 ms (max 633) |
| fresh-sync | warm, progfresh=6003 | 0 | 2,297 (6,010, mid-fight) | 9 | 2,297 ms / 5,734 ms | none |
| async-cold | cold | 1 | 33 (3,106, the room jump's load) | 1 | (fight 24 ms / 27.3 ms) | 33, median 357 ms (262-1,622) |

- **Done for #164:** with new keys mid-fight, the run has no `programs` window over 19 ms and the fight's slowest frame
  stays at 21.8 ms (22.9 ms before F). Compiled on the GPU thread, the same keys cost 1.5-2.3 s windows and a 5.7 s
  frame.
- Loading the worker's bytes (`glShaderBinary`) takes under 1 ms on the GPU thread (0.9.1641's cache reads: 2-50 ms).
  A compile on the worker takes ~0.35-0.46 s (median), against 0.5-1.2 s on 0.9.1641.
- progfresh makes all ~16 of the fight's fragment shaders new at once, so the last waited until frame ~6,600 (the
  draws that needed them skipped meanwhile, at 60 pictures a window). An enemy or effect in play brings 1-3: 0.3-1 s late
  the first time.
- async-cold's one window over 30 ms (33 ms) is the room jump's load (slowest frame 861 ms).

## Left for later

- A cold cache still costs start-up time with progwarm's list (10.5 s for this route's 35 programs). progasync could
  take those too (skip the draws of the first frames instead), but the start is a load screen already.
- A skipped draw is visible for the time a compile takes (0.3-1 s): an enemy or effect appears late the first time.
