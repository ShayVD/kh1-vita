# The GS path's conversion on the GS worker (road-to-30.md step 8, `gsconv`)

2026-11-16, ticket 9 of [vita-run-2026-11-16.md](vita-run-2026-11-16.md) (on `feat/run-triage`). Branch
`feat/gs-conv-worker`.

## What moved

The GS path draws the HUD, the 2D, the text, the effects and the particles: primitives the GS worker decodes from
GIF packets through the GS register model. Up to 0.8.0 the worker put each kick on the recording queue with the
GS's own vertices (`KH1GsVert`, the GS integers), and the GPU thread did, for every primitive:

- primasm (a strip's or fan's kick as one list primitive, IIP 0's colour) or `primprep`,
- vertex.h's form (`kh1_vertex_of`: target pixels, depth, s / t / q, colour) and the depth lift of an overlay
  (`kh1_vertex_lift`),
- the batcher's signature (`prim_sig`, a hash of the GS vertices),

and for every state op, the draw state and pass (`kh1_drawstate_of`, `kh1_target_of`, or statememo's kept copy).
Only after that did it reach the recorder (the batcher's tests, the joins, a new command).

None of that reads the recorder. It is a function of the op's words, the view's margin and the resolution scale. With
`gsconv=1` (the default) the worker does it as it puts the op:

| op | old form (GPU thread converts) | `gsconv` form (worker converted) |
| --- | --- | --- |
| state | `r_state`: the registers, SCISSOR, XYOFFSET, the u stretch (6 qwords) | `r_state_c`: the same 6 qwords, then the worker's `KH1DrawState` and `KH1RenderPass` |
| primitive | `r_prim`: PRIM and n; n GS vertices | `r_prim_c`: PRIM and n; a qword (signature, vertex count), then 6 (sprite) or n GPU vertices |
| strip | `r_strip`: PRIM and n; the draw bits and n GS vertices | `r_strip_c`: PRIM and n; a qword (triangle count t), t signatures, then 3 GPU vertices a triangle |

The GPU thread's `r_state_c` still keeps `rec_r`, `last_d` and `last_p` as `r_state` did, so the native ops (which
fold their matrices with `last_p`) and any GS op still sent the old way read the same state. A primitive with no vertex
(n 0) or a type with more than 6 vertices still goes the old way. statememo's table moves to the worker with the
derivation (only one thread uses it in either mode). `state_of` no longer writes `kh1_sampler_remap` to make a u
stretch's state; it passes the switch (`kh1_drawstate_of_rm`), so the worker never writes a global the GPU thread
reads.

**Off switch:** `gsconv=0` in config.txt, `KH1_HOST_GSCONV=0` on the host: the ops as before.

**Cost on the worker:** the conversion it now does (`kh1_pipes_gc_us`, 1 put in 8 timed) and more queue traffic:
a strip of n vertices becomes 3 (n - 2) GPU vertices at most, a sprite 6 instead of 2.

## The split first (the step's first product)

Step 8's row asked for an `fnprof` split of an op's 40-55 us. `fnprof` samples the game thread only, so the split
comes from clock marks instead, as the native ops have had since 2026-11-03 (`nt_mark`): in the recording ops
gsqueue.c already times (1 in 8, x8), each mark gives the time since the op's last mark to a part. The watchdog's
new line:

```
kh1-vita: recording's GS ops: state A ms derived + B the rest; primitives C ms vertices + D the recorder;
strips E ms vertices + F the recorder; gsconv=G: the worker made H ms of them (... primitives, ... strips, ...)
```

With `gsconv=1`, C and E are only the copies into the bulk buffer; the conversion is H, on the worker.

### The 0.8.0 play run's recording ops, mapped

The 0.8.0 log's `recording ops:` addresses are the ELF's (`build/symbols/0.8.0/kh1.elf`) plus 0x28000 (`r_frame`,
`r_state`, `r_strip`, `r_prim` and `r_nat_dir` all land on their symbol's first instruction, Thumb bit set). By room,
ms a window (ops a window), 1 op in 8 timed x8:

| room | windows | `r_prim` | `r_strip` | `r_state` | GS path | `r_nat_dir` + `r_nat_dend` + `r_nat_chain` |
| --- | --- | --- | --- | --- | --- | --- |
| Traverse Town r0, First District | 25 | 141 (7,123) | 9 (199) | 37 (5,900) | **187** | 514 |
| Traverse Town r11, synthesis shop | 16 | 114 (5,985) | 29 (696) | 40 (6,357) | 183 | 454 |
| End of the World r28 | 122 | 182 (9,654) | 109 (2,537) | 26 (5,414) | **317** | 221 |
| End of the World r29 | 53 | 123 (5,380) | 87 (2,156) | 27 (5,537) | 237 | 259 |

So an `r_prim` op is ~20 us and an `r_strip` op ~43 us on the console.

**Section 6's "`nt_mark` 99" is very likely not the GS path.** `nt_mark` is the native ops' clock (pipes.c); it is
never put on the queue, so no op can run it. 0.0.152's table was mapped by hand with an offset (0x5f000), and a wrong
offset lands an op on a neighbouring symbol. In 0.8.0, `nt_mark` sits among the native ops' helpers, and 0.0.152's ELF
was not checked. If so, the GS path at the Destiny Islands horizon was `r_strip` 130 + `r_prim` 54 + `r_state` 53 =
~237 ms a window, not ~336.

### The split by part (Vita3K, Traverse Town's First District)

VPK 0.8.190 (this branch), Vita3K, `renderer=native fps=1 wide=1 frames=6400 pad=ux0:data/kh1/tt_vita.txt goto=3,0,0`,
one run with `gsconv=0` and one with `gsconv=1`; the means of the 27 watchdog windows from frame 3,000 to 6,400 (the
First District), ms a window. Vita3K's clocks are not the console's, so this is the shape, not the size.

| part | `gsconv=0` | `gsconv=1` |
| --- | --- | --- |
| state ops: draw state and pass derived | 16 | 0 (the worker's) |
| state ops: the rest (recorder state; with gsconv the copy) | 6 | 8 |
| primitive ops: vertices | 31 | 1 (the copy into the bulk buffer) |
| primitive ops: the recorder | 100 | 100 |
| strip ops: vertices | 2 | 1 |
| strip ops: the recorder | 8 | 6 |
| **the GS ops on the GPU thread** | **163** | **116** |
| the worker's conversions (`kh1_pipes_gc_us`) | 0 | 25 |
| **recording** (`rec/submit` line) | **362** | **314** |
| submit | 361 | 332 |
| GS worker busy | 423 | 414 |
| pictures/s | 33.7 | 33.8 |

So of an op's time on the GPU thread, **about 30 % was the conversion** (the state's derivation, primasm, vertex.h's
form and lift, the signature) and **about 70 % is the recorder** (the batcher's tests, the joins, the bulk put): the
conversion moves, the recorder's part does not. The worker's clock for the conversion reads about half what the GPU thread
paid (both are 1-in-8 samples x8: a put on the worker, an op on the GPU thread; why it is lower is not checked). The
worker's busy clock did not rise above run-to-run noise.

What it means on the console, by the 0.8.0 play run's table above: ~30 % of 187 ms is **~55 ms a window** in the
First District (of a GPU thread at 1,873 / 2,000), and of 317 ms ~95 in End of the World r28, where strips are a third
of the GS path. The recorder's 70 % is step 7's ground (the per-draw and per-primitive cost of the recorder).

## Checks (host)

The ARM build under qemu (`tools/vita/build.py --linux-arm --gxm`, the kh1-armx image), `KH1_HOST_VITALIKE=1`, the
GXM stand-in's picture hashes every 151st frame from 3,019 (`KH1_HOST_GXM=151 KH1_HOST_GXM_START=3019
KH1_HOST_GXM_HASH=1`), GS digests every 250 frames (`KH1_HOST_GSQ_CHECK=250`), the recording and GPU queues on.
One binary, `KH1_HOST_GSCONV=1` against `=0`:

| route | pictures | result |
| --- | --- | --- |
| Traverse Town's First District (`tt2_en.txt`, `KH1_HOST_GOTO=3,0,0`, 5,600 frames) | 18 (3,019-5,586) | **36 / 36 hash lines (display and 3D target) identical; 22 / 22 GS digests identical** |
| Destiny Islands (`shop_en.txt`, `KH1_HOST_GOTO=1,3,10`, 4,600 frames) | 11 (3,019-4,529) | **22 / 22 hash lines identical; 18 / 18 GS digests identical** |

statememo's check counts are the same on and off (344,436 state ops, 314,869 kept, 0 differ in TT), and no primitive
was short (`0 short`: the assembler always gave the vertex count the op asked for). The GS path's primitive ops
number 429,540 against 425,707: the queue joins a new op with the one before only while it fits before the ring's
end, and the ops' sizes changed, so a few joins split elsewhere. The pictures show it changes nothing.
(A first `gsconv=1` Destiny Islands run never loaded its save at frame 2,530, a known flake of the route under a loaded
VM; it was run again.)

The host's split over the whole Traverse Town run (qemu, seconds of the run's GPU thread):

| | `gsconv=0` | `gsconv=1` |
| --- | --- | --- |
| state derived + rest | 7.3 + 4.1 | 0 + 4.6 |
| primitives: vertices + recorder | 13.8 + 41.7 | 0.1 + 39.5 |
| strips: vertices + recorder | 1.4 + 1.1 | 0.2 + 3.2 |
| **GS ops on the GPU thread** | **69.4** | **47.6** |
| the worker's conversions | 0 | 33.4 |

## The Vita pair (2026-11-17, issue #144)

VPK `build/VPK/KH-Vita-0.8.220.vpk` (main at e16fb238, vitaGL 2b5f7389), on the PS Vita at 192.168.1.4 through
`tools/vita/hw_run.sh` (`HW_KEEP_APP=1`: the owner's eboot.bin and config.txt went back after each run, read back
identical). A Vita3K smoke run first (`gsconv=1`): Traverse Town from frame 2,841, to `6400 frames: stop`. Then four
console runs, alternated (on, off, on, off), Traverse Town by the usual route:

```
renderer=native fps=1 wide=1 frames=6400 skipscenes=1 goto=3,0,0 gsconv=1   (PAD=tests/host/pads/tt_vita.txt)
renderer=native fps=1 wide=1 frames=6400 skipscenes=1 goto=3,0,0 gsconv=0
```

All four reached `frames=` (390 s each) and entered Traverse Town's First District (world 3 room 0) at frame 2,838
+/- 1. The table is the mean of the 32 watchdog windows (2.005 s each) from frame ~3,040 to the run's end, ms a
window (the logs and the script that reads them, `fdwin.py`, are in the main checkout's `build/hw/0.8.220-gsconv/`):

| part | on (run 1) | on (run 3) | off (run 2) | off (run 4) |
| --- | --- | --- | --- | --- |
| state ops: draw state and pass derived | 0 | 0 | 31.6 | 31.8 |
| state ops: the rest | 19.8 | 20.4 | 10.3 | 10.4 |
| primitive ops: vertices | 4.6 | 4.7 | 41.0 | 39.9 |
| primitive ops: the recorder | 60.7 | 58.2 | 55.6 | 55.0 |
| strip ops: vertices | 3.4 | 3.6 | 8.7 | 8.7 |
| strip ops: the recorder | 13.2 | 13.9 | 13.2 | 13.6 |
| **the GS ops on the GPU thread** | **101.7** | **100.8** | **160.4** | **159.4** |
| the worker's conversions (`the worker made`) | 50.6 | 54.0 | 0 | 0 |
| **recording** (`rec/submit` line) | **571.0** | **568.7** | **620.8** | **615.9** |
| submit (`rec/submit` line) | 1,045.1 | 1,045.8 | 1,023.3 | 1,024.7 |
| of the submit, waits for the GPU (`gpu:` line) | 203.8 | 202.7 | 187.3 | 187.9 |
| the GPU thread in all (`recording:` line) | 1,616.6 | 1,615.0 | 1,644.7 | 1,641.1 |
| GS worker busy | 1,455.6 | 1,443.5 | 1,387.0 | 1,386.1 |
| the GS worker's waits for the GPU thread | 357.8 | 353.0 | 386.7 | 392.5 |
| the game's waits for the GS worker | 237.2 | 227.3 | 230.6 | 234.0 |
| pictures/s | 25.9 | 26.0 | 26.0 | 26.0 |

**The done criteria hold, so `gsconv=1` stays the default:**

- **The recording is lower with `gsconv=1` in both runs**: 571 and 569 against 621 and 616, **-49 ms a window
  (-8 %)**. The GS ops on the GPU thread fall from ~160 to ~101 ms (**-59, -37 %**), the ~55 the 0.8.0 table forecast.
  The derived state and the vertices go (31.7 + 40.5 + 8.7 -> 0 + 4.7 + 3.5); the state ops' rest rises by ~10 (the copy
  of the worker's draw state and pass) and the primitive ops' recorder by ~4.
- **The worker's busy clock rises by less than its wait**: +63 ms a window (1,450 against 1,387, +4.5 %; its own clock
  for the conversions says ~52), while it still waits ~355 ms a window for the GPU thread (~34 less than with
  `gsconv=0`). The game's waits for the worker do not move (232 against 232 ms).
- **Nothing on the screen differs**: three more runs with `frames=7000 ... shot=5900,1060,2` (on, off, on). The
  off run and the second on run each wrote the 3D target at GPU frame 5,604 (Traverse Town's arrival event, Goofy and a
  subtitle line, so GS-path text over the 3D), and the two are **identical pixel for pixel** (`tools/vita/ppmcmp.py`).
  The runs wrote no display picture and no second picture, and the first on run wrote none of its own (why was not
  looked into); the host's 36 / 36 and 22 / 22 identical hash lines above stand for the rest.

**What it does not change: pictures/s.** It stays at 26.0 on and off. Of the ~49 ms the recording saves, ~22 come
back in the submit, of which ~16 are more waits for the GPU: the GPU thread reaches the GPU sooner and waits for it.
In this route's First District the GPU thread in all is ~1,615 of 2,005 ms and the GS worker ~1,450, so neither CPU
thread is what holds the pictures; the step frees ~27 ms a window on the GPU thread for the steps after it (step 7's
recorder, which is now ~60 % of the GS ops' ~101 ms, and the native draws' recording).

## The GS path's blocks as recording runs (`gifrec=`, #325, on by default)

### Why

`w_block` is the GS worker's largest op on the console: 130-418 ms a 2 s window with `w_block_ref` and `w_qwords`
(0.8.282, `docs/emulation-map.md` row 1a). In the 0.8.287 runs (`runtime/hw-0.8.287/`, the `gs senders` line, the
addresses named against `build/symbols/0.8.287/kh1.elf` with each log's own load offset) its senders are the 2D:

| run | largest senders, ms a window (the line's 1-in-8 sampled clock) |
| --- | --- |
| tt (event and walk; `w_block` 175 ms, 4,440 ops) | an overlay's code at `0x00f228c8` (dktitle's slot in the ELF) 39, the menus' and windows' `func_001f94f0` 33, gfx/gspkt `func_00237018` 23, `func_00106000` 13, the rest 11 (logged as `func_001ff488`) |
| tt2 fight | `func_00237018` 90, `func_001f94f0` 24, the overlay's 24, `func_00106000` 15, `func_00109770` 10 |
| di3 | PPP's `func_001aa650` 86, the overlay's 37, `func_001f94f0` 33, `func_0010e4f0` 28, `func_00237018` 12 |
| Gummi flight | `func_00237018` 103, `func_00113ee0` 68, wm.x `func_00f67040` 37 (logged as `func_00106b98`), `func_001f94f0` 33 |

These logs are from before #472 and #495: a chain started by a CHCR write (the overlays' node sends, the VU0 builders)
was counted under the last `PlatDmaSend` caller, so the other rows can hold such blocks too. The Gummi name is from
#472's host runs, where all but 150 of `func_00106b98`'s 6,600 blocks in 300 flight frames were `func_00f67040`'s.

**The table's last slot (#504).** The census keeps 24 senders a window on the Vita, and its last slot also counts every
sender that finds the table full. Until #504 that slot had the name of the first sender to reach it. tt's
`func_001ff488` row is that slot, not one function: the call it names sends one tag and 5 qwords a block (71 blocks,
355 qwords in 900 di3scene frames on the host with 96 slots), and the row's 4 windows hold up to 12,000 blocks with
17,520 tags and 141 K qwords. With 24 slots the same host run gave that name 84,982 blocks, the VU0 builders'
among them. Another row of an old log can be this slot in some of its windows.

Since #504 the slot's sender is `KH1_DMA_SENDER_REST`, also when only one sender reached it: the `gs senders` lines
print "the rest", `gsprov=1` and the host's `regprov` print `ffffffff`, which is no code address. The host keeps 96 slots, enough for
di3scene's 77. The Vita keeps 24: the search is linear and runs for every block on the GS worker, and what more slots
would cost there is not measured.

Most of these 2D blocks carry no IMAGE data: GIF tags, A+D state writes and PACKED vertices (tt walk: `func_00237018` 780 blocks,
3,660 tags, 30 K packed and 20 K A+D qwords a window). The worker decoded each block as its own op (`w_block`, never
joined in the ring), and each primitive it kicked went to the recorder as its own op (`kh1_pipes_prim`: the draw
state's look `prim_state`, the conversion `gc_prim`, a recording queue put).

### What changed

`host/null/dmawalk.c` (`gs_block`, `w_grec`) and `host/null/pipes.c` (`kh1_pipes_grec_begin` / `_end`), config.txt
`gifrec=` (host `KH1_HOST_GIFREC`):

- **The walk** (game thread): a GIF channel block with no IMAGE packet's data in it (its skim saw no IMAGE tag and it
  did not start inside one) is put as a `w_grec` op, its arguments the sender and 0, so a quiet walk's consecutive
  blocks of one sender join in the ring (one op a run of blocks, usually a send's). A loud walk (`KH1_HOST_TRACE` 4 and
  up, which compares the worker's block counts with its own after each send) gives each block a number, one op a
  block. Blocks with IMAGE data stay `w_block` / `w_block_ref` ops: `img_piece`'s whole-packet rules read block bounds.
- **The worker**: `w_grec` decodes the words with the same `gif_block` on the same stream (`ws[0]`), with pipes.c's
  run hooks in place of the primitive and strip hooks (the hooks pppgpu gives `w_ppp`): a primitive kicked in the draw
  state of the one before (same PRIM, same `kh1_gs_gen`, no texture look waiting, no object texture waiting) joins the
  open run (one `r_prim_c` / `r_strip_c` op), with no `prim_state` and no put of its own. The chunks are gsconv's own
  makers (`gc_prim_chunk`, `gc_strip_chunk`), the bytes the primitive ops carried; PPP's makers (`pppsprconv`,
  `pppconv`, `pppquad`) are not used here. The op's end puts the open run.
- The GS register model gets the same writes in the same order, so GS memory, the digests and the recorder's
  primitives are the same; only how many recording ops carry them changes.
- **Repeated CLUT loads**: the menus' and the text's sprites load the same CLUT before each glyph (TEX0 with CLD 1).
  Inside `w_grec`, as inside `w_ppp`, a load whose outcome's every input is unchanged (the same TEX0, no block of GS
  memory stored or bound, no waiting block copied in, no other load since: gsmem.c `kh1_gsmem_tex0`'s `rep_*`; the
  palette answer's keys in pipes.c `on_clut`) is counted and its hooks called with no lookup (issue 223's and 229's
  `pppskip=` / `pppskip1=`, which also switch it off here; `pppskip=2` checks these loads too).
- **Counts**: `gs.blocks` (`kh1_dma_blk_n`, perfcount, and the watchdog's `gs blocks:` line) counts the `w_block`,
  `w_block_ref` and `w_ppp` blocks only, so it falls by the blocks gifrec takes. The `gs senders` line counts a
  `w_grec` op as one block of its sender.

Switches:

- `gifrec=1`, the default.
- `gifrec=0`: every block a `w_block` op and every primitive an op of its own, as before.
- `gifrec=2`: the check mode: each primitive that joins a run is also run through `prim_state` (which must put
  nothing and look up nothing) and its chunk made again with a vertex context of its own (the same bytes).

The Vita's watchdog adds a line after `natgsdirect=` (`host/vita/keys/keys_gs.c` case 20); the host prints it at the
end:

    kh1-vita: gifrec=1: B GIF blocks with no IMAGE data in O ops (Q K qwords), W left to w_block; P primitives in R
    recording runs, C CLUT loads repeated; check mode: L looked at, S put or looked up, D not the same bytes

### Measured (host, 2026-11-25)

ARM `kh1-arm-gxm` under qemu (the Vita's GPU renderer `gxm.c` on its stand-in), `KH1_HOST_GSQ=1 GPUQ=1 RECQ=1
VITALIKE=1`, GS digests every 50 frames, picture hashes every 501 frames (`KH1_HOST_GXM_HASH=1`: the display and 3D
targets); `KH1_HOST_GIFREC=0` against `1`. Run scripts and logs: `runtime/autopilot/runs/issue-325-1/`
(`hostrun.sh`; `run-tt0`, `run-tt1`, `run-ttc`, `run-it0`, `run-it1`, `run-it2`). A temporary split of the worker's
blocks with no IMAGE data (clock marks round the GS model's calls out, not committed: `diag-*.patch`) ran in the same
binaries.

| route | | gifrec=0 | gifrec=1 |
| --- | --- | --- | --- |
| tt (`tt_vita.txt`, `goto=3,0,0`, 7,000 frames: the field and its HUD) | `w_block` ops with no IMAGE data | 277,211 | 2,617 (`w_grec` 218,035 ops for 274,594 blocks) |
| | recording ops of their primitives | 483,244 | 197,018 runs |
| | picture hashes (frames 3,005-6,512) | | **24 of 24 identical** |
| | GS digests | | **140 of 140 identical** |
| items (`items_vita.txt`, 8,400 frames: the field menu's Items, Equipment and Status pages) | `w_block` ops with no IMAGE data | 1,600,788 | 23,539 (`w_grec` 1,379,430 ops for 1,577,249 blocks) |
| | recording ops of their primitives | 2,781,551 | 1,248,346 runs |
| | CLUT loads with no lookup inside `w_grec` | | 731,490 of the 2,406,115 TEX0 writes |
| | picture hashes (frames 4,007-8,015, the menus) | | **27 of 27 identical** (with and without the CLUT repeats) |
| | GS digests | | **168 of 168 identical** |

The check run (tt, `KH1_HOST_GIFREC=2 KH1_HOST_PPPSKIP=2`): 286,226 joined primitives looked at, 0 put or looked up
anything, 0 chunks not the same bytes; 310,957 CLUT loads and 190,689 palette answers that would have repeated done in
full, 0 not the same; pictures 24 / 24 and digests 140 / 140 identical to `gifrec=0`.

**What the worker's time says.** The split of `gifrec=0`'s no-IMAGE blocks (tt, qemu seconds of the run; the clock
marks themselves inflate it): 69.2 s in all, of which the recorder's primitive hook (`prim_state`, the conversion, the
put) 26.5 s, the CLUT loads under TEX0 9.8 s, the draw state's lookups (`gs_find`) 6.0 s, GS memory's sprite models
3.8 s and its draw marks 2.4 s; the rest (the GIF decode and the register model) ~21 s. The items route: 278 s, hook
106, CLUT loads 39, `gs_find` 22, sprite models 17, draw marks 10. With `gifrec=1` the hook's time did not fall
measurably (tt 25.2 s against 26.5; items 103 against 106): a primitive's cost there is its conversion and its state's
texture look, which a run keeps, not the put it saves. The VM's load moved every part's time between runs by up to
2x (the parts gifrec does not touch included), so the host does not size the CLUT repeats' gain; by count they take
30 % of the menus' CLUT loads off their lookup. The console pair below sizes both.

So gifrec moves the 2D's blocks off `gs.blocks` and their primitives into runs, with the same pictures, but it keeps
the GIF decode and the GS register model for them on the worker. What would take most of the rest off is the per
primitive work: the conversion (half the hook), the CLUT loads and the draw-state lookups, i.e. drawing these
primitives from the builders' own records (a sprite's rectangle, UV and colour) with their state written once a run,
which needs the game side (gfx/gspkt, menu/, hud/: outside this issue's files).

### The console run that should confirm it

The same build with `gifrec=0` against the default on the tt route (`tt_vita.txt goto=3,0,0`, the HUD) and a menu
route (`items_vita.txt`): the `gs worker ops` line's `w_block` + `w_grec` against `w_block` alone, the `gs senders`
line, the `gifrec=` line, `gs.blocks` (perfcount), and the GS worker's busy clock and the game's wait for it. The
pictures: `shot=` at fixed frames in the menus (items 4,000-8,000) and the HUD, both switches, compared pixel for pixel
(`tools/vita/ppmcmp.py`).
