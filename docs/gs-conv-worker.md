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

## The Vita pair (owed)

VPK `build/VPK/KH-Vita-0.8.191.vpk`: this branch merged with main (so with the item names' fix of #128); 0.8.190
is the same GS code on the older decomp pin, the build the Vita3K pair above ran. Both are also in the main checkout's
`build/VPK/`. Two runs a side, alternated (on, off, on, off), Traverse Town by the usual route (`skipscenes=1`, as
tt-route-skipscenes.md says the route needs):

```
renderer=native fps=1 wide=1 frames=6400 skipscenes=1 pad=ux0:data/kh1/tt_vita.txt goto=3,0,0 gsconv=1
renderer=native fps=1 wide=1 frames=6400 skipscenes=1 pad=ux0:data/kh1/tt_vita.txt goto=3,0,0 gsconv=0
```

Read per window in the First District: the `rec/submit` line's recording, the `recording's GS ops` line, the `gs
worker` busy line and the waits for the GPU thread, pictures/s. Done when the recording is lower with `gsconv=1` in both
runs, the worker's busy clock rises by less than its wait, and nothing on the screen differs.
