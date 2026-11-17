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

### Step 3's measure: where the short path's ~9.5 µs go (0.0.148, `drawsplit=1`; the vitaGL fork changed: `make deps`)

Before building step 3 (a `SceGxmPrecomputedFragmentState` per texture, so a texture change is one
`sceGxmSetPrecomputedFragmentState` instead of the texture units bound again), the short path's draw is split, sampled one
draw in eight, in a new log line `drawrep split`:

- in the port (`vitagl.c`), for the same-texture draws and the texture-rebound ones apart: the draw's bookkeeping before
  the drawrep compare (texture lookup, sampled-texture marks), the compare itself (`memcmp` of the uniforms, `xf`, the
  matrices), and the fork's call;
- in the fork (`custom_shaders.c`): `vglDrawElementsPackedTexKH1`'s textures bound again (`kh1_bind_textures`) and its
  stream + `sceGxmDraw`; `vglDrawElementsPackedSameKH1`'s stream + `sceGxmDraw`. The fork's checks are the call less
  these.

Each clock read costs ~0.68 µs and the sampled draws take three in the port (one or two more in the fork), so the parts
are each a little high; the comparison between them is what decides step 3: the textures' part is its ceiling, the
compare's part is what commands pointing at state (main's road-to-30 step 7) would save.

**0.0.148 at the horizon** (the user's run, the last 14 windows; sampled draws ~155 of each kind a window; µs each, each
part with about one clock read in it):

| | bookkeeping | compare | fork call | in the call |
| --- | --- | --- | --- | --- |
| same texture (~1,250 draws a window) | 1.9 | 3.2 | 2.2 | stream + draw 1.4, so checks ~0.8 |
| texture rebound (~1,250) | 2.0 | 5.4 | 4.3 | textures 0.95, stream + draw 2.8, checks ~0.5 |

**Step 3 is not worth building.** The textures' rebind is under 1 µs a draw (less the clock read, ~0.3), over ~1,250 draws
a window: ~1 ms in 2,000. The whole short path is ~25 ms a window now, the compare its largest part (~10 ms). Step 3
stays parked; drawrep 1–2 stay as they are.

**The run also showed a new bottleneck**, not drawrep's: the map ran 13–24 pictures a window (7–12 a second, against
36–37 with 0.0.147 at the same view), the branch having taken main's merge (cbeb6dd: `framewait=0`, `regmap=1`, the
regtile cache). The graphics thread is at ~2,000 ms with `gpu ops: texture` ~1,200–1,550 ms (~3,900 ops, ~320 µs each);
the draws ~145 ms, and no GPU waits (`framewait=0`: none; `gpu waits`: 0). The game thread waits for the GS worker, the GS
worker for the graphics thread. Next run: `subtime=1` (the texture op by step: target uploads / snapshot / bind and
palette / modes).

**0.0.148 with `subtime=1`** (same view): the texture op's 1.24 s a window is all `texture: bind and palette` (~3,880
ops); its target uploads and snapshots are under 1 ms. That step holds `loose_texture` (GS memory read, compare with the
kept texels, conversion and store), regmap's `tile_texture`, the palette pointer and the bind. The window's loose
textures: 47 converted (16,624 KiB) and 105 read back equal (10,560 KiB): ~150 reads of 512 x 256 / 512 x 512 GS-memory
rectangles (TBP 3000-3400 PSMT4 512 x 256 and TBP 0e00 CT24 512 x 512, pages GS memory gives to target 1), and the
512 x 256 ones are past `LOOSE_KEEP_TEXELS` (256 x 256), so never kept for the equal check. The suspect, unproven:
0.0.149 times the step's parts (`texture bind by part` line, with `subtime=1`).

**The picture is broken too** (the user's screenshots, 0.0.148 after main's merge, Destiny Islands): the sky, Sora, a
Heartless and the HUD's map drawn with noise for texels, 8–10 FPS in those views. All are indexed textures, and the sky
is one of the 512 x 256 PSMT4 loose textures above. 0.0.147 (before the merge) drew them right. The vitaGL pin is not
it (main's 8284ffd is fed409c's ancestor); the merge's one hand-resolved hunk is drawrep's, unchanged. First suspect:
main's `regmap=1` (indexed textures' region windows drawn from remapped copies, cached by their source); A/B run with
`regmap=0` in config.txt.

**0.0.149 with `regmap=0`**: the picture is as broken (the user), so regmap is not it. The new split puts the texture
op's cost in `loose_texture`: 1,332 ms a window, 935 ms of it reading GS memory (177 reads, ~5.3 ms each), 164 ms
the compares with the kept texels (134), 122 ms the stores (43); tile_texture 62 ms, the palette pointer and the bind
~2.5 ms each. The loose textures are TBP 2600-3400 PSMT4 512 x 256 (the sky) and TBP 0e00 CT24 512 x 512. Next A/B:
`framewait=1` (main's `framewait=0` lets the CPU write a frame's textures and target uploads, renderer B's ~14,000
slot-capture blocks a window among them, while the frame before may still be drawing).

**`framewait=1`**: as broken (the user), so not framewait either. Why the sky is loose: GS memory marks its pages
(TBP 2600-3400) drawn by target 1 (`page_drawn` / `page_tgt`), so `kh1_texcache_get` gives no slot and the GPU thread
reads it out of GS memory each frame. Next A/B: `cdbulk=0` (main's disc reads in one file-system read; the broken
textures, the sky's, Sora's, the HUD map's, all come from the disc's files while the geometry is right).

**main's merge discarded (2026-11-15, the user's call):** `cdbulk=0` did not fix the picture either; the branch went
back to b2889ad (before cbeb6dd), the merge kept as `backup/precomputed-draws-main-merge`. The step 3 measurement and
0.0.149's `texture bind by part` timers were put back on top. 0.0.150 measures step 3 again on the code that drew
right in 0.0.147 (config: `drawrep=2 drawsplit=1`, no `subtime`).

**0.0.150 (main's merge gone): still broken (the user).** So the cause is on this branch. The vitaGL fork's change
(fed409c) only moved the texture loop into `kh1_bind_textures`; it reads the same. **The port's drawrep had a bug:**
its state kept the bound texture's GL id but not its palette. `SET_TEXTURE` sets an indexed texture's palette with
`vglTexturePalettePointer`, which writes it into the texture's GXM state; a map draw with the same id and another palette
took the Same path (no rebind), and GXM kept the palette before. Fixed for 0.0.151: `bound_palp` / `rep_palp`, and a
draw of the same id with another palette takes the Tex path. Not yet known: whether this is all of it (by drawsplit's
counts, Sora's draws, "other native", never take the short path); the A/B for that is `drawrep=0`.

**0.0.151 (palette fix): still broken (the user).** The fork reviewed whole against main's pin 8284ffd: what
vglDrawElementsPackedKH1 lost is back unchanged (the texture loop in `kh1_bind_textures`), the rest only runs on the
short paths; the log has no GXM or vitaGL error. The broken textures are the ones whose GS pages are marked drawn by a
target (the sky's loose reads), so the suspect moves to the GS state the native map leaves out of the walk (C2 / C3's
tag 2 / C4 / natsetup). A/B: `natmap=0 natmapc2=0 natsetup=0 natmapc4=0`, drawrep kept at 2.

**`natmap=0 natmapc2=0 natsetup=0 natmapc4=0` (0.0.151): the picture is right again** (the user's screenshot: sky,
Sora, Riku, HUD). The log agrees: 0 loose textures converted (43–47 a window before), the texture op ~30 ms a window
(1.2 s), ~34 pictures a window. drawrep=2 stays on in that run, so drawrep and the fork are not it: one of the native
map's pieces leaves GS state out. Bisection: next `natmap=3` alone (C2, natsetup, C4 off).

Step 3's split in that run (native map off): same texture bookkeeping 1.8 / compare 4.9 / call 2.6 µs (stream + draw
1.5); texture rebound 1.8 / 6.0 / 4.2 (textures 0.87, stream + draw 2.9). The textures' part stays under 1 µs: step 3
stays parked.

**`natmap=3` alone: right** (the user): 0 loose conversions, texture op ~29 ms, ~36 pictures a window, 6,031 cells
native and none walked. The base (M4) is not it. Next: `natmapc2=5 natsetup=1` (C2 step 2, C3, the set-up as C), C4 off.

**`natmap=3 natmapc2=5 natsetup=1`, C4 off: right** (the user; 54 set-ups natively a window, 0 loose textures,
texture op ~23 ms). **C4 (`natmapc4=1`) is what breaks the picture.** natmap_test checks each cut batch's words are
exactly its own, so the suspect is the VU1 double buffer's phase: the batches drawn from the room run no MSCNT (no
TOPS swap), so a walked cut batch runs in another buffer than the stream had it, while C3 wrote tag 2's GIF tag once;
its XGKICK could send a stale GIF tag (register writes or an image into GS memory). A/B: `natmapc2=4 natmapc4=1` (C4
with C3 off).

**`natmapc2=4 natmapc4=1` (C4 with C3 off): broken** (the user's screenshot, the hideout: Sora and the HUD's map as
noise; 299 cut batches walked, 45 loose textures converted, texture op 1.5 s a window). So C4 alone breaks it, not its
meeting with C3. **C4 is off by default in code from 0.0.152** (natmap.c `kh1_natmap_c4 = 0`); config back to
`natmap=3 natmapc2=5 natsetup=1 natmapc4=0 drawrep=2`. The cause inside C4 is open.

## The graphics thread at the horizon, whole (0.0.152, `subtime=1`, C4 off, picture right; one 2 s window)

35 pictures a window (~17.5 a second). Threads: **gpu 1,962 ms** (98 %), game 1,756 ms, gs worker 961 ms; the GS
worker waits 1,058 ms for the graphics thread. The graphics thread is recording **905 ms** + submit **1,113 ms**
(35 frames: ~26 + ~32 ms a frame); 30 a second needs ~1 s a window.

**Submit (1,113 ms), by step:** the draws (17,177 a window) ~500 ms: the port ~20 µs a draw (matrices 7.2, texture +
uniforms 4.2, program / pipeline / stencil / cull 3.3, checks 2.9, attributes 2.7) and vitaGL's call ~9.5 (stream +
draw 3.5, uniforms 2.6, vertex program 1.3); `native GL draw` 122 ms, `matrices` 82. **Uploads into targets the CPU
writes: `begin: target uploads` 209 ms + block lists 27** (renderer B's slot capture 35,842 blocks a window, off-screen
5,236). The call list 89, `end: flush` 61, texture bind and palette 69 (no loose textures now), a scene's first GL
draw 37, the frame-start GPU wait 35, the vertex copy 33, other ops 19, programs 13.

**Recording (905 ms), by op** (ELF 0.0.152, offset 0x5f000): `r_nat_chain` 238 ms (3,675), `r_nat_dir` 176
(6,475), `r_strip` 130 (2,949), `nt_mark` 99 (1,925), `r_prim` 54, `r_state` 53, `r_clut` 23, `r_texture` 14,
`r_upload` 10, `r_palette` 9. Inside: the matrices' fold 131, the batcher and new commands 140, the joins 101, the
records' assembly 65.

**Step 10 again:** natjc's lookups 39 ms a window (P0 26 ms / 1,610 ops / 49,700 records; the map form 13 ms / 6,370
ops / 14,735 records; jcplan already avoids 39,060 hashes) = 2 % of the graphics thread. Still not worth its key
carried through the worker's ops.

**What would move it, by size:** the per-draw cost (~500 ms; step 7's ground: commands pointing at state, and the
matrices), the native chains' recording (`r_nat_chain` + `r_nat_dir` ~414 ms), the CPU's target uploads (~236 ms,
renderer B's slot capture). And the game thread is at 1,756 ms too: the graphics thread at half would still leave
~20 pictures a second until the game thread falls as well.

**After main's merge (2026-11-16):** main's review of PR 99 (a6f301c) found C4's bug, the cause of the broken picture
above: a cut batch's words started after its DIRECT, so it was walked as its MSCNT alone with none of its vertices; C4
walks both runs now and is on by default again (main's). Main's upstamp (PR 101) is the same cut as this branch's
`pendid` (a held target block known by a frame-copy id with no read), with host tests and Vita checks: it is kept and
`pendid` dropped in the merge. drawrep is off by default (main's 0.7.110 runs); its palette fix stays.

## The submit by step in Destiny Islands' heavy view (0.0.162, `subtime=1`, 2026-11-16)

41 windows with 4-5 shadows a picture, the owner's route (the beach seen whole, fights, a walk); `subtime=1` reads the
clock at each step's end, so the totals run a little high. First run with main.c reading the per-pass steps at
vitagl.c's row length: it had read `[9][40]` against `[9][ST_N]` (31), so every pass after the first printed the wrong
steps (road-to-30.md "Housekeeping").

| step | ms a window | count a window | each |
| --- | --- | --- | --- |
| **begin: target uploads** | **155** | 664 scenes | 234 us |
| draw: native GL draw | 92 | 10,029 | 9.2 us |
| the call list (gxmrec) | 72 | 44 frames | 1.6 ms |
| draw: matrices | 71 | 12,171 | 5.9 us |
| end: flush (`glFlush` a scene) | 71 | 664 | 107 us |
| texture: bind and palette | 59 | 8,304 | 7.1 us |
| draw: a scene's first GL draw (vitaGL's scene start) | 43 | 664 | 65 us |
| draw: checks | 41 | 12,171 | 3.3 us |
| vertex copy | 32 | 44 | 720 us |

By pass, the begins' target uploads are the shadows': slot capture 87 ms a window (201 scenes) and off-screen 65 ms (201
scenes), against 10 for the 3D target's 219 and 1 for the display's 44.

What the uploads are, from the same windows' lines (one window):

- The characters' textures and CLUTs streamed through the slot's and the off-screen buffer's pages. These blocks are
  written into the GPU targets at each shadow scene's begin.
- **7,805 blocks written** (CPU), against **38,687 left out by their id**. Every one left out had its id taken by
  **content hash**: `ids taken at frame copies: hash 39,640, source key 0, store number 0`.
- 20,928 more were left out under a covering draw (`pendunder`). The 111 flushes took 138 ms in all.

So most of the step is the test that finds a block unchanged: a 256-byte read and hash per block, ~39 K a window, not
the writes. The source-key and store-number ids (`pendid`, `upstamp`), which need no read, never applied here. Why is
not known. It is road step 2's ground (target uploads by stamp / identity).

**The next GPU-thread lever, by measure: make those blocks' ids come without a read.** Its ceiling is the step's 155 ms a
window (~4 ms a picture at 19 pictures/s), the largest single item on the thread. After it come the matrices' and the
draws' per-draw costs (#114's ground) and the scenes' own 107 + 65 us.
