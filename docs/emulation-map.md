# What runs natively on the Vita, and what is still emulated PS2 (2026-11-18)

A study of kh1-decomp against the port: for each PS2 component the game uses, whether the Vita runs it as native
code, as a thin model, or as an emulation fed the game's original packets or instructions. Nothing was built or run
for this document. The defaults are read from the code at `9932bd8` (branch `fix/shader-bug-waterfall`). The costs are
copied from [road-to-30.md](road-to-30.md) section 2 and the docs it cites, from builds 0.5 to 0.8, and were not
measured again.

"Emulated" has road-to-30's meaning: the port keeps a model of a PS2 component and feeds it the game's packets or
instructions, instead of the game's data reaching the Vita's API directly.

## The shape of a frame

The game's code is native: 6,982 of the main ELF's 6,988 functions are byte-matched C compiled for the ARM, and the 12
overlays run as native C. But that code still builds **PS2 packets**: DMA chains, VIF codes, GIF packets and textures
in GS formats. The port takes those packets through models of the hardware. The `nat*` paths are shortcuts that skip
parts of that flow.

```
game code (ARM) -> DMA / VIF chains -> dmawalk.c (EMULATED, game thread)
   +- 3D: VU1 program -> native draw nd_* (GPU)     [map: natmap skips the walk]
   +- GIF: GS registers + 4 MB of GS memory (EMULATED, GS worker, core 1)
          -> recorder -> vitaGL -> GPU (native)
sound: the IOP driver (LIBSSL.IRX) translated + an SPU2 model (EMULATED)
```

## 1. Component by component (the Vita's defaults)

Legend: **native** = the Vita's own code or API; **model** = a thin stand-in for PS2 behaviour; **emulated** = see
above.

| PS2 component | State | Where |
| --- | --- | --- |
| Game code (EE): `src/ai`, `camera`, `coll`, `event`, `game`, `menu`, `obj`, `vm`, ... | native | `src/`; 6 functions from drafts checked against the original (native-plan.md "The main ELF's last six functions") |
| Sony's SDK (`src/sdk`, 721 functions) | replaced | `host/port/sdk_host.c` and the Vita's libc (newlib's `rand` kept); `tools/host/census.py` leaves `src/sdk` out |
| `src/asm`'s 33 functions | hand-written C | `host/port/asm_c.c`, `tasks.c`; except the seven VU0 builders (below) |
| 12 overlays (wm, gb, the summons, xl_limit, title, movie front end, floor break) | native C | 187 functions from near-miss drafts, checked in PCSX2 on ten routes, not byte-matched (native-overlays.md) |
| EE kernel: threads, semaphores | native | `host/port/tasks.c`, `host/null/threads.c` |
| VBlank / INTC | model | the vblank hook with `gametime` (game-time.md) |
| VU0 macro mode (inline COP2) | mostly native | C / NEON through `platform/vu.h`, with a modelled register file `PlatVu0` for the ops kept across calls (`PlatVu0Fmac`, `Lq`, `Sq`) |
| VU0 micro P21 (Euler to matrix) | C | `host/port/vu0.c` `PlatVu0RotRows` |
| CDVD | native | file reads of the user's ISO (`host/port/cd_image.c`, `cdbulk=1`) |
| IPU / movies | native | the port's own MPEG-2 intra decoder with NEON (`host/port/moviedec.c`, `host/vita/movie.c`) |
| Memory card | native | the card's files in a folder (`host/port/mc_dir.c`) |
| Pad | native | `host/vita/pad.c` |
| Display and flip | native | `host/vita/display.c` |
| Rasterisation | native | the GPU through vitaGL |
| **DMA + VIF1** | emulated | `host/null/dmawalk.c`, game thread |
| **GIF + the GS's registers and memory** | emulated | `host/null/gsregs.c`, `gsmem.c`, `pipes.c`, the GS worker |
| **IOP + the sound driver** | emulated | the disc's LIBSSL.IRX, translated to C at build time, the interpreter as fallback (`host/port/iop.c`) |
| **SPU2** | hardware model | `host/port/spu2.c` in C / NEON; the Vita's NGS is not used |
| SIF RPC | model | `kh1_iop_rpc` in `host/port/iop.c` |

### VU1 programs (roles from decomp/docs/renderer-spec.md section 2)

| Program | State |
| --- | --- |
| P0-P8, P10-P16, P18, and the Gummi programs C0, C1, C3 (P100, P101, P103) | native GPU draws (`nd_*` in `host/port/vu1_draw.h` and `vu1_draw_rest.h`), all on by default |
| P17 (renderer B: skinned, flat colour, full clipping), P19 / P20 (three models' object scripts: tz12, he03 / he07, pc05 / pc15) | emulated: VU1 microcode translated to C (`out/gen/vu1_tr.c`) |
| Gummi C2 / C4 (P102, P104) | translated; dead code on the disc |
| P9 (VU1's random seed), P21 (VU0) | never run on the port's VU1 |

Even the native programs still receive their data through the DMA / VIF walk (unpacks into the VU memory model, or
natchain's held unpacks) and the GS's state. Only the microcode's execution and the rasterisation were replaced. A
native draw that declines a run (counted as "handed back") falls back to the translated program.

The dispatch is `host/port/vu1.c` `start_run`; the defaults are in `vu1_draw.h` (`kh1_vu1_draw_p*`) and
`vu1_draw_rest.h:41` (P5-P8 and P16).

### VU0 builders (`src/asm/vu0_render_*.s`, `host/port/vu0r.c`)

| Builder | State |
| --- | --- |
| `func_001b8198` (trails and sprites), `func_001b3870` (models) | native C (`vu0rnat=0x50`, `host/port/vu0r_native.c`); b3870 also draws on the GPU (`b3870gpu=1`, native-b3870.md) |
| `func_001ab0e0`, `func_001b6910` | emulated: translated, with VU flag emulation (`vu0r_fast.c`); 21 % and 24 % of the game's profile rows in the Dive's fights (host) |
| `func_001ae010`, `func_001afac0`, `func_001b1ab8` | translated; never seen running in the Vita logs |

## 2. What is not native, by cost

Vita ms of a 2 s watchdog window (30 pictures/s needs each thread under ~1,000). Sources as road-to-30.md section 2.

| # | Emulated piece | Thread | Measured cost | What would replace it |
| --- | --- | --- | --- | --- |
| 1 | **The GS worker**: every GIF packet, image load, CLUT load and local copy run against the GS memory model | core 1 | 707-1,063 (Destiny Islands 707, Traverse Town 869-921) | stage 7 (road-to-30.md section 5); today the worker is the cheapest use of core 1, and taking it off cost pictures both times it was measured |
| 2 | **The DMA / VIF walk** (tag by tag, unpacks into VU memory) | game | 559-863; at the island grid P3 193 and renderer B's meshes 200 | native calls from the game's draw code, as natmap did for the map |
| 3 | **Renderer B (objects)**: the game still builds and sends each part's packets; natcall, natone and natbjoin shorten the path, and `natobj=2` (the Vita's default since 0.0.167, `host/vita/main.c`; the host's is 0) draws 40-88 % of the parts from GPU meshes but still takes the send and replays the VU state | game, worker, GPU | ~820 across the threads before natobj (~27 ms a picture, native-objects-renderer.md); the walk 302-389 in the First District with `natobj=0`; with `natobj=2` not measured | the parts taken at the game's call ([dma-vif-native.md](dma-vif-native.md) step 1) |
| 4 | **The GS path's draws**: HUD, 2D, text, effects, PPP particles | worker, GPU recording | recording ~246; `w_ppp` 145 and the 2D GIF 86 on the worker (0.5.0) | ops recorded from the builders' records; `gsconv` already moved the vertex conversion (gs-conv-worker.md) |
| 5 | **Uploads into render targets** and the per-frame GS memory copy for the GPU thread | GPU, worker | 150-257, plus ~74 for the copy (0.5.0) | per-block stamps (upstamp / pendid already cut part) and targets read from their sources |
| 6 | **Textures and CLUTs**: they enter GS memory, the texture cache decodes from it | worker | lookups ~89 and CLUT loads ~25 (island, 0.0.135) | `texsrc` / `objtex` already key by source; the map's T3 (textures straight from the file) is not done (native-map-renderer.md) |
| 7 | **The IOP driver and the SPU2** (550 M IOP instructions in 139 s) | sound threads | 415-482 | nothing planned: the driver stays the disc's (native-plan-stages-8-9.md) |
| 8 | **Full-screen effects** (blurs, frame copy, the `StoreImage` capture) | worker, GPU | not measured apart | they read GS memory; they go with item 5 |
| 9 | Translated VU0 builders `ab0e0`, `b6910` | game | not measured on the Vita | hand-written forms, only if a fight stretch needs them |
| 10 | Translated VU1 P17, P19, P20 | game | rare: no measured route reached them | P17 would follow the other programs' pattern |
| 11 | The map's leftovers: sphere-map cells still walked; P2's native set-up not checked on the Vita; with `natp23eye=0` the batches behind the eye go back to the GS path | game | small | natmap |

## 3. The root cause

What keeps the emulation is mostly the **data**, not the code. The models, maps and textures on the disc are in the
PS2's formats (VIF packets, PSMT4 / PSMT8 textures with CLUTs). As long as the game builds packets from them, something
has to read those packets.

The pieces that really left the emulated path are the ones that read the files directly and take the game's draw call:

- **natmap** did it for the map (native-map-renderer.md, on by default since 2026-11-15);
- **natobj** would do the same for the objects, so it is the next large lever;
- the 2D and PPP draws recorded from the builders' records are what would let the GS worker be retired (stage 7).

## Keeping this current

When a piece changes state (a `nat*` switch on by default, a translated program given a native form, the worker
retired), update its row in section 1 or 2 with the switch and its source. The costs belong in road-to-30.md; this file
only says what is emulated and where.
