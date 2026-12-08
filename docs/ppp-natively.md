# PPP effects natively (`pppnat`, 2026-12-02)

The goal of this track: the particle and effect system (PPP: `func_00181b30`'s traversal, the sparks, trails, magic, hit
effects, water spray) built and drawn as native Vita code, from the game's effect data to the GPU, with no GIF packet
build-and-parse and no GS model work for them; blend and order exactly as the GS model gives them. This document is the
track's log: what each step does, how it was checked, and what it measured. Earlier PPP work is in
[ppp-native.md](ppp-native.md) (ordered records, `pppref`, the bulk decoders, `pppgpu` runs) and
[native-b3870.md](native-b3870.md) (b3870's meshes on the GPU).

## Where it starts (the 0.0.242 / 0.0.243 logs)

`w_ppp_ref` is the GS worker's op for PPP's batched records. From the user's two logs (2 s windows, at least 20
pictures):

| log | room | windows | `w_ppp_ref` mean | heaviest windows |
| --- | --- | --- | --- | --- |
| 0.0.243 (`kh1.log`) | Destiny Islands 1:0 | 169 | 33 ms | 231, 202, 186, 182 ms (frames 11,025, 12,589, 6,705, 5,746) |
| 0.0.242 (`kh1.log.1`) | Wonderland 4:4 / 4:3 | 105 | 43 ms | 225, 204, 169 ms |

In the island's heaviest window (frame 11,025, the player at the shore, 1315 62 -902): 8,589 PPP sends a window,
2,258 KiB, 7,455 strips of ~4.5 vertices (`pppquad`) and 391 sprites, 11,384 CLUT loads repeated (`pppskip`): about one
textured quad a send, ~27 us a send on the worker. The game thread runs 1,470-1,720 ms a window there (the limit), the
GPU thread ~1,650.

### What sends them (host census, the beach)

The host's beach route (`beach_vita.txt` with `KH1_HOST_GOTO=1,0,0`, the PT-BR disc, `KH1_HOST_PPPDUMP=6000:4000`) dumps
6,000 records. 95 % of them come from one send, `func_00181b30`'s per-object `PlatDmaSend(D_00372908, D_00370140)`
(`src/ppp/pppsys.c` line 747): the chain of what the object's effect programs built. By form:

| first GIF tag(s) of the record | records | qwords | builder |
| --- | --- | --- | --- |
| PACKED PRE 0x5C, NLOOP 8, `[ST RGBAQ XYZF2] x 4` | 1,416 | 62 % | `func_001b3870`'s quad batches (8 quads a packet) |
| `[CLAMP_1, A+D]`, then PACKED PRE 0x54, NLOOP 1-4, `[TEX0_1, A+D, (ST RGBAQ XYZF2) x 4]` | 2,286 | 22 % | `func_001b8198`'s quads (one textured, blended quad each, its own TEX0 and ALPHA) |
| A+D x 4 (`TEX0, ALPHA, TEST, CLAMP`) | 1,217 | 3 % | `func_001b3870`'s per-command set-up |
| other PRE 0x5C counts | ~600 | 13 % | `func_001b3870` |

Both builders are already C (`host/port/vu0r_native.c`, NEON through `vu0r_v4.h`). What is not native is their
output: GIF packets that the GS worker reads back register by register through the GS model.

`pppprof=1` on the same route (x86 host, `KH1_HOST_CLOCK=2`): `w_ppp` 1,586 ms for 152,004 records and 1.96 M vertices:
records 156, registers 431, bulk vertices 998 (of them, in the recorder's hooks: draw state 118, conversion and put
557).

## Step 1: the builders write native packets (`pppnat=1`)

`func_001b8198` (sprites and quads) writes a **native packet** where its GIF packet was: the same values, without GIF
tags, A+D addresses or PACKED padding (`host/include/platform/pppnat.h`):

- each loop the builder writes (TEX0, A+D, then `[ST RGBAQ XYZF2]` qwords) is packed where it stands (`np_pack`):
  `[TEX0, ALPHA]` in one qword and two qwords a vertex (`[S, T, Q, RGBA]`, the XYZF2 words as written). A sprite takes 80
  bytes instead of 112, a quad 144 instead of 224;
- the packet's header (CLAMP_1, TEST_1 with flag 0x10, the A+D of `D_0061E830`, the tail's A+D of `D_0061E860`) becomes
  state qwords in an A+D qword's layout, so the ordering-table priority, which reads the word at `t8 - 8`, reads the same
  word as from the GIF form;
- the packet is wrapped in a GIF tag of NREG 1 NOP writes (`REGS 0xF`) with a magic word, in the same DMA packet, so the
  chain, the ordering table and the draw order are the same, and the game thread's skim and `ppp_batch.c` read it as
  before.

It is written only inside the PPP draw (`ppp.c` sets `kh1_pppnat_emit` around `kh1c_func_00181b30`). The GS worker's
`gif_block` (`dmawalk.c`) finds a native packet at a tag boundary (`kh1_np_at`) in any stream and draws it with
`gsregs.c` `kh1_gs_np_draw`: the state qwords through `kh1_gs_write`, each sprite through `kh1_gs_packed_sprite` (the
`pppsprite` loop), each quad's TEX0 and A+D through `kh1_gs_write` and its four vertices through
`kh1_gs_packed_stq_xyzf` (the `gifbulk` / `pppquad` path). No GIF tag or A+D word is decoded for them.

`pppnat=0` (config.txt; host `KH1_HOST_PPPNAT=0`) is the off switch: the builders write GIF as before. `pppnat=2` is the
check mode: the builders write native packets and the worker draws each through the GIF form it stands for
(`kh1_np_gif`) and the old GIF path, so one VPK compares both. The watchdog's line:

```text
kh1-vita: pppnat=1: B native packets built (P primitives); D drawn natively (Q primitives), G through their GIF form (check mode), R refused
```

### Checked (host, the beach)

The x86 host (`beach_vita.txt`, `KH1_HOST_GOTO=1,0,0`, 6,500 frames, `KH1_HOST_TRACE=2 QUIET=1 VITALIKE=1 GSQ=1 GPUQ=1
RECQ=1 GSQ_CHECK=50`), `tools/host/hashsum.sh`:

| run | result |
| --- | --- |
| `pppnat=1` | 58,560 native packets built (69,771 primitives), all 58,560 drawn natively, 0 refused |
| `pppnat=2` | the same 58,560 drawn through their GIF form |
| `pppnat=0`, `=1`, `=2` | **the same 130 GS digests** (state, memory, registers, commands) |

## Step 2: the quads' vertices in one pass, and func_001b3870's batches

- **The quads natively** (`gsregs.c` `np_strip`, `pipes.c` `pn_strip`): a native packet's quad is drawn as
  `gs_strip1` draws its PACKED form, but the recorder's one-pass maker (pppquad's `pq_strip`, as `pn_strip`) reads the
  native vertices (two qwords) in place: the same GS model words, counts, queue, draw bits, GPU vertices, triangles
  and signatures, and the same GS memory marks (`gs_strip_draws`), with no PACKED qwords made first. Taken where
  `gs_strip1` would be taken; anything else (a stretch, the check mode of `pppquad`, no run hooks) goes through the
  PACKED qwords and the old calls.
- **`func_001b3870`'s batches** (types 6 and 7: textured quads, eight a batch, the PPP models' quads that are 62 % of
  the beach's record qwords): packed where they stand into a native packet of form `KH1_NP_STRIP4` (`np_b3870`, at the
  channel-2 kick: two qwords a vertex for three) and drawn as one strip, as `gifbulk` takes the PACKED loops. The
  per-command A+D set-up (TEX0, ALPHA, TEST, CLAMP) stays a GIF packet for now: `func_001b3870` rewrites part of it in
  place for each command, so it cannot be packed where it stands.
- `pppnat=3` draws native packets with each quad's vertices made into PACKED qwords first (step 1's way), for an A / B
  of step 2 in one VPK.

The watchdog's `pppnat=` line counts the quads drawn in one pass and through PACKED qwords. A new `pppgame:` line gives
the PPP draw's time on the game thread (every call: two clock reads a picture) and the sends' capture in it (1 in 8
timed):

```text
kh1-vita: pppgame: T ms in the PPP draw (N calls), of it C ms capturing its sends (sampled)
```

### The builders' native packets checked against the original's GIF (selftest)

`tests/host/vu0r_native_test.c` runs each random case of `func_001b8198` and `func_001b3870` once more with
`kh1_pppnat_emit` on, and reads every packet as the GS model would (each GIF tag's start with its PRE PRIM, each
register write with its values as `kh1_gs_packed` gives them), the native packets through their GIF form
(`host/port/pppnat.c` `kh1_np_gif`), against the translation's GIF packets:

```text
vu0r_native_test: pppnat: 4000 cases, 1034 native packets read as their GIF form, 0 differ from the translation's GIF packets
vu0r_native_test: pppnat b3870: 4000 cases, 330 native packets read as their GIF form, 0 differ from the translation's
```

A deliberate fault (a colour byte packed to the wrong place) is caught at once (cases 2, 4, 6, 8 of 400).

### Host notes

- `pppnat=0`, `=1` and `=3` give the same 130 GS digests on the beach route; `=2` too except the digest at frame 5,500
  (memory only), which takes the value a slower GS worker gives there (the same as with `KH1_HOST_IMGLOG`): a timing
  race right after the room change of frame 5,497, not PPP's.
- Two host binaries that differ only in layout give different GS memory from frame 5,550 on (world 1 room 11; 917 CT32
  words in 19 pages; the uploads are the same), and which gets which value flips with the environment's strings: an
  uninitialised read of the issue 263 kind, outside PPP (`pppnat=0` shows it too). Compare runs of one binary.
- `KH1_HOST_GSQDUMP=FRAME` (host only, opt-in, `host/null/main.c`) writes that digest's 4 MiB of GS memory to
  `gsqmem.FRAME`.

### Measured (host, x86, the beach to frame 5,400, `KH1_HOST_CLOCK=2`)

`pppprof=2` (w_ppp's whole time; two runs each, three side by side in the VM):

| | `pppnat=0` | `pppnat=1` | `pppnat=3` |
| --- | --- | --- | --- |
| w_ppp | 2,010 / 2,206 ms | **1,837 / 1,921 ms** | 1,994 / 2,074 ms |
| record bytes (the game thread's capture copies them) | 103,482 KiB | **72,645 KiB (-30 %)** | 72,645 KiB |

`pppprof=1` (by part; its clock reads inflate every part): registers **750 -> 252 ms** (the GIF tags and A+D words
gone; what is left is func_001b3870's set-up packets, the other small senders and the native packets' state writes);
the native packets' drawing (counted under "bulk vertices") 1,810 ms, of it the recorder's conversion and put 867 and
draw state 207; records 257 -> 270. The conversion (each vertex to the GPU's form, each triangle's three GPU vertices and
signature) is now the largest part.

`pppnat=1` draws 114,941 native packets (491,836 primitives) on this route, 489,435 quads in one pass, 0 refused.

## Step 3 (natppp-2): the conversion four vertices at a time, and func_001b3870's set-up natively

- **The conversion** (`pipes.c` `pn_conv`, in `pn_strip`): a native strip's vertices go to the GPU's form four at a
  time in GCC's vector types (NEON `vcvt` / `vmul` / `vadd` on q registers on the Vita, SSE on the host), the same
  operations in the same order as `pc_vert` (X / Y less the pass's offset + 8, as a float, x 1/16, which is exact as
  `/ 16.0f` is, + the origin, x the scale; Z clamped, as a float, x the depth scale; the rest copied). The test for a
  vertex that repeats the one three before (`pc_same`) is gone: a repeat converts to the same bytes. `pppnat=4` is the
  check mode: every native vertex is also made by `pc_vert` and compared byte for byte (the `pppnat=` line's
  `check (pppnat=4) N vertices, B not pc_vert's bytes`).
- **func_001b3870's per-command set-up** (the END chain of an A+D tag of NREG 4 or 5: TEX0, ALPHA, TEST, CLAMP, ...)
  is sent as a native packet of state alone (form `KH1_NP_STATE`, `np_b3870_hdr`). The set-up is rewritten in place for
  each command, so the packet is written in the last 128 bytes of the first batch half, where no batch reaches (a batch
  ends 1,568 bytes into its 2 KiB half at most), and that chain is kicked instead. A set-up of another form keeps its
  GIF chain.

`vu0r_native_test`: 4,000 random func_001b3870 calls, **4,367 native packets** (batches and set-ups) read as their GIF
form, 0 different from the translation's GIF packets (func_001b8198: 1,034, 0 different).

What stays GIF in PPP's records: the traversal's own set-up sends (`pppsys.c` `D_00370140` / `D_00370170`, a few A+D
words a picture) and opdma's `func_001aa008` set-up (five A+D), which are game C in decomp; func_001ab0e0 (native C,
per-primitive packets into the ordering table, not seen on the beach).

## On the Vita: 0.0.245 (natppp-1 and natppp-2), and where PPP's time is now

`pppnat=1` ran on the Vita in 0.0.245 (with natrb-1/2 and snapblk). `kh1.log.1` (Destiny Islands 1:0, 111 windows of
exploring and fights): 291,919 native packets built and drawn, 0 refused, no effect faults seen; `kh1.log` (Wonderland
4:3 / 4:4 / 4:8): 270,128. The worker's ops summed over the log (`gs worker ops`, addresses less the 0x44000 code
offset, `build/symbols/0.0.245/kh1.elf`):

| island, 111 windows | ms | calls | heaviest window |
| --- | --- | --- | --- |
| `w_gpu_frame` (the worker waiting for the GPU thread's recording) | 33,983 | 11,463 | 2,205 |
| `w_grec` | 25,317 | 292,725 | 2,550 |
| `w_nmap` | 17,187 | 10,692 | 743 |
| `w_native_dir` | 9,772 | 417,286 | 190 |
| `w_ppp_ref` | 5,433 (49 a window) | 97,104 | 203 |

`pppgame:` (the PPP draw on the game thread) summed 19,619 ms over the same 111 windows (177 a window).

One heavy window in a fight (frame 4,535, 57 pictures):

| thread (core) | busy ms of 2,000 | PPP in it |
| --- | --- | --- |
| game (0) | 1,729 (and sound mix's 315 on the same core) | `pppgame` 312 (5.5 a picture), of it capture 22 |
| GS worker (1) | 1,995 busy, of it `w_gpu_frame` 756-1,017 waiting for the GPU thread | `w_ppp_ref` 116-127 |
| GPU thread (2) | recording 2,021; "the GS worker waited 928 ms for it" | (its share of the strips' draws) |

The split line: 1,328 ms the game's code, 523 the DMA walks, 152 waiting for the GS worker. The worker is not the
limit: it waits for the GPU thread for about half of each window, and core 1 has ~850 ms a window spare (worker 948
ms of own work, sound ticks 141, sound out 52). The limits are core 0 (the game thread with the sound mix) and the GPU
thread's recording. Moving `w_ppp_ref`'s work to either of them would cost pictures; taking it off the worker alone
gains nothing while the worker waits for the GPU thread. PPP's cost on the limiting thread is `pppgame`'s ~5.5 ms a
picture in fights: the traversal and the particles (`func_00181b30`, `func_00180ab8` / `00180b40` / `00182ec0`), and
the builders (`func_001b8198` ~0.7 ms a picture and `func_001b3870` 2.7-5.1 at the island in 0.8.170's `vu0rtime=1`
tables, [game-thread-tables.md](game-thread-tables.md); b3870's are not all PPP's).

## What is left: PPP on the game thread (host profile, 2026-12-03)

The track ends here: the GS side is native (`pppnat=1`, 0 refused on the Vita) and the worker's `w_ppp_ref` is not on
the critical path (above). What PPP still costs is the PPP draw `func_00181b30` on the game thread, `pppgame`'s 177 ms
a window at the island and ~312 ms in fights (0.0.245). It is the game's own C: it steps the effects as it draws them.

Where that time goes, from scratch timers around `func_00181b30`'s calls (not kept in the tree), on the x86 host
(`beach_vita.txt`, `KH1_HOST_GOTO=1,0,0`, `KH1_HOST_CLOCK=2 KH1_HOST_VU0RTIME=1 KH1_HOST_VU0RNAT=0x151`, the first
4,096 draws; emulated x86 thread time, so take the shares, not the ms):

| part of `func_00181b30` | ms | share |
| --- | --- | --- |
| `func_00183878`: the effects' programs (`pppStepPrograms`: each class's frame and draw functions, the builders in them) | 12,873 | 68 % |
| `func_00180ce0` / `func_00180e10`: the shared textures and CLUTs loaded again each draw (`func_00180ab8` / `PlatGsExecLoadImage`) | 3,268 | 17 % |
| `func_00180c20`: each object's own textures loaded again (`func_00180ab8`) | 1,446 | 8 % |
| set-up (`func_00180ea0`, `func_001aa008`, `func_001aa8d0`, the heap, `func_0017f948`) | 431 | 2 % |
| the object matrices `func_00180280`, `func_00180d50`'s CLUTs, the rest | ~300 | 2 % |
| all of `func_00181b30` | 18,977 | |

Over the whole run `vu0rtime` gives `func_001b8198` 3,465 ms (all of it PPP's) and `func_001b3870` 8,015 ms (models'
and PPP's), so the sprite builder is about a sixth of the PPP draw and the rest of the programs is the effects' own
step and draw code (`func_00180ab8` / `00180b40` / `00182ec0` and the classes in `src/ppp`).

Candidates, none built:

- **The texture loads, a quarter of the draw.** `func_00180ce0` reloads every shared PPP image each draw and
  `func_00180c20` each object's. They go through `PlatGsExecLoadImage` to the load path (`ldgen`'s "small loads kept on
  the game thread", which samples each image to find it unchanged). A per-image "uploaded, unchanged since" memo keyed by
  the image's address and a write generation would skip the sample and the copy. It has to hold the GS memory exact:
  the loads also restore pages other draws overwrote, so a skipped load is only safe when its destination pages were
  not written since (the GS model's page stamps).
- **The builders.** `func_001b8198` (~1/6) is native C already; NEON on its vertex loop would gain a part of that.
- **The class step and draw code** (~half of the draw): the game's C, spread over many classes; only a per-class
  profile (a timer around `pppStepPrograms`' `frame` / `draw` calls, keyed by function) can rank them. The scratch
  version was written but not run.
- On the Vita, `vu0rtime=1` in config.txt gives the builders' real ms in the `vu0r` line, next to `pppgame:`.
