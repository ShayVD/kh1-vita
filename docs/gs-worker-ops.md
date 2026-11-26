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

## Next

Find what arms `tex_look` between two identical HUD loops (a counter per cause in pipes.c: a CLUT load put, a state
op, a transfer, objtex, the frame's end) and why the CLUT memo repeats only every other load. If the second loop's load
can be answered as a repeat, its lookup goes with it: up to ~12 ms of the menu's and ~5 of the gauges' a window.
