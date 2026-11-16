# The graphics thread at 0.0.140 (2026-11-14)

After the native map (natmap M4, C1–C4: every map cell from the room, the chain's set-up native), the graphics thread
(core 2) is the limit: **1.96–1.99 s busy of each 2 s window** in the user's walk, ~15 pictures a second at the wide
island view, 30 close in.

## Where its time goes (0.0.140's log, one 2 s window, 78 recorded frames; ops resolved on its ELF, offset 0x48000)

`rec/submit (recthread=0)`: **recording 966 ms + submit 1,044 ms, in series on the same core.**

| recording (pipes.c, the GS worker's ops replayed into commands) | ms | calls |
| --- | --- | --- |
| native ops by kind: map (P0 / P4) / renderer B / other | 202 / 191 / 100 | 2,011 / 2,876 / 4,223 |
| `r_nat_chain` (renderer B's kept chains) | 187 | 2,284 |
| `r_strip` (GS-path strips) | 156 | 3,236 |
| `r_nat_dir` (native records) | 152 | 5,569 |
| `r_prim`, `r_state`, `r_clut`, `r_upload`, `r_texture` | 53 / 37 / 24 / 18 / 11 | |
| native draws' parts: matrices' fold 101, joins 123, batcher and new commands 207 | | |

| submit (vitagl.c, the commands into vitaGL / GXM) | ms | count |
| --- | --- | --- |
| draws | 282 | 17,124 (~16.5 µs each) |
| target uploads | 142 | 6,646 |
| begin / end (scenes) | 77 / 54 | 519 / 518 |
| CLUT readbacks | 99 | 612 |
| textures / programs / uniforms | 57 / 24 / 13 | 8,335 / 3,463 / 17,124 |
| not in these ops (GXM, fences, the rest) | ~290 | |

## What can take the graphics thread off the limit

1. **Recording beside the submit (item B, finished).** native-plan.md "Item B": with `recthread=1` the split itself
   worked (0.0.123: submit 43 %, the recording never waiting), but the GS worker waited **755 ms a window** for the
   submits before changing its frame copies (GS memory's snapshot, the decoded texels and palettes a frame names),
   so the rate stayed ~14.5. Doubling those copies (one for the frame being submitted, one for the next) removes
   that wait; then recording (~1 s) and submit (~1 s) each fit a core, and the next limit is the game thread
   (~1.5 s a window now; 30 pictures needs it near 16.7 ms a game frame).
2. **Fewer draws** (17,124 a window): the map's are already joined by natjc; renderer B's and the GS path's are the
   rest. Each draw is ~16.5 µs in the submit plus its recording.
3. **The submit's fixed costs**: target uploads (6,646 a window, 142 ms), CLUT readbacks (99 ms), scene begin / end
   (131 ms).

## Item B finished: two frame copies (0.0.141, config `snap2=1` with `recthread=1`)

**Why the split did not pay (0.0.123):** the GS worker keeps one copy of what a frame's submit reads (GS memory by
pages, the decoded texels and palettes the frame uploads), and with the recording on its own thread it had to wait for
every submit put so far before writing that copy for the next frame (`rq_frame`): 755 ms a window.

**The change:**
- `gsmem.c`: two copies of GS memory. `kh1_gsmem_snap_take_into(k)` copies into copy k the pages stored to since the
  last take (into either copy) and the pages the other copy took since k's last take, the latter with the version they
  got there, so a page's version (`snap_tex_ver`, which loose textures are keyed on) moves only with its bytes,
  whichever copy is read. `kh1_gsmem_snap_select(k)`: the copy the readers (vitagl.c / gxm.c, in the submit) read.
  With `snap2` a take stores every block still waiting in its source instead of noting it (a note read two frames
  after its take could outlive the source's frame).
- `pipes.c`: the texel and palette copies twice as well. `rq_frame` writes the other copy than the last one, after
  waiting only for the submit that last read that copy (the frame op before last), passes the copy's index with the
  frame op, and `w_submit` (or the inline hook) selects it before the submit. A frame that changed nothing keeps the
  last copy, as before.
- `snap2=0` (default) is the old single copy.
- Host: `gsfast_test`'s snap2 section (two copies taken by turns, each read back as GS memory was at its own take while
  the other is written; the same bytes give the same version in both; a store moves it once).

On the Vita: `recthread=1 snap2=1 sndcore=2` (0.0.123's best placement: the sound beside the submit, the recording on
core 3). Watch `rec/submit`: the GS worker's wait for the submits should fall from ~755 ms, the graphics thread carry
only the submit, and the pictures a window.

### 0.0.141 on the Vita (`recthread=1 snap2=1 sndcore=2`): the split still does not pay, and the stutters

A 30 s walk on the island (log lines 10,865–13,994 of the user's run, 11:57:07–11:57:56), per 2 s window: 36–57
pictures (18–28 a second), against 29–61 for 0.0.140's walk. No disc reads in the walk.

| per window | 0.0.141 |
| --- | --- |
| threads (CPU): game / gs worker / gpu (submit) / rec | 1.49–1.61 s / 1.50–1.56 / 1.0–1.14 / 1.06–1.25 |
| gpu thread wall (`gpu thread: N ms busy`) | 1.74–1.83 s |
| the recording waited for the submit | 632–1,029 ms |
| the GS worker waited for the submits (its copies) | 631–860 ms |
| the game waited for the GS worker | 97–325 ms (20–39 waits) |

The two copies work (the worker writes one while the submit reads the other), but **the submit is now the chain**: its
thread spends ~1.0–1.1 s of CPU in ~1.8 s of wall time, because the sound (`sndcore=2`, ~0.6 s a window) shares its
core. So the recording waits for the submit, the worker for the submits, and the game for the worker: a chain of waits
of a few tens of ms at a time, which is what a stutter feels like. The four cores carry ~6 s of work a window (game 1.6,
worker 1.55, submit 1.1, recording 1.1, sound 0.6), and with the recording split off no placement leaves the submit's
core free.

0.0.142 adds `picture gaps: N over 50 ms, over 83, over 133, over 250; the longest` to every watchdog window (since
2026-11-16 only with `picgaps=1` in config.txt)
(display.c, at each picture shown), so a stutter is counted, not guessed. The config goes back to 0.0.140's
(`recthread=0 sndcore=3 snap2=0`) to measure the stutters the user saw before the split.

### 0.0.142: the stutters counted (`recthread=0 sndcore=3 snap2=0`, the user's walk)

`picture gaps` per 2 s window (display.c: the time between two pictures shown):
- **Loading** (59 s and before, disc reads 2–12 a window): gaps of 350–640 ms, the room's load (and one 14.8 s gap
  across the title / load screens).
- **Close views** (61–99 s): 50–61 pictures a window, gaps over 50 ms 0–1, the longest 35–65 ms; one 93 ms gap (79 s).
- **The wide view** (103–133 s): a steady 30–33 pictures a window, **every** gap 63–70 ms (four vblanks) and none over
  83: no hitch, the GPU thread at 1,994 ms of 2,000 (100 %), the game waiting ~200 ms a window for the GS worker.
- **Between them** (59, 101, 135–137 s): pictures alternating 33 and 50–70 ms (7–30 gaps over 50 ms in a window).

So with `recthread=0` there is no long stall in play: what reads as stuttering is the pace changing, a picture every
two vblanks then every three or four as the GPU thread reaches 100 %, most of all on the way into the wide view. 0.0.141's
`recthread=1` added real waits (the chain above) and should stay off. A steadier feel needs either the GPU thread below
100 % at the wide view (the submit's and recording's costs) or a pace held at three vblanks there (20 a second, even)
instead of switching between two and four.

## The submit's costs at the wide view (0.0.142, one window, 66 frames / 33 pictures)

`gpu parts`: calls from the commands 75 ms, vertex copy 35, scenes 129, draws 342, **transfers 274** (target uploads
167 ms for 8,456, CLUT readbacks 91 for 528). Passes: 3D 484 ms (177 scenes, 16,310 draws), slot capture 87 (165
scenes, 165 draws), off-screen 73 (165 scenes, 1,221 draws). A draw: port 11.9 µs (matrices 5.4, texture + uniforms 2.5,
checks 1.6, program 1.3, attributes 1.1) + the vitaGL call 7.4 µs; 17,729 draws (map 4,125, other native 12,177, ring
1,427). The CPU's writes into targets: 47,652 whole blocks a window (slot capture 42,504, off-screen 5,214), ~4 µs each
(`pend_write`), and a CLUT readback first flushes them too.

### pendskip (0.0.143, config `pendskip=`)

The slot capture's uploads carry the same bytes every frame (VITAGL-MIGRATION.md). `vitagl.c pend_skip`: before a
whole block is written into a target from the frame copy, its 256 bytes are hashed; when the hash is the one last
written there and nothing but CPU uploads wrote the target since (`gver`: bumped by a scene drawing into it, a blit, a
GPU-copied upload, a new layout or a re-keyed one; a partial block write drops the block's record), the write is left
out. `pendskip=2` only counts (the first run: how many would be left), `1` leaves them. Log: `pendskip=N: W whole blocks
into targets, S of them the bytes last written with nothing else writing the target since, ms hashing`.

**pendskip=2 on the Vita (0.0.143, a walk):** 28–71 K whole blocks a window into targets (slot capture ~55 K, off-screen
~6 K); **only ~11 K (~22 %) the bytes last written with nothing else writing the target since**, and the hash costs
50–56 ms a window (~1 µs a block: the copy's 256 bytes read). Leaving those writes out would save ~45 ms of ~4 µs writes
for ~55 ms of hashing: nothing. The GPU draws into the slot capture every frame (its scenes), which is what keeps the
rest from repeating. pendskip stays off (`pendskip=0`, the default).

## Precomputed draws, proof of concept: step 0, the map's draws measured (0.0.144, `drawsplit=1`)

(The research behind it: `docs/vita-gpu-draw-submission.md`.) Before building precomputed GXM draws for the map, the
log splits the draws by kind (`vitagl.c`, `drawsplit by kind:`): the map's (its P2 / P3 variants, and P0's joined lists
from natjc, `xkeep == KH1_KEEP_JC`), the other native draws, the vertex ring's; for each the sampled draws' port and
vitaGL-call time, and over every draw how many **set nothing** (program, pipeline, stencil, cull, texture, the 4-float
uniforms and the matrices all the draw before's, only the vertices and indices differing). A precomputed draw saves the
most where the state per draw is the same and the call's own work dominates; the counts say which of the two shapes
(one precomputed state per texture state, or one per draw) the map needs.

**Step 0 on the Vita (0.0.144, drawsplit by kind):** the map 2,100–8,900 draws a window, **~40–50 % of them setting
nothing** (only vertices and indices differ from the draw before), at port ~10.7 µs + vitaGL ~6.0 µs each; other
native draws 0.7–4.8 K (almost none set nothing), port ~14 + call ~10–12 µs.

### Step 1: the draw that keeps the state before (0.0.145, config `drawrep=1`; the vitaGL fork changed: `make deps`)

GXM keeps what a draw bound (programs, textures, the default uniform buffers) for the draws after it; vitaGL itself
reserves no uniform buffer for a draw whose uniforms are clean. So a draw with the same state needs only
`sceGxmSetVertexStream` + `sceGxmDraw`.
- **Fork** (`custom_shaders.c`): `vglDrawElementsPackedKH1` notes what it left bound (program, vertex and index buffers,
  stride, index type, fragment / vertex program); `vglDrawElementsPackedSameKH1` checks vitaGL's own state has not
  moved (the same program and buffers, no dirty uniforms, the same blending and float target, no scene to reset:
  `gxm.c vgl_kh1_scene_pending`) and then sets the stream and draws; else GL_FALSE and nothing done.
- **Port** (`vitagl.c`, `drawrep=`): a draw from GPU memory whose pipeline, program, texture and its scale, stencil,
  depth, cull, the 16 uniform floats, the 4 transform floats and its matrices equal the last packed draw's (copied when
  it was drawn), with only SET_UNIFORMS / SET_PROGRAMS / a SET_TEXTURE that kept its parameters in between (anything
  else ends it), skips the port's state code and goes to the fork's call; when the fork says no, the full path.
- Log: `drawrep=1: N draws with the state before kept (µs each, sampled), N the fork refused`, beside drawsplit's.

Expected: the map's repeated draws (~2–4 K a window) from ~17 µs to ~2–3 µs each, ~30–60 ms of the graphics
thread a window; the image must be the same (any difference: `drawrep=0`).

**Step 1 on the Vita (0.0.145, `drawrep=1`, the horizon view):** ~3,800–3,940 draws a window took the short path
(the map's that set nothing: 3,840–3,968 of 9,030–9,331 map draws), **0 refused by the fork, 0 GXM errors**, at
~5.8–6.3 µs each from the command's start (the fences' bookkeeping, the port's compare of up to 384 bytes of
matrices, the fork's two calls) against ~18.6 µs for a full map draw: ~45–50 ms a window saved. The graphics thread
still at 1,994 ms of 2,000 and ~15 pictures a second at the horizon (every gap ~67–70 ms): the saving is ~2.5 % of
the thread, below what moves the pace there, where the map has ~9.2 K draws, the other native draws ~7.5 K and the
recording ~1 s.

The image with `drawrep=1` is the same (the user, at the horizon view, 0.0.145); `drawrep` stays on.

### Step 2: the draw that changes only its texture (0.0.147, `drawrep=2`; the vitaGL fork changed: `make deps`)

After main's regtile fix (consecutive map draws with different REGION_REPEAT tiles bind their own tile textures),
0.0.146's map draws set nothing in ~3 % of cases (142–187 of ~5 K a window): most change their texture.
- **Counter** (`drawsplit by kind`): each kind's draws that set nothing but the texture (`only the texture`).
- **Fork** (`custom_shaders.c`): the packed draw's texture loop moved into `kh1_bind_textures` (the same code), and
  `vglDrawElementsPackedTexKH1`: the same checks as `vglDrawElementsPackedSameKH1`, then the program's texture units
  bound again (the texture the unit names now, its sampler / filters as the packed draw sets them), the stream and the
  draw.
- **Port** (`vitagl.c`, `drawrep=2`): a draw equal to the packed draw before in everything but the texture goes to the
  fork's texture call (`drawrep=1`: only the draws with the same texture, as step 1). The texture is the one the
  SET_TEXTURE before it bound (its parameters unchanged: a texture parameter change still ends the run).
- Log: `drawrep=2: N draws with the state before kept, N of them with only the texture bound again (µs each)`, and
  drawsplit's `only the texture` per kind.

**Step 2 on the Vita (0.0.147, `drawrep=2`, the horizon view, per 2 s window):**

| | 0.0.145 (`drawrep=1`) | 0.0.147 (`drawrep=2`) |
| --- | --- | --- |
| map draws: set nothing / only the texture | 3,840–3,968 / – | 2,052–2,109 / 2,628–2,738 (of 8,316–8,547) |
| draws on the short path (texture-only of them) | 3,810–3,937 | **4,680–4,810 (2,628–2,701)**, 0 refused, 0 GXM errors |
| a short-path draw | ~5.8–6.3 µs | ~9.3–9.7 µs (against ~22.4 µs full: port 13.4 + call 9.0) |
| pictures a window | 30–31 (~15 a second) | **36–37 (~18 a second)** |
| picture gaps | all 67–70 ms (four vblanks) | all 57–61 ms, none over 83 |
| threads: game / gs worker / gpu | 1,545 / 1,260 / 1,995 ms | 1,777–1,804 / 1,145–1,151 / 1,904–1,929 ms |

The horizon moved from a picture every four vblanks to one every three (about +3 a second); the graphics thread is
just below 100 % now and the game thread (~1.8 s) close behind it.

The image with `drawrep=2` is the same (the user, at the horizon view, 0.0.147).

`drawrep=2` was the code default from 2026-11-15 (`vitagl.c`). **Since 2026-11-16 it is off by default** (`drawrep=2` / `1` in
config.txt turn it on): on 0.7.110 (main #96-#104 merged in) `drawrep=2` against `0` moved neither the pictures a second nor
the graphics thread beyond the spread of two runs of one setting (`docs/pr99-review-fixes.md`).
