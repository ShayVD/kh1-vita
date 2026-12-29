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

## Object textures bound by their source (`otkeep=1`, 0.0.237)

In the Guard Armor fight renderer B's binds from the model's file (pipes.c `ot_bind`: objtex) were 2,900-5,000 a
window and 98-135 ms: the key (a sample of the picture, the patches hashed whole), the texture cache's key lookup,
and the palette (the CLUT hashed whole, 1 KiB) every frame, because most textures are bound once a frame and the
samples' memo (`ot_smp`) is a frame's.

`otkeep=1` (pipes.c; host `KH1_HOST_OTKEEP`) keeps each bind's answer (the texture cache's slot and its `sgen`, the
palette slot and its `gen`) by its sources (the CLUT's, the picture's and the patches' addresses and sizes in the
file, and the TEX0). The same sources bound again take that answer, with the caches' use marks set as the lookups
would set them and the same ops put, while:

- neither cache dropped it (the slot's `sgen`, the palette's `gen`);
- a 12-word sample (eight CLUT words, four of the picture) is the same, checked every bind;
- its turn has not come: the whole bind is done again every `per` frames, 1 doubling to 16 while it gives the same
  answer, back to 1 when it differs. A texture changed in place that the sample misses is seen at the latest then.

0 is the off switch; 2 the check mode (every bind whole, the kept answer compared). The `otkeep=` line a window:
binds from a kept answer, whole binds on their turn (and how many gave another answer), answers kept, the check
mode's compares and differences.

Host (the Wonderland route with the pause menu, 7,500 frames): `otkeep=0`, `1` and `2` give the same GS digests,
commands included, on every frame; `otkeep=2` compared 2,848 binds, 0 different. The host's runs without the
recorder's thread do not move the texture cache's frame, so the turns are seen on the Vita only. The full selftest
passes.

## Next

1. `w_grec`'s decode: a block (or a run of one sender's blocks) whose words and incoming GS state equal the frame
   before's replays its recorded runs and its final register state without decoding (the HUD's and the menus' blocks
   repeat from frame to frame).
2. `w_native_dir` / `w_nmap`: the native ops' GS side (road-to-30.md section 5, item 2).
3. The GPU thread's readers of GS memory (CLUT readbacks, uploads into targets), then the frame copy off; then the
   `gsworker=2` pair.

## `gsworker=2` on the Vita again (0.0.238, 2026-12-01)

The first console run of the GS ops on the game thread since 0.6.0 (road-to-30.md section 5, condition 5). Host
first: the Wonderland route (4:4 entrance 13, 6,000 frames, Vita-like) gives the same 120 `gsq digest` lines with
`KH1_HOST_GSWORKER=1` and `=2`. On the Vita, one run a side, read with the scratchpad's per-room script and
`tools/vita/gsops.py` (`gsworker=1`: build/logs/0.0.238; `gsworker=2`: build/logs/0.0.238-gsw2):

| room | fps 1 / 2 | game thread ms a window 1 / 2 | worker | GPU thread 1 / 2 |
| --- | --- | --- | --- | --- |
| Wonderland 4:4 e13 | 29.7 / 27.3 | 947 / 1,772 | 868 / - | 1,205 / 1,351 |
| Wonderland 4:3 e11 | 31.3 / 26.2 | 884 / 1,691 | 1,045 / - | 1,069 / 1,246 |
| Traverse Town 3:0 e5 | 26.2 / 26.3 | 1,049 / 1,766 | 906 / - | 1,236 / 1,243 |

- The ops cost less inline: 750 ms a window in 4:4 against the worker's 867 (its waits left out).
- But the game thread had 713 ms a window of vblank wait in 4:4 with the worker, and 59 without: the ops fill
  it, the game thread is full, and the room drops under 30. Traverse Town's 3:0 ties in pictures a second but
  not as played (the user felt it heavier): the `gametime=1` line gives the game 1.49 vblanks a hook against 1.16
  with the worker, and 56 of 86 windows have a frame of 3 vblanks or more (6 of 10 with the worker). The game's
  frames come later and catch up in bigger steps; pictures a second alone hide it. Read `gametime` with fps.
- The inline ops in 4:4, ms a window: `w_grec` 241, `w_nmap` 111, `w_gpu_frame` 95, `w_native_dir` 93,
  `w_ppp_ref` 70, `w_load_gen` 36, `w_objtex` 31, `w_load_big` 26, `w_block_ref` 22; frame copies 32.
- To tie in Wonderland the game thread needs ~250-300 ms a window back. `w_grec` (item 1 of "Next" above) is
  the largest single piece; then the frame op and its copies (condition 4).

`gsworker=1` stays the default; the Vita's config is back to it.

## `w_grec` replayed: the ceiling (`grecrep=1`, measuring, host, 2026-12-01)

dmawalk.c `grecrep=1` (host `KH1_HOST_GRECREP=1`; off by default, no Vita key yet) keys each `w_grec` op by its
sender, its words and the GS registers it starts from (KH1GsState up to the counters), and hashes its outcome: every
recording put made while it runs (gsqueue.c `kh1_recq_tap`: function, args, data) and the registers it leaves. The
Wonderland route (4:4 entrance 13, 6,000 frames, Vita-like, `GSQ_CHECK=50`; the 120 digests the same as without it):

- 208,726 ops, 4,383 K qwords.
- Key seen before, the same outcome: 165,704 ops (79 %), 2,948 K qwords (67 %).
- Key seen before, another outcome: 2,384 ops (1.1 %), 15 K qwords: a key of words and registers alone is not
  enough; the recorder's own state (its last state, the open run, the lookups waiting, the caches) must be in it.
- Key not seen: 40,638 ops, 1,420 K qwords (32 %).

What stands in the way of a replay at the op: `grspan` keeps 155,275 runs past their op and 133,335 of them are
joined by the next op, so an op's puts are mostly another op's run. A replay must append its recorded chunks to the
open run under `pg_joins`' rules, set the recorder's state (`last_*`, `tex_look`, `pal_look`, the palette cycle) as
it was left, touch the caches' use marks as the lookups would, and make GS memory's side (draw marks, CLUT loads,
sprite models) the same. Upper bound on the Vita's 4:4 (`w_grec` 241 ms a window inline): ~60 % of it, less the
key's hash (grecprof's hash cost ~12 us an op, ~30 ms a window).

### What a simple replay would cover (the same run, `grecrep=1` with the op's class counted)

An op is "clean" when, while it runs, nothing is put to the recording queue, no texture is looked up, no CLUT load
is put, no sprite model is called (gsregs.c `kh1_gs_spr_calls`) and no run is opened (pipes.c
`kh1_pipes_pg_opens`): its whole outcome is chunks added to the open run, the registers and GS memory's draw marks.

- Clean: 43,183 ops, 159 K qwords (4 %); of the same-outcome hits, 30,317 ops and 114 K qwords (4 % of the
  hits' qwords).
- The others, by cause (an op can have several): sprite models 120,508, puts 87,054, CLUT loads put 70,752, runs
  opened 60,622, lookups 47,389.

So a replay of the clean ops alone is worth ~4 % of `w_grec`. The 67 % ceiling needs a replay of the recorder's
own work: the state ops and runs it opens (their order against the `grspan` run kept from the op before), the
CLUT loads put (`on_clut`: the palette cache, `clutbound`, the palette cycle and repeat keys), the lookups (the
texture cache's use marks) and the sprite models' calls, with the recorder's and GS memory's state put back as the
op left it. Not built (2026-12-01): see the session's decision.

## `w_nmap`, the frame op and the texture work without the worker (0.0.238 `gsworker=2`, 2026-12-01)

From the logs of the `gsworker=2` run (ms a window, per room; scratchpad scripts over the window lines):

- `w_nmap` (4:4 entrance 13): the map's DIRECT words 46 (CLUT loads 18 of it), payloads 64 (texture lookups 24);
  ~2,400 records a window at ~20 us. Traverse Town 3:0: 61 + 68.
- The frame op: the copies for the GPU thread ~30, "the rest" 60-67 (split by `frameparts=1`: run pending).
- The texture work by GS address (4:4): the map's pages 6,781 CLUT loads (37 ms) and 2,104 lookups (29 ms); the
  rest (HUD, effects, objects' GS path) 5,293 CLUT loads (24 ms) and 4,583 lookups (97 ms).
- The lookups' parts: the pages' stamp 3-6 ms, the texture cache's get 40-94 ms (4:4: 69 mean). The cache's
  answers (`texver=2` line, 4:4, a window): 7,471 lookups, 3,272 stamp hits, 812 version hits, 465 signature hits,
  **2,350 hashed hits**, 3 decodes. Traverse Town 3:0: 6,405, 2,945, 645, 320, **2,110**, 3. Lookups whose pages'
  stamp moved (an upload rewrote the same texels) are answered by hashing: the likely bulk of the get's time, and a
  candidate for an answer kept by the upload's source.

## The frame op's "rest" is the copy check (0.0.238 `frameparts=1`, 2026-12-01)

With the worker on, Wonderland, ms a window: the copy check 58-102 (4:4 74, the boss room 4:1 entrance 2 102), the
recording queue's put 1, everything else 0. With `snapoff=1` that "check" is the take's GS memory half
(`kh1_gsmem_snap_changed`, `kh1_gsmem_snap_flush` = `take_flush`: `sig_flush` and `lz_keep_src`) and
`kh1_gsmem_snap_need`, not `kh1_gsmem_snap_same` alone. The `snapoff=` line in the boss room: 1,607 pages taken a
window, 512 of 512 pages wanted (so `snapoff` leaves none out), 4,031 of 4,043 uploads into targets' pages read.
So the frame copy costs the copies (~30) plus this (~70-100) a window.

For VPK 0.0.239: gsmem.c `kh1_gsmem_tf_us` / `kh1_gsmem_tf_n` time the signatures' stores, the waiting blocks and
`snap_need`, with their counts, on a `the copy check's parts (frameparts=1)` line.

## The copy check's parts (0.0.239 `frameparts=1`, 2026-12-01)

Wonderland, ms a window (2 s), from the `the copy check's parts` line:

| Room | Signatures' stores | Waiting blocks | `snap_need` | Blocks looked at | Takes' flushes |
|---|---|---|---|---|---|
| 4:3 | 8 (1,825 blocks) | 33 | 1 | 49,559 | 60 |
| 4:1 (boss room) | 13 (9,492 blocks) | **65** | 2 | 96,705 | 60 |

The waiting blocks' part is `lz_keep_src`. It stores almost no source block: 2 blocks a window aged out, 0 large
uploads, ~400 notes. Its work is copying the kept blocks (`kblazy`, `lz_s`) into GS memory at every take. The
`kblazy` line in 4:1 shows ~65,000 kept blocks left to copy a window and ~33,000 copied, nearly all at the takes.
That is ~8 MB of 256-byte copies a window. On the same window the GPU thread read 76 blocks of the frame copy
(`gsreadsrc` line). The 4:1 room's other worker costs: texture lookups 114 ms (the cache's get 56: stamp scan 13,
signatures 8, versions 7, decodes 7), CLUT loads 72. In 4:1 the GPU thread is the busiest (1,465 ms a window, 795 of
it the frame's commands); the worker is at 978.

## Kept blocks noted in the frame copy (`kbnote=1`, 2026-12-01)

`kbnote=1` (the default; config `kbnote=`, host `KH1_HOST_KBNOTE`) stops copying the waiting kept blocks at the take:

- `lz_keep_src` leaves a waiting kept block in `lz_list`, once.
- The take notes its kept bytes as it notes a source's block: `snp_src` points at the `kb_pool` slot, with
  `snp_psm` = `SNP_RAW`. `snp_decode` copies a raw note's 256 bytes. So `snp_put` and `kh1_gsmem_snap_src_block`
  read it, and the CT32 / rectangle source readers refuse it, so their callers read the copy through `snp_put`.
- Pages not wanted (`snapoff`) are left out as for a source's block. `snap_need` also asks for a take when a wanted
  waiting kept block is not noted at its slot.

Why a note stays good: a `kb_pool` slot is written only by `kb_keep`, after the pool's reset. With a raw note made
since the last reset (`kbn_any`), `kb_keep` does not reset the pool. It leaves the upload unkept and marks the reset
pending (`kb_rs_pend`). The next take (`kh1_gsmem_snap_take_into`, when no reader reads the copy) then:

1. copies every raw note into the copy;
2. copies the waiting kept blocks into GS memory (`lz_all`);
3. empties the pool.

`take_flush` alone (`kh1_gsmem_snap_flush`, which can run while the GPU thread reads the copy) never resets the pool.
`kbnote` is on only with `kblazy`, `snapsrc` 1 or 3, `texsrc=1` and `snap2=0`, the same conditions as `lz_keep_src`.

`kbnote=2` is the check mode: each raw note's bytes are hashed when noted and compared when a reader copies them, to
catch a pool slot written under a note. The Vita prints a `kbnote=` line a window and the host prints one at exit:
- blocks left waiting past a take's flush;
- notes made;
- pool resets waited for a take, and the notes copied in at those;
- the check's blocks and differences.

When no take comes, the pool's reset must not wait forever:
- a take that leaves no note at all clears `kbn_any`;
- `kh1_gsmem_lz_off` (the copy given up) copies the raw notes into the copy and drops a pending reset.

The take's id check (`idchk`) skips a waiting kept block in a copied page: GS memory still holds its old bytes. The
note loop checks the kept bytes instead.

Tests (2026-12-01):
- `gsfast_test lz` (small pool) runs the `kblazy` 0 / 1 comparison three times: with `kbnote=1`, `kbnote=2` and
  `kbnote=0`. Every read of GS memory and of the frame copy is the same. Check mode: 1,112 notes, 330 compared,
  0 differ, 4 pool resets waited for a take.
- `gsfast_test`, `id` and `sig` pass.
- Host route 4:4 (6,000 frames): the 120 `gsq digest` lines are the same with `kbnote=2` and `kbnote=0`. The host
  route takes no frame copy (`snapoff` line: 0 pages), so the Vita run is what measures the cut.

### On the Vita (0.0.240, Wonderland and Destiny Islands, 2026-12-01)

Averages a window (ms, the worker's frame op), against 0.0.239:

| room | build | the copy check's waiting blocks | the take's copies | pages copied |
|---|---|---|---|---|
| Wonderland 4:1 | 0.0.239 | 65 | 44 | 1,668 |
| Wonderland 4:3 (steady) | 0.0.239 | 43 | ~31 | ~1,260 |
| Wonderland 4:3 | 0.0.240 | 5 | ~68 | ~1,230 |
| Wonderland 4:4 / 4:8 / 4:9 | 0.0.240 | 5-7 | 62-73 | 1,200-1,500 |
| Destiny Islands 1:0 | 0.0.240 | 6.5 | 83 | 1,495 |

- The waiting blocks' part went from 43-65 ms to ~5. Check mode was off; the run shows 0 differences in what it
  counts, and no picture fault was reported.
- The take's copies grew by about as much (~31 → ~68 ms in 4:3 at the same page count): the take's loop over the
  kept blocks (~40,000 noted a window) costs about what their copies did. Net, the worker gained little.
- 0.0.241: a kept block whose note stands from an earlier take (same slot, page unchanged) is passed over in that
  loop; and the `frameparts=1` line times the take's two loops (`the take's copy: N ms its pages, N its waiting
  blocks`) to see what is left there.

## Retiring the worker (`gsworker=2`): where it stands (2026-12-02)

`gsworker=2` (the GS queue's ops on the game thread) gives the same pictures, but on the Vita's 0.0.240 log of
Destiny Islands (1:0) the worker's own work is ~830 ms a window and the game thread already runs ~1,170 (~1,600 at
the heavy spot near the player at -1449, -470, -2572, where the GPU thread is at ~1,800). The ops inline would fill
the game thread. Retiring the worker needs the ops to shrink first; the gain then is core 1, where the recording
(`recthread=1`: ~509 ms of the GPU thread's ~1,800 at that spot) can go.

The worker's ops on the island (0.0.240, ms a window, `tools/vita/gsops.py`): `w_nmap` 234, the frame op 234 (its
copies 76, the copy check 29, waiting for the GPU thread ~127), `w_grec` 210, `w_native_dir` 83, `w_ppp_ref` 53,
`w_load_gen` 45, `w_objtex` 33. `w_nmap`'s parts: the map's DIRECT words 79 (CLUT loads 33), payloads 111 (lookups
41): ~4,200 DIRECTs and ~4,200 payloads a window, ~19 and ~26 us each.

### `w_nmap`'s census (`nmcensus=1`, measuring, 0.0.241)

dmawalk.c `nmcensus=1` (host `KH1_HOST_NMCENSUS`; off by default) counts the map's texture DIRECTs: repeats of the
one before, a memo's hits keyed by the record's address, qwords and natgrid's generation (the bytes stay while it
holds) with their outcome (context 2's TEX0 / CLAMP / TEX1 and the bound palette slot and generation), the CLUT
loads that stored, the A+D registers written, and the DIRECTs' time in parts (the whole, the TEX0's CLUT load, the
recorder's CLUT hook inside it).

Host, the island (`di_jump.txt`, 7,000 frames; the 140 digests the same with it on and off):

- 8,250 map DIRECTs, every one 3 qwords: a GIF tag, `TEX0_2` and `CLAMP_2` (registers 07 and 09 only).
- 8,243 keys seen before, **all 8,243 with the same outcome**: a memo by record is exact on the island.
- 7,865 reload the CLUT buffer (the groups alternate palettes); 0 repeat the DIRECT before with nothing changed.

So the natmap T3 cut (docs/native-map-renderer.md "The map's textures natively") can key on the record: per group the
registers' values, the palette slot and the texture slot are known. What it must keep right is the CLUT buffer of
the GS model (a later `CLD 0` draw or a lookup's `pal_of` reads it): the loads it leaves out are owed to whatever
reads the buffer next, as `clutlazy` already does for one load. The Vita's `nmcensus=1` line times the parts to say
how much of the ~19 us a DIRECT that cut can take.

Host timing of the same route (`KH1_HOST_CLOCK=1`, without `GPUQ`, which with the clock hung a run for hours): the
map's DIRECTs 77 ms in all, 67 of it the TEX0's CLUT load (gsmem.c), 53 of that the recorder's CLUT hook (pipes.c
`on_clut`: the conversion's copy, `pal_get`, the op put); the GIF words and registers ~10. On the host the cut's
target is the hook; the Vita's ratios (qemu's are not the A9's) come from its `nmcensus=1` line.

### What a T3 can take exactly (2026-12-02, read against the code)

A map DIRECT on the worker: the GIF tag and two A+D writes (`gif_qword`, `kh1_gs_write`), `set` of `TEX0_2` (the GS
state's generation moves), `kh1_gsmem_tex0` (the CLUT load: `clut_kept` finds the palette by its blocks' hashes,
`cluthash`, and the buffer's copy waits, `clutlazy`), and the recorder's hook `on_clut` (the conversion copied out of
its kept slot, `pal_get` by the conversion's id, the `clutskip` / `clutbound` tests, the `r_clut` op). Its payload then
makes a new state op (the TEX0 moved) and a texture lookup (a hinted stamp hit) whose tail copies the CLUT entries
again to check the bound palette.

Leaving the DIRECT out entirely is not exact: the CLUT buffer a later lookup's palette check reads, the recorder's
state (`oc_*`, `a_pslot`, `lt_*`, the palette cycle's and repeats' keys) and the caches' use marks would all have to be
replayed (the same wall as `w_grec`'s replay, above). Validating the packet costs about what parsing three qwords
does, so a GIF skip is not worth it either. Two exact cuts are:

- **`clutpeek=1`** (pipes.c, gsmem.c `kh1_gsmem_clut_peek`; host `KH1_HOST_CLUTPEEK`; 1 the default, 0 off, 2 the check
  mode): a CLUT load, and a lookup's bound-palette check, ask gsmem.c for its kept answer without the 1 KiB copy; when
  the conversion's id names a palette slot that still holds it (`pal_known`), that slot is the answer, as `pal_get` /
  the bound check would give it. The `clutpeek=` line counts them and the check mode's differences.
- **`tmsmp=1`** (pipes.c, texcache.c; host `KH1_HOST_TMSMP`; 1 the default, 0 every one timed): the CLUT loads' and
  lookups' always-on timers read the clock for 1 in 8 and count it x8. A clock read is ~0.68 us on the Vita
  (docs/gpu-thread-0.0.140.md); a lookup took ~8 (prim_state's, tex_lookup's three, texcache.c's paths), a load ~3:
  on the island (~8,000 lookups and ~11,400 loads a window) ~60 ms a window of the worker. The counts stay exact.

Host, the island (`di_jump.txt`, 7,000 frames, `GSQ_CHECK=50`): `clutpeek=0`, `1` and `2` give the same 140 digests as
before the change. `clutpeek=1`: 159,220 CLUT loads and 77,833 lookups' palette checks answered by the known slot with
no copy; `clutpeek=2`: 237,053 compared, 0 different.

### On the Vita (0.0.242, `clutpeek=1 tmsmp=1`, 2026-12-02)

Destiny Islands 1:0 (53 windows, through the heavy spot at -1450, -470, -2570) and Wonderland 4:3 / 4:4, against
0.0.240 (the island) and 0.0.241 (Wonderland), `tools/vita/gsops.py` and the `w_nmap's parts` line:

| | build | a map DIRECT | its payload | `w_nmap` ms a window |
|---|---|---|---|---|
| island 1:0 | 0.0.240 | ~19 us | ~26 us | 234 (~4,200 DIRECTs) |
| island 1:0 | 0.0.242 | ~13 us | ~21 us | 177 (~5,400 DIRECTs) |
| Wonderland 4:4 | 0.0.241 | ~22 us | ~46 us | 142 |
| Wonderland 4:4 | 0.0.242 | ~17 us | ~23 us | 88 |

- `clutpeek=1` on the island: ~7,600 CLUT loads and ~4,600 palette checks a window answered with no copy (4:4:
  ~6,850 and ~2,500). No picture fault reported.
- At the island's rates of 0.0.240, 0.0.242's DIRECTs would have cost ~240 ms; they cost ~183: ~55 ms a window.
- The heavy spot: 46-54 pictures a window, the game ~1,550 ms and the GPU thread ~1,750 (as on 0.0.240); the worker
  waits ~470 ms a window for the GPU thread. There the worker is not the limit: the GPU thread is, and its recording
  is what retiring the worker would let move to core 1.
- `kbnote`'s pass-over of blocks already noted does nothing on the Vita: ~48 of ~40,000 notes a window (the note
  stands for another slot). The take's copy is its pages: 75 ms a window for ~1,450 pages on the island (54 for
  ~1,400 in 4:4); its kept-block walk is 15 ms.
- The worker's work on the island is still ~870 ms a window (`w_grec` 187, the frame op 179 without its waits,
  `w_nmap` 177, `w_native_dir` 109, `w_ppp_ref` 57, `w_objtex` 49): `gsworker=2` would still fill the game thread.

## The frame copy by blocks (`snapblk=1`, 2026-12-02)

The 0.0.242 island log: the takes copied ~1,450 pages a window (~12 MiB, 75 ms of the worker), while the GPU thread
read from the copy a few dozen blocks a window (`gsreadsrc` line: 0-1,700 blocks, most windows under 60). Its target
uploads (~4,000 a window) go by the blocks' ids (`upstamp`: ~90,000 ids taken at the frame copies, the uploads left
out by an id they already hold), and the pages are those uploads' (`snap_want` stays set once a page is wanted: 400
pages). A page is dirtied by any store, even of the same bytes (`TOUCHED`, a kept block of the same hash), and copied
whole.

gsmem.c `snapblk=1` (host `KH1_HOST_SNAPBLK`; 1 the default, 0 whole pages, 2 the check mode): each of the two copies
keeps, per block, the id (`blk_id`) of the bytes it holds; a take copies a page's block only when its id moved since
that copy got it. The ids are upstamp's (the same three words: the same 256 bytes, which `idchk` checks), so a block
left out holds the bytes it would have been given. A block waiting in a source or as a kept block (GS memory's bytes
there are not its own; the copy notes it) is copied as before and its id forgotten, and so is a block a reader decoded
into the copy (`snp_put`) or a kept block's note copied in at the pool's reset (`kbn_flush`). Check mode compares each
block left out with GS memory and copies it when they differ. The watchdog's `snapblk=` line counts the blocks copied
and left; `frameparts=1`'s "the take's copy: N ms its pages" is the take's time.

Host: the island route (`di_jump.txt`) takes no frame copy on the host (0 pages), so its digests say nothing here.
`snapoff_test` (random pixel stores over 16 pages, one copy and two, every wanted page compared with GS memory at the
take) passes with `snapblk` 1, 2 and 0. With 2, 376,779 blocks were left and compared, 0 different (61,066 copied,
737,398 left in all). A gsmem.c whose take skips a block on a held id without comparing it (the selftest's
`snapblk-ignores-id` mutant) fails it (13,621 different). `gsfast_test` passes. What the Vita gains is its
`frameparts=1` "the take's copy: N ms its pages" against 0.0.242's 75 ms a window on the island (54 in 4:4), and the
`snapblk=` line's blocks copied and left.

### On the Vita (0.0.243) and the waiting blocks (0.0.244)

The 0.0.243 island (1:0, 136 windows): 29.4 fps. The worker's work went from ~870 to ~742 ms a window, and its frame
op without waits from 179 to 108 ms. The take's pages, though, were still 75 ms for ~1,480 pages: `snapblk=1` copied
~40,400 blocks a window and left only ~7,000 by their id. The upstamp line says why. All the ids at the frame copies
are content hashes (~94,000), and no target upload was left out by its id. The images (~10.7 MB a window, 720
pieces) are bound to their sources (`texsrc`), and the take notes them (~53,600 notes). Their blocks are the ones
copied: GS memory's bytes there are not theirs, and every reader decodes the note over them first (`SNP_BLOCK`,
`snp_rect`, `snap_src32` / `src_block`).

0.0.244: a waiting block (in a source or as a kept block) is no longer copied, since the take notes every waiting
block of a page it takes. In check mode it is copied, and the take counts each one left with no note.
`gsfast_test` (texsrc uploads read back from the copy): PASS with `snapblk` 0, 1 and 2. With 1, 7,311 waiting
blocks were not copied; with 2, 0 waiting with no note and 202,746 compared with 0 different. The `snapblk=` line now
also counts the waiting blocks left to their note.

## 0.0.244: the override and IPA-RA (a crash entering Destiny Islands, 2026-12-02)

0.0.244 stopped with a data abort on the game thread when the island loaded (psp2core, `tools/vita/psp2dmp_threads.py
--code-off 0x6c000`):
- The fault: `func_00104eb0` (mapdata.c) read triangle `0x02B230AC`, far past the table. That index is a clock value
  (~45 s in us).
- The stack: the field camera (`func_00178468`) → `func_001191c8.constprop.1` (mapcoll.c) → `func_00119128` →
  `func_00104eb0`.
- In `func_001191c8` the face id sits in `r0` for `func_00115940(id)`, and the call `func_00119128(id, ...)` after it
  does not load `r0` again. gcc's IPA-RA (on at -O2 / -O3) knew that the game's own `func_00115940`, in the same file,
  leaves `r0` alone.
- `tools/vita/build.py` makes that name weak after the compile, so host/ovr's form takes the call. With `neonprof=1`
  (config, the profile the renderer B track asked for), that form's timed path (`OVR_DISPATCH`) returns with
  `r0 = kh1_ovr_now_us()`.

The same can happen with any override that uses a caller-saved register (r0-r3, r12, d0-d7, d16-d31) its game form
does not: a NEON form, a profiled path. Since then `tools/vita/build.py` (`noipa`) compiles each game file that
defines a function of the override table with `-fno-ipa-ra`. That is 12 files, one of them a draft: vu0.c,
mapcoll.c, mdlgs.nostrict.c, mdldraw.nostrict.c, motion.nostrict.c, pppsys.c, pppsys.nostrict.c, pppapi.c,
script_vm.c, gspkt.nostrict_nofill.c, voice.nofill.c, and the draft of `func_001636d0`. Calls from other files were
never at risk: the game is not built with LTO.

### On the Vita (0.0.245: snapblk with the waiting blocks, natrb-1/2, natppp-1/2, `-fno-ipa-ra`)

Destiny Islands 1:0 (91 windows of exploring and fights): 29.6 fps; game 1,415, worker 778 and GPU thread 1,386 ms a
window. `snapblk=1`: ~6,400 blocks a window left by their id and ~34,600 waiting blocks left to their note. The frame
op without its waits fell from 108 (0.0.243) to 39 ms, and the take's copies from 95 to 38 ms. The worker now waits
~324 ms a window for the GPU thread, so on the island the GPU thread is the limit. `pppnat=1`: 291,919 native
packets built and drawn, 0 refused. `rbtex=1`: 258,056 texture sends taken at the call. `rbop=1`: 0 parts, with the
cause left to the renderer B track. Wonderland (kh1.log): a player NaN at frame 11,737 in 4:8 made the picture black.
This is the 0.0.237 case of docs/black-after-scenes.md, which predates these changes.

### 0.0.246: `rbop` on the Vita cost the GPU thread (2026-12-03)

0.0.246 added natrb-3, which made `rbop` take effect on the Vita for the first time: 4,821 parts a window put as one
op. At the island's horizon, (-1550, -472, -2540), 0.0.246 drew 47-50 pictures a window against 55-60 for 0.0.245 at
the same spot, run again right after. The GPU thread is the limit, and its cost per picture went from ~29.5 to
~36 ms. Per heavy window, 0.0.245 → 0.0.246:

- the native draws' joins: 153 → 434 ms;
- `native ops on the gpu thread … other`: 479 → 724 ms;
- the native-draw recording op: 42 → 67 us a call;
- the vertex copy: 21 → 63 ms;
- the worker's wait for the recording: 863 → 1,118 ms.

One op a part breaks the GPU thread's joining of renderer B's draws. `rbop` now defaults to 0 (dmawalk.c), and the
Vita config has `rbop=0` until renderer B's track fixes it.

## The map's ops straight to the recorder (`natrec=1`, 2026-12-09)

Step 1 of retiring the GS worker (native-status.md "Order"): `w_nmap`'s groups, payloads and PATH1 marks go to the
recorder with no GS register or GS memory model state written per group. The DMA/VIF1 walk and the VU1 model stay as
the fallback, and a group that cannot take the new path takes the old one.

### What each piece of `w_nmap` still needed from the GS model (natra-nmap2's state, read against the code)

| need | written by (old path) | read by | natrec |
| --- | --- | --- | --- |
| `TEX0_2`, `CLAMP_2` | `rac_fast` → `kh1_gs_nm_tex2` (`set()` twice; `g_tex0` with the CLUT load held, so a no-op) | the recorder's `prim_state` (the state op's words, the texture lookup's key); the draw record's key; the digest's register file; whatever op comes next | kept in shadows (`nr_ctx`); the recorder reads them through `kh1_gs_nr_view`; written into the register file once, when the op ends |
| `PRIM` (a payload's PRE) | `kh1_gs_write(0x00)` | the same, plus `gs_prim()` | a shadow (`nr_prim`), settled at the same time |
| `kh1_gs_gen` | `set()`, at each change of value | the recorder's change tests (`dir_gen`, `last_gen`: a new state op and a lookup) | moved exactly as `set()` would move it, so the recorder makes the same ops |
| the draw record (`cur`, `gs_find`) | `kh1_gs_native_sum_nm` | the frame's draw list (`kh1_gs_draws`: the TRACE=5 list, `lost` in the digest), later draws with the same key | kept as before from the material (natra-nmap2), with the shadows as the key's registers; `cur` / `relook` are left exactly as `set()` leaves them |
| the texture lookup | the recorder (`tex_lookup`, `nm_stamp`) | — | unchanged: it is the recorder's own work, keyed by the shadow `TEX0` |
| the CLUT binding | raclut (`kh1_pipes_ra_clut`; loads owed to `rac_sync`) | — | unchanged (it was already owed) |
| PATH1 marks | `kh1_gs_path1` / `_n`: `KH1GsState.path1` and a draw into context 2's targets | the digest (`path1`, GS memory's target counts) | counted; added once when the op ends |
| the draws' GS memory marks | `kh1_gsmem_draw_n` | GS memory's target counts (digest and statistics); a draw's first marking of a target (pages drawn), read by later texture lookups | owed only while the draw would just count (`kh1_gsmem_draw_memo`: the same registers as the last draw, no upload since). Otherwise the owed counts are added first and the draw is made as before, in the same order |

Only map records run inside `w_nmap`, and they write nothing but `TEX0_2`, `CLAMP_2` and `PRIM`, so the view
(context 2 as the register file holds it, with the shadows' `TEX0` / `CLAMP`) is what the register file would hold.
Settlement (`kh1_gs_nr_end`) happens when the op ends, and also before any record inside it that goes the GS way: a
DIRECT with no fast material (new material, changed words, `TEXA`, CLUT pages), a payload with no one-PRIM summary, or
a payload with no material. The marks before the op's first fast group still go the old way.

Code: `host/null/gsregs_nmap.h` (`kh1_gs_nr_*`, the check mode `kh1_gs_nrc_*`), `gsnmap.h`, `dmawalk.c` (`rac_fast`,
`nat_one`, `w_nmap`), `gsmem.c` (`kh1_gsmem_draw_memo`, `kh1_gsmem_draw_count`), `pipes.c` (`prim_state` reads
`kh1_gs_nr_view`). Config `natrec=` (0 the old path, 1 the default, 2 the check mode: the old path runs, and the
shadows, the recorder's view of context 2, `PRMODE` / `TEXA`, the generation and the marks' count are compared with the
model after every write and at the op's end); host `KH1_HOST_NATREC`. Needs `nmat` (the payloads' draw record comes
from the material). The Vita prints a line every window:

    kh1-vita: natrec=1: straight to the recorder: map groups N, payloads N, PATH1 marks N (settles N; draws counted N,
    marked N); through the GS model: map DIRECTs N, map payloads N, map PATH1 marks N, other payloads N; check mode:
    N compared, N differ

"draws counted" and "marked" are GS memory's target draw counts (triangles, as `kh1_gsmem_draw_n` counts them) owed
and made live. "other payloads" are `w_native_dir`'s and the other ops' `nat_one` payloads, all through the model.

### Host, the island (`tests/host/pads/di_jump.txt`, 7,000 frames, `KH1_HOST_GSQ_CHECK=50`)

- `natrec=0`, `1` and `2`: the 140 `gsq digest` lines are identical. With the new `KH1_HOST_GSQDRAWS=1` (host/null/main.c,
  gsregs.c `kh1_gs_dhash`: every send's draw records hashed when they are cleared, which the digest does not hold), the
  140 `gsq draws` lines are identical too (285,297 records). `tests/port_selftest.sh`: PASS.
- `natrec=1`: 49,724 map groups, 49,724 payloads and 468,339 PATH1 marks went straight to the recorder, with 2,920
  settlements (2,821 `w_nmap` ops). The draws' GS memory marks were all owed: 15.5 M draw counts, 0 drawn live. Through
  the GS model inside `w_nmap`: 75 DIRECTs (new materials), their 75 payloads, and 7,483 marks that came before an
  op's first fast group. Outside it: 72,143 other payloads (`w_native_dir` and the others).
- `natrec=2`: 102,368 compared (each write's shadows, view, `PRMODE` / `TEXA` and generation, and each op's marks
  count), 0 differ.
- Across builds: a build of main and this one differ in 2 of the 140 digests (frames 4,900 and 4,950, memory only),
  and they do so with `natrec=0` too. `KH1_HOST_GSQDUMP=4900` shows 20 words at x 1-13, y 930-939 (CT32 rows of 1,024).
  They hold host addresses of game data (`D_00370200` + n), which an upload carries into GS memory. Any change that
  moves the host's data segment moves them (here by 0x1000), so this predates natrec. Compare digests within one build.

What it costs, `KH1_HOST_OPSPLIT=1000:6900` (the GS worker's ms by op over 5,900 frames, about 49 windows of 2 s),
`natrec=0` and `=1` run side by side, three pairs (the host is emulated amd64, so this is a guide only):

| pair | `w_nmap` 0 → 1 | `w_native_dir` 0 → 1 | all worker ops 0 → 1 |
| --- | --- | --- | --- |
| 1 | 1,881 → 1,930 | 2,065 → 2,086 | 48,121 → 48,139 |
| 2 | 2,034 → 2,064 | 2,234 → 2,367 | 48,705 → 49,330 |
| 3 | 1,763 → 1,673 | 2,081 → 2,083 | 46,287 → 47,094 |
| mean, ms a window | 38.5 → 38.4 | 43.2 → 44.3 | |

On the host, `w_nmap` costs the same with natrec as without: the difference is under the noise (`w_native_dir`,
which natrec does not touch, varies as much). `KH1_HOST_NDTIME=1` on the old path (1 payload in 4, x4, all `nat_one`
payloads, 7,000 frames) shows why: of 5,970 ms, the GS model's part is 546 (the PRIM write 105, the draw record 306,
GS memory's targets 135), and the recorder's is 4,875 (an open op ended 249, the state 1,821 with its 285 ms of new
state ops and 906 ms of texture lookups, the op put 2,805). natra-nmap2 had already taken most of the record's
part for the map. What natrec adds is the cut itself: inside `w_nmap`, the GS model's state now comes from the
material and is settled once per op. The worker's work there is now the recorder's. This is the precondition for
the later steps (running these ops anywhere other than the worker, the frame copy, `gsworker=2`). On the Vita, the
`natrec=` line counts the same items. The `w_nmap's parts` line measures the time.

### What is left (not done here)

- **`w_native_dir`** (renderer B, natobj, P13, the walked-to-native payloads). Its draw state comes from registers
  that the GIF senders (`w_send`, `w_objtex`, gspkt; B textures `func_0015ff78` / `func_0015f388`) write as A+D words
  through the model, and its `gs_find` keys on those. No material holds them. This waits for step 3 (the GIF senders
  recorded from their builders), when the state comes from the builder rather than the register file.
- **`w_path1` / `w_path1n`** outside the map: marks are held and handed over with the next op (`natgsdirect`); each one
  is a counter plus GS memory's draw count, already memoised (`kh1_gsmem_draw`'s `dl_*`). Owing them across ops would
  need the next op's registers to be known.
- **The draw record per map payload** (`gs_native_nm`) is still kept, because the frame's draw list (the
  `gsq draws` hash, `lost` in the digest, later draws with the same key) reads it. A list kept per material and frame
  could leave it out.
- **Groups whose DIRECT goes the GS way.** On the island these are only new materials (75). In Deep Jungle, the
  0.0.265 and 0.0.266 logs show raclut failing its "CLUT pages" test on almost every group in 5:0, 5:1, 5:2, 5:11 and
  5:12: in 5:11, 15,246 fast against 406,932 failed, and each failure learns the material again. There `w_nmap` stays
  the GS way (CLUT load, register writes, a material learned per group), and natrec covers nothing. The CLUT's pages
  move every frame (palette animation uploads, or drawn bits from the texanim sprites), so a key by the CLUT's content
  (`clut_kept`'s hash) would be needed rather than the pages' stamp.
- **The recorder's own cost** is the largest part of `w_nmap`: the op put (`kh1_recq_put`) and the state ops. That
  work stays wherever the ops run.

## natrec on the Vita (0.3.1), step 1's leftovers and step 2's readers (2026-12-09, measuring)

0.3.1 (natrec-1) on the Vita: the picture is right. Destiny Islands 1:0 went from 55 to 58 pictures a window
(0.0.263 → 0.3.1), and Deep Jungle 5:5 from 56 to 58. Coverage per room (`natrec=` line, summed): 1:0 166,299 groups
straight, 124 through the model; 5:14 843,269 / 188; 5:5 286,863 / 53. raclut's "CLUT pages" failures in Deep
Jungle (0.0.265-0.0.266) are gone in 0.3.1 (5:12: 1 in 42 windows), so those rooms are covered too. The GPU thread
(~1,410 ms a window) is now the busiest thread. The GS worker does ~780-810 ms.

A one-off: one window of `kh1.log.1` has `w_nmap` at 2,958 ms in 75 calls (35 pictures). Its texture lookups decoded
2.4 M texels (`texture lookups' parts: ... 914 the cache's get`, 484 ms of decodes, 283 of raw words): new map
textures after a load, decoded on the worker inside the map's lookups. It is not natrec's work.

### (a) What is left of step 1 in `w_nmap` is not worth a cut

5:5, a window: `w_nmap` 274 ms in 172 ops. Its parts are the DIRECT words 41 ms and the payloads 143 ms, 95 of them
lookups. Map lookups take the material's page answer 7,728 times a window. All texture lookups: 11,443 a window,
199 ms. That breaks down into the pages' stamp 24 ms, the cache's get 109 ms (hinted stamp hits 10, stamp scan 22,
versions 12, signatures 12, raw 9, decodes 14), and the palette check plus the `r_texture` op ~66 ms. The hinted hit
is a hash and five compares, ~2 us. A material holding its cache slot could leave out only that, plus some of the
stamp scan: under ~15 ms a window, below what a 2 s window's noise shows. The rest is the recorder's (the op put, the
palette). The per-payload draw record is the same case: a probe after each frame's clear, already from the
material's kept key. Not done.

### (b) What the GPU thread still reads of GS memory (0.3.1, a window, gameplay rooms)

| room | frame copy: pages taken | copy on the worker (ms) | copy read (blocks) | GS blocks read: into targets / loose | from sources | target blocks drawn from kept copies (`pendkeep`) | uploads into targets' pages |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1:0 | 1,556 | 38 | 2,419 | 1,708 / 141 | 147 | 55,982 | 4,067 |
| 5:5 | 1,512 | 37 | 704 | 124 / 119 | 14 | 43,698 | 4,140 |
| 5:14 | 1,448 | 29 | 769 | 19 / 70 | 0 | 51,658 | 3,745 |
| 5:12 | 1,446 | 32 | 1,338 | 106 / 800 | 1 | 51,513 | 3,728 |

- `snapoff=1` already copies only the pages a reader can read. What keeps ~1,450-1,550 pages a window wanted is the
  uploads into targets' pages (~3,700-4,100 a window, the slot-capture and off-screen targets). Their blocks are
  drawn on the GPU from kept copies (`pendkeep`, ~44,000-56,000 blocks) with no CPU write. The frame copy still gives
  them their ids (`upstamp`'s hashes are taken at the copy) and the few blocks read whole.
- The blocks really read from the copy are 89-1,850 a window. Sources answer 0-147 of them (`gsreadsrc`), and
  `pendsrc` answers none (whole CT32 blocks only).
- Ceiling of step 2 on these numbers: the copy's 29-38 ms a window on the worker, plus the GPU thread's `target
  upload` op (24-40 ms) and `pendkeep`'s quads (~62 ms in 1:0). The worker is not the limit now (the GPU thread is),
  so dropping the frame copy frees about 2 % of the worker and less of the GPU thread.
- Dropping the copy needs: (1) the target uploads' block ids from the upload's source at the upload, not from the
  copy; (2) the read blocks of uploads into targets (1:0: ~1,700) and the loose textures (5:12: ~800) from their
  sources, whose binding (`texsrc`, `snapsrc`) does not cover them today; (3) `pendkeep` / `upstamp` keyed by those
  ids. Each one needs a Vita (or gxmcheck) measurement of which sender the blocks come from first. The host run has no
  GPU thread readers.

## Who writes the blocks still read (`gsprov=1`, 2026-12-09, profiling)

Step 2 binds the blocks the GPU thread still reads to the source they come from. First it needs to know which game
code sends them. `gsprov=1` (config, 0 the default; host `KH1_HOST_GSPROV=1`) keeps, per GS memory block, its last
writer: the GS worker op that ran the store (`gsqueue.c` `q_run`), the sender of the block that op ran (`dmawalk.c`
`kh1_dma_prov_who`: the running `w_block`'s sender, the `PlatDmaSend` / `kh1_dma_gif_direct` return address;
for the uploads, `w_load` / `w_load_gen` / `w_load_big`, the code that called `PlatGsExecLoadImage`, carried in the
op), and the kind of store:

| store | where | what |
| --- | --- | --- |
| 0 changed bytes | `STORED` | a store that changed bytes: local copies, IMAGE pixels, the other writers of `vm` |
| 1 pixel store | `st32_was` | a draw's or a pixel's word |
| 2 source binding | `sb_bind` | an upload bound to its source (`texsrc`), its bytes not yet in `vm` |
| 3 upload | `band_mark` | an upload's block, the same bytes again included |

The writer is 1 + a slot in a 128-slot table (`kh1_gsmem_prov_key`); the last slot takes the rest. `blk_id` puts it
in the frame copy's fourth id word (`kh1_gsmem_snap_id[b][3]`, unused before). The GPU thread's readers count the
blocks they still read from the copy by it: `pend_write`'s and `gs_read_block`'s (uploads into targets) and
`gs_read_rect`'s (loose textures). The watchdog prints the eight largest per reader under the `gsreadsrc=` line:

    kh1-vita: gsprov=1: uploads into targets: 1708 blocks read from the copy, by last writer (37 writers known):
    kh1-vita: gsprov=1:      1210 blocks: op 8111xxxx sender 81yyyyyy store 3 (upload)

`op` and `sender` are code addresses: name them with `tools/vita/gsops.py` (log address = ELF address + the
`image: code` offset + 1). Sender `ffffffff` is no address: it is the shared last slot of the sender census
(`dmawalk.h` `KH1_DMA_SENDER_REST`, 24 slots on the Vita, 96 on the host), which takes every sender that finds the other
slots taken, so the row belongs to no one function (#504). The `gs senders` and `walk senders` lines print it as
"the rest" (#508). A block kept by `snapblk` keeps the writer of its last take. Nothing else reads the
writer: the stores and the copy are the same as with 0 (host: 140/140 digests the same, `gsprov` 0 against 1, one
build).

The host has no frame copy and no GPU thread, so its `gsprov=` line counts GS memory's blocks at the end of the run by
last writer instead. On the island route (7,000 frames), 53 writers were known. The largest:

| blocks | op | sender | store |
| --- | --- | --- | --- |
| 5,168 | (never written) | | |
| 3,807 | `w_load_big` | `func_00100e08` (src/game/roombg.c) | upload |
| 2,560 | `w_load_big` | `func_00100ef8` (roombg.c) | pixel store |
| 2,575 | `w_load_big` | `func_00109f88` (src/screen/capture.c, two calls) | pixel store |
| 935 | `w_load_big` | `func_0010c4b0` (src/text/fldtext.c) | changed bytes |
| 495 | `w_load_gen` | `func_0010b030` (src/gfx/objwin.c) | pixel store |

These are the blocks in GS memory, not the ones read. Which of them the GPU thread still reads is the Vita's to say.

### What 0.3.2 named (Traverse Town and Agrabah, `gsprov=1`; tools/vita/gsprov.py)

| room | uploads into targets: blocks read a window | the largest writers | loose textures: blocks read a window | the largest writers |
| --- | --- | --- | --- | --- |
| 3:24 | 1,573 | the PPP texture reloads (`w_load_gen`: `func_00180b40` 854, `func_00180ab8` 496) | 3,264 | the field text's font (`w_load_big`: `func_0010c4b0` 2,839) |
| 3:0 | 530 | `func_00180b40` 264, `func_00101048` pixel stores 135 | 562 | `func_0010c4b0` 160 |
| 8:3 | 8 | | 583 | `func_0010c4b0` 303, `func_00109e20` / `func_00109cd0` pixel stores 164 |

"Writer not known" is 43-120 blocks a window.

## Reads answered from notes in any PSM (`srcany=1`, 2026-12-10)

`func_0010c4b0` (src/text/fldtext.c) uploads the field text's font as CT32 256x256 at block 0x3600 (row length 4).
Its draws read the same 256 KiB as T4 512x512 (TEX0 `0x2000000665423600`, row length 8). `kh1_gsmem_snap_src_rect`
answered a loose texture only when every block's note was in the PSM it is read in. So these reads, the largest
reader left (2,839 of 3,264 blocks a window in 3:24), went to the frame copy.

`srcany=1` (config, the default; 0 as before; host `KH1_HOST_SRCANY`) answers a rectangle whose blocks are all noted
in another PSM, or that does not start at a block's corner (`gsmem.c` `src_rect_any`):

- Each block's 256 bytes are decoded from its note, as `snp_put` would leave them in the copy (`snp_decode`: a source's
  rows in its PSM, or a kept block's raw bytes).
- The texels are taken from those bytes by their place in the block, which depends on the PSM alone (`ib_tab`, built
  once a PSM from `kh1_gsmem_addr`). T4, T8 and CT32 have their own loops; the other PSMs go through `at_in`.
- Z formats are left to the copy.

The check mode is `gsreadsrc=2`: every rectangle answered from notes is also read from the copy and compared (the
`gsreadsrc=` line's "differ"). The watchdog's `srcany=` line counts the rectangles and blocks answered, and the
rectangles that still went to the copy because one of their blocks had no note (a page copied whole: its bytes are in
the copy, not noted).

Host: `tests/host/gsfast_test.c` now also reads each copy's blocks in another PSM (CT32, T8, T4, CT16; any corner, 1-64
texels a side) and compares with the copy. 14 rectangles a run, 0 differ, in the plain, `lz` and `id` runs. A copy of
`gsmem.c` with the texel's place off by one gives 14 of 14 differ. The host has no GPU thread readers, so how much of
the 2,839 blocks `srcany` answers is the Vita's to say: the notes cover a block only while it waits (a source's
binding, or a kept block not yet copied into GS memory) when the copy is taken.

### Next: the PPP reloads (uploads into targets)

The largest readers of uploads into targets are the PPP effects' reloads, small loads (`w_load_gen`) from the game's
PPP data in EE memory, every frame:

- `func_00180b40` (src/ppp/pppsys.c): the effects' CLUTs, 16x16 or 8x2 CT32 at block 0x3D40 and on.
- `func_00180ab8`: their textures.

Small loads are never bound to a source (`w_load_big` passes its tag only for `ldsrc`'s own copies), so their blocks
are stored into GS memory (store 3, "upload") and the GPU thread reads them from the copy. Binding them to the PPP
data, or to their kept copy, needs that buffer to stay as it is while the binding waits. The kept small copies are
written again in place.

## The small loads bound to their own copies (`smlsrc=1`, 2026-12-10)

`smlsrc=1` (config, the default; host `KH1_HOST_SMLSRC`) gives the small loads (`ldgen`'s kept copies, `w_load_gen`)
`ldsrc`'s rule: a kept copy is never written again once an op may have bound to it (`gsimage.c` `copy_drop`):

- New bytes go into a new buffer. The old one goes to the worker in order (`w_big_drop`: its waiting blocks stored, the
  buffer freed after the next frame copy).
- A copy evicted for the 8 MiB budget goes the same way. Its bytes leave the budget at once; the buffer is freed after
  the take.
- `w_load_gen` passes its generation as the tag, so `load_image` binds the upload to the copy (`texsrc=1`,
  `kh1_gsmem_image_src`) when `sb_ok` allows it: whole blocks, a PSM `band_*` stores, a word-aligned source. The PPP
  CLUTs of 16x16 qualify; the 8x2 ones do not, and are stored as before.
- The blocks then wait in their binding. The frame copy notes them, and the GPU thread's readers decode them from the
  copy (`pendsrc` for whole CT32 blocks into targets, `gsreadsrc` / `srcany` for the rest).
- The list of buffers waiting for a take to be freed (`snp_free`) was 64 long, and freed the oldest when full. The small
  loads give up a few copies a frame and more at a load, so it now grows.

`ldsrc` (the large loads) stayed 0 here (the default is 1 since 2026-12-15). It was turned off in 0.0.984 because the frame copy then stored the bound blocks every
frame for the GPU thread's target uploads. Since then the take notes waiting blocks (`snapsrc`), and the readers decode
them (`pendsrc`, `gsreadsrc`, `srcany`).

`smlsrc=2` is the check mode: each own copy's hash is taken when its bytes are copied in, and compared when the copy is
found the same again and when it is given up (the `smlsrc=` line's "differ"). `gsreadsrc=2` and `pendsrc=2` check the
readers' answers from the notes. 0: the copies are written again in place and the loads stored, as before.

The watchdog's `smlsrc=` line, under `ldgen=`: small loads bound to their own copy, own copies given up, the check.

Host, the island (7,000 frames, one build): 112,469 small loads, 97,889 of them bound to their own copy. `smlsrc` 0, 1
and 2 give 140/140 the same digests, as does 1 with `KH1_HOST_GPUQ=1`. The check compared 112,273 copies found the same,
0 differ. The route gives up no copy (196 new bytes, 256 slots), so a build with an 8-slot table
(`-DSML_KEPT=8`) gives one up at nearly every load: 112,461 given up and checked, 0 differ, digests the same as
`smlsrc=0` in that build.

## 0.3.3 (`srcany=1`) on the Vita, and `srcany` for rectangles noted in part (natrec-5)

0.3.3 (Agrabah 8:7, Traverse Town 3:7, 3:0, 3:1, 3:17, 3:24, 3:10): no visual problem. Means a window:

| room | GS blocks read: all / into targets / loose / from sources | `srcany` answered |
| --- | --- | --- |
| 3:24 | 1,343 / 1,128 / 214 / 210 (0.3.2: 4,222 / 1,375 / 2,847 / 305) | 0 |
| 3:17 | 8,252 / 142 / 8,110 / 329 | 291 blocks; 65 rectangles to the copy |
| 3:0 | 4,711 / 4,486 / 226 / 154 (0.3.2: 1,093 / 530 / 562 / 7) | 0 |

- The fall of 3:24's loose reads is the play's. In these windows the field text was not drawn (loose textures 0 in
  most windows), so `func_0010c4b0`'s font was never read. `srcany` did not answer it.
- 3:17's loose textures are noted in part. 76-104 rectangles a window went to the copy because one block of theirs
  had no note, while the readers decoded 6,500-12,000 notes into the copy for them ("decoded by readers").
- 3:0's 4,486 blocks into targets are this run's play (0.3.2 had 530). Their writers need `gsprov=1`.

`srcany` now takes a rectangle with some blocks noted and some not: the noted blocks from their notes, the others from
the copy (`kh1_gsmem_snap_read_block`). Only those count as the copy's reads (`gsreadsrc=`'s "loose textures"), and
with `gsprov=1` they are counted by their last writer. A rectangle with no block noted is read from the copy as before.
The `srcany=` line now reads: rectangles answered, blocks from notes, blocks from the copy, rectangles with no block
noted. Host: `gsfast_test` answers 24 rectangles a run in another PSM (14 before), 0 differ.

## 0.3.4 (`smlsrc=1`), and the frame copy's wanted pages by frame (`snapage=1`, natrec-6)

0.3.4 (Traverse Town 3:10, 3:0, 3:1, 3:24; Agrabah 8:10, 8:7, 8:2, 8:5, 8:3, 8:18): no visual problem. `smlsrc` binds
~1,700-3,100 small loads a window. The blocks answered from sources went up in Traverse Town (3:24: 1,222 a window,
0.3.2: 297), and the reads into targets fell where the PPP effects run.

What the frame copy still costs, from 0.3.4's lines in Agrabah 8:5 (a window):

- `snapoff=`: 1,149 pages taken, 0 left out, 504 pages wanted, the copy read 182-190 times.
- `snapblk=`: the takes copied 22-100 blocks. 5,000-5,200 were left as the copy held them (the same id), and 31,500
  waiting blocks went to their note.
- The worker's frame op: 30-32 ms "the copies for it", against ~1,100-1,190 ms waiting for the GPU thread.

So the copy's bytes are already almost gone (`snapblk`, `snapsrc`, `kbnote`). The pages it "takes" are a walk over each
wanted page's blocks for their ids and notes. What kept that walk at ~1,150-1,550 pages a window is `snap_want`: a page
handed to a reader once stayed wanted for good. After a few minutes of play, 502-504 of the 512 pages were wanted.

`snapage=1` (config, the default; host `KH1_HOST_SNAPAGE`) wants a page only for the frame it was handed in:

- `want_rect` stamps the page with the coming frame op's number (`snap_wtk`). A take wants the pages stamped for it,
  and the pages a reader reached left out (`snap_rd`), which stay wanted for good as before.
- A page not wanted is left out of the take, and copied by the first take that wants it (`snapoff`'s own rules:
  `snap_leftb`, `snap_pend`).
- With two copies (`snap2`), a frame op whose take would copy nothing still takes when a wanted page was left out of
  the copy the readers read now. Without that take they would read the page there.

`snapage=2` is the check mode: a page handed once is wanted for good, as with 0, and the reads of a page the frame's
own set would have left out are counted (the `snapage=` line's "check"). 0: as before.

Host: `tests/host/snapoff_test.c` has a fifth part. Each of 3,000 frames hands the pages its readers read (one page in
four) and reads only those. Every read equals GS memory, none is stale, with one copy and with two, and pages of
earlier frames are left out (2,937 and 4,662). Two more mutants in `port_selftest.sh` must fail it: the take ignoring
the frame's own stamp (`>` for `>=`), and `snap2` not taking for a page left out of the copy read (14 stale reads).

The watchdog's `snapage=` line: takes, pages wanted a take, and the check. Watch `snapoff=`'s "on a page left out" too.
It counts reads that found a page left out (stale bytes, one frame), and must stay 0.

## 0.3.4 with gsprov=1: the readers' writers, and natrec-7

The 0.3.4 run with `gsprov=1` (`logs/0.3.5/kh1.log`, summed by `tools/vita/gsprov.py`) named who last wrote the blocks the
GPU thread read from the frame copy.

### A page's version moves only with its bytes (`snapver=1`)

In 3:1, ~10,800 of 11,100 loose-texture blocks a window were last written by `func_00101048+0x1cf`, a "pixel store".
That is roombg.c's `func_00100ef8`: the room's 256 x 1024 PSMT8H texture at TBP 0. The `loose textures:` lines of those
windows show it was never converted: `loosesame=1` read 10-54 of them a window back equal to their GPU copy (~2.5-14 MiB).

The cause: `st32_was` touches a page (`TOUCHED`: `dirty_pg`) even when the store puts back the bits the word held. The
sprites and pixel stores do that most of the time. The next take copied the page and moved its version (`snap_verb`).
With `snapblk` it copied none of its blocks, since no block id had moved. The loose textures' stamp
(`kh1_gsmem_snap_tex_ver`, gxm.c's too) is the newest version of their pages. So every take that found pages 0-31
touched sent the whole texture back through `gs_read_rect` and `loosesame`'s compare.

`snapver=1` (config, the default; host `KH1_HOST_SNAPVER`) moves a page's version only when `snap_page` copied a block
of it, or the lz loop changed a note. Otherwise the page keeps the version of the bytes it still holds. With `snap2`,
the other copy takes that same version (`snap_pver`). `snapver=2` checks it: each page taken with no block copied is
compared whole with GS memory (its waiting blocks aside), and the line counts the differences. 0: as before.

Host: `snapoff_test` part 5 now stores pixels back with their own bits too. At each read of a page whose version was
read before, it requires the same texels: 7,023 and 6,212 such reads (one copy, two), none different. A mutant that
keeps the version though blocks changed fails it.

### Agrabah's loose textures

8:7, 8:2 and 8:0's writers are capture.c's `func_00109f88`, `func_0010a378`, `func_00109cd0` and `func_00109e20`, plus
pause.c's `func_00102a48`. They load a stored frame back as PSMCT24, 512 x 192 at TBP 0xE00 and 0x1400 (the menu and
pause backgrounds). The texels are new each time: one conversion of each capture (~1 MiB), in the windows where a menu
opens. 8:5 had 10 blocks a window this run. A CT24 upload keeps each word's alpha byte, so its blocks are not a source's
bytes alone, and `sb_ok` does not bind it. Binding them would need a CT24 source kind. That is left for the step that
drops the frame copy, for ~200 blocks a window at most.

### The signatures' CT32 blocks left in their source (`sigct32=1`)

In 3:24 and 3:0, 420-560 blocks a window into targets were "source binding" blocks of pppsys.c's `func_00180ab8` and
`func_00180b40` (the CLUTs, 16 x 16 and 8 x 2 CT32), still read from the copy. The `blocks stored from a source, by
reader` line names why: 2,700-2,900 a window stored for signatures. `srcsig=2` (#291) stores at the take every waiting
block a texture's signature hashed from the memo, because in 0.6.0 the GPU thread paid to decode the notes otherwise.

A CT32 note needs no decoding. `pendsrc` reads its rows straight from the source, and `kh1_gsmem_snap_src_rect` reads a
loose texture's. `sigct32=1` (the default; host `KH1_HOST_SIGCT32`) leaves a CT32 binding's blocks waiting at the take,
noted. 2 stores them as before and counts the ones 1 would leave. 0: as before. The reads from sources are checked by
`pendsrc=2` and `gsreadsrc=2`.

Host: `gsfast_test sig` runs a CT32 64 x 32 binding under `srcsig=2`. With 0, 32 blocks are stored and none read from
the source. With 1, none are stored, 32 are left waiting, and 32 are read from the source with the same words as memory.
A mutant that stores the CT32 blocks too must fail it.

What to watch on the Vita, per window:

- `snapver=`: pages that kept their version. `loose textures: ... read back equal` should fall to ~0 in 3:1 and 3:24.
- `sigct32=`: blocks left in their source. `pendsrc=1: N blocks into targets from their source` should rise by about
  that much, and `gsprov=1: uploads into targets` should lose the `func_00180ab8` / `func_00180b40` lines.

## 0.3.6 on the Vita, and natrec-8

0.3.6 (natrec-6 and natrec-7, `gsprov=1`; rooms 8:7, 3:7, 3:0, 3:1, 3:7):

- `snapver=1` works. `loose textures: ... read back equal` is 0, and the check finds 0 pages differing. 3:1's loose reads
  fell from 5,121 to 206 blocks a window.
- `snapage=1` works. About 192 pages are wanted a take, against ~500 before, and 0 reads fell on a page left out.
- `sigct32=1` left no block: 0 CT32 blocks, and 0 in count mode too. 2,700-2,900 blocks a window were still stored for
  signatures in 3:0, where the uploads into targets read 1,914 blocks a window from the copy: `func_00180ab8` 1,070,
  `func_00180b40` 341, and w_block_ref's `func_00242c08` 258 and `func_00249a48` 171, all "source binding".

### Why `sigct32` matched nothing

`func_00180ab8` loads a PPP texture with the PSM its header names (`PlatGsSetDefLoadImage(&li, dbp, c, d, ...)`: T8 and
T4 here), not CT32. The signature's blocks that `sig_flush` stored were those, and w_block_ref's bound textures. CT32 is
only `func_00180b40`'s CLUTs, and a CLUT is no texture signature's. Those CLUT blocks reach the copy another way, which
the next log names (below). 3:0 also stores ~430 blocks a window for `rects` (`kh1_gsmem_read_rect` on a binding, e.g.
`kh1_gsmem_tex_src_read`'s lookups by a view over several bindings).

### The signatures' blocks left in their source, any PSM (`sigany=1`)

`sigany=1` (the default; host `KH1_HOST_SIGANY`) leaves a signature's T8 / T4 binding's blocks waiting at the take, as
`sigct32` does the CT32 ones. The take notes them. The GPU thread's readers decode them from the source:
`gsreadsrc` (`kh1_gsmem_snap_src_block`) for the uploads into targets, `srcany` for a loose texture's rectangle. Any
other reader of the copy decodes the note into the copy first, as for every note, so what is read is unchanged.

The cost #291 saved moves back to the GPU thread's decode. In 0.6.0, ~2,400 notes a window made its target uploads
~24 ms dearer. Compare the GPU thread's ms in 3:0 with `sigany=0`. 2 stores as before and counts the ones 1 would leave.
0 leaves only `sigct32`'s CT32 ones.

The watchdog line is now `sigct32=1 sigany=1: signature-noted blocks left in their source at the take: CT32 N, T8 N, T4
N, other N (count mode: ...); N blocks stored for signatures`.

Host: `gsfast_test sig` adds a T8 128 x 64 binding under `srcsig=2`. With 0, 32 blocks are stored and none decoded from
the source. With 1, none are stored, 32 T8 blocks are left waiting, and 32 are decoded from their notes with the same
bytes as memory. A mutant that stores the other PSMs' blocks too must fail it. The host's routes (the island and the
First District) make no signature stores (`srcsig=2: 0`): the signatures are the Vita texture cache's.

### Who stored the bound blocks (`gsprov=1`)

A bound block stored from its source (`sb_put`) now keeps its binding's writer, with store kind 16 + the reader that
stored it (`KH1_SBW_*`). `tools/vita/gsprov.py` prints these as `bound, stored: signatures`, `bound, stored: rects`,
`bound, stored: CLUT`, `bound, stored: take` and so on. So the next `gsprov=1` log says why each "source binding" block
read from the copy is there, the w_block_ref ones and `func_00180b40`'s CLUTs included. `gsprov=0` is unchanged.

### 3:7's field-text font ("changed bytes")

The 2,152 "changed bytes" blocks a window in 3:7 are fldtext.c's font: `func_0010c4b0` uploads it as CT32 256 x 256 at
0x3600 (1,024 blocks), and the text is drawn from it as T4 512 x 512. It is about two font uploads a window. The font
is drawn again into EE memory when a new line of text is shown, so the bytes really change. Neither `srcany` nor
`snapver` can spare that read: the texels are new.

What stores it is `w_load_big` with `ldsrc=0`. A large upload is stored into GS memory, so the frame copy copies it
and the loose texture reads it from the copy. With `ldsrc=1` it is bound to its kept copy, the take notes it, and
`srcany` decodes the T4 rectangle from the CT32 note: the same decode on the GPU thread, but no store and no copy.
`ldsrc` stayed 0 by default here, and is 1 since 2026-12-15 (0.0.984's measurement, before `pendsrc` / `gsreadsrc` / `srcany`). An A/B in 3:7 and 3:24
with `ldsrc=1` tells whether it is worth turning on now: the `snapsrc=1 ldsrc=1` line's large uploads bound, and
`gsprov=1: loose textures` losing the `func_0010c4b0` lines.

## The effects' uploads taken back (`srcback=1`, #448)

### Why the small loads bound again

`ldprof=1` (config; host `KH1_HOST_LDPROF`; profiling, off by default) times each part of `w_load_gen` and
`w_big_drop` and counts why a small load is no repeat of its binding. The route is the Darkside fight won on Vita3K
(`tests/host/pads/di8_darkside_win_vita.txt`, `goto=1,8,20`, docs/destiny-islands-profile.md "Room 8"). With
`srcback=0`:

| | frames 3,424-4,500 (9 windows) | the fight's end, 4,500-5,300 (6 windows) |
| --- | --- | --- |
| small loads | 31,456 | 28,980 |
| no repeat: another source reached the rectangle since | 14,536 | 11,865 |
| no repeat: no binding of the source known (new bytes) | 434 | 3,094 |
| no repeat: stored over / stored from the source / sample moved | 3 / 2 / 0 | 23 / 33 / 0 |

So nearly every new binding was the slot's order: A, B, A, each with the bytes it had before.

### The change

`gsmem.c` keeps each binding in a chain by its source's 4 KiB page. An upload that is no repeat looks there for the
earlier binding of the same source, generation and rectangle, and takes it back (`sb_back`):

- The rectangle's blocks become that binding's again. Their versions, stamps, hashes and marks move exactly as a new
  binding moves them, so the texture cache, the signatures and the frame copy see what they saw before.
- What it saves is the source's sample (a word in 64, read cold), the hash memo's lookup, a new slot in the ring and
  the blocks' addresses (the binding's own list). The walk over the blocks stays.
- A kept copy (`ldsrc` / `smlsrc`: a tag that is not 0) is never written while a binding names it, so it is not sampled
  again, for a plain repeat either. Any other source (the native payloads' textures) is sampled as before.
- `kh1_gsmem_src_forget` (`w_big_drop`) finds a given-up copy's bindings by the chains. It walked all 2,048.
- A new binding takes a slot no block waits in and no upload named since the last frame copy but one, when one is
  within 64 places, so the bindings that are taken back every frame are not pushed out of the ring.

The path is every bound upload's, so the native payloads' textures (A, B, A through natfar's slots) are taken back too.

### A repeated binding whose blocks were stored (`srcwait=1`)

With `srcback` alone, batch 112 found more GS memory blocks read by the GPU thread (`gpu.gsreads`) in Traverse Town:
1.2 -> 19.9 a frame. All of the increase was uploads into targets; the loose textures' reads were the same.

- The frame copy notes a block's source only while the block waits in its binding. A block that was stored (a texture's
  signature, a rectangle read on the worker, the binding's age at a take) is read from the copy instead.
- An unchanged upload over such a binding is still a repeat, because the blocks' versions stand. Nothing puts the
  blocks back to wait, so the GPU thread reads them from the copy at every upload from then on.
- `srcback=0` hid this. Its ring of 2,048 bindings came round every few hundred frames, the upload was bound anew and
  its blocks waited again. `srcback` keeps the bindings in use, so the reads never ended.

`srcwait=1` (the default; only with `srcback`) puts a repeated binding's stored blocks back to wait in their source.
GS memory holds the same bytes, so no version, stamp or hash moves. An upload not also sent since the last take but
one stays stored (it would be stored for its age again). While a block waits so, a rectangle or block read on the
worker takes its bytes from GS memory and leaves it waiting (`sb_in`). Without that, the CLUT uploads that the worker
itself reads went back and forth in the day-end cutscene, one store and one page of the take each time. Nearly all of
those stores came from rectangles read in a format `kh1_gsmem_addr` does not know: `lz_rect` then stores every waiting
block. `srcwait=0` leaves the blocks stored. `srcback=2` compares each block put back with GS memory, then and at each
such read. The watchdog's `srcwait=` line has the counts.

Measured on Vita3K, one VPK, one run a side, a frame:

| frames | counter | `srcback=0` | `srcback=1`, `srcwait=0` | `srcback=1`, `srcwait=1` |
| --- | --- | --- | --- | --- |
| Traverse Town, 6,000-6,900 | `gpu.gsreads` | 1.35 | 19.79 | 0.51 |
| | `gs.snap.pages` | 0.162 | 0.048 | 0.067 |
| Traverse Town, 3,600-5,700 | `gpu.gsreads` | 7.46 | 18.98 | 6.55 |
| | `gs.snap.pages` | 1.72 | 1.48 | 1.61 |
| the day-end cutscene, 3,300-7,200 | `gpu.gsreads` | 19.65 | 26.53 (batch 112) | 3.46 |
| | `gs.snap.pages` | 2.39 | 2.35 (batch 112) | 2.37 |
| the Darkside fight, 3,424-4,500 | `gpu.gsreads` | 3.82 | | 0.64 |

(The `srcwait=0` column for Traverse Town is an earlier build of the same change.) The fight keeps its gain with both on:
uploads bound anew 24,859 -> 52, `w_load_gen` 246 ms -> 183. The check mode found 0 differences on Traverse Town and the
fight, and 15 window pictures of the two are byte for byte the same with `srcback` 0 and 1.

`srcback=0` is the path before. `srcback=2` is the check mode: a kept copy's whole hash is compared at each repeat and
each time its binding is taken back, the binding's block list with the upload's addresses, and the chains with the full
walk. The watchdog's `srcback=` line has the bindings made, repeated and taken back, and the check's counts.

### Measured (Vita3K, one VPK, one run a side)

| | `srcback=0` | `srcback=1` |
| --- | --- | --- |
| uploads bound anew, 3,424-4,500 | 24,935 | 52 (24,555 taken back) |
| uploads bound anew, 4,500-5,300 | 22,160 | 2,808 (18,973 taken back; the new bytes are 2,784) |
| `w_load_gen`, 3,424-4,500 | 166 ms, 7.2 % of the worker's ops | 130 ms, 6.5 % |
| `w_load_gen`, 4,500-5,300 | 231 ms, 9.4 % | 186 ms, 9.1 % |
| `w_big_drop`, 4,500-5,300 | 60 ms (2,784 calls) | 1 ms |

By part, with `ldprof=1` (3,424-4,500): binding 66.8 ms -> 35.9, samples 23.5 ms -> 0.2 (they are inside the other
parts), repeat tests 55.6 -> 40.8, the registers and address table 76.5 -> 72.5. Vita3K's times are not the Vita's. The
samples and the 2,048-entry walk are cache misses, which cost more there (`w_big_drop` was 321 us a call on the
console, 21 us here), but only a console pair can say how much: the room 8 fight with and without `srcback=0`.

What is left of `w_load_gen` is mostly the registers and address table (`kh1_gsmem_trxdir`: 2.3 us a load, 4.0 at the
fight's end) and the walk over the blocks.

The check run (`srcback=2 smlsrc=2 srchash=2`) found 0 differences. The Vita3K window pictures at frames 3,500, 3,900,
4,300, 4,700, 4,900, 5,100 and 5,250 are byte for byte the same with `srcback` 0 and 1.

Host (the ARM build, the same fight to frame 5,400): the 108 GS digests (GS state, GS memory and registers every 50
frames) are the same with `srcback` 0 and 1, and so are the 20 picture hashes (every 200 frames from 3,401). At the
time the memory digest at a picture's frame differed between two runs of the same setting with `KH1_HOST_GXM` on; #478
fixed that, and "The host digest's fields" below says what can be compared. `KH1_HOST_SRCBACK=2` found 0 differences in 112,278 checks.

## The transfer's address table (`attab=1`, #477)

`kh1_gsmem_trxdir` keeps each upload rectangle's pixel addresses (`trx_addrs`, `at_key` / `at_pool`): up to 256
rectangles and 1 Mi addresses. When either is full the whole table is started again. `ldprof=1` now counts its look-ups
(the two `ldprof=1: address table` lines: the small loads', every other upload's) and times three parts of `trxdir`.

The Darkside fight won on Vita3K (`di8_darkside_win_vita.txt`, `goto=1,8,20`), `attab=0`, small loads and others together:

| | 3,424-4,500 | the fight's end, 4,500-5,300 |
| --- | --- | --- |
| found | 42,636 | 36,242 |
| not found (addressed again) | 101 | 501 |
| of those, rectangles the table had held before | 76 | 445 |
| table started again: no room for the pixels / no entry free | 1 / 0 | 4 / 0 |
| time: look-ups / new entries / `kh1_gsmem_xfer_hook` | 23 / 15 / 154 ms | 19 / 75 / 117 ms |

(The rectangles held before come from a diagnostic build that logged each miss; its miss counts are the same.) So only
1.4 % of the look-ups miss at the fight's end, but a miss addresses ~8,000 pixels (~150 us), and most are the table's own
doing: about 110 rectangles are in use, and each new one that does not fit throws all of them away.

`attab=1` (the default; host `KH1_HOST_ATTAB`): the pool holds 1.5 Mi addresses (2 MiB more, .bss until #530: [vita-main-memory.md](vita-main-memory.md)), and a rectangle's entry
is looked for by a hash of its key before the scan (the whole key is still compared). `attab=0`: 1 Mi and the scan, as
before (the memory stays reserved). `attab=2`: check mode, each entry found compared with the scan's and its addresses,
one in 61 and the last, with `kh1_gsmem_addr`'s (the `attab=` line). One VPK, `ldprof=1`, one run a side:

| 4,500-5,300 | `attab=0` | `attab=1` |
| --- | --- | --- |
| not found | 501 | 164 |
| table started again | 4 | 1 |
| entries compared (found) | 1,603,842 | 264,469 |

Without `ldprof`, three interleaved runs a side on Vita3K, `w_load_gen`:

| | `attab=0` | `attab=1` |
| --- | --- | --- |
| 3,424-4,500 | 248, 251, 311 ms (9.9-10.9 % of the ops) | 257, 261, 273 ms (9.0-9.6 %) |
| 4,500-5,300 | 296, 367, 493 ms (12.4-13.5 %) | 298, 298, 317 ms (9.8-10.2 %) |

The times' ranges overlap, so they show no gain; the shares' do not, but the ops' total moved between the runs too. A
console pair decides (room 8, `attab=0` against 1).

Checks: `attab=2` over the whole Vita3K route compared 200,691 entries, 0 different; its window pictures at frames 3,500,
3,900, 4,300, 4,700, 4,900, 5,100 and 5,250 are byte for byte the same with `attab` 0 and 1; so are the ARM host's 106 GS
digests of the fight (every 50 frames to 5,300). A mutant whose hash look-up ignores the buffer's address was caught by
both the check mode (55,712 of 79,564) and the digests.

The largest part of `trxdir` is not the table. It is the hook, pipes.c `on_xfer`, ~4.5 us an upload in the diagnostic
run, of which ~3.9 us is `snap_want_xfer` (#329, #486): it finds the rectangle's pages, then looks at all 512 pages of
the bit map one by one. The rest is `nat_flush` (0.3 us) and the recording op (0.4 us).

## A new table, a block at a time (`atrows=1`, #547)

A rectangle the table above does not hold is addressed anew, and a room's load brings mostly such ones. Traverse Town's
First District (`goto=3,0,0` on Vita3K, `ldprof=1`) asks for 18 large ones, 2,162,688 pixels, in the 2 s log window of the
room change (the log does not say in how many frames). A diagnostic build that logged each miss names them: 12 T4 of
512 x 256, 4 T8 of 256 x 256, a T8H of 256 x 1,024 and a CT32 of 256 x 256. The 12 T4 ones fill the pool by themselves
(1.5 Mi addresses), so the table is started again twice in that window. The room before had asked for the same 12 places,
and they are missed again.

Each pixel of a new table went through three loops:

1. `addr_rect`: the pixel's block (x / the block's width) and its place in it (the remainder). The widths are powers of
   two, but gcc cannot know that and the Cortex-A9 has no divide instruction, so this was a call of `__aeabi_uidivmod`.
2. `trx_addrs`: the pixel's page, its bit, and the lowest and the highest address.
3. `kb_ok`, once a table, when a whole-block upload is bound to its source (`ldsrc=1`): whether the pixel lies in its own
   block, with a division again. In the Traverse Town run to frame 4,100 it walked 5.75 M of the 7.19 M new pixels.

`atrows=1` (the default) does all three a block at a time:

- A row is written in runs of a block: the block's start plus the format's row of places, eight at a time (gcc makes that
  NEON from plain C). The start is `kh1_gsmem_addr`'s as before, so a block past the end of GS memory wraps by itself.
- The pages, the lowest and the highest come from the blocks' starts. A block lies in one page in every format: 32 blocks
  a page, and T8H, T4HL and T4HH are addressed by CT32's words.
- `kb_ok` asks the format's places, once a format: every address is a block's start plus a place, so the places say it for
  all of them.

`atrows=0`: the three loops, as before. `atrows=2`: check mode, both ways, every address, the pages and `kb_ok`'s answer
compared. The `atrows=` line counts the new tables, their pixels, what `kb_ok` walked and what the check compared. Host:
`KH1_HOST_ATROWS` (the line at the run's end). A local copy (`cp_fast`) makes its two tables the same way.

Instructions a pixel, for a 128 x 128 upload of whole blocks from its table to its binding (the Vita's own object code
before and after, counted under qemu-arm; work, not time on the console):

| format | before | `atrows=1` |
| --- | --- | --- |
| T8 | 105.0 | 3.0 |
| T4 | 106.1 | 2.3 |
| CT32 | 109.3 | 5.7 |

About 40 of the 105 were the two divisions: vitasdk's has a short way for a power of two, so each is some 20 instructions.

Checks, all with 0 differences:

- `gsfast_test` (its ordinary run on x86, `up` as ARM code under qemu): 520 rectangles in all 13 formats, made with
  `atrows` 1 and 0, every address, page bit, the lowest and the highest page against `kh1_gsmem_addr`'s, and the words past
  the table's end. 89 of them wrap at the end of GS memory, 47 reach past 2048, 197 are narrower or lower than their
  format's block. Then 60 uploads with `atrows=2`. Three broken copies fail it: block starts not renewed at a new row of
  blocks, the highest page not kept, and no format whole. `atrows=2` itself must count what each gets wrong (addresses,
  pages, `kb_ok`'s answers), so a check mode that no longer compares one of them is caught too.
- `gsimage_test` with `KH1_HOST_ATROWS=2`: 17.7 M addresses, the pages of 709 rectangles, 672 of `kb_ok`'s answers.
- Vita3K, `atrows=2` to frame 4,100: `tt` 7,194,448 addresses, 418 rectangles' pages, 233 answers; `di3scene` 7,087,456,
  330 and 179. `ldprof=1` counts the same misses and pixels at a room change with `atrows` 0, 1 and 2 (`tt` 18 and
  2,162,688, `di3scene` 18 and 2,359,296), and the window pictures are the same byte for byte: five of `tt`'s (3,000 to
  4,000), five of `di3scene`'s, and three more of those with `natvbjoin=0`, which Vita3K needs to draw that scene's
  frame 3,600 right (#453; 0.4.6 draws it as wrong).
- The GS digests on Vita3K (a diagnostic build that hashes GS memory, the register file and the targets on the GS worker,
  as the host's `gsq digest` does): the same with `atrows` 1 and 0 at all 63 frames looked at, every 50 from 1,000 to
  4,100, of `tt` (21 different memories among them) and of `di3scene` (35).

Not measured: the step's length on the console. That takes a pair, `atrows=1` against `0`, over a room change: `gs worker:
the game waited`, `w_load_big`'s time and the slowest frame ([di-slow-stretch.md](di-slow-stretch.md), "A room change's
wait").

What reads a table a pixel at a time now: the uploads that are not whole blocks, CT24's and the 16-bit formats', T8H, T4HL
and T4HH, the blocks an `ldunder` check or take looks at, and the local copies. A whole-block upload bound to its source
needs only its blocks' starts and its pages (from reading the code, not tried). So the next step could be to keep those
alone and to fill in the pixels' addresses when something first asks. In the room change above the 17 whole-block
rectangles hold 1.9 M of the 2.2 M pixels but only 5,120 blocks; the T8H one would still need all of its 262,144. The pool
(6 MiB) could be smaller too. It touches every use of `trx.at`, so it was not done here.

## The upload's pages against the targets' (`snapbits=1`, #513)

With `snapoff=1` every upload asks one question (`snap_want_xfer`, pipes.c): does its rectangle lie in a page of a render
target? If so, the frame copy must take its pages. `kh1_cmd_rect_pages` gives the rectangle's pages as 512 bits, and each
bit was then looked at by itself, from page 0 up to the first one that is a target's.

How often it is asked, from the `snapoff=` line (batch 130's runs, one items run of #516 and the runs below):

| route | uploads a frame | in a target's page |
| --- | --- | --- |
| the title | 17 | 0 % |
| tt, First District | 37 (42 in frames 3,600-5,700) | 100 % |
| dj, the Bamboo Thicket fight | 30 | 98 % |
| items (`items_slot_vita.txt`), the menu | 31 | 97 % |
| the Darkside fight, 3,424-4,500 / its end | 39 / 51 | 92 % / 94 % |
| gummi, the whole of room 8:7 | 38 (83 in the busiest window) | 83 % |

So in play nearly every answer is yes, but the look starts at page 0 and the textures' slots lie far from it (the map's
textures from block 0x2600, page 304; renderer B's slot and its palettes at 0x3600 and 0x3700, pages 432 and 440).

### The change

`snap_targets` keeps the targets' pages as 16 words (`snap_tbit`) beside the bytes (`snap_tpg`), and an upload's 16 words are
tested against them. It costs the same for every upload.

- Both maps have one writer, `snap_targets`, at each frame op on the recording side. It goes through all the targets again
  every time, so a new target or one with more pages cannot be missed.
- Nothing has to be taken out: the recorder never drops a target and never makes one smaller, there is one recorder for the
  whole run, and the bytes were never cleared either. A target with another width is a new entry in the recorder's list.
- With `snapbits=1` the bytes are written only for pages that are new, and only `tgtpsm=0`'s look still reads them.

`snapbits=0` is the look at each bit (host `KH1_HOST_SNAPBITS`). `snapbits=2` is the check mode: it writes the two maps
separately, compares both answers and takes the old one. The `snapbits=` line has the counts. An upload that comes while a
frame op is writing the maps is not compared, and is counted as such.

### Measured (Vita3K, `ldprof=1`, the hook's time for one upload)

"The hook" is the whole of `on_xfer`; the part that is left is the rectangle's pages, `nat_flush`, the recording op and
marking the wanted pages.

| frames | before | `snapbits=0` | `snapbits=1` |
| --- | --- | --- | --- |
| the Darkside fight, 3,424-4,500 | 4.72 us | 5.26, 5.07 us | 2.21, 2.19 us |
| its end, 4,500-5,400 | 4.71 us | 4.83 us | 2.20 us |
| tt, 3,600-5,700 | | 4.23 us | 2.28 us |
| tt, 6,000-6,900 | | 4.93 us | 2.34 us |

"Before" is batch 130's build; the other two columns are one VPK. In the fight that is 201-217 ms of the worker's ops down to
93-98 ms in ~1,080 frames, from about 8 % of the ops to 3.4 %. These are Vita3K's times on a busy Mac, not the Vita's. A
console pair decides (room 8, `snapbits=0` against 1, both with `ldprof=1`).

### Checked

- `snapbits=2` on Vita3K, whole runs: 153,991 uploads compared on the fight, 207,210 on tt and 115,611 on the items route, 0
  differ (1, 9 and 30 not compared).
- The ARM host, `KH1_HOST_SNAPBITS=2`: 154,458 on the fight and 170,631 on tt, 0 differ. A mutant that forgets the pages
  added after frame 1,000 is caught: 29,892 of 77,109 differ.
- The ARM host's GS digests (every 25 frames) are the same with 0, 1 and 2: 212 on the fight, 240 on tt. Such a run draws
  no GPU frames, so it does not test the frame copy's readers; the pictures below do. With `KH1_HOST_GXM` set the host
  seemed to hang on tt at frame ~3,025, with `snapbits=0` too. It was only slow, and is not since #519.
- The window pictures are the same with 0 and 1: on tt at frames 3,700, 4,300, 4,900, 5,500, 6,500 and 6,800, and on the
  fight at 3,500, 3,900, 4,300, 4,600, 4,700, 4,800, 4,900, 5,100 and 5,250. Two of the three fight runs with
  `snapbits=1` have captures that differ in the Mac's window frame (the row under the title bar and the two rounded corners,
  24 x 24 pixels) and in no pixel inside it. The third is byte for byte the runs with 0.
- `tests/host/snapbits_test.c` compares the three settings with a model of its own while targets are added and grow, and
  runs the check mode with the frame op on another thread. The check mode catches five mutants of `snap_targets`.

## Two images in one slot (`ldunder=1`, #516)

The item menu runs at 46-55 pictures a second on the console (0.8.312, `runtime/hw-0.8.312/items`), with the GS worker
busy 1,814 ms of a 2 s window. `gsops.py` puts 628 ms of that in `w_load_big`: two uploads a picture, 3.4 ms each, both
taken as unchanged. They are:

| image | sent by | format, size | bytes |
| --- | --- | --- | --- |
| the message font's sheet | `func_0010c4b0` (`src/text/fldtext.c`), from `D_00495280` | CT32, 256 x 256 | 262,144 |
| the stored frame behind the menu | `func_0010a470` (`src/screen/capture.c`), from `D_002B6778` | CT24, 256 x 192 | 147,456 |

Both go to block 0x3600, so each replaces the other every picture.

The sheet costs little. It is bound to its kept copy (`ldsrc`), so its blocks wait and GS memory is not written; before
the menu opens it is the only large upload and `w_load_big` takes 0.15-0.4 ms a call.

The stored frame cost the rest. CT24 cannot be bound, because it leaves the fourth byte of each word alone. Its generation
said "unchanged", but the sheet's binding had moved the stamps of its 24 pages, so all of it was stored again:

1. the sheet's 768 waiting blocks under it were dropped (the log's "waiting blocks dropped under a whole upload"), which
   clears their content hashes;
2. 49,152 pixels were compared one by one with GS memory, which still held them: nothing had been written there;
3. the next texture lookup hashed the 768 blocks again.

The `biggen=` line shows none of this. It counts part stores only for the formats that can be kept as blocks.

### The change

`und[b]` notes what GS memory holds under a block when the block begins to wait: its version and its hash. The upload's
address entry notes the version at which its bytes were last whole (`mver`). A store that changes a byte always leaves a newer
version, so a block whose version is not above `mver` still holds the upload's bytes. Such a block stops waiting, with the
same stamps and versions as before, and gets its hash back. Only the other blocks are stored, and an upload with more than
half of its blocks (or 256) to store goes the old way.

The rule for "unchanged" is the same as before: this runs only after `kh1_gsmem_image_same`'s own test has passed.

`ldunder=0` is the old way (host `KH1_HOST_LDUNDER`). `ldunder=2` is the check mode: it compares every block left alone with
the upload's pixels, and its hash with its bytes; a block that differs is counted and stored. The `ldunder=` line has the
counts. The notes take 208 KiB of .bss.

### Measured (Vita3K, `items_slot_vita.txt`, `saveslot=7`, frames 3,800-8,100, a picture)

| | `ldunder=0` | `ldunder=1` |
| --- | --- | --- |
| blocks of the stored frame compared or stored | 768 | 28 |
| blocks hashed at a lookup | 796 | 56 |
| signature hits | 2.00 | 2.00 |
| version hits / stamp hits | 1.35 / 23.8 | 1.35 / 23.8 |
| `w_load_big`, ms a window (one run a side) | 91 | 24 |
| texture lookups, ms a window | 65 | 42 |

The 28 blocks belong to a third image in the slot, a T8 one of 104 x 56 pixels, sent every picture between the two. It ends in
part blocks, so it cannot be bound either and is written to GS memory; what it overwrites does have to be stored.

The signature hits stay at 2 a picture; what they cost is gone. A lookup by version takes the newest version of the texture's
blocks, and that is safe only because versions never go back. Giving the blocks their old versions again could make a
changed texture look like an old one, so the lookup still goes by the hashes, which are now kept.

### Checked

- `ldunder=2` over the whole items route on Vita3K compared ~3.65 million blocks: 0 differ. The gummi route's menus
  send the same pair: 1,521 uploads, 1.12 million blocks, 0 differ. `tt`, `di3scene` and `dj` hardly use the path (a few uploads a
  run). The four routes' counters stay within batch 129's.
- Window pictures held at eight frames of the menu (3,700-7,700) are byte for byte the same with `ldunder` 0 and 1.
- The ARM host's GS digests (state, memory, registers and work, every 25 frames) are the same with 0 and 1: 344 on the items route
  (and with 2), 240 on `tt`, 180 on `dj`, 240 on `di3scene`.
- A lock-step test (`ldunder_test.c`) runs random uploads, reads, signatures, pixel writes, copies, draws and frame copies with
  `ldunder` 0, 1 and 2 and compares every answer and GS memory. A mutant that ignores `und[b]`'s version is caught by the check mode.

The ARM host with `KH1_HOST_GXM` set seemed to hang when this menu opens (frame ~3,606), with `ldunder=0` too, so its picture hashes
were not used here. It was only slow, and runs through since #519 (docs/autopilot-routes.md, "Picture hashes on the item menu").

Vita3K's times say little about the console. What this saves there needs a pair on the items route (`items_slot_vita.txt`,
`saveslot=7`, `frames=8600`), `ldunder=0` against 1: read the pictures a second, the worker's busy time, `w_load_big` and the
texture lookups' time in frames 3,700-8,600.

### Left alone

`lz_upload` drops a waiting block that an upload covers whole, also when the upload's format writes only some of its bits (CT24 over a
CT32 source, T8H, T4HL, T4HH). GS memory then keeps older bits there instead of the source's: in a 64 x 64 test nearly every
pixel does with `texsrc=1`, none with `texsrc=0`. No scene that shows it is known. `ldunder` gives the same result as before.

## A rectangle read in a format the model has not (`lzfmt=1`, #489)

`lz_rect` copies in the blocks a rectangle touches before it is read or stored. For a pixel format `kh1_gsmem_addr`
does not know it could not say which, and stored every waiting block (`lz_all`).

### Who asks, and with what

Counted with a call-site table in `lz_rect` and `lz_all` (Vita3K, whole runs, one VPK, `lzfmt=0`'s behaviour):

| route | rectangles in a format not known | blocks they stored | of all blocks "rects" stored |
| --- | --- | --- | --- |
| di3scene (7,500 frames) | 641 | 287,004 | 287,148 |
| the storm, di5 (8,500) | 556 | 230,345 | 230,489 |
| tt (7,000) | 59 | 29,191 | 29,335 |
| gummi (9,000) | 0 | 0 | 144 |

There is one caller: `tex_read` (pipes.c), the texture cache's decode for `tex_lookup`, through
`kh1_gsmem_read_rect_src` and `kh1_gsmem_read_rect`. The formats are not formats: nearly every value the model lacks
turns up (0x03 to 0x3F), with random TBP0 and TBW and sizes such as 2 x 512 or 8 x 32. The TEX0 is not one, but other
data read as one: the top byte of most is a coordinate-sized float's (0x42-0x47, 0xC2-0xC6; the commonest in the
day-end cutscene, 0x46BF51A0, is 24,488.8). They all come from the GS path's recorded blocks: a second diagnostic
build named the worker op running at each, `w_grec` (dmawalk.c) for 641 of 641 on di3scene and 556 of 556 on the storm.
Which sender's block carries them is not found. docs/ppp-native.md describes one source of the kind, the leftover TEX0
of an untextured VU0 particle block, but whether this is another case of it was not looked at.

### The change

`kh1_gsmem_addr` gives ~0 for such a format whatever x and y are, so no pixel of the rectangle lies in any block:
`kh1_gsmem_read_rect` answers -1 and writes nothing, the pixel reads after it give 0, and `put_at` stores nothing.
`lzfmt=1` (the default) therefore stores no block. Each goes on waiting, and a reader that does reach it stores or
decodes it through its own hook, as for any other waiting block. `lzfmt=0` stores them all, as before.

What can differ is only when a block is stored. `lzfmt=2` checks that: at such a read it keeps a hash of the bytes each
waiting block would have been stored with, and compares it with the bytes each later frame copy notes and the block's
later store leaves (until the block is bound or written again). The watchdog's `lzfmt=` line has the counts. On the
host, `KH1_HOST_LZFMT` sets the switch and prints the same line at the end.

`sb_why` (the "blocks stored from a source, by reader" line) is also set where it kept an earlier reader's value: a
sprite's own blocks after its texel or palette reads, a repeated binding's room, a kept upload's blocks, the kept
pool's reset at a take, and `kh1_gsmem_lz_off`. The "rects" named by #448 were labelled correctly.

### Measured (Vita3K, whole runs, one VPK, `lzfmt=0` against 1)

| route | blocks stored by rectangles | blocks stored from a source, all readers | `gs.snap.pages` a frame | `gpu.gsreads` a frame |
| --- | --- | --- | --- | --- |
| di3scene (frames 3,300-7,200) | 287,148 -> 144 | 304,743 -> 17,768 | 2.381 -> 0.461 | 3.459 -> 3.093 |
| the storm (3,300-8,400) | 230,489 -> 144 | 249,852 -> 19,523 | 1.862 -> 0.532 | 3.394 -> 2.883 |
| tt (3,600-5,700) | 29,335 -> 144 | 56,932 -> 27,808 | 1.649 -> 1.298 | 6.363 -> 6.328 |

The block columns are whole runs; the counters are perf_report.py's for the frames given, from one pair of runs. On tt,
frames 6,000-6,900, `gpu.gsreads` is 0.428 to 0.647 in four runs of `lzfmt=0` and 0.527 to 0.651 in four of 1 (means
0.534 and 0.565). perf_report.py calls some pairs worse (the last one 0.428 -> 0.651), but no such rectangle is read in
those frames, and the runs of one setting differ as much.
Vita3K gives counts, not times: what this saves on the console is not measured yet.

`lzfmt=2` found 0 differences in 462,361 checks on di3scene, 401,990 on the storm and 172,938 on tt. On the host (the
ARM build) the GS digests are the same with `lzfmt` 0, 1 and 2: 88 on di3scene, 130 on the storm, 100 on tt. Pictures
held at fixed frames are the same with 0 and 1 on di3scene (8) and tt (8), and on the storm in 7 of 8. The storm's
frame 5,301 comes out in one of two ways, 1,056 pixels apart by at most 3 levels, and both settings give both (three
runs each). `gsfast_test rect` checks that such a rectangle stores nothing and reads the same.

## The host digest's fields (`state` and `work`, #493)

`KH1_HOST_GSQ_CHECK=N` prints, every N frames:

    kh1-host: gsq digest frame F: state S, memory M, C commands in P passes, registers R, work W

| field | what it hashes | compare it between |
| --- | --- | --- |
| `state` | the register file, and gsmem's render targets (block, width, format, height, bits written) | any two runs |
| `memory` | all 4 MiB of GS memory | any two runs |
| `registers` | the register file alone | any two runs |
| `work` (new, last on the line) | gsmem's counts (`KH1GsMemStats`): uploads, CLUT loads, draws into targets, ... | runs that should do the same work |

`KH1_HOST_GSQWORK=1` adds a `gsq work` line a digest that names the counts. Before #493 `state` was the registers and
these counts, with no targets, so `state` values from older builds do not compare with new ones, and a change that
leaves an upload or a CLUT load undone now moves `work`, not `state`. Nothing in the model reads the counts.

### Why `KH1_HOST_GXM` moved `state`

On the Darkside fight, with a digest every frame, two of the 13 counts differ, first at frame 2,837, and by the same
amount in every frame after it:

| count | `KH1_HOST_GXM` unset | set | |
| --- | --- | --- | --- |
| `clut_loads` | 169,797 | 170,094 | +297 |
| `target_draws` | 5,700,767 | 5,700,751 | -16 (all in the 3D target's colour) |

The room changes there, and natmap may lay the new room out only when the GPU has read the old one's draws
(`kh1_natvb_done`). Without a GPU renderer `pipes.c` publishes a frame's number when the frame's hook returns. `gxm.c`
publishes it one frame later, after the GPU's finish (`kh1_natvb_fenced`), as on the Vita. So with `KH1_HOST_GXM` set
that frame's map is walked, not drawn from the room (`pending 57` in the `natmap=3` line, against 0): more CLUT loads,
and the PATH1 marks taken in another order. A run with `KH1_HOST_GXM` set and `kh1_natvb_fenced` forced to 0 gives the
counts of the run without it at every frame. The picture is the same either way: 352 draws against 156, both of 5,064
triangles, and equal hashes of the display, 3D and slot targets at frames 2,832 to 2,842.

### Picture comparisons on frames with no draws

At 30 pictures a second every other frame draws nothing. When a comparison (`KH1_HOST_GXM=N` without
`KH1_HOST_GXM_HASH`) is due on such a frame, `gxm_mock.c` says so and compares the next frame that draws. A hash line
stays on its frame, so that hashes compare with older logs, and ends in `no draws in this frame: an earlier frame's
picture`. The comparison is with the GS model's own pixels, which it draws only with `KH1_HOST_SHOT`; without that the
log says that the comparisons mean nothing.

## A sprite matrix 8 bytes off (`vu0rnat` bit 0x200, #490)

192 more bytes of locals in the host's `main()` gave 36 more CLUT loads by frame 2,925 of `di3_scene_vita.txt` on the
ARM host build, and digests that differed from there on. No memory was read unset and no hash or cache was at fault. The
read is `func_001b8198`'s load of its sprite matrix, and the build without the 192 bytes was the wrong one.

- **The read.** `func_001b8198` (the VU0 sprite builder) loads the matrix its parameter block names at +16 with four
  `lqc2`. That instruction ignores the low four bits of its address, and the port keeps the rounding (`LQ` in
  `host/port/vu0r_native.c`, `vu_lq` in the translation).
- **The caller.** `func_001a5740`, for `func_001a60e8`, `func_001a62c0` and `func_001a6550` in
  `kelns.nostrict.c` (the lens flare classes `pppKeLnsArnd`, `Crn` and `Fls`). Each passes a local `Mtx4 m`, a plain
  `f32[4][4]` with no aligned attribute.
- **On the PS2** the stack is 16-byte aligned, so `m` is too and the whole matrix is read.
- **On ARM** the stack is 8-byte aligned, so `m` can sit 8 off 16. The builder then reads two words of the stack in
  front of the matrix and never its last two. The sprites are projected with a wrong matrix and most are clipped away.

`main()`'s frame went from 236 to 292 bytes of locals. The 56 bytes between are 8 mod 16, which moved every matrix of
that call path from off 16 to on it. In the scene that is 24 calls at frames 2,906 to 2,916, 24 more channel-2 sends when
the matrix is whole.

Checked over 4,000 frames: with the bit on, the builds with and without the 192 bytes give the same digests, counts and
picture hashes; with it off they differ from frame 2,925 as before. The picture does not change in this scene. At frames
2,906 to 2,916 each drawn frame has five more draws (12 triangles) with the matrix whole, but they cover no pixel, and
the 3D and display targets are equal at every frame from 2,904 to 2,919.

### The change

`vu0r_params.h`'s `kh1_vu0r_align_mtx` copies such a matrix onto 16 bytes, in a copy of the parameter block, before
the builder runs. It looks at `func_001b8198`'s two matrix pointers only (+16, and +28 when set). `vu0rnat=0x351` is the
default and `vu0rnat=0x151` the off switch (host `KH1_HOST_VU0RNAT`). With the bit on or off, the `vu0r` log line counts
them: `b8198 stack matrices off 16 bytes N (copied)` or `(read rounded down)`; no text means none in that window.

Two limits of the test are deliberate:

- **The model builders' matrices are not followed.** No builder reads the block's +48 as a pointer, and its callers
  leave it unset without flag 0x2000. A first version followed it and crashed at frame 3,466. The aligned stack
  matrices the model callers pass at +68 need no copy.
- **"On the stack" is "less than 65,536 bytes above the wrapper's frame".** It says nothing about the size of the
  thread's stack, and the copy does not rely on it: the builder loads 64 bytes through the same pointer, from up to 15
  bytes lower, whatever the answer. A stack matrix further up would be read as before. Game data at 8 mod 16 within that
  distance would be read whole, where the PS2 rounds.

### On the Vita

The Vita build has the same ABI and the same code, so it can happen there. Each call path is off or on 16 for the whole
life of a build, and any change to a frame above it can flip it. When it is off, flare sprites that are in view
could be missing or misplaced; no scene that shows it has been found. How often it happens on the Vita has not been measured: read the count in the log.
