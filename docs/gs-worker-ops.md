# The GS worker by op and by room (2026-11-25)

The next emulated piece after DMA + VIF1 is GIF + the GS's registers and memory, run by the GS worker on core 1
(emulation-map.md item 1). road-to-30.md section 5 says retiring the worker whole costs pictures today, so the work
goes op by op, where an op's cost holds a thread over ~1,000 ms a window. This note is the measurement that picks
them.

## How it is measured

No build switch is needed: every watchdog window already prints `gs worker ops:` (each handler's address, ms and
calls), the worker's busy time and the game's waits for it, the frame op's wait for the GPU thread, and the texture
work. `tools/vita/gsops.py` reads them:

    tools/vita/gsops.py kh1.log --elf build/symbols/<version>/kh1.elf [--rooms 3:2] [--top 12]

It names the handlers from the ELF of the same build (the log's addresses are the ELF's plus a per-build offset,
found by voting over the `w_*` functions: 0x7e000 for 0.0.221), groups the windows by room (`room change` lines,
world:room) and averages the windows with 20 pictures or more. `w_gpu_frame` is shown without its wait for the GPU
thread, which is not work. Copy `build/work/vita/kh1.elf` to `build/symbols/<version>/` for each build measured.

## 0.0.221, Traverse Town (the Guard Armor run, `shcopy=1`)

| room | pictures a window | worker busy | game waited for it | worker waited for the GPU thread | worker's own work |
| --- | --- | --- | --- | --- | --- |
| 3:0 | 55.6 | 691 | 106 | 53 | ~640 |
| 3:1 | 56.1 | 791 | 74 | 57 | 725 |
| 3:2 | 54.7 | 1,595 | 373 | 482 | 1,227 |

The worker's ops in 3:2, ms a window: `w_block` (GIF packets through the register model) 256, `w_gpu_frame` without
its wait (the frame's copies for the GPU thread and its passes) 224, `w_nmap` (the map's native ops) 189,
`w_native_dir` 180, `w_ppp_ref` (the effects) 124, `w_objtex` 47, `w_load_gen` 46, `w_block_ref` 41. In 3:2 the GPU
thread is the limit (1,611 ms run, the worker waiting 482 on it); the worker's own work (~1,230) is over the
budget too.

## 0.0.222, Destiny Islands only (offset 0x4e000)

| room | pictures a window | worker busy | game waited for it | worker waited for the GPU thread | worker's own work |
| --- | --- | --- | --- | --- | --- |
| 1:6 | 58.9 | 691 | 80 | 31 | 630 |

Threads run 733 (game), 740 (worker), 1,195 (GPU thread) ms a window: 30 pictures/s held, the GPU thread the busiest.
Ops, ms a window: `w_block` 224 (2,798 calls, 80 us each), `w_nmap` 173 (109 calls, 1.6 ms each), `w_gpu_frame`
without its wait 75, `w_load_big` 43, `w_native_dir` 41, `w_load_gen` 25. The worker is not the limit here; the
Traverse Town rooms are still to measure on this build.

## 0.0.222, Traverse Town (offset 0x39000)

| room | windows | pictures a window | worker busy | game waited for it | worker waited for the GPU thread | worker's own work |
| --- | --- | --- | --- | --- | --- | --- |
| 3:0 | 8 | 52.8 | 812 | 183 | 70 | 639 |
| 3:1 | 17 | 55.6 | 861 | 108 | 85 | 646 |
| 3:2 | 158 | 55.4 | 1,424 | 354 | 476 | 972 |

3:2 ops, ms a window: `w_block` 197, `w_nmap` 150, `w_gpu_frame` without its wait 144, `w_native_dir` 132,
`w_ppp_ref` 112, `w_load_gen` 41, `w_objtex` 40, `w_block_ref` 39.

3:2 split by pictures:

| windows | n | pictures | game waited for the worker | worker waited for the GPU thread | threads run: game / worker / GPU thread | GPU thread's waits for the GPU (frame start, CLUT readbacks) |
| --- | --- | --- | --- | --- | --- | --- |
| 58 or more | 76 | 59.9 | 115 | 205 | 1,088 / 960 / 1,492 | 107 (24, 81) |
| under 50 | 24 | 43.3 | 772 | 912 | 928 / 759 / 1,093 | 630 (403, 223) |

In the slow windows every thread runs less, and the GPU thread waits for the GPU itself (the frame before still
drawing at each frame's start, `framewait`: 44 of 44). The drops are GPU time, not the worker's work: making worker
ops native gives headroom in the 30-picture windows but does not lift the slow ones.

## 0.0.222 with `gputime=1`, Traverse Town (offset 0x51000)

The GPU's time a window (the scenes' fences polled; "?" is the scenes vitaGL ends on its own, untagged):

| room | windows | pictures | GPU busy | 3D target | ? | off-screen | slot capture | display | other |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 3:0 | 8 | 52.2 | 1,104 | 664 | 136 | 88 | 69 | 124 | 21 |
| 3:1 | 60 | 59.7 | 1,404 | 992 | 121 | 85 | 65 | 129 | 10 |
| 3:2 | 113 | 56.0 | 1,774 | 1,027 | 242 | 166 | 157 | 99 | 81 |

3:2 by pictures: 58+ (59 windows) 29.6 ms of GPU a picture; 50-57 (43) 33.4; under 50 (11) 39.2. The GPU is the wall
in the Second District: a window holds 2,000 ms and the busiest ones read 2,000-2,047.

- Frames 27026-27505 (the wave): 2,000 ms busy at ~60 pictures; slot capture ~220, off-screen ~220, ? ~310, other
  ~125, 3D ~1,010.
- Frames 27627-27864: 3D target 1,380-1,580 and the GPU thread waiting 631-1,084 ms on CLUT readbacks (`pal readback`
  640-1,090 ms in `gpu ops`; `rbstale` took none): 31-43 pictures.
- Frames 27984-29306: 3D 870-1,430, slot capture and off-screen under 130 each, ~60 pictures.

So the GS worker's ops are not what holds the Second District under 30: the 3D scenes' GPU time is (55-75% of it),
then the untagged scenes, the off-screen passes and the slot captures, and the CLUT readbacks that wait behind a
full GPU.

## w_block by sender (0.0.222, `tools/vita/gssenders.py`)

The `gs senders` line names each w_block by the code that started the send (PlatDmaSend's return address). Traverse
Town, ms a window (3:2 / 3:1 / 3:0):

| sender | ms | what it sends |
| --- | --- | --- |
| `func_00237018` (gspkt: the GS packet send helper) | 114 / 138 / 110 | 41-56 K qwords, ~3,500 tags: PACKED and A+D, ~2.5 us a qword |
| `func_00106e18` (grideff) | 38 / - / - | 900 K IMAGE qwords (~14 MB a window) |
| `func_00106000` (brightfade: the frame's fade and full-screen passes) | 37 / 55 / 46 | ~2 K REGLIST qwords in 52-60 blocks: ~0.9 ms a block |
| `func_001274c8` (shadow) | 18 / 7 / 8 | A+D |

`func_00237018` is a helper the HUD, the damage numbers, the markers, prim.c and drawlist.c all send through, so the
line put all of them under it. 0.0.223 (measurement only, no change to what is drawn):

- `host/ovr/gspkt.c` overrides `func_00237018` (overrides.tsv, no mask bit) to note its own caller
  (`kh1_dma_sender_up`), which PlatDmaSend then takes as the sender: the line names the builder.
- `gs senders' parts:` (host/vita/main.c, dmawalk.c `sp_begin` / `sp_end`): each sender's w_block time split by the
  timers the parts already keep, read before and after each block: CLUT loads, texture lookups, local copies (with
  their counts), IMAGE pieces, the primitive ops made; the rest is the stream's decode and the register model.
  `gssenders.py` prints it as a second table.

## 0.0.223: w_block by builder (offset 0x29000)

With `func_00237018`'s callers named, ms a window (3:2 / 3:1 / 3:0) and 3:2's parts (CLUT loads, lookups, the rest:
the decode and the register model):

| builder | ms | 3:2 parts | 3:2 qwords |
| --- | --- | --- | --- |
| `func_0023a968` (hud/cmdmenu.c: the command menu's draw hook) | 57 / 55 / 57 | CLUT 7 (1,561), lookups 15 (1,366), rest 35 | 25.8 K: 13.3 K packed, 5.5 K A+D |
| `func_00241260` +0x4c / +0xb4, `func_002416a8`, `func_00242c08` (hud/gauge.nostrict.c: the gauges) | 83 / 40 / 37 | CLUT 10, lookups 19, images 2, rest 53 | ~80 K, ~45 K of it images |
| `func_00249a48` (hud/timload.c: TIM2 uploads) | 25 / 6 / 11 | CLUT 3, lookups 6, rest 15 | 21 K, 13 K images |
| `func_00106e18` (grideff) | 35 / - / - | images 33 | 800 K images |
| `func_001274c8` (shadow) | 18 / 7 / 7 | rest 16 | 8 K A+D |
| `func_00106000` (brightfade) | 10 / 14 / 10 | rest 9 | 28 K, 26 K images |

w_block a window: 281 (3:2), 210 (3:1), 177 (3:0); the HUD (command menu, gauges, TIM2 uploads) is ~165 / ~100 / ~95
of it, constant from room to room. Its time is mostly the decode and the register model (~100 of the 165 in 3:2),
then the texture lookups and CLUT loads (one of each per HUD sprite, ~1,400 and ~1,600 a window for the command menu
alone). The fade's 37-55 ms on 0.0.222 is 10-14 here: its few blocks a window made the 1-in-8 sampled time noisy.

## The command menu's packet (0.0.224)

What the command menu sends (src/hud/cmdmenu.nostrict_nofill.c `func_0023a318`, a list at a time): its environment
packet (22 qwords, `func_002370c8`), then the staging buffer `D_00351E10` that the sprite helpers fill
(hud/hudspr.nostrict_nofill.c `func_00239630` / `func_00239860` / `func_00239b90`, each through
gfx/prim.nostrict_nofill.c `func_002388b8`). `func_002388b8` writes one textured quad as 24 qwords: a PACKED tag with
PRE (a triangle PRIM), NLOOP 2 a quad and 12 registers a loop, `[A+D, A+D, A+D, UV, RGBAQ, XYZ2, UV, RGBAQ, XYZ2, UV,
RGBAQ, XYZ2]`, the first A+D a TEXFLUSH. So each quad is two triangles, and each loop writes its TEX0 again: two CLUT
loads and their palette answers a quad, the second the same as the first. On 0.0.223 that is ~13 quads a picture for
the menu: ~1,560 CLUT loads and ~1,370 lookups a window. The gauges' sprites go the same way.

0.0.224 (two pieces):

- `hudskip=1` (the default; `0` off, `2` the check mode): pppskip's repeat memo (gsmem.c `kh1_gsmem_tex0`, pipes.c
  `on_clut`), which answers a CLUT load that repeats the one before with nothing stored, bound, copied in or loaded
  since, now also runs while `w_block` runs, not only `w_ppp`. Its keys are the same, so a repeat finds the same entries
  in the same slot. The `hudskip=` line counts the repeats and, in the check mode, those done in full that were not the
  same.
- The senders' parts gain the primitive hook (the recorder's op, with the texture lookups inside it) and GS memory's
  draw marks (gsregs.c `g_hook` / `g_draw`, timed only in the sampled blocks and weighted like the block's time), and
  hudskip's repeats per sender. With those, the "rest" is the decode and the register model only, and the native quad
  loop (the quad's two triangles from the packet in one call, as `pppsprite` does for the effects' sprites) can be sized
  before it is written.

## 0.0.224 on Traverse Town (offset 0x4000)

The run took in cutscenes in the Second District (3:2, 155 windows), so 3:1 (26 windows, 57 pictures) is the
comparable room. The command menu (`func_0023a968+0x278`), ms a window:

| room | all | CLUT (n) | lookups (n) | hook (lookups in it) | draw marks | decode | hudskip repeats |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 3:1 | 60 | 8 (1,517) | 14 (1,315) | 31 | 2 | 20 | 778 |
| 3:2 | 36 | 5 (851) | 8 (746) | 16 | 1 | 14 | 455 |

The gauges (`func_00241260+0x4c`) in 3:1: 24 ms, hook 10, decode 9, 565 repeats. hudskip answers about half the
menu's CLUT loads (the second TEX0 of each quad) and nothing looked wrong, but it gains only ~1-2 ms: a repeated
load was already cheap. The weight is the hook (each TEX0 a texture lookup and the triangles recorded one by one) and
the decode: ~860 quads a window in 3:1, ~70 us a quad, of which ~36 the hook and ~23 the decode of 24 qwords.

## The HUD's quads in one pass (0.0.225)

`hudquad=1` (config.txt; host `KH1_HOST_HUDQUAD`; the default): a PACKED tag whose registers are exactly
`func_002388b8`'s (`0x413413413EEE`, 12 a loop) has its whole loops in the block read by gsregs.c
`kh1_gs_packed_quad`, a loop (one triangle) at a time, instead of `gif_qword` twelve times:

- the three A+D writes go through `kh1_gs_write` as before (the TEXFLUSH; the TEX0 and its CLUT load, so `hudskip`
  still answers the quad's second load);
- the draw state is found once for the triangle (UV and RGBAQ move no state, so the second and third kicks' lookups
  would find the one the first left), the three vertices made as `gs_kick` makes them (the extent, the kicks, the UV
  stretch of a full-screen copy), then the hook, the draw count and GS memory's draw mark, as `gs_kick` orders them;
- a loop is refused (left to the qwords) when an A+D register is not one `kh1_gs_write` only keeps (the sprite loop's
  list, TEX0, TEXFLUSH) or an XYZF has ADC; its vertices go one by one when the PRIM in force is no TRIANGLE, a vertex
  is queued or the state has no record (the `slow` count).

dmawalk.c counts the loops' registers and the sender's writes as `gif_qword` would. `hudquad=0` is the off switch;
`hudquad=2` the check mode: each loop also read qword by qword from the state before and compared (the GS model's whole
state, the calls out of it with their vertices, the stream's and the sender's counts), as `pppsprite=2` does.
tests/host/gsregs_test.c compares the two ways on two made-up quads.

The `hudquad=` line also counts the texture lookups (pipes.c) inside the loops' hooks, for the quad's first triangle and
its second (a loop with the same three A+D as the loop before): whether the second triangle looks the texture up again,
which decides if the next step is joining the quad's two triangles into one primitive op.

## 0.0.225 on Traverse Town (offset 0x14000)

The cutscene blur is right again (docs/vita-build.md). `hudquad=1` took every HUD loop, none slow. The decode ("the
rest"), ms a window, against 0.0.224:

| sender | 3:1 (14 windows) | 3:2 (171 windows) |
| --- | --- | --- |
| menu `func_0023a968+0x278` | 16 (was 20) | 13 (was 14) |
| gauges `func_00241260+0x4c` | 7 (was 9) | 8 (was 11) |

A few ms a sender; the hook is unchanged (menu 31 ms in 3:1, its lookups 12). The `hudquad` line shows why: every
loop's hook makes a texture lookup, the quad's second triangle too (e.g. 4,560 loops, 600 first triangles with 600
lookups and 3,960 repeats of the loop before with 3,960). Between two loops with the same A+D nothing moves the state
(prim_state finds the same generation and PRIM), so the lookup must come from `tex_look` armed again: by a CLUT load
put (not a hudskip repeat) or something else between them. hudskip repeats only about half the loads.

## What arms the HUD's lookups (0.0.226, diagnosis)

pipes.c keeps what armed `tex_look` last (start, a transfer, a CLUT load put, objtex, a state op, the frame's end) and
counts each lookup by it; inside gsregs.c's HUD quad loops (`kh1_pipes_hq_in`: 1 a quad's first loop, 2 a loop with the
same A+D as the one before) apart. In those loops each CLUT load also counts the first of `rp_same`'s tests that failed
(no memo, natmap T1, TEX0, TEXA, no bound palette, slot, palette use, palette frame, or which word of
`kh1_gsmem_rep_key`: wst_now, lz_n, clut_ver, clut_cgen, seq, marks), or a repeat. The `hud lookups armed by` and
`hud CLUT loads` lines give them a window. Nothing else changes.

## 0.0.226: the HUD's lookups found (Traverse Town)

A window in 3:1 (37 windows; 3:0, 3:2 and 3:7 the same shape):

| | armed by a CLUT load | armed by a state op | CLUT loads: repeats | not: no bound palette (`oc_ok` 0) | TEX0 | no memo |
| --- | --- | --- | --- | --- | --- | --- |
| first loops | 0 | 264 | 0 | 38 | 151 | 75 |
| repeated loops | 1,806 | 264 | 0 | 1,919 | 151 | 0 |

So the quad's second triangle looks its texture up again because its CLUT load was put, and the load was put because
`oc_ok` was 0: none of the HUD's loads is a pipes.c repeat. The cycle, a loop at a time:

1. the loop's CLUT load is put (`r_clut`): palette slot X bound, `oc_ok` 1, `tex_look` armed;
2. the triangle's hook looks the texture up, and `tex_lookup`'s tail (session 136) finds that the draw reads the CLUT
   buffer at its own CSA with entries that are not slot X's (`pal_of`: a 16-colour palette inside the loaded one, or
   the like), so it binds the draw's own palette Y (`r_palette`) and clears `oc_ok`;
3. the next loop's identical load finds `oc_ok` 0, so it is put again (X), and its triangle rebinds Y.

Between two identical loops the load and the lookup leave exactly what was there (Y bound, the same texture), but cost
a CLUT load, a lookup and two palette binds a triangle: ~1,800 of each a window in 3:1.

## The palette cycle (0.0.227)

`palcycle=1` (config.txt; host `KH1_HOST_PALCYCLE`; the default), pipes.c: the cycle above is kept when a lookup armed
by a CLUT load put rebinds the draw's palette (`pc_*`: the load's TEX0 / TEXA; once its primitive is put, the ring's
position, the palette cache's use and frame, the slot bound and `kh1_gsmem_rep_key`). The same load again with all of
them unchanged is left out: not put, `tex_look` not armed, so neither the lookup nor its palette bind follow; what the
GPU has bound (the draw's palette, the texture) is what that load and lookup would leave. A left-out load's primitive
moves the ring's position on, so the kept position follows it when nothing else was put or looked up (`pc_ref`), and a
run of identical loops is left out from its second loop on. A transfer, a new load put, the frame's end, a palette used
or any op in the ring between drop it.

`palcycle=0` is the off switch; `palcycle=2` the check mode: the load is done in full and the lookup after it compared
(the slot it binds, the texture it finds). The `palcycle=` line counts the loads left out, the checks and those not the
same, and the misses by the first test that failed; a `palcycle sample` line shows one HUD rebind a window (the TEX0,
the loaded slot's and the draw's entry counts, `pal_known`, whether the colours were the same), to see why the draw's
palette is not the loaded one. tests/host/cmdbuf_test.c runs indexed quads through the recorder off, on and in the
check mode (the same draws and palette colours); the HUD's rebinding case itself is only seen on the Vita.

## 0.0.227 on Traverse Town (offset 0x12000)

The `palcycle` line, Traverse Town's First District (3:0) with the menu up, a window: ~2,200 CLUT loads left out, 0
in the check's differences (not run), misses 240 by the ring (two a frame: the first quad after another op) and none
else. The HUD's second triangles' lookups went from ~2,980 of ~3,000 (0.0.226) to ~1,000 of ~3,000. The sample, every
window: TEX0 `de409400 0007fb05` (the menu), a 256-entry slot loaded, the draw's 16 entries, 2 colours the same: the
load binds the whole CLUT and the draw reads 16 of it at CSA, so the lookup rebinds. By sender (`gssenders.py`, 3:0):
func_0023a968 13 → 11 ms, func_00241260 9 → 9 ms a window (more quads in this run: 373 loads against 263); what is
left is the primitive hook (6 and 4 ms) and the decode. The world map after leaving the town loads (wm.x pinned).

## The HUD's triangles in runs (0.0.228)

`hudrun=` (dmawalk.c `hq_loops`, host `KH1_HOST_HUDRUN`; 1 the default): the loops `kh1_gs_packed_quad` takes run
inside pipes.c's pppgpu runs (`kh1_pipes_ppp_begin` / `_end`, the effects' w_ppp), so a triangle whose PRIM and GS
state generation are the run's, with no lookup waiting, joins the open run (one `r_prim_c` op) instead of a
`prim_state`, a `nat_flush` and an `r_prim` op of its own. A quad's second triangle writes the same three A+D (the
generation does not move) and, with palcycle, its CLUT load is left out, so it joins; any op pipes.c puts (the next
quad's CLUT load, a state op) puts the run first through `nat_flush`, so the ring's order is the same. palcycle's
cycle is kept in `pg_open` as in `kh1_pipes_prim`; its ring position is the run's start (the run is put by the next
op, which moves the ring and ends the cycle). 0 the off switch; 2 the check mode: pppgpu's own (each joining triangle
also through `prim_state`, which must put and look up nothing, and its chunk made again), counted on the `hudrun`
line, not the effects'.

Host: `cmdbuf_test` `hudrun`: four quads, eight loops, the same draws, vertices (24), textures and palette colours as a
triangle an op; one palette for all: 8 triangles in 1 run; two palettes in turn: 4 runs (a run a quad).

## 0.0.228 on Traverse Town (offset 0x27000): no triangle joined

The `hudrun` line, every window: as many recording ops as HUD triangles (3,840 in 3,840, 1,920 blocks: a block a
quad), none refused. palcycle fell from ~2,200 loads left out a window to ~800, its ring misses rose from 240 to
~990, and the second triangles' lookups from ~1,000 to ~1,800 of ~2,600. The cause: the cycle mostly forms on a
quad's second triangle (its load put, `oc_ok` 0 after the first's rebind), and the load it leaves out is the next
quad's first, the same TEX0 (the gauges' segments, the menu's rows). With hudrun the block's run is put at the
block's end (`kh1_pipes_ppp_end`), which moved the ring past the cycle's position (kept at the run's start), so the
next quad's load missed by "ring", was put, armed a lookup, and its triangles opened runs of their own. 3:0 in this
run: worker busy 1,518 ms, the game waited 841, the GPU thread ran 1,415 (189 ms of CLUT readbacks).

## 0.0.229: the cycle past a put run

`pg_flush`: when the cycle was kept at the position the run starts at, the run's put moves it past the run (its ops
are draws only, as `kh1_pipes_prim` moves `pc_pos` past a primitive's). The `hudrun` line gains why each HUD triangle
opened a run (`kh1_pipes_hr_why`): no run open (a block's first), PRIM / n, GS state generation, a lookup waiting,
objtex, the run full.

## 0.0.229 on Traverse Town (offset 0x17000)

3:0 (61 windows, 50.8 pictures): worker busy 1,241 ms, the game waited 461, the worker waited 504 for the GPU thread;
threads run: game 923, gs worker 761, GPU 1,380. 3:10 (53 windows, 68.8 pictures): busy 1,335, the game waited 686;
GPU thread 1,285.

- `palcycle` is back: ~2,280 loads left out a window, 240 ring misses (0.0.228: ~800).
- `hudrun` still joins nothing: 3,840 triangles in 3,840 ops (1,920 blocks, 2 loops each). Opened by: no run 2,820,
  GS state 1,020, nothing else. So every block's first triangle opens a run (1,920), and its second either finds the
  run closed (900: the `hud lookups armed by` line's 900 CLUT load puts in repeated loops) or finds `kh1_gs_gen` moved
  since the run opened (1,020).
- `hudquad`: 3,360 of the 3,840 loops have the loop before's three A+D, so the TEX0 write of the second loop is the
  same value and `set` does not move the generation. What moves it is not in the code read: no other write in a
  block's two loops is known to change a register the draws read.

## 0.0.230: the GS state inside a HUD run

- **Diagnosis** (the `hudrun's breaks` line): gsregs.c keeps the register whose write moved `kh1_gs_gen` last
  (`kh1_gs_gen_reg`; 0x100 the full-screen stretch, 0x101 a reset) with its value before and after. pipes.c counts the
  "GS state" opens by that register, keeps the last one's values, and counts the "no run" opens in a loop with the
  loop before's A+D and the runs a HUD CLUT load's put closed.
- **`hrstate=1`** (config.txt; host `KH1_HOST_HRSTATE`; the default; 0 the off switch): a HUD triangle
  (`kh1_pipes_hq_in`) whose open run's generation moved runs `prim_state` itself. When that puts nothing (the
  registers the draw reads are the run's: `last_r`, the scissor, the stretch) and looks nothing up, the triangle joins
  the run with the new generation. Otherwise its put has closed the run already (`nat_flush` before any put), and the
  run opens on that state without `prim_state` again (`pg_open`'s `stated`). The same rule as `kh1_pipes_prim`'s
  state op: nothing in the recording changes but the op count.
- tests/host/cmdbuf_test.c `hrstate`: the 4 quads with context 2's TEX0 (which no draw reads) written with another
  value each loop. Off: 8 triangles in 8 runs. On: 8 in 1 run (7 joined after the state moved), with the same draws,
  vertices and palettes' colours as a triangle an op.

## 0.0.230 on Traverse Town: hrstate joins

`hrstate=1` took every "GS state" open: in the 3:0 windows of the 0.0.229 shape (1,920 blocks) `hrstate=1: 1,020 joined
after the state moved, 0 where prim_state put`, and the `hudrun` line's "GS state" count is 0. So `kh1_gs_gen` moved
between a quad's two triangles while every register prim_state reads stayed the same: the HUD ops fall from 3,840 to
~2,820 a window. (The breaks line's register table stays empty: it counts only the opens, and none is left.) What
opens the rest: each block's first triangle (1,920, the run ends with the block) and 900 second triangles whose CLUT
load was put (`runs a HUD CLUT load closed` ~900).

## 0.0.231: Wonderland, and gifrec over hudrun (offset 0x24000)

The merge of main brought #325's gifrec (dmawalk.c `w_grec`, on by default): every GIF block with no IMAGE data is a
`w_grec` op whose primitives go to the recorder in runs. The HUD's blocks go that way before dmawalk's hq_loops, so
hudrun and hrstate see nothing (0 triangles in every window): gifrec is the general form of the HUD runs.

| room | windows | pictures a window | worker's own work | `w_grec` | `w_native_dir` | `w_gpu_frame` (no wait) | `w_nmap` |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 3:0 | 93 | 54.2 | 778 | 178 | 130 | 105 | 26 |
| 4:0 | 33 | 57.3 | 561 | 138 | 48 | 178 | 95 |
| 4:2 | 33 | 56.2 | ~690 | 154 | 95 | 122 | 207 |
| 4:1 | 55 | 61.4 | 991 | 334 | 123 | 121 | 65 |
| 4:3 | 72 | 55.9 | 662 | 162 | 159 | 65 | 56 |

`w_grec` is now the worker's largest op (54-79 us a call). By sender (gssenders.py), its time is "the rest" (the
GIF decode and the register model), not CLUT loads or lookups: in 4:1 func_00241260+0x4c 64 of 65 ms,
func_0023a968+0x278 55 of 55. The Wonderland black screen of 0.0.230 did not come back; the `view:` lines show
finite player and camera values in every room.

## w_grec's parts (`grecprof=1`, 0.0.232, measuring)

Before a memo for `w_grec`, config.txt `grecprof=1` (host `KH1_HOST_GRECPROF=1` with `KH1_HOST_CLOCK=1`) times its
parts the way `pppprof=1` times `w_ppp`'s (dmawalk.c `pp_to`, pipes.c `kh1_pipes_pppprof`), into its own totals, and
hashes each op's words (outside the timed parts) into a 4,096-entry table of the ops seen before. The window's line:

    grecprof=1: w_grec N ms (ops, K qwords; ops seen before, their K qwords; the same sender's last): start,
    registers, bulk vertices (vertices), uploads; in the recorder's hooks: draw state, conversion and put;
    of all: texture lookups, CLUT loads, gsconv

"Seen before" is the memo's upper bound (the same words; the incoming GS state is not compared). "Registers" is the
GIF stream read qword by qword with its register writes and CLUT loads; "draw state" and "conversion and put" are
inside the vertex parts. Off by default; it costs a hash of every op's words while on.

### On the host (Wonderland route, 5,000 frames, `KH1_HOST_VITALIKE=1 TRACE=2 GSQ=1 GSQ_CHECK=1 VU1=1 VU1TR=1 NATIVE=1 CLOCK=1`)

165,241 `w_grec` ops (2,545 K qwords) in 3,464 ms. 155,244 of them (94 %; 2,129 K qwords, 84 %) had words seen
before; 35,746 were the same sender's last op's words. Parts: start 82, registers 3,381 (the qword-by-qword read:
no `w_grec` vertex goes through the bulk decoders), of which the recorder's hooks 1,341 (draw state 692, conversion
and put 649). So ~2,040 ms (59 %) is the GIF decode and the register model alone, ~1,340 (39 %) the recorder's
side. The host's times are not the Vita's; the Vita's line (0.0.232) gives the split there.

### On the Vita (0.0.232, offset 0x7b000), ms a window

| room | windows | `w_grec` | ops | seen before (ops / qwords) | the same sender's last | registers | of them draw state | conversion and put | decode and registers alone | texture lookups (all) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 4:4 | 100 | 224 | 2,475 | 97 % / 76 % | 36 % | 204 | 58 | 28 | 118 | 36 |
| 4:1 | 58 | 302 | 3,044 | 93 % / 68 % | 29 % | 295 | 86 | 33 | 177 | 56 |
| 4:3 | 67 | 629 | 12,297 | 89 % / 87 % | 24 % | 610 | 229 | 84 | 297 | 179 |
| 0:0 (title) | 12 | 251 | 4,559 | 90 % / 82 % | 26 % | 244 | 95 | 35 | 113 | 78 |

The hash made each op ~12 us dearer (gsops.py's `w_grec` against grecprof's own). In 4:3 the game waited 1,077 ms a
window for the worker (`w_grec` 706 with 12,297 calls, `w_load_big` 553). Of `w_grec`: the GIF decode and the
register model ~45-58 %, the draw state ~25-38 % (texture lookups most of it), the conversion and put ~10-14 %.
Nine ops in ten repeat words seen before.

### The GS model's parts inside `w_grec` (host, the same route, 0.0.233's grecprof)

grecprof also sets `kh1_gs_kick_prof` around `w_grec` and adds gsregs.c's TEX0 side (`kh1_gsmem_tex0`) and sprite
models (`kh1_gsmem_sprite` / `_flat_sprite`) to its timers. Host: `w_grec` 4,653 ms (3,464 without these clock
reads: ~1,190 ms is the timers' own cost); primitive hook (pipes.c, the recorder) 1,795, TEX0's GS memory side
(the CLUT loads and their repeat checks) 544, sprite models 179, draw marks 147. What is left for the GIF decode and
the register writes is ~1,890 less the timers' ~1,190, about 700 ms: ~20 % of `w_grec`, not the ~59 % the first
split suggested (that "registers" part held the hook and GS memory's work). A memo of the decode alone (a compiled
list of writes and kicks) is worth about that 20 %; the recorder's hook (~45 %) and the TEX0 side (~15 %) need
the runs' output replayed, which depends on the texture cache and GS memory staying the same.

### Why a memo of the decode alone was not built (2026-11-27)

A compiled list replayed through the same `kh1_gs_packed` / `kh1_gs_write` / `kh1_gs_giftag` calls skips only
`gif_qword`'s own dispatch (the tag's fields, the register index, `gif_set`, the sender's counts): the ~20 % above is
mostly gsregs.c's own work under those calls (`set`, `gs_kick`'s queue and extent, `gs_find`), which a replay still
runs, so the saving is a few per cent. Skipping `gs_kick` too means replaying the model's outward calls (the ck_*
interface: TEX0, target, draw marks, sprites, the primitive hook) against a key that holds the model's whole state
(`struct CkState`, the draw records included), which costs about what it saves. The costs worth a memo are the
recorder's hook (~45 %: draw state and its texture lookups, conversion and put) and TEX0's GS memory side (~15 %).

## w_grec's runs across its ops (`grspan=1`, 0.0.233)

A recorder memo was not built either: the hook's cost is spread over the state op's put, the lookups (which the
texture cache already answers by its hints), the palette binds and the conversion, and a replay of its output would
have to check the texture and palette caches' answers, which is that cost. What the counts showed instead: on the
host's route 165,241 `w_grec` ops made 141,508 runs, about one an op, because `kh1_pipes_grec_end` put each op's run
at its end, and each run pays a `prim_state`, a put and a GPU draw.

`grspan=1` (pipes.c, the default; host `KH1_HOST_GRSPAN`) keeps the open run past the op (`pg_held`) until the next
`w_grec` op's primitives join it (pg_joins' rules, and now the run's owner: a w_grec run is joined by w_grec only) or
anything is put to the recording queue: gsqueue.c's `kh1_recq_before` hook runs before every `kh1_recq_put` and puts
the kept run first, so every other op's records (native ops, uploads, the frame's end) stay after it, as before.
`kh1_pipes_ppp_begin` puts a kept run before the effects' own. hrstate's join after a state move (prim_state putting
and looking up nothing) applies to `w_grec`'s runs too. `grspan=0` is the old behaviour. The `grspan=` line a window:
runs kept, joined by the next op, hrstate's joins and puts, and why a `w_grec` primitive opened a run.

Host, the same route with `gifrec=2` (each join's prim_state and chunk checked):

| | runs | check: put or looked up | check: bytes differ | GS digests |
| --- | --- | --- | --- | --- |
| `grspan=0` | 137,588 | 0 of 215,336 | 0 | |
| `grspan=1` | 69,534 | 0 of 223,334 | 0 | the same 2,505 frames' digests |

With `grspan=1`: 124,231 runs kept past their op, 112,965 joined by the next; hrstate joined 63,976 after a state
move (10,114 where prim_state put). The new runs left are 62,221 with no run open (a put between the ops closed it)
and 7,313 another PRIM or size. cmdbuf_test's `grspan` checks (eight quads as eight ops, with and without an
untextured triangle put between them): the same draws, vertices, textures and palettes in the same order; 8 runs
off, 0-1 on.

### 0.0.233 on the Vita: Traverse Town, the Guard Armor fight (offset 0xd000)

| room | windows | pictures | `w_grec` ms (calls, us) | primitives / runs a window | primitives a run (0.0.231) |
| --- | --- | --- | --- | --- | --- |
| 0:0 (title) | 16 | 116 | | 13,235 / 2,426 | 5.46 (2.49) |
| 3:0 | 20 | 55.0 | 177 (1,915, 92) | 5,742 / 1,776 | 3.23 (3.33) |
| 3:1 | 24 | 57.0 | 207 (1,845, 112) | 6,025 / 1,910 | 3.15 |
| 3:2 | 90 | 54.6 | 280 (2,676, 105) | 7,957 / 2,852 | 2.79 |

The title's runs halved, as on the host's route, but in play they barely moved: a window keeps ~700-1,100 runs past
their op and only ~480-570 are joined by the next op; most new runs (~930-2,700 a window) find no run open, closed
by a put between the ops or inside one (each CLUT load puts `r_clut` before the draws that read it: 12,000-15,000
CLUT loads a window here). In 3:2 the GPU thread is the limit (1,561 ms run a window, the worker waiting 466 ms on
it; recording 145, submit 394, CLUT readback waits 81).

## The CLUT loads (0.0.234: counts by op, `clutbound=1`, `grlook=1`)

Every window now prints `CLUT loads by op:` (pipes.c `kh1_pipes_clop`, dmawalk.c `kh1_dma_opk`): for w_grec, w_ppp,
w_block and the other ops, the loads, those left out (palcycle, pppskip, clutskip), and of those put what pal_get
answered (the palette bound already, another kept palette, a filled one) and the puts that came right after another
CLUT put with nothing put between (gsqueue.c `kh1_recq_puts`, which counts with or without the queue).

0.0.233 in the Guard Armor fight (3:2): 12,000-20,000 CLUT loads a window, ~6,000-9,000 left out (most by pppskip in
the effects), ~80-140 ms. On the host's Wonderland route: w_grec 168,763 loads, 88,457 left out, and of the put ones
25,133 bound already and 55,147 another kept palette; the other ops (the native ones) 52,431, almost all another
kept palette.

`clutbound=1` (pipes.c; host `KH1_HOST_CLUTBOUND`): a load whose palette is the one bound already (pal_get's slot
`a_pslot`, nothing filled), whose entries are in no drawn page (clutskip's rule: no readback), after a CLUT or
palette command put earlier in the same frame (as `oc_ok`, the first one each frame is always put: cmdbuf.c's
`r->pslot` is the recorder's and a frame's commands start from it), is not put: on the GPU it only broke the batch
and bound the same slot. The rest of the load's work stays (the palette's mark, `oc_*`, the lookup armed, the cycle's
and the repeat's keys). 2 is the check mode (put, counted).

`grlook=1` (host `KH1_HOST_GRLOOK`): in w_grec's runs hrstate's look also runs when a lookup waits, and joins when
prim_state looked up but put nothing (the run is still open after it: every put there puts the run first). On the
host's route it joined nothing: the glyphs' loads come with another TEX0, so prim_state puts a state op.

Host, the route with `gifrec=2`, both switches 0 against both 1: the same GS state, memory and register digests on
every one of the 5,000 frames; 9,589 loads not put (the last frame 201 commands against 202); the check mode 0 of
223,334. cmdbuf_test's `clutbound` checks (two textures with one CLUT loaded again each loop): the same draws,
vertices, textures and palettes, 7 of 8 loads not put. A first version without the frame rule crashed cmdbuf_test:
the test's recorder started a frame from a slot the worker thought bound.

### 0.0.234 on the Vita: the Guard Armor fight (3:2, 93 windows)

Pictures 54.6 -> 54.7, GPU thread 1,561 -> 1,555 ms run a window: no change. CLUT loads a window by op:

| op | loads | left out | put: bound already | put: another kept palette | put right after a CLUT put | ms |
| --- | --- | --- | --- | --- | --- | --- |
| other (the native ops) | 4,456 | 0 | 104 | 4,350 | 0 | 49 |
| w_grec | 5,286 | 2,163 | 5 | 3,119 | 1,071 | 23 |
| w_ppp | 6,348 | 5,175 | 48 | 1,124 | 0 | 19 |

`clutbound` left out ~157 loads a window and `grlook` joined nothing: in the fight the loads put are palette
switches (another kept palette), not the bound one. The worker's CLUT time is ~90 ms a window and the worker is not
the fight's limit; the GPU thread is. pendkeep (the GPU session, docs/gs-clut-readback.md) removed the CPU's writes
into the shadows' targets (133 -> 20 ms) but its quads cost ~95 ms on the GPU thread, so that thread's total stayed.

## w_nmap's parts (0.0.235, measuring)

In the fight `w_nmap` (the map chain as one op, natmapop) is 228 ms a window, ~2.1 ms an op and ~36 us a record.
Its records are of three kinds: the map's own DIRECT GIF words (w_qwords: state, TEX0 / CLUT, through the register
model), the payloads (nat_one: each payload's state, lookup and hand-over), and the rows. Every window now prints
`w_nmap's parts`: per kind the ms (1 op in 8 timed, x8: w_smp_on), the records sampled, and the CLUT loads' and
lookups' ms inside (pipes.c's running totals), to pick the cut.

### 0.0.235 on the Vita: Wonderland (w_nmap's parts)

| room | windows | pictures | GPU thread run | `w_grec` | `w_nmap` | map DIRECT words (CLUT in it) | payloads (lookups in it) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 4:1 | 209 | 59.8 | 1,229 | 303 | 62 | 24 (11) | 36 (12) |
| 4:4 | 156 | 59.8 | 1,171 | 272 | 133 | 56 (24) | 76 (29) |
| 4:5 | 23 | 55.8 | 1,157 | 215 | 149 | 62 (27) | 80 (31) |
| 4:3 | 16 | 62.0 | 1,078 | 348 | | 15 (8) | 128 (116) |

Wonderland runs at or near 30 pictures a second. In `w_nmap` the payloads are a little over half and the map's own
GIF words the rest; the lookups inside the payloads are ~11 us each except in 4:3, where new textures arrive
(`w_load_big` 317 ms, the game waiting 587 ms for the worker). `w_grec` (215-348 ms) stays the worker's largest op.

### The pause menu (0.0.235, Wonderland 4:3; host repro)

The last windows of 0.0.235's log are the pause menu: no native part drawn, 70-88 pictures a window, the game waiting
~1,600-1,700 ms a window for the worker (`w_load_big` 500-1,500 ms, ~160 large uploads a window, ~32 MB, all
unchanged; lookups hashing ~60,000 blocks). 0.0.231 and 0.0.232 show the same windows (the game waiting ~1,700 ms):
not a regression, and the menu stays at 35-44 pictures a second. The host reproduces it (`aw_pause.txt`: the
Wonderland route, START at 5,800, 7,500 frames, against the same route without START): with the menu, 2,538 more
large uploads (all unchanged), 1.16 M more blocks stored back from kept blocks (biggen: their pages were stored to
between two uploads of the same image), 46,000 more blocks hashed at a lookup and 15,000 more textures decoded from
a source. Left for later: it does not take the menu under 30 pictures a second.

## The native ops' GS side, measured (0.0.236, `ndtime=1` in the Vita's config.txt)

`w_native_dir` and `w_nmap`'s payloads both go through dmawalk.c `nat_one` (the PRE's PRIM write, `gs_find`, GS
memory's draw marks) and pipes.c `nat_direct` (an open op ended, `prim_state`: objtex's waits, a new state op, the
texture lookup; the op put). 0.0.236 runs with `ndtime=1` (1 payload in 4 timed: the `ndtime=1:` line) next to
`w_nmap's parts`, in the Guard Armor fight and in Wonderland, to pick the cut. The Vita's config.txt before it is
kept as config.txt.bak-prendtime.

### 0.0.236 on the Vita: the Guard Armor fight (3:2, 138 windows, `ndtime=1`)

54.1 pictures a window (the user: fine, with short ~0.5 s stutters). Threads run: game 1,108, worker 977 (its own
work 1,041), GPU thread 1,335 (0.0.234: 1,555: pkmemo). The game waits 355 ms a window for the worker, the worker
432 for the GPU thread.

`ndtime=1` (1 payload in 4, x4), the native payloads of `w_native_dir` and `w_nmap` together, ms a window: all 342
for 8,736 payloads (39 us each): `prim_state` 224, `gs_find` 32, the op put 17, GS memory's targets 11, an open op
ended 10, the PRIM write 9. Of `prim_state`: new state ops 45 (4,932: a part's own TEX0), texture lookups 63 (4,330),
and the rest ~116, objtex's binds (they return before the lookup's timer): the `objtex=1` line puts them at 2,900-5,000
binds and 98-135 ms a window, the `otsmp=` split at the key 17-45, the palette 27-60, the cache 6-11, the ops 7-12.
Their samples are per frame already (`ot_smp`): most textures are bound once a frame, so a frame's memo does not
help, and a memo across frames would skip the change check that the samples are.

`w_nmap's parts`: the map's DIRECT words 72 ms (CLUT loads 37 of it), payloads 108 (lookups 34).

What is left on the worker is spread: `w_grec` 216, `w_nmap` 184, `w_native_dir` 180, `w_ppp_ref` 123,
`w_gpu_frame` 112, each made of parts of 10-60 ms; no single cut left is worth more than ~50 ms a window.

## Next

1. `w_grec`'s decode: a block (or a run of one sender's blocks) whose words and incoming GS state equal the frame
   before's replays its recorded runs and its final register state without decoding (the HUD's and the menus' blocks
   repeat from frame to frame).
2. `w_native_dir` / `w_nmap`: the native ops' GS side (road-to-30.md section 5, item 2).
3. The GPU thread's readers of GS memory (CLUT readbacks, uploads into targets), then the frame copy off; then the
   `gsworker=2` pair.
