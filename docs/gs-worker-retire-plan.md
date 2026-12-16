# Retiring the GS worker: the plan (2026-12-14, from 0.4.12's logs)

Goal: no op of the game's graphics goes through the GS model (register file + 4 MB GS memory) on its way to the
recorder; the GS worker thread then has nothing left and goes (`gsworker=` keeps the model as the fallback, as the
VU1 model is kept). This is a structural goal: on 0.4.12 the worker is not what holds the frame rate (the GPU and,
on the horizon, the game thread are; docs/native-plan.md "Item B on 0.4.12").

## What the worker still does (0.4.12, `recthread=1 reccore=3`, ms a 2 s window, `tools/vita/gsops.py`)

| op | 1:0 horizon | 8:5 | 8:19 | what it is | step |
| --- | --- | --- | --- | --- | --- |
| `w_grec` | 201 | 398 | 203 | GIF blocks with no image: decoded register by register, primitives to the recorder | 3 |
| `w_nmap` | 179 | 110 | 102 | the map's materials (natrec=1 already records their groups straight) | 1 |
| `w_native_dir` | 129 | 65 | 126 | native payloads (renderer B, P13, walked-to-native): state from the register file | 1 (needs 3's B state) |
| `w_gpu_frame` (no wait) | 105 | 54 | 257 | the frame copy of GS memory for the GPU thread | 2 |
| `w_ppp_ref` | 79 | 53 | - | PPP particles (GS side native, queued here) | 1 |
| `w_load_gen` / `w_load_big` | 71 / 39 | 57 / 184 | 47 / 22 | image uploads stored into GS memory | 2 |
| `w_objtex` | 63 | 26 | 71 | renderer B's texture slots stored into GS memory | 2 / 3 |
| `w_qwords*`, `w_send`, `w_path1*` | ~60 | ~40 | ~50 | small GIF words, sends, PATH1 marks | 3 / 1 |

`w_grec` by sender (`tools/vita/gssenders.py`; "the rest (decode, registers)" is all of each one's time):

| sender | file | 1:0 | 8:5 | 8:19 |
| --- | --- | --- | --- | --- |
| `func_0023a968` | hud/cmdmenu.c (the command menu) | 51 | 41 | 31 |
| `func_00241260` (+0x4c, +0xb4) | hud/gauge.nostrict.c (HP / MP gauges) | 36 | 55 | 53 |
| `func_001274c8` | gfx/shadow.c (the shadows' sprites) | 21 | 11 | 48 |
| `func_00200648`, `func_001f94f0` | menu/choice, menu/equip | - | 52 / 18 | - |
| `func_00106000`, `func_00109770` | game/gamestate.c | 23 | - | 14 |
| `func_00242c08` | hud/gauge (images) | 3 | 11 | 7 |
| `func_00249a48`, `func_00113ee0` | hud/timer.c, game/pause.c | 2 | 15 / 18 | - |

## Order (the user's: 1, 2, 3; the Gummi last)

**Step 1, the ops whose draws are already native go to the recorder without the register file.**
1. `w_native_dir` / `w_p13`: `nat_one` takes its state (TEX0, CLAMP, ALPHA, TEST, FOG...) from the register
   file, written by renderer B's A+D packets (`func_0015f388`, `func_0015ff78` case 2, `func_0015f488`). Piece 1a: those
   packets also write a native B state (the same values, set by the builder), `nat_one` reads it under a switch, and
   a mismatch counter against the register file proves it before the register path is dropped.
2. `w_nmap`'s leftovers: groups whose DIRECT still goes the GS way (new materials), the draw record per payload.
3. `w_ppp_ref`: pppgpu straight to the recorder (no queue stop on the worker).
4. `w_path1*`: the marks owed with the next op's known registers.

**Step 2, uploads bound to their EE source; then the frame copy goes.**
1. `w_load_gen` / `w_load_big` / `w_objtex`: an upload keeps a reference to its source (the EE bytes and a
   generation) instead of a store into GS memory; texture lookups and target uploads read the source
   (srcany / smlsrc / sigany did the reads for most kinds already, natrec-4..8).
2. The readers left (gsprov=1's list: Agrabah's capture CT24, PPP reloads into targets) bound the same way.
3. `w_gpu_frame`'s copy removed once nothing reads GS memory (the GPU thread's `gs_read_*`, `pend_*`).

**Step 3, the GIF senders recorded from their builders.** One sender at a time, largest first: the gauges, the
command menu, the shadows' sprites, the menus, gamestate. Each builder's primitives (sprites, their texture and
blend) go to the recorder as they are built; the GIF packet is still built when `gsworker=` keeps the model. Each
one is checked on the host by the frame's draw hash (`KH1_HOST_SUBHASH`) with the piece on and off.

**Last: the Gummi** (it runs well): its chains still feed VIF1 / VU memory.

## Checks for every piece

- A switch, on by default, off for A/B (`AGENTS.md`).
- Host: the 8:19 route (`../al_runs`, docs/shadow-copies.md) and the Destiny Islands jump, `KH1_HOST_SUBHASH=1`: the
  same counts and hash with the piece on and off; a mismatch counter where the piece replaces a register read.
- Vita: the `gs worker ops:` line (the op's ms falls) and the picture.

## Piece 1a's census: who writes what the native draws read (host, 2026-12-14)

`KH1_HOST_REGPROV=1` (with `KH1_HOST_GSPROV=1`; gsregs.c `kh1_gs_regprov_note`, called by dmawalk.c `nat_one` for every
native payload drawn straight): for each register the payload's draw key reads (gsregs.c `gs_find`: PRIM, XYOFFSET,
SCISSOR, TEST, FRAME, ZBUF, with TME TEX0 / CLAMP / TEX1 / TEXA, with ABE ALPHA, with FGE FOGCOL), the queue op and the
game's sender that wrote it last. The 8:19 route (3,700 frames, 138,402 native draws: 114,335 in context 2, the map;
24,067 in context 1, renderer B):

| register | context 1 (renderer B) | context 2 (the map) |
| --- | --- | --- |
| PRIM | the payloads' own PRE (`w_native_dir`, `w_kick`, `w_bdraw`) | the payloads' own (`w_nmap`) |
| TEX0, CLAMP | `w_objtex` (22,714 of 23,154) | `w_qwords` (108,412 of 114,335: the map's texture words) |
| TEX1, ALPHA, TEST, FRAME, ZBUF | `w_objtex` | `w_grec`: FRAME / ZBUF by `func_00106b18` (dmapool.c, the send helper), the rest by the text's environment packet (`func_001f94f0`'s `D_003F2270`, wintext.nostrict.c) |
| XYOFFSET, SCISSOR | `w_grec` (`func_00106b18`, the text's packet) | `w_grec` (the text's packet; `w_drawenv` 410) |
| TEXA, FOGCOL | `w_grec` (the text's packet), FOGCOL also `w_objtex` | the same |

So renderer B's draw state is its own op's (`w_objtex`) but for SCISSOR and XYOFFSET, and the map's frame environment
is whatever the last GIF packet left: here the text renderer's environment packet, sent before each text run. A
native draw state for these payloads needs `w_objtex`'s writes and the environment packets (`func_00106b18`'s callers,
`D_003F2270`) set natively; those are a few packets a frame, so the cost they hold is small. What `w_native_dir`
spends its ~65-129 ms on is the draw record per payload (`gs_find`, `kh1_gsmem_draw_n`) and the hand-off, which the
native state would let go.

### Why piece 1a stops at the census (2026-12-14)

Read against the code, the register file is not a cost to retire on its own: it is the draw state every op leaves for
the next, and the recorder builds each draw's GPU state from it (pipes.c `nat_direct` -> `prim_state`, which reads
`kh1_gs_state()`); `w_native_dir`'s own work is the draw record (`gs_find`: the key and its render-target lookup) and
the GS memory draw marks (`kh1_gsmem_draw_n`), which exist for GS memory's readers (step 2). A "native draw state"
filled by `w_objtex` and the environment packets would be the same struct written by the same values, with the same
draws; it would remove no work and no emulation. What does remove emulation is: the GIF decode (`w_grec`, step 3: the
builders hand the recorder their primitives and state instead of packets) and GS memory (step 2: uploads by source,
then no draw marks and no frame copy, after which `w_native_dir`'s record and marks can go). So the order becomes
step 3's senders first (the gauges, the command menu, the text and its environment packet), then step 2, then 1's
leftovers.

## Step 3, piece 1: the gauges' arcs as native packets (hudnat, 2026-12-14)

The HP / MP gauges (func_00241260's packet, 32-39 ms a window on the GS worker in 0.4.12, nearly all of it the GIF
decode: 14 K PACKED qwords a window) are drawn by 57 HUD functions; rewriting them would be many rounds. The packet's
bulk is the arcs: func_0023e160's TRIFAN (a colour tag, then PACKED [UV, XYZ2] loops), 6 callers. So the leaf is
replaced (host/ovr/hudfan.c, an override in host/ovr/overrides.tsv; config `hudnat=`, 1 the default; host
`KH1_HOST_HUDNAT`): it calls the game's function, then packs the arc in place as a native packet (platform/pppnat.h,
the new form `KH1_NP_FAN`: the colour as one state qword, each vertex one qword with the UV and XYZ2 words as the GS
model holds them), wrapped in a NOP GIF tag as PPP's native packets are. The worker hands it to gsregs.c
`kh1_gs_np_draw`, which makes the same register writes in the same order as the GIF decode, so the picture is the
same by construction; pppnat=2's check mode draws it through host/port/pppnat.c `kh1_np_gif` (the GIF form again)
for a comparison. The Vita's log has a `hudnat=` line (arcs written native, their vertices, arcs left in GIF form).

## Step 2, piece 1: palettes kept by content, and `ldsrc=1` again (2026-12-14)

0.3.9 turned `ldsrc=1` off again: a large upload's kept copy is a new buffer each time, and clutsrc (gsmem.c
`clut_kept`) keyed a palette whose blocks wait in a source by each block's binding (the source's address, size,
sample, generation). The same palette in a new copy came back under a new key: a new kept slot, a new conversion id,
pipes.c's palette loaded anew mid-frame, and on Destiny Islands 1:0 the 3D scene split ~281 times a window against
~75 (the shadow copies given up at check 11).

`clutcont=1` (config, 1 the default; host `KH1_HOST_CLUTCONT`): the key is each block's content instead, the hash a
store would leave (`blk_h0` / `blk_h1` when srchash found it at the bind; else the block decoded from its source with
`snp_decode` and hashed, nothing kept), with the CLUT's address and format. The entries are a function of those bytes,
so a palette finds its slot whatever buffer holds it. A block whose place lies outside its binding's bytes (168 on the
host route below: a binding's `sb_xy` beyond its rectangle, not read so far because those blocks are never stored)
keeps the binding's key. With it, `ldsrc=1` is the default again (gsimage.c); `ldsrc=0` and `clutcont=0` are the off
switches. The Vita's `clutsrc=` line now reads `clutsrc=1 clutcont=1 ldsrc=1: ... N blocks decoded for their content;
N large uploads bound to their copy`.

Host, the 8:19 route (3,700 frames): `ldsrc=0 clutcont=0` and `ldsrc=1 clutcont=1` give the same frames (11,169 passes,
163,938 draws, hash `12c97e7f`). Check mode (`clutsrc=2`, `ldsrc=1`): 15,005 source-bound CLUT loads, 0 blocks differ,
11,912 found kept by content (12,307 by binding). The host route does not show 0.3.9's split (it is Destiny Islands
1:0's large uploads; the host's island route does not reach the island in this build), so the Vita decides: 1:0's
pictures and passes with `ldsrc=1` against `ldsrc=0`.

### On the Vita, 0.4.13 (2026-12-14: `logs/0.4.13`, Destiny Islands then Agrabah, a battle and the pause menus)

- No split: Destiny Islands 1:0's GPU scenes a frame median 2.9 (0.4.12: 3.7), Agrabah 8:19's 4.2 (4.3). shchain: every
  8:19 frame chained, none refused. clutcont: 0 blocks differ; 1:0 found 596 of 598 source-bound palettes kept by content.
- The GS worker in 8:19, same spot and fps (25.5, the GPU chip the limit): 922 ms a window against 1,222 in 0.4.12.
- hudnat: 624 gauge arcs native in Agrabah's battle, 0 left in GIF form.
- What still reads GS memory (gsprov, blocks a window, gameplay rooms): 1:0 224 into targets (func_00180b40's
  w_load_gen uploads, stored for their rectangles or as pixel stores); 8:5 126 into targets + 159 loose; 8:19 67 + 178
  (w_load_big's bound blocks stored for rects, and "the rest"). These are step 2's next pieces.

## Step 2, piece 2: palettes read from their sources (`clutread`, 2026-12-14)

0.4.13's gsprov: Destiny Islands 1:0's largest reader of GS memory was the GPU thread's uploads into targets, ~146
blocks a window "bound, stored: rects" from func_00180b40 (pppsys.c: a PPP palette, 16x16 or 8x2 CT32, uploaded where
a target lies). A palette not kept was read with `kh1_gsmem_read_rect` / `_read_pixel`, which store every block still
waiting in a source first; stored, the blocks reach the frame copy as GS memory.

`clutread=1` (config, 1 the default; host `KH1_HOST_CLUTREAD`; 2 check mode): gsmem.c `clut_read_src` decodes the
waiting blocks from their sources into GS memory's bytes just for the read (`snp_decode`, the frame copy readers'
decode) and puts the bytes back, so the blocks keep waiting; the frame copy notes them and the GPU thread decodes them
from the source (snapsrc). A kept block, a block outside its binding's bytes, or no waiting block: read as before.
The Vita line: `clutread=1: N palettes read from their sources, nothing stored`.

Host, 8:19 route: `clutread=0` and `1` give the same frames (hash `12c97e7f`); check mode 0 of 4 differ (Agrabah
reads few such palettes; the first try shared rect_in's SPLIT_RECT slot with other tables and gave 2 of 4 wrong, fixed
by sharing read_rect's). The Vita decides the effect: 1:0's "uploads into targets" blocks a window, 224 in 0.4.13.

### clutread on the Vita, 0.4.14 (2026-12-14, `logs/0.4.14`)

Destiny Islands 1:0's uploads into targets read from the copy: 224 blocks a window in 0.4.13, **5** in 0.4.14 (the
palettes stopped being stored; 9 read from their sources in the whole session, each then kept). Same fps and worker
time in 1:0, 8:5 and 8:19. What still reads GS memory, blocks a window:

| Room | Into targets | Loose textures | Writers |
|---|---|---|---|
| 1:0 | 5 | 84 | pixel stores of func_00109cd0 / _e20's large uploads (not bound) |
| 8:5 | 167 | 54 | func_00101048's large uploads, pixel stores; func_0010c4b0's bound, stored for rects |
| 8:19 | 369 | 144 | func_0010c4b0's bound, stored for rects (361); w_block_ref "the rest" (83) |
| 8:18 | 1,130 | 768 | func_00101048 / _109f88 / _10a378 / _10b030 pixel stores; func_0010c4b0 rects, signatures |
| 0:0 (title) | 0 | 273 | the title's own uploads (dktitle), pixel stores |

Two causes left: uploads that are never bound (stored as pixels at the upload: `sb_ok` refuses them) and bound blocks
stored because something reads them as a rectangle or a signature on the worker.

## Step 2, piece 3: the two causes left (2026-12-14, host diagnosis; nothing on by default)

Host route 8:19 with the new host-only counters (gsmem.c `kh1_gsmem_sbok_report`, printed with `KH1_HOST_SBWHY=1`):

- **Uploads never bound** (`sb_ok` refused): 3,372 x CT24 512x192 (`size`: CT24 writes 3 bytes of each 4 and keeps the
  high byte GS memory held, so the result is not a function of the source alone), 13,142 x CT32 8x2 palettes (a part
  of one block, the same reason), a few T8 rectangles not on block edges. These are partial writes: a binding would
  need the bytes underneath, so they stay stored. Not addressed.
- **Bound blocks stored later**, by reader: signatures 151,948 (the texture cache's raw words, `kh1_gsmem_tex_raw`
  from `texcache_get`), rects 16,984, forget 7,680. `rawsrc=1` (config, **0 the default**) gives the raw words from the
  sources (0 of 137,185 blocks differ, same frame hash), but the same blocks are then stored by the texture's decode
  (rects 17,000 -> 154,000): no gain. A version of `kh1_gsmem_read_rect` that swapped decoded bytes into GS memory
  for the read crashed on the host in a thread race (a block's source read while it changed) and was taken out. The
  next attempt is the decode itself reading the sources (texcache.h's KH1TexSrcRead), not GS memory.

### The texture decode from sources (2026-12-14): written, off

`kh1_gsmem_read_rect_src` (gsmem.c): the GS worker's texture decodes (pipes.c `tex_read`, the source views of
`kh1_gsmem_tex_src_read`) read a private 4 MB copy where each block the rectangle covers is put, a waiting one
decoded from its source, so GS memory is not written and the blocks keep waiting. With `rawsrc=1` the host's Agrabah
route crashed in `snp_decode` reading a waiting block's source (a heap address, unmapped) in two runs out of three; a
run with a few more stores in the loop to record the block did not crash. So some binding's source is freed by
another thread while blocks still wait in it, and only these new readers reach those blocks. Not found yet: until it
is, `rawsrc=0` is the default and both new readers are off (the read falls back to `kh1_gsmem_read_rect`).

### The texture decode from sources: the crash found, on (2026-12-14)

The crash was two bugs in the new reader, neither a freed source:

1. `kh1_gsmem_read_rect_src` took a block number without wrapping it (`& 16383`) for a texture past the end of GS
   memory, so it wrote past its private copy.
2. It called `snp_decode(..., sb_at(b, &st), st)`: `st` (the source's row stride) is set by `sb_at` in the same call,
   and C leaves the order of arguments open, so the decode could take the stride of the block before and read past
   the source. Timing changed which block came before, so debug prints hid it. `clut_read_src` (clutread, 0.4.14)
   had the same pattern: fixed too (on the host route it read 4 palettes, the check mode found no difference).

Also, the source decode now runs only on the GS worker's thread (`kh1_gsq_on_worker`, gsqueue.c); on any other thread
the read falls back to `kh1_gsmem_read_rect`.

Host, Agrabah 8:19 route, `rawsrc=1` now the default:

| | rawsrc=0 | rawsrc=1 |
|---|---|---|
| frame hash | 12c97e7f | 12c97e7f |
| blocks stored by signatures | 151,948 | 14,945 |
| by rects | 16,992 | 14,915 |
| by forget (a copy dropped) | 7,676 | 10,626 |
| texture blocks decoded from sources | 0 | 153,361 |

So about 136,000 fewer blocks are written into GS memory on the route; they stay in their sources and the frame
copy notes them. On the Vita, `gsprov=1` shows whether the GPU thread's reads from the copy drop with it.

### 0.4.15 on the Vita (2026-12-14): rawsrc measured

Two boots: Destiny Islands (0:0, 1:1, 1:0) and Agrabah (8:18, 8:5, 8:19), CapUnlocker on, recthread=1 reccore=3.
No crash, no visual fault reported. Medians a 2 s window against 0.4.14 (game / GS worker / GPU thread / recording, ms):

| room | 0.4.14 fps | 0.4.15 fps | game | worker | GPU thread | recording |
|---|---|---|---|---|---|---|
| 1:0  | 29.0 | 28.0 | 1752 -> 1565 | 1048 -> 1010 | 1160 -> 1060 | 887 -> 766 |
| 8:5  | 29.5 | 30.0 | 1078 -> 1008 | 1037 -> 918 | 970 -> 932 | 641 -> 596 |
| 8:19 | 25.5 | 26.0 | 1324 -> 1327 | 918 -> 878 | 1203 -> 1188 | 840 -> 770 |

Against 0.4.12 (rc3, before ldsrc/clutcont/clutread/rawsrc), gsops: the game's wait for the worker 8:5 520 -> 104 ms,
8:19 447 -> 306 ms; the worker's wait for the GPU thread 8:19 885 -> 414 ms; frame copies a window 8:5 32 -> 13,
8:19 28 -> 5, 1:0 44 -> 10.  snapoff=1: 113 of 115 frame ops without a take in the Agrabah boot.

GS memory read by the GPU thread (gsprov, blocks a window, into targets / loose textures): 1:0 69 / 114, 8:5 70 / 0,
8:19 23 / 293 (219 of them past the provenance table's keys: "the rest"), 8:18 706 / 1520, 1:1 905 / 848.

What is left is mostly the transitions: 8:18 and 1:1 (room loads) and the title.  The largest single writer is
screen/capture.c (func_00109cd0, func_00109f88, func_00109e20): the fade between scenes uploads the captured screen
again, two PSMCT24 512x192 halves at 0xE00 and 0x1400 (the host's 3,372 "size or format" refusals).  PSMCT24 keeps
the byte of alpha GS memory held, so a binding of it needs that byte kept a block (decoded as source RGB plus the
kept alpha): sb_at, band_c32's store, snp_decode, the views and the hashes all take the default as 4 bytes a pixel
today, about 15 sites.  In the steady rooms the frame op already skips its copy almost always; w_gpu_frame there is
17 ms (8:5) to 85 ms (1:0) a window, against 368 (8:18) and 713 (1:1) in the room loads.

### PSMCT24 at its source: measured, dropped (2026-12-15)

The host route (8:19, KH1_HOST_SBWHY=1, a temporary counter in gsimage.c load_image, removed since): 3,372 PSMCT24
uploads (screen/capture.c's fade halves and the title's), 3,366 of them answered by kh1_gsmem_image_same (the same
bytes again, nothing stored).  Six were stored.  Binding PSMCT24 (its alpha kept a block, about 15 sites) would save
those six, so it was not written.  The room loads' w_gpu_frame (1:1, 8:18) is the load's own new textures.

The GS worker's largest op is now w_grec (the HUD and the menus' GIF packets): 288 ms a window in 8:5 (0.4.15),
225 in 8:19, 194 in 1:0.  By sender in 8:5 (gs senders, ms a window): func_00241260 (the gauges) 72, func_0023a968
(the command menu) 44, func_00242c08 20, func_001274c8 10, func_00246750 10, func_002410b8 9.  The gauges' images and
the command menu's sprites end in one leaf, gfx/prim func_002388b8 (5 callers; through hud/gauge func_0023d700 and
hud/hudspr), the next piece of step 3.

### The HUD sprite leaf: already on the fast paths, not converted (2026-12-15)

gfx/prim func_002388b8's packet (a PACKED tag, NREG 12, REGS 0x413413413EEE: three A+D qwords then three [UV, RGBAQ,
XYZF2] vertices a loop, two loops a quad) is the shape dmawalk.c's hudquad (2026-11-25) takes a loop at a time through
gsregs.c kh1_gs_packed_quad, and hudrun (0.0.228) joins its triangles into pppgpu runs.  A native packet would replace
only that loop's parse: kh1_gs_np_draw still makes the same register writes into the GS model, and the recording is
the same.  The gauges' time on the worker (0.4.15, 8:5: func_00241260's sends about 63-103 ms in the gs senders lines,
33 K qwords of which 21 K PACKED and 7 K A+D, plus 73 K qwords of images) is the model's writes and the recording
themselves, which move with the work wherever it runs.  So the leaf was not converted.

Where the frame is held now (0.4.15 screenshots): the GPU itself, 93% in 8:19 and 100% at the Destiny Islands
horizon, with the CPU cores at 56-88%.  Further GS worker pieces move CPU work between threads; they do not lower the
GPU's load.
