# What runs natively on the Vita, and what is still emulated PS2 (2026-11-24)

> Current summary (2026-12-08): [native-status.md](native-status.md). This file keeps the 2026-11-24 detail.

A study of kh1-decomp against the port: for each PS2 component the game uses, whether the Vita runs it as native
code, as a thin model, or as an emulation fed the game's original packets or instructions. Nothing was built or run
for this document. Phase 7 (native) files its backlog from section 3.

- **Defaults** are read from the code at `30841da8` (`develop`, 2026-11-24); every switch carries its `file:line`.
  The Vita's own overrides of a host default are in `host/vita/main.c` `config()` (lines 6070-6100).
- **Costs** are the console's only (kb `method: A counter win in an emulator is not a console win`: Vita3K figures
  are not costs). Sources:
  - **R282** = `runtime/hw-0.8.282/RESULTS.md` (0.8.282, autopilot `6571fe8a`, 2026-11-24), **R274** =
    `runtime/hw-0.8.274/RESULTS.md`, **R261** = `runtime/hw-0.8.261/RESULTS.md`. These are in the owner's checkout,
    outside Git.
  - **L282** = the 0.8.282 runs' own logs, `runtime/hw-0.8.282/<run>/kh1.log`: the mean of every watchdog window
    wholly inside the scene's frame range (tt event 3,628-5,658: 19 windows; tt walk 6,008-6,850: 7; dj 3,030-4,421:
    12; di3 2,900-7,456: 39; dc2skip 1,527-3,337: 16). These means were worked out for this document, so they are
    **(arith.)**. R282's thread totals are quoted where both exist.
  - **DV** = [dma-vif-native.md](dma-vif-native.md) "What is left of channel 1" (0.0.208 / 0.0.211, 2026-11-23).
- The GS worker's `gs worker ops` line and the walk's `walk senders` / `gs senders` lines print code addresses. They
  were named here with `arm-vita-eabi-addr2line` on `build/symbols/0.8.282/kh1.elf`, the address less the run's load
  offset (tt 0x40000, dj 0x57000, di3 0x11000, dc2skip 0xd000; each found from `w_gpu_frame`, the op that runs once a
  frame). A `walk senders` address is a return address, so the name is the function that called the send.
  **Before #472 (2026-12-23) that held for `PlatDmaSend` only**: a chain started by a CHCR write
  (`PlatDmaPutVif1Chcr`, `PlatDmaPutGifChcr`) was counted under whichever function had called `PlatDmaSend` last, so
  older logs name the wrong function for renderer A, the shadows' set-ups, the Gummi overlays and the VU0 builders'
  GIF sends. The channel-1 names below are corrected from #472's host runs (`runs/issue-472-1/names.txt`); L282's
  channel-2 figures by sender are as logged.
- "ms a window" is of the watchdog's 2 s window. "not measured" means no console figure exists.

"Emulated" has road-to-30's meaning: the port keeps a model of a PS2 component and feeds it the game's packets or
instructions, instead of the game's data reaching the Vita's API directly.

**What stays emulated by design (the owner, 2026-11-24):** the IOP sound driver (LIBSSL.IRX, translated) and the SPU2
model. Everything else that is a PS2 model is phase 7's: renderer B (natobj) to completion, the DMA / VIF walk replaced
by native calls (this overrides the 2026-11-23 "Step 5 is not planned" decision in dma-vif-native.md), and the GS
worker retired (stage 7, [road-to-30.md](road-to-30.md) section 5). Each goes one switch at a time, the old path kept
behind its switch until a console pair has run the new one.

## The shape of a frame (2026-11-24)

The game's code is native: 6,982 of the main ELF's 6,988 functions are byte-matched C compiled for the ARM, and the
12 overlays run as native C. That code still builds **PS2 packets**: DMA chains, VIF codes, GIF packets and textures
in GS formats. Since 2026-11-18 most channel-1 (VIF1) senders are taken **at their send** by a native path, but the
send still reaches `kh1_dma_walk`, and the native paths keep the VIF1 / VU1 state model up to date for the senders
that are still walked.

```
game code (ARM)
 |- renderer B (mdlgs): parts drawn by natobj at the game's call (func_0015ff78 state 4)  [native, GPU meshes]
 |     header / program owed (bowe=2, bcall=1); refused parts -> their chain -> walk
 |- map grid chains: natmap at the game's draw task, not sent (natmapcall=3, natmapop=1) [native, room on the GPU]
 |- renderer A and the shadows' set-ups (func_00108d90), shadow END blocks (func_00127500): taken at the send
 |     (raset=4, natp1call=1, natfar=2); the set-ups WRITTEN at their send, never paid
 |- Gummi: chains taken at the send (gumsend=3, gumcall=3), still fed to the VIF1 / VU1 model
 |- effects P6-P8: would be walked; 0 sent on the gate routes (#320)
 |- GIF (channel 2): walked, GS packets queued for the GS worker
 v
 GS worker (core 1): GS registers + 4 MB of GS memory (EMULATED): GIF blocks, PPP, image and
 CLUT loads, texture lookups, the frame copy of GS memory for the GPU thread
 v
 GPU thread: recorder -> vitaGL -> GPU (native); still reads the frame copy (uploads into
 targets, loose textures, CLUT readbacks)
sound: the IOP driver (LIBSSL.IRX) translated + an SPU2 model (EMULATED, stays by design)
```

## 1. Component by component (`develop`'s defaults on the Vita)

Legend: **native** = the Vita's own code or API; **model** = a thin stand-in for PS2 behaviour; **emulated** = see
above.

| PS2 component | State | Where; the switch and its default |
| --- | --- | --- |
| Game code (EE): `src/ai`, `camera`, `coll`, `event`, `game`, `menu`, `obj`, `vm`, ... | native | `src/`; 6 functions from drafts checked against the original (native-plan.md "The main ELF's last six functions") |
| Sony's SDK (`src/sdk`, 721 functions) | replaced | `host/port/sdk_host.c` and the Vita's libc (newlib's `rand` kept) |
| `src/asm`'s 33 functions | hand-written C | `host/port/asm_c.c`, `tasks.c`; except the VU0 builders (below) |
| 12 overlays | native C | 187 functions from near-miss drafts, checked in PCSX2 (native-overlays.md) |
| EE kernel: threads, semaphores | native | `host/port/tasks.c`, `host/null/threads.c` |
| VBlank / INTC | model | the vblank hook with `gametime` (game-time.md) |
| VU0 macro mode (inline COP2) | mostly native | C / NEON through `platform/vu.h`, with a modelled register file `PlatVu0` |
| VU0 micro P21 | C | `host/port/vu0.c` `PlatVu0RotRows` |
| CDVD, IPU / movies, memory card, pad, display | native | `cd_image.c`, `moviedec.c` / `host/vita/movie.c`, `mc_dir.c`, `host/vita/pad.c`, `host/vita/display.c` |
| Rasterisation | native | the GPU through vitaGL |
| **DMA + VIF1 (channel 1)** | emulated, mostly bypassed | `host/null/dmawalk.c` `kh1_dma_walk`, game thread. Senders taken at the send: "Native paths" below. Gummi's too since #421 (`gumsend=3`). Still walked: effects (0 on the gate routes, #320), refused renderer B parts, renderer A far blocks whose key changed |
| **VU1 (state and programs)** | emulated model; programs native or translated | `host/port/vu1.c`: VU memory, VF / VI registers, TOPS, STCYCL kept for every send. Programs: `vu1tr=1` (`vu1.c:1435`) translated C, `vu1nat=1` (`vu1_nat.h:12`), `natsetup=1` (`vu1_nat.h:2660`) set-ups as C. 0 runs on the interpreter in every 0.8.282 scene (L282 `vu1 runs`) |
| **GIF (channel 2)** | emulated | walked by `dmawalk.c`, put on the GS worker's queue (`gifref=1` `dmawalk.c:648`, `p2ref=1` `dmawalk.c:1355`) |
| **GS registers and memory** | emulated | `host/null/gsregs.c`, `gsmem.c`, `gsimage.c`, `pipes.c`, on the GS worker (`gsworker=1`, `host/vita/main.c:1152`; 2 runs the ops on the game thread, 0 on the GPU thread) |
| **IOP + the sound driver** | emulated, **stays by design** | the disc's LIBSSL.IRX translated to C at build time (`host/port/iop.c`; `iopcb=1` `iop.c:112`) |
| **SPU2** | hardware model, **stays by design** | `host/port/spu2.c` in C / NEON; its threads float over cores 0-2 (no `sndcore=` line; `host/vita/main.c:928-932`, `host/vita/audio.c:60`) |
| SIF RPC | model | `kh1_iop_rpc` in `host/port/iop.c` |

### Native paths and their switches (all on by default on the Vita)

What each takes off the model, and what still goes through it. Counts are a tt walk window (L282, 6,008-6,850)
unless said.

| switch (default, file:line) | takes | what still goes through the model |
| --- | --- | --- |
| `natobj=2` (host 0: `host/port/natobj.c:91`; Vita 2: `host/vita/main.c:6082`), with `natobjprog` P18 / P11 / P15 / P10 / P13 (`natobj.c:639`), `natobjmb=8` (`natobj.c:640`), `natobj13=1` (`natobj.c:370`), `natobjfd=1` (`natobj.c:373`), `natobjvu=1` (`natobj.c:635`), `natobjf=1` (`natobj.c:929`), `natobjpack=1` (`natobj.c:97`) | renderer B's parts drawn from GPU meshes at the game's call (`func_0015ff78` state 4); the part's chain is not built or sent, its bone matrices not copied | `kh1_vu1_obj_draw` (`vu1.c`) still replays per packet the TOPS swaps and slot loads the chain would leave; in di3 1,910 B programs a window are paid on the VU, as many as natobj13's skinned parts (L282 `bowe=2`, `[O4] natobj13`); refused parts (over 31 bones, reserve full) go on their chain to the walk |
| `bowe=2` (`host/null/dmawalk.c:2939`), `bcall=1` (`dmawalk.c:3055`), `natbsend=1` (`dmawalk.c:2816`) | renderer B's header (`func_0015f798`) and program (`func_0015fc00`) taken at the game's call and owed | an owed program is paid (run on the VU) before a B mesh chain that is walked, and before any other send that reads its state; P10's set-up kicks one RGBAQ packet (DV step 3) |
| `natmap=3` (`host/port/natmap.c:341`), `natmapcall=3` (`dmawalk.c` `kh1_dma_nmc_call`; 2 until #318), `natch=1` (`host/ovr/natch.c`), `natmapop=1` (`dmawalk.c:2061`), `natmapc4=1` / `natmapc5=1` (`natmap.c:1149-1150`), `natmapmemo=1` (`natmap.c:809`), `natmapc2=5` (`host/port/vu1.c:2023`) | the six grid chains (P0 x2, P2 x2, P3 x2) drawn from the room at the game's draw task (grideff.c `func_00107d30`; at the chain's send with `natmapcall=2`), set-ups left out, cut cells drawn whole | none walked (L282: "cells walked in them 0" in tt, dj and di3; 7 a window in dc2skip); the two PATH1 marks still put on the GS worker; the chain no longer reaches `kh1_dma_walk` (#318), and only P2's is still built (P0's and P3's lists point into the map's cell table, `natch=1`) |
| `raset=1`, `natp1call=1` (`dmawalk.c:3275`), `natfar=2` (`natmap.c:1664`) | renderer A's draw-list node (`func_00108d90`, mdlpkt.c): set-up owed with its state from the game's data, the far block drawn by natfar; the shadows' END blocks (`func_00127500`) drawn from their words | every owed set-up is **paid** on the VU (owed = paid in every scene: 634 a window in tt walk); a far block whose key changed is walked (98 a window); the shadows' set-ups are paid |
| `natchain=1` (`vu1.c:101`), `natcall=1` (`vu1.c:155`), `natone=1` (`vu1.c:372`) | a B mesh chain that is still sent: handed to VU1 as one op, no tag reader | the VU programs' native forms parse the payload from VU memory |
| `natp0`, `natp4`, `natp11`, `natp15`, `natp23`, `natp10` = 1 (`host/port/vu1_draw.h:21-34`), `natp12` (`:364`), `natp1` (`:993`), `natp13` (`:3722`), `natp14` (`:4566`), `natgummi` / `natgummi3` (`:1715`, `:1726`), P5-P8 and P16 (`vu1_draw_rest.h:41`) | the VU1 program's output drawn on the GPU (`nd_*`) instead of run | the data still arrives in the VU memory model (unpacks) unless natobj / natmap took the sender |
| `natp23eye=0` (`vu1_draw.h:1157`), `natp23lift=1` (`vu1_draw.h:1170`) | | a P2 / P3 batch with a vertex behind the eye is handed back to the program and the GS path; 0 such batches in any 0.8.282 scene (L282 `natp23eye`) |
| `gumcall=1` (`dmawalk.c:2505`), `gumfast=8` (`dmawalk.c:2519`), `gumhand=1` (`host/port/natdraw.c:2446`) | a Gummi batch's CALLed chain replayed from its record; code words checked 1 frame in 8 | the replay still feeds VIF1 / VU memory and `nd_gum` parses it; the chains around it are taken at their send since #421 (`gumsend=3`) |
| `vu0rnat=0x150` (`host/port/vu0r.c:84`), `b3870gpu=1` (host 0: `host/port/b3870mesh.c:509`; Vita 1: `main.c:6087`), `b3870tri=1` (host off: `b3870mesh.c:55`; Vita 1: `main.c:6092`) | VU0 builders `b8198` and `b3870` as native C; b3870's flag-4 models and type 2 projected on the GPU | builders `ab0e0`, `b6910` translated (`vu0rfast=1`, `vu0r.c:74`) |
| `objtex=1` (`dmawalk.c:714`), `texsrc=1` (`host/null/gsmem.c:1897`), `clutsrc=1` (`gsmem.c:2780`), `snapsrc=1` (`gsmem.c:1914`), `pendsrc=1` (`gsmem.c:4052`), `srcsig=2` (`gsmem.c:2007`), `ldgen=1` / `ldtrust=1` (`host/null/gsimage.c:214`, `:231`), `upstamp=1` (`host/vita/vitagl.c:1820`) | textures, CLUTs and uploads keyed by their EE source | the uploads still enter GS memory on the worker; the GPU thread still reads the frame copy (section 3c) |
| `pppnative=1` / `pppref=1` (`host/port/ppp.c:26`, `:63`), `pppgpu=1` (`host/null/pipes.c:1639`), `gsconv=1` (`pipes.c:756`), `hudmemo=1` (`dmawalk.c:593`) | PPP particles handed by reference and put as one op a run; the GS path's vertex conversion on the worker | every PPP batch and 2D packet still decoded through the GS register model on the worker |
| `ldsrc=0` (`gsimage.c:99`) | off: large uploads bound to their EE copy | |

### VU1 programs (roles from decomp/docs/renderer-spec.md section 2)

| Program | State | Dispatch |
| --- | --- | --- |
| P0-P8, P10-P16, P18; Gummi C0, C1, C3 (P100, P101, P103) | native GPU draws (`nd_*`), all on by default | `host/port/vu1.c:1897-1912` (`start_run`) |
| P17 (skinned, flat colour, full clipping), P19 / P20 (object scripts) | P17 translated. P19 / P20 native by default with translated fallback | `vu1.c` calls `nd_rest` in `vu1_draw_rest.h` for P19 / P20. See [room doors #373](native-objects-renderer.md#room-doors-373) |
| Gummi C2 / C4 (P102, P104) | translated; dead code on the disc | |
| P9 (VU1's random seed), P21 (VU0) | never run on the port's VU1 | |

The set-up programs (the MSCAL 0 runs of P0 / P1 / P2 / P3 / P4) run as C (`natsetup=1`) whenever an owed set-up is
paid. Per window the VU programs cost 5-31 ms (L282 `vu1:` line: tt event 31, tt walk 19, dj 15, di3 30, dc2skip 5)
over 18,692-75,294 runs, 0 interpreted.

### VU0 builders (`src/asm/vu0_render_*.s`, `host/port/vu0r.c`)

| Builder | State | 0.8.282 calls a window (L282 `vu0r=` line) |
| --- | --- | --- |
| `func_001b8198` (trails and sprites), `func_001b3870` (models) | native C (`vu0rnat=0x150`); b3870 on the GPU (`b3870gpu=1`, `b3870tri=1`) | b8198 5,537-7,469, b3870 764-1,865 in tt and di3; 0 in dj and dc2skip |
| `func_001ab0e0` | translated, VU flag emulation (`vu0r_fast.c`) | 33 (tt event), 38 (tt walk), 0 in dj, di3, dc2skip |
| `func_001b6910` | translated | 0 in every 0.8.282 scene |
| `func_001ae010`, `func_001afac0`, `func_001b1ab8` | translated | 0 in every 0.8.282 scene |

## 2. What is not native, by cost (0.8.282)

ms of a 2 s window on the console. Five columns: tt event / tt walk / dj fight / di3 cutscene / dc2skip.

| # | Emulated piece | Thread | Cost on 0.8.282 | Source | What replaces it |
| --- | --- | --- | --- | --- | --- |
| 1 | **The GS worker** (all of it) | core 1 | CPU 756 / 872 / 844 / 886 / 621; busy, its waits for the GPU thread included, 1,321 / 955 / 1,449 / 1,065 / 744; the game's waits for it 398 / 26 / 518 / 89 / 179 | R282; L282 `gs worker:` (arith.) | stage 7; section 3c |
| 1a | - GIF blocks (`w_block` + `w_block_ref` + `w_qwords`) | GS worker | 130 / 192 / 418 / 260 / 344 | L282 `gs worker ops` (arith.) | 2D / GS-path draws recorded from the builders' records |
| 1b | - native payloads' and map ops' GS side (`w_native_dir` + `w_nmap` + `w_path1`) | GS worker | 311 / 373 / 185 / 367 / 105 | same | the native ops handed to the recorder without the GS register model (only the PATH1 marks' order kept) |
| 1c | - PPP particles (`w_ppp_ref`) | GS worker | 106 / 66 / 65 / 63 / 4 | same | PPP draws recorded from pppgpu's runs, no GIF decode |
| 1d | - image loads (`w_load_gen` + `w_load_big`) and texture slots (`w_objtex` + `w_qwords_p2ref`) | GS worker | 128 / 140 / 103 / 108 / 83 | same | uploads bound to their EE source, no GS memory store unless read back |
| 1e | - CLUT loads; texture lookups | GS worker | CLUT 58 / 64 / 76 / 35 / 46 ms (14,080 / 13,695 / 17,010 / 9,376 / 10,873 loads); lookups 76 / 135 / 128 / 130 / 124 ms | L282 `gs worker's CLUT loads` | CLUTs and textures keyed by source only (`clutsrc`, `texsrc` already do part; loads by source since #327); the lookups' half: section 3c, "Source-keyed lookups" (#401) |
| 1f | - the frame copy of GS memory for the GPU thread (in `w_gpu_frame`) | GS worker | copies 83 / 90 / 106 / 100 / 38 ms; 1,333 / 1,408 / 1,366 / 1,440 / 510 pages | L282 `gs worker's frame op`, `gpu thread:` | goes when nothing on the GPU thread reads GS memory |
| 1g | - local copies (texanim) | GS worker | 0 / 0 / 0 / 2 (53 copies) / 0 (7) | L282 `lzcopy` | copies done on the GPU or from sources |
| 2 | **The DMA walk** (all senders, both channels) | game | 304 / 273 / 165 / 254 / 174; VIF1 234 / 204 / 77 / 172 / 56, GIF 69 / 69 / 88 / 83 / 118 | L282 `split:`, `walk split` (arith.) | native calls per sender; section 3b |
| 2a | - map grid chains (natmap's own work; nothing walked). Taken at the send on 0.8.282, at grideff.c's draw task since #318 (`natmapcall=3`), so no longer a send or a `walk by kind` row | game | P0 106 / 70, P3 69 / 61 (tt only: the other scenes' line does not print the grid kinds in every window) | L282 `walk by kind` | done: natmap at the game's draw task, no send (#318; on 0.8.300 no gain in pictures/s against `natmapcall=2`, [hardware-0.8.300.md](hardware-0.8.300.md)). Left: P2's chain, still built |
| 2b | - renderer A far mesh (natfar; its key-changed blocks walked) | game | 48 / 57 / 20 / 15 / 6 ms, of it VU1 12 / 14 / 6 / 1 / 2; blocks walked 92 / 98 / 40 / 0 / 11 | L282 `other VIF1 by shape`, `natfar=` | natfar at the game's call; the key change handled natively |
| 2c | - owed set-ups paid (raset; the program-alone and set-up-only sends) | game | 9 / 10 / 8 / 23 / 4 ms; 426 / 634 / 268 / 160 / 34 paid a window, 0 dropped | L282 `other VIF1 by shape`, `raset=` | set-up state written once from the game's data, no VU run |
| 2d | - renderer B's refused parts (on their chains) | game | 0 / 0 / 4 ms (7 sends) / 0 / 0 (1 send) | L282 `renderer B's VIF1 sends` | natobj takes every part (section 3a) |
| 2e | - GIF senders (channel 2) | game | 69 / 69 / 88 / 83 / 118; the largest: renderer B's textures `func_0015ff78` 31 / 40 / 43 ms (tt walk, dj, di3), the GS packet builder `func_00237018` (gfx/gspkt) 11 / 23 (tt walk, dj), the menus' `func_001f94f0` 53 (dc2skip) | L282 `walk split`, `walk senders` | section 3b |
| 3 | **The VU1 model** (programs run on it) | game | 31 / 19 / 15 / 30 / 5 ms in programs; 0 interpreted | L282 `vu1:` | no VU run for any sender taken natively |
| 4 | **Gummi flight** (VIF1 walk and VU memory feeds) | game | 0.8.261: DMA walks 1,597 of the game's 1,909 ms (the Gummi programs 918, VU memory feeds 403, the walk ~256); 20.2 pictures/s. Since then `gumcall` (#280) and `gumfast` (#295): **not measured on the console** (the route does not reach the flight, #293) | gummi-flight-profile.md (0.8.261), R261 | Gummi batches drawn from GPU meshes at their CALL |
| 5 | **The GPU thread's reads of GS memory** | GPU | uploads into targets written by the CPU 90 / 121 / 67 / 88 / 15 ms; CLUT readbacks 984 a window, 36 ms (tt walk; 2 of its 7 windows print `gpu ops`) | L282 `uploads into targets written by the CPU`, `gpu ops` | targets read from their sources; CLUTs answered from bookkeeping |
| 6 | **The IOP driver and the SPU2** | sound threads | ticks 105 / 106, mix 220 / 217, out 44 / 44 (tt event / walk) | L282 `threads` | **stays by design** (owner, 2026-11-24) |
| 7 | Translated VU0 builder `ab0e0` | game | 33-38 calls a window (tt); time not measured on the console | L282 `vu0r=` | a hand-written form |
| 8 | VU1 P17, P19, P20 | game | 0 runs on [#315](native-objects-renderer.md#p17--p19--p20-counted-not-reached-315-2026-12-01) and [nine room routes #373](native-objects-renderer.md#room-doors-373). Stealth Sneak ran P20 about 2,970 times a window on 0.0.265 | `vu1.p17`, `vu1.p19`, `vu1.p20` | P19 / P20 native since the fight investigation. Find a P17 trigger before planning a native path |

Two things this says:

1. **The GS worker is the largest emulated piece by far** (621-886 ms of CPU a window), and the walk is now 165-304 ms,
   most of it native work done at the send (natmap's lookups, natfar's checks), not VU emulation: the VU programs are
   5-31 ms.
2. **No 0.8.282 scene has a thread full of CPU work**: every thread is under 1,400 ms of the 2,000 (R282). The scenes
   under 30 are held by waits (dj: the game waits 518 ms a window for the GS worker, the GPU thread 427 ms for the
   GPU; L282 `split:`, `gpu:`). Only the Gummi flight on 0.8.261 was game-bound (game 1,549 ms, R261; 93-97 % of
   core 0 in the flight, gummi-flight-profile.md). So taking work off the GS worker is a lever on the waits too, not
   only on the emulated share.

## 3. Phase 7 inventory

Every item below is emulated work left on `develop`. Each lists its sites, its switch (existing, or **new**), its cost
today (section 2's sources) and what checks it. "Host digests" = the host GS digests (`KH1_HOST_GSQ_CHECK`, 0 of 140
differing, or every frame); "pictures" = host picture hashes and, for a path that draws on the GPU, a **console**
picture check (kb `trap: A GPU path for a CPU model builder can drop effects while counters look like a trade`: Vita3K
does not draw every GPU path, native-b3870.md "Why: the GPU path's draws are invisible in Vita3K").

Console picture checks that exist for today's native paths: `b3870gpu` / `b3870tri` (0.8.268 grids,
`runtime/hw-0.8.268-b3870/RESULTS.md`, native-b3870.md); natobj (by eye on the Vita from 0.0.167,
native-objects-renderer.md) and natobj13 / natobjvu (0.0.210 / 0.0.211, by eye, DV "Step 2, the rest"); natmap and the
First District's defaults (pr99-review-fixes.md; first-district-gpu.md, 0.8.180). raset, natp1call, natfar,
natmapcall, natmapop and bowe were checked by host digests (raset every frame, DV "Step 4, third") and run clean on the
console; no fixed-frame console picture comparison of them is recorded.

### 3a. Renderer B (natobj) to completion

| item | sites | switch | cost today | check |
| --- | --- | --- | --- | --- |
| Parts over 31 bones (no `natobjpack` group fits) | `host/port/natobj.c:816-819` (`no_mesh_build`, `why = 2`) | `natobjpack=1` (`natobj.c:97`); **new**: more matrices a group | 10 parts a window in tt event, 0 elsewhere (L282 `[O4] natobj=2`) | the `[O4]` line's "over 31 bones" 0; host digests |
| The mesh reserve's refills ("reserve full", resets) | `natobj.c:648` (`kh1_natobj_reserve`), `:701` (`kh1_natobj_res_full`), `:1121-1125` (the reset in `no_draw`) | `natobjmb=8` (`natobj.c:640`) | parts sent for "reserve full": 8 (tt event), 7 (dj), 1 (dc2skip) a window; 1-3 resets; 2-12 meshes built (2-8 ms) (L282) | "reserve full" and resets 0 over a whole route; no failed creation (`heapinfo`) |
| The VU state replay per part | `host/port/vu1.c` `kh1_vu1_obj_draw`, `kh1_vu1_obj_x13` | **new** (e.g. `natobjvs=`): the state a later walked chain reads written once, not per packet | not measured apart (inside natobj's own ms; B's walk rows are ~0) | host digests; a counter of parts whose state was replayed |
| B programs paid on the VU for native parts (di3: as many as natobj13's skinned parts) | `host/null/dmawalk.c:2939-2950` (`bowe`, `kh1_vu1_b_paid`); `natobj.c:370` | **new**: the colour / F / flags read from the header's data for P13 as well (DV step 3's mapping) | di3: 1,910 programs run a window (L282 `bowe=2`); inside the 30 ms of `vu1:` | `bowe=2`'s "programs run" 0; host digests |
| The header and program (`func_0015f798`, `func_0015fc00`) owed, then paid | `dmawalk.c:2816` (natbsend), `:2939` (bowe), `:3055` (bcall) | `bowe=2`, `bcall=1`; **new**: not owed when every part of the model is native (DV step 3) | paid 0-260 a window (tt event 260, 30 replayed; L282) | `bowe` paid 0; P10's RGBAQ packet at its place (DV step 3); host digests |
| P17 (skinned, flat colour, clipped), P19 / P20 (object scripts) | P17 translated, P19 / P20 in `vu1_draw_rest.h` | No P17 switch. `natp19=0` / `natp20=0` disable the native paths | [#373](native-objects-renderer.md#room-doors-373) recorded zero for all three even when pc05 reloaded with `xa_ex_2430` | P19 / P20 passed the host proxy check. Use a pre-event save for a repeatable gameplay comparison |
| Parts refused for other reasons (plan, F, program, VU entry, async) | `natobj.c:1100-1140` (`no_draw`) | existing | 0 in every 0.8.282 scene (L282) | stays 0 |

### 3b. Channel-1 senders still walked or paid through the VU model, and channel 2

| item | sites | switch | cost today | check |
| --- | --- | --- | --- | --- |
| Renderer A's set-ups written at their send (never owed, never paid) | `dmawalk.c:3893` (`ra_send`), `:3813` (`ra_write`); the old pay `:3766` (`ra_pay`) | `raset=4`, the default since #316 (DV "Step 4, ninth"): the set-up's state written at its send from the game's data, the P1 / P2 / P4 set-up runs as C (`vu1_nat.h`); `raset=1` the old path (owed, then paid on the VU); `raset=5` the check (written, then walked, the VIF1 / VU1 states compared); a tag 0 of another shape still owed and paid (none on the routes) | raset=1 (0.8.282): 160-634 paid a window, 8-23 ms (section 2, row 2c); raset=4: 0 paid on the host routes, not yet measured on the console (the raset=4 / raset=1 pair) | `raset=5`: 7,661 (island) and 6,377 (di3scene) set-ups compared, 0 differ; host digests every frame (`KH1_HOST_GSQ_CHECK=1`), raset=4 vs raset=1 0 differ; the watchdog's `paid` 0 |
| Renderer A's far blocks whose key changed (walked) | `natmap.c:1664` (natfar), `dmawalk.c` `ra_send` | `natfar=2`; **new**: the plan rebuilt at the call | 0-98 blocks a window; far mesh 6-57 ms with 1-14 of VU1 (row 2b) | `natfar=` "key changed" 0; host digests |
| The map's grid chains: taken at the draw task since #318, not sent; P2's still built | `host/ovr/grideff.c` `grid_task`, `dmawalk.c` `kh1_dma_nmc_call` / `kh1_dma_natch_call` (both through `nmc_send`), `w_nmap` (natmapop); `host/ovr/natch.c` | `natmapcall=3` (2 the fallback: taken at the send), `natch=1` (P0's and P3's lists without a chain), `natmapop=1`; **new**: P2's list without a chain | 0.8.282, at the send: P0 70-106, P3 61-69 ms (tt, row 2a), natmap's own work | the `natmapcall=` line's draw task counts: 0 refused, 0 tasks sent instead (#371); host digests (the PATH1 marks' order) |
| Shadows (END blocks `func_00127500`, shadow.c; set-ups `func_00108d90`, mdlpkt.c) | `dmawalk.c:3270-3275` (`natp1call`, `p1_send`) | `natp1call=1`; **new**: at the call | **0 walked on the gate routes (#320)**, but the first of each (raset learns from it); END blocks 0-4 ms; set-ups in row 2c | host digests |
| Gummi C0 / C1 / C3 chains (wm.x / gb.x) | `dmawalk.c` `gw_send` (gumsend), `gc_call` (gumcall, gumfast); `vu1_draw.h` (`nd_gum`) | `gumsend=3` (#421: the overlays' chains taken at their send; 0 the walk, +4 the check mode), `gumcall=3` (#319), `gumfast=24`; **new**: the program and matrix feeds left out | `dma.v1.walked` 23,316-46,914 a 300-frame window in the flight before, **0 after** (Vita3K, frames 7,201-8,400); the feeds and the draws remain. 0.8.301 (before #421): game thread 793 ms a window at 38 pictures/s; not measured on the console since | `gumsend=7` (0 of 89,577 chains differ on the host route); a console pair `gumsend=3` / `0` on the flight |
| ~~HUD VIF1 sends (gauge.c `func_00242c08`, dmgnum.c)~~ | - | - | **not a channel-1 sender** (#472): the HUD's code sends on channel 2 only; the "few ms" (DV) were other functions' chains under its name | - |
| Effects P6-P8 (VM-driven, rare) | `vu1_draw_rest.h:41` (`nd_rest`) | `kh1_vu1_draw_rest`; **new**: at the call | **0 walked on the gate routes (#320)**; before: rare; not measured | a counter of channel-1 sends walked |
| ~~`func_00106e18` (grideff.c)~~ | - | - | **not a channel-1 sender** (#472): it sends on channel 2 only; the ~2 ms, ~48 sends (DV, 0.0.211) were another function's chains under its name | - |
| Channel 2: renderer B's texture sends (`func_0015ff78`, `func_0015f388`, mdlgs) | `dmawalk.c:714` (`objtex`), `:834` (`w_objtex`) | `objtex=1`; **new**: not sent when the texture is bound from the file | 31-43 ms, ~2,000-2,700 sends a window (tt walk, dj, di3) | host digests; `objtex`'s "uploads never done" |
| Channel 2: the GS packet builder `func_00237018` (gfx/gspkt) and any other one-END send (one END tag and its data) | taken before the walk: `dmawalk.c` `gpk_take` (#321, [dma-vif-native.md](dma-vif-native.md#channel-2-the-one-end-sends-before-the-walk-321-2026-12-08-gspktrec1)), the walk's ops (`w_send`, `w_block` / `w_grec`) put without the tag reader, not counted in `dma.gif.sends`; `w_block` still on the worker | `gspktrec=1` the default, `gspktrec=0` walked as GIF as before; **new**: their primitives recorded directly | game 11-23 ms (tt walk, dj) before #321; host: GIF sends counted 305,332 -> 132,955 (tt), 283,783 -> 68,201 (di); not yet measured on the console (the gspktrec=1 / 0 pair); worker in row 1a | host digests and pictures identical (issue-321-2); `dmawalk_test` (the same GS queue ops on and off); a console pair |
| Channel 2: the menus (`func_001f94f0`, items.c) | walked as GIF; `w_block` on the worker | **new**: their primitives recorded directly | 53 ms (dc2skip) | host picture hashes; a console picture of the menus |
| Channel 2: PPP sends (`func_001aa650`, pppobj.c / opdma.c) | `host/port/ppp.c:26`, `:63` | `pppnative=1`, `pppref=1` | game 11 ms (di3); worker in row 1c | host digests |
| Translated VU0 `ab0e0` | `host/port/vu0r_fast.c` | **new**: a native form under `vu0rnat`'s bits | 33-38 calls a window (tt) | `vu0r_native_test`; host digests |
| The VIF1 / VU1 state model itself | `dmawalk.c`, `vu1.c` | **new**: a counter of channel-1 sends still walked; then the model off where it is 0 | the sum of the rows above | DV step 5's "done when": the walk's channel-1 path off on the measured routes with identical digests |

### 3c. The GS worker's ops, by kind (stage 7)

| op | sites | switch | cost today (worker ms a window: tt event / walk / dj / di3 / dc2skip) | check |
| --- | --- | --- | --- | --- |
| `w_block`, `w_block_ref`, `w_qwords` (2D, HUD, text, GS-path primitives) | `host/null/dmawalk.c:510`, `:656`, `:523` | `gifref=1`, `gsconv=1`; **new**: records from the builders | 130 / 192 / 418 / 260 / 344 | host picture hashes; console pictures of the HUD and menus |
| `w_ppp_ref` (PPP) | `dmawalk.c:1932`, `:2015` | `pppref=1`, `pppgpu=1`; **new**: pppgpu's runs straight to the recorder | 106 / 66 / 65 / 63 / 4 | host digests; a console picture of effects |
| `w_native_dir`, `w_nmap`, `w_path1` (native payloads, the map's ops, PATH1 marks) | `dmawalk.c:1160`, `:2120`, `:585` | `natdirect=1` (`dmawalk.c:1104`), `natmapop=1`, `natrec=1` (2026-12-09: `w_nmap`'s material groups with the registers and marks owed, gs-worker-ops.md); **new**: `w_native_dir` after the GIF senders | 311 / 373 / 185 / 367 / 105 | host digests |
| Image loads (`w_load_gen`, `w_load_big`) and texture slots (`w_objtex`, `w_qwords_p2ref`) | `host/null/gsimage.c:295`, `:307`, `:468`; `dmawalk.c:834`, `:1358` | `ldgen=1`, `ldtrust=1`, `ldsrc=0`, `objtex=1`, `p2ref=1` | 128 / 140 / 103 / 108 / 83 | host digests; `ldtrust`'s check |
| CLUT loads | `host/null/gsmem.c:3122` (`kh1_gsmem_clut`), `:2759-2942` | `clutsrc=1`, `cluthash`, `clutskip`, `rpsrc=1` (#405), `clutmm=1` (#415) | 58 / 64 / 76 / 35 / 46 | `clutsrc`'s check |
| Texture lookups | `gsmem.c:1897` (`texsrc`) and the texture cache; `pipes.c` `prim_state` -> `tex_lookup`, `on_clut` | `texsrc=1`, `texskip`, `srcsig=2`; profile `lkop=1` (#401, below) | 76 / 135 / 128 / 130 / 124 | `texcheck`; the design and its steps: [Source-keyed lookups](#source-keyed-lookups-owned-by-the-recording-thread-401-2026-12-14) |
| texanim's local copies | `gsmem.c:672-720` (`cpfast`) | `lzcopy=1`, `cpfast=1`, `cpblk=1` | 0 / 0 / 0 / 2 / 0 | host digests |
| The frame copy (`kh1_pipes_snap`) | `host/null/pipes.c:3407`, `:3490` (`snap_texels`), `:3564` (`snap_frame`); `gsmem.c:3923` (`kh1_gsmem_snap_take_into`); `host/vita/main.c:1261` (`w_gpu_frame`) | `snapsrc=1`, `snapchunk` | copies 83 / 90 / 106 / 100 / 38; 510-1,440 pages | goes with the next row |
| What on the GPU thread reads GS memory | `host/vita/vitagl.c:37` (`gs_read_block`), `:51` (`gs_read_rect`: loose textures at `:1279`, `:1428`), `:1639` / `:1668` (`pend_src`, `pend_write`: uploads into targets), `:3957` (`KH1_GXM_TEX_UPLOAD`, `kh1_pipes_frame_texels`, `pipes.c:3634`), `:3977` (`KH1_GXM_PAL_READBACK`), `:4097` (`KH1_GXM_TARGET_UPLOAD`) | `upstamp=1`, `pendsrc=1`, `loosepart=1`, `rbcache` | uploads into targets 90 / 121 / 67 / 88 / 15 ms on the GPU thread | each reader answered from sources: 0 frame-copy reads a window (a new counter) |
| The worker itself | `host/vita/main.c:1152` (`use_gsworker`), `:6337-6340` | `gsworker=1` (2: the ops on the game thread) | 621-886 ms of CPU (R282) | road-to-30.md section 5's measurement |

### Source-keyed lookups owned by the recording thread (#401, 2026-12-14)

Row 1e's lookup half, and what #326 (PPP recorded off the GS worker, runtime/autopilot/reports/326-2.md) and stage 7's
retirement of the worker (#330) wait on. #327 keyed the uploads and CLUT loads by their sources; the lookups that read
them are still the worker's. This is the design note, with what was measured and what still has to be.

**What a lookup reads today** (`pipes.c`, all on the GS worker, in the GS queue's order):

| step | reads | owned by |
| --- | --- | --- |
| `prim_state` | the register file (`kh1_gs_state()`: TEX0, TEXA, the context), `kh1_gs_gen` | the GIF decode (worker) |
| `kh1_gsmem_ot_sync` / `ot_bind` (objtex) | the uploads waiting with renderer B's texture | worker (`dmawalk.c` `ot_q`) |
| `tex_lookup`: `nm_stamp` | the texture's pages' stamp and target (`kh1_gsmem_tex_stamp` / `_target`: every store, binding and draw mark moves them) | GS memory model (worker) |
| `tex_lookup`: the last one's again (`texskip`) | TEX0, that stamp and target | recorder (worker) |
| `kh1_texcache_get` | the stamp hint; `srcdirect` / `src` (`kh1_gsmem_tex_src`: `sb_of`, `sbd`, `sb_h`, `sb_hr`, `tex_blocks`); else the pages' version, signature or words, then `tex_read` (GS memory) | the texture cache (recorder) over `gsmem.c`'s binding tables (worker) |
| the palette half: `clutpeek`, natra's answer, `pal_of` | `kh1_gsmem_clut_peek` / `kh1_gsmem_clut` (the CLUT buffer, `clut_k`, `clutsrc`'s keys over `sb_of`), the palette cache | `gsmem.c` (worker), palette cache (recorder) |
| `on_clut` (a CLUT load) | the memo (`rp_same`, palcycle: `kh1_gsmem_rep_key`, gsmem.c's stamps), `clutpeek`, `kh1_gsmem_clut` | worker |

The recorded ops (`kh1_recq_put`: texture, palette, CLUT) carry the answers (slots) to the GPU thread; nothing there
looks anything up again.

**What a source-keyed lookup needs.**

1. *The key, without GS memory.* A texture whose every block waits in a source is a function of each block's binding
   (source address, size, sample, kept copy's generation, PSM, row length) and the block's place in it: exactly
   `kh1_gsmem_tex_src`'s key (1: one binding is the texture, `srcdirect`; 2: a view, or `texmulti`'s several
   bindings). A CLUT whose blocks wait in sources is keyed the same way (`clut_kept`'s `sk[3]`, `clutsrc`), with CBP,
   CPSM, CSA and TEXA (the conversion's alpha) beside it (kb `gs-clut-readback-honours-cbp-block-offset`: the entries
   are read at the blocks CBP names). Nothing in those keys is GS memory; all of it is the binding tables.
2. *The binding tables on the recording thread.* `sb_of` / `sbd` are written by the worker when it runs an upload
   (`kh1_gsmem_image_src`, from `w_load_gen` / `w_load_big`). A recorder on another thread needs its own map from a
   GS block to the binding that last covered it, written in the order that thread records: for PPP that is the game
   thread at the send, where `gsimage.c` already holds every upload's bytes in a kept copy (`load_kept`, BITBLTBUF /
   TRXPOS / TRXREG parsed). The map is small (16,384 blocks, a binding id each) and only its owner writes it.
3. *Who owns the caches.* The texture and palette caches hand out slots the GPU thread binds. Two ways:
   (a) a cache per recording thread (duplicated GPU textures, a second budget), or (b) **the recording thread makes
   only keys, and the slot is found where the ops are consumed** (the GPU frame's thread already runs the recorder's
   ops, `kh1_recq`): a texture op carries the source key and the source's pointer and generation, and the GPU thread
   decodes from the source on a miss. (b) is the one this note proposes: one cache, one owner, no lock. It needs the
   kept copy to live until the GPU thread has consumed the op that names it, so the kept copy's release
   (`kept_drop` -> `w_big_drop`) moves from the worker's queue to the consumer's.
4. *What stays out.* A lookup with no source key (a render target: the pages' draw marks; blocks stored from GS
   memory's own bytes: ring uploads `ldgen=0`, uploads in pieces, texanim's local copies; a binding stored since)
   cannot be answered from a key. It needs the GS memory model at that point of the queue, i.e. the worker, or a
   fence that waits for it (no gain). The profile below counts them (`GS memory only`, `a target`).

**What ordering the recording queue must keep.** Per GS block, the order of: (i) an upload's binding before every
lookup or CLUT load that reads the block, and a later upload over it after them (the map in point 2 is written in
the recording thread's own order, so this holds by construction for one thread; across the PPP thread and the
worker it holds only when they never share blocks: PPP's texture and CLUT pages have to be shown disjoint from the
others', or each shared block handed over with a sequence number); (ii) draws into a page before a lookup that reads
it as a texture (targets stay on the worker's path); (iii) CLUT loads in register order (the CLUT buffer is one piece
of state: CLD, CBP / CSA); (iv) the frame op after every op that names a kept copy. The memo that leaves out PPP's
repeated CLUT loads (`pppskip`, `rp_same`) keys by `kh1_gsmem_rep_key`, gsmem.c's stamps: off the worker it must key
by the CLUT's source key and the palette cache's state instead.

**Measured.** Vita3K, tt route, the First District event (frames 3600-5700, 18 watchdog windows), counters only, from
the `CLUT loads by op` and `gs worker's CLUT loads` lines of #327's final run (runs/vita/issue-327-2b/final/kh1.log,
`develop` with #327): the worker made 279,997 CLUT loads, 168,899 of them inside `w_ppp` (60 %; 50-76 % a window in
the event, 9-13 % in the three windows with few effects), and 156,712 of w_ppp's (93 %) were left out by the memo;
12,187 went through `kh1_gsmem_clut`. The worker made 116,332 texture lookups in the same frames (5,363-8,395 a
window); how many of them are `w_ppp`'s, and how many have a source key, is what the new profile counts:

- **`lkop=1`** (pipes.c `kh1_pipes_lkop`, 0 the default; host `KH1_HOST_LKOP`): `kh1_pipes_lk_tex[op][]` and
  `kh1_pipes_lk_clut[op][]` by `kh1_dma_opk` (other, w_grec, w_ppp, w_block): lookups by what answered them (the last
  one's, the cache's stamp, source key, source read, GS contents, decoded from a source, from GS memory, no entry),
  what could key each (one binding, a view or several, a target, GS memory only), the palette half (known with no
  copy, CLUT buffer read, put); CLUT loads by memo, natra, source, hash, GS memory, and those peeked. Off, the
  lookup and the load run exactly as before (one test each). The config key and the watchdog's `lkop=` lines are in
  `host/vita/keys/keys_gs.c`, outside #401's files: the patch is runs/issue-401-1/lkop-keys_gs.patch (and
  lkop-host-main.patch for the host's variable).
- Not run in #401: the relink against the batch's build was refused (the batch's vitaGL was rebuilt since, relink_kh1
  asks for `make vpk`), so the `w_ppp` lookup share waits for a batch build with the patch and a tt run with `lkop=1`.

**The steps** (each behind its own switch, the old path one line away):

1. Measure: the batch build with the `lkop` patch, tt and dj with `lkop=1`. Decides whether PPP's lookups are worth
   moving (if most are `the last one's` or `a target`, the lookup is not what holds PPP on the worker).
2. A send-side block map (gsimage.c, the game thread): each kept-copy upload's binding id per block, with a check mode
   comparing it to the worker's `sb_of` at each `w_ppp` lookup (0 differ on tt and dj).
3. PPP's CLUT memo keyed by source (the palette's source key and TEXA, not `kh1_gsmem_rep_key`), check mode against
   `rp_same`. Done in #405 (below, "The CLUT memo by source key").
4. Texture ops that carry a source key, resolved on the GPU thread (texcache owned there), with the kept copies
   released by the consumer; check mode: the worker's slot and the GPU thread's key give the same texels.
5. Then #326: w_ppp recorded on the game thread for draws whose textures and CLUTs all have keys; the rest stay.

#### The CLUT memo by source key (#405, 2026-12-15)

`rpsrc=1` (the default; `pipes.c` `kh1_pipes_rpsrc`, host `KH1_HOST_RPSRC`; config key and the `rpsrc=` line in
`host/vita/keys/keys_gs.c`): the memo that leaves out a repeated CLUT load (`pppskip`, `rp_same`) no longer keys its
GS memory half by `kh1_gsmem_rep_key` (every store, binding, waiting copy and draw mark anywhere moves it) but by
`kh1_gsmem_clut_srckey`: the key `clut_kept` found the load's entries by (`clutsrc`'s source key: the blocks'
bindings and places with CBP, CPSM and the 8 / 4-bit read; else `cluthash`'s content hashes), with the kept
conversions' generation and, when a draw mark moved, `clutskip`'s test of the CLUT's pages made again. TEX0 (CSA,
CLD) and TEXA are compared in `pipes.c` as before, and so is the palette cache's state (the bound slot, its use and
frame). A load read by its address alone (neither key) keeps the stamps. `rpsrc=0` is the old key; `rpsrc=2` is the
check mode: the stamps decide, the source key is asked beside them on every load, and a load only the source key
would have left out is done in full and must be left out by `clutskip` into the memo's slot. `lkop=1` also counts the
loads that reached the memo by its first test that failed (the `lkop=1 <op> memo:` lines).

Measured in Vita3K (`lkop=1`, the relink of #405 against batch 92, `runtime/autopilot/runs/issue-405-1/`, whole routes,
w_ppp's CLUT loads):

| route | rpsrc | loads | memo | "GS memory" | memo misses by first failed test |
| --- | --- | --- | --- | --- | --- |
| tt | 0 | 218,467 | 191,260 | 27,207 | another TEX0 16,811, palette use moved 9,041, stamps 1,355 |
| tt | 1 | 218,459 | 192,615 | 25,844 | another TEX0 16,804, palette use moved 9,041, source key 0 |
| dj | 0 | 53,438 | 36,877 | 16,561 | another TEX0 6,531, palette use moved 9,934, bound CLUT moved 96, stamps 0 |
| dj | 1 | 53,261 | 36,767 | 16,494 | another TEX0 6,484, palette use moved 9,914, bound CLUT moved 96, source key 0 |

The check mode (`rpsrc=2`): tt 195,136 loads both keys took, 1,355 only the source key took, 0 of them not left out
in full, 0 only the stamps took; dj 40,255 both, 0 / 0 / 0. Fixed-frame window grabs `rpsrc=0` against `1`: dj 3 of 3
the same; tt 3 of 4 the same (frame 1501 is Vita3K's own shader-compile overlay in both, at a different count).

What this says: GS memory's stamps held only 1,355 of tt's 27,207 loads the memo missed (5 %) and none of dj's. The
memo is now off GS memory's state, but w_ppp's "GS memory" loads are not near 0: the memo has one entry, and the
effects alternate TEX0s (A, B, A: 62 % of tt's misses, 39 % of dj's), and a lookup between two loads moves the palette
cache's use (33 % / 60 %). Those loads still go through `kh1_gsmem_clut` (most of them answered by `clutpeek` with no
copy). The next step for them is a memo with an entry per (TEX0, TEXA, source key), whose answer is the palette slot
checked still held (as natra's `kh1_pipes_ra_pal_ok`) rather than the cache's use count unchanged.

**The multi-entry memo (#415, 2026-12-15).** `clutmm=1` (the default; `pipes.c` `kh1_pipes_clutmm`, host
`KH1_HOST_CLUTMM`; config keys `clutmm=` and `clutmmn=` and the `clutmm=` line in `host/vita/keys/keys_gs.c`): a load
in the memo's mode (`pppskip`: `w_ppp`, and `w_grec` under `hudskip`), outside natmap T1, that `rp_same` did not leave
out looks in a table of `clutmmn=` entries (16, at most 64) keyed by TEX0, TEXA and the CLUT's source key
(`kh1_gsmem_clut_srckey`'s k[0..3]: `clutsrc`'s key or `cluthash`'s, and which). An entry holds the answer of the
last full load of that key: the conversion's id, its count, the palette slot and the slot's gen. When the slot still
holds that gen and count (`kh1_pipes_ra_pal_ok`, natra's test), the load takes the answer the way natra's is taken:
no `kh1_gsmem_clut_peek` / `kh1_gsmem_clut`, no `pal_get`. It hits the slot as `pal_get` would, so the palette cache's
order stays the full load's, and then goes on as before (`clutskip`, the put). A full load keeps its answer
(round-robin). `lkop=1` counts these loads as `memo`. `clutmm=0` is the off switch. `clutmm=2` is the check mode: a hit
is done in full as well, and its slot, count and fill are compared (`differ`, must be 0), with its id counted apart.

The kept conversions' generation (`kh1_gsmem_clut_srckey`'s k[4], which any new conversion anywhere moves) is not in
the key. With it, the first cut missed 95 % of its loads on tt (another key of the same TEX0 kept, only the
generation moved), and `w_ppp`'s "GS memory" fell only 42 %. Without it, the slot's gen is what says the palette is
still the one the source key names. When the generation moved, `gsmem.c` may have converted this CLUT again under a
new id. The colours are the same and so is the slot, but the answer carries the older id. An id belongs to one
conversion, so two loads with the same id still have the same palette and `clutskip`'s test stays exact. The only
cost is a skip lost between this load and a neighbour that got the newer id. The check mode counts these ids:
1,681 of tt's 145,789 compares and 324 of dj's 194,355.

Measured in Vita3K (`lkop=1 rpsrc=1`, `make vpk` of #415's first cut, relinked with the final `pipes.c` /
`keys_gs.c`, `runtime/autopilot/runs/issue-415-1/`, the same routes as #405, whole runs):

| route | clutmm | w_ppp loads | memo | "GS memory" | w_grec "GS memory" | clutmm taken / no entry |
| --- | --- | --- | --- | --- | --- | --- |
| tt | 0 | 218,483 | 192,615 | 25,868 | 134,847 | - |
| tt | 1 | 218,476 | 211,067 | 7,409 (-71 %) | 7,321 | 148,626 / 14,730 |
| dj | 0 | 52,220 | 36,180 | 16,040 | 190,344 | - |
| dj | 1 | 53,450 | 49,964 | 3,486 (-78 %) | 13,309 | 196,780 / 16,795 |

`clutmm` covers `w_grec`'s HUD loads too, because `hudskip` sets `pppskip` there: its "GS memory" loads fall by about
95 %. The check mode (`clutmm=2`): tt 145,789 hits compared, 0 differ; dj 194,355, 0 differ. Taken hits never found a
slot no longer held (`slot not held` 0), and no load lacked a source key. Fixed-frame window grabs (`CAPTURE=1` with
`hold=`, #410), `clutmm=0` against `1` on the same VPK: tt 1501 / 3001 / 4501 / 6001 and dj 3001 / 3501 / 4001,
7 of 7 byte-identical. The entry count matters little: with the generation in the key, 16 and 64 entries took
58,847 and 58,558 on tt.

#### The lookups with no source key (#406, 2026-12-15)

`lkop=2` (a profile, opt-in; `pipes.c` `nk_note` / `nk_report`): `lkop=1`'s counts, plus a census of `w_ppp`'s texture
lookups that only GS memory could key (`GS memory only`): by texture (TBP, TBW, PSM, size), with the last writer of
each of its blocks as `gsmem.c`'s `gsprov=1` keeps it (the worker op, the game code that sent it, the store's kind:
2 a binding, 16 + the reader for a bound block stored from its source). The table is printed every 1,000 GS frames
(`lkop=2 w_ppp no-key` lines in the Vita's log) and at the host's exit. Run it with `gsprov=1`, or every writer reads
"not known".

Measured in Vita3K (`lkop=2 gsprov=1`, a `make vpk` of this branch, `runtime/autopilot/runs/issue-406-1/v3k-tt`,
`v3k-dj`, #405's routes). The watchdog's windows give 3,416 no-key lookups of `w_ppp`'s 10,745 on tt and 3,540 of 8,874
on dj (#401's share). The census, to its last print (tt frame 7,000, dj 4,000), names 3,443 and 3,067. All of them read
PPP's texture slots at 0x3600-0x3C00 (PSM T8, two T4 textures), and every block they read was last written by an upload:

| texture | tt | dj | its blocks' last writers |
| --- | --- | --- | --- |
| 0x3600, TBW 4, T8 256 x 256 | 1,841 | 2,978 | all 256 bound: `pppsys.c` `func_00180ab8`'s small loads (`w_load_gen`, each bound to its own kept copy, smlsrc) |
| 0x38C0, TBW 4, T8 256 x 256 | 180 | 0 | 240 bound (224 by `func_00180ab8`, 16 by `fldtext.c` `func_0010c4b0`'s large load), 16 stored from their source |
| 0x3800-0x3C00, TBW 2, T8 128 x 64 (9 textures), T4 128 x 128 (2) | 1,422 | 89 | some blocks bound (`func_00180ab8`, `func_0010c4b0`); the others stored from their source (by a signature read or the frame copy's age rule), or never written since boot; on dj, one lookup also read a `gauge.nostrict.c` `func_00242c08` block (`w_block_ref`) |

None of them read a render target or a local copy. There are two reasons:

1. **Past 128 blocks.** The 256 x 256 slots are filled piece by piece, and each piece is its own binding. `texmulti`
   keys a texture over several bindings, but only through `tex_blocks`' list, which stops at `TB_MAX` (128 blocks).
   Past that, `sb_tex_view` walked the cells and wanted one binding. **`texbig=1`** (`gsmem.c`, config key in
   `keys_gs.c`; 0 the old walk, 2 the check mode) keys those textures as `texmulti` keys the small ones, over the cells
   in the texture's order. That change is in `gsmem.c` and `keys_gs.c`, outside #406's files, so it waits as a patch:
   `runtime/autopilot/runs/issue-406-1/texbig-gsmem-keys.patch`. `pipes.c` has the check and its counts, through weak
   symbols, so it builds without the patch.
2. **Blocks with no binding left.** `sb_put` stores a bound block for any reader that wants its bytes in GS memory (a
   signature, the frame copy for a block past its age, a rectangle read), and it clears the block's binding. Some of
   the 128 x 64 slots then read some blocks still bound and some stored, and some read blocks that nothing has
   uploaded since boot. A stored block's bytes are in GS memory only, and no key names them. These lookups go the
   signature way, which stores the bound half too, so they stay keyed by GS memory and on the worker.

With the patch (`kh1-406-texbig.vpk`, a relink of the patch onto this branch's build; runs `v3k-{tt,dj}-b{0,1,2}`):

| route | texbig | w_ppp lookups | GS memory only | answered by a source key | by GS contents | keyed past 128 blocks |
| --- | --- | --- | --- | --- | --- | --- |
| tt | 0 | 10,762 | 3,433 | 3,786 | 2,268 | 0 |
| tt | 1 | 10,761 | 1,603 | 4,931 | 1,122 | 1,158 |
| dj | 0 | 8,818 | 3,496 | 375 | 447 | 0 |
| dj | 1 | 8,807 | 90 | 784 | 31 | 384 |

The check mode (`texbig=2`) compares each texture a lookup got, while a key past 128 blocks answered it, with GS
memory's decode. tt: 1,158 compared, 0 differ (75.9 M texels). dj: 384 compared, 0 differ. In the check mode the census
reads as `texbig=0` does, because the compare's GS read stores the blocks. The pictures at fixed frames, `texbig=0`
against `1` (window grabs, `CAPTURE=1`, tt 1501 / 3001 / 4501 / 6001, dj 3001 / 3501 / 4001), are byte for byte the
same, 7 of 7.

**What #326 must do with the rest** (with `texbig=1`, tt 1,603 and dj 90). Either the worker answers these lookups, or
`gsmem.c` keeps a stored block's binding identity until a store changes its bytes. That is "stored, still the
source's": `sb_put` would keep the key, and `STORED` / `st32_was` would drop it. A texture whose blocks are partly
waiting and partly stored-clean would then have a key. A block never written since boot would need a key of its own
(the reset's bytes, one constant). The recording thread's block map (step 2 above) would have to carry the same states.

#### Stored blocks keep their binding (#419, 2026-12-16)

**`texkept=1`** (`gsmem.c`, the default; config key in `keys_gs.c`, host `KH1_HOST_TEXKEPT`; 0 off, 2 the check mode)
does the second half of the plan above. When `sb_put` stores a bound block from its source (and the source was still
as it was bound), the block keeps that binding's identity: the source's address, size, PSM, row length, sample and
generation, and its place in the rectangle (`sb_xy`, which only a new binding moves). It also keeps `blk_wst` as it was
then. Every store that changes a byte moves `blk_wst` (`STORED`, `st32_was`, `sb_bind`), so while it is unchanged the
block still holds the source's bytes and the identity still names them. A block that no store has reached since the
reset (`blk_wst` still the reset's) holds zeros and gets one constant identity. A block in a page a draw has marked
gets neither.

`sb_tex_multi` keys a texture from these identities, word for word as it keys a waiting block. So a texture keeps the
same key when its blocks go from waiting to stored. Its texels are then read from GS memory, as a view's are. A
texture whose first block is not waiting now goes to `sb_tex_multi` instead of giving up, and the walk past 128
blocks (`texbig`) takes such blocks too. `texkept=0` is the walk before. The host has `KH1_HOST_TEXBIG` now for #406's
`texbig`. Counts: `texkept=` lines (the Vita's watchdog, the host's exit): lookups keyed with a kept or never-written
block. The check mode (`texkept=2`) decodes each such texture from GS memory and keeps its hash under the key and TEX0.
It counts a key that comes back with other texels.

Host tests (`gsfast_test.c` `kept_test`, and `multi_test`'s "not keyed once stored" check under `texkept=0`) are a
patch outside #419's files: `runtime/autopilot/runs/issue-419-1/texkept-gsfast-test.patch`.

Measured in Vita3K (`lkop=2 gsprov=1`, a `make vpk` of this branch, `texkept=0` against `1` on the same VPK, #406's
routes; `runtime/autopilot/runs/issue-419-1/v3k-{tt,dj}-k{0,1,2}`, totals of the watchdog's windows by `sum.py`):

| route | op | texkept | lookups | GS memory only | answered by a source key | by GS contents | decoded from GS memory |
| --- | --- | --- | --- | --- | --- | --- | --- |
| tt | w_ppp | 0 | 10,770 | 1,603 | 4,940 | 1,122 | 16 |
| tt | w_ppp | 1 | 10,739 | 0 | 5,489 | 542 | 1 |
| tt | other ops | 0 | 151,566 | 117,249 | 19,606 | 6,611 | 111 |
| tt | other ops | 1 | 150,295 | 12,684 | 20,814 | 5,093 | 55 |
| tt | w_grec | 0 | 91,435 | 54,289 | 1,024 | 5,937 | 88 |
| tt | w_grec | 1 | 90,536 | 40,940 | 1,536 | 5,146 | 74 |
| dj | w_ppp | 0 | 8,914 | 90 | 833 | 31 | 13 |
| dj | w_ppp | 1 | 8,945 | 0 | 883 | 1 | 0 |
| dj | other ops | 0 | 26,488 | 14,126 | 4,428 | 2,710 | 58 |
| dj | other ops | 1 | 26,877 | 4,625 | 4,536 | 2,728 | 20 |
| dj | w_grec | 0 | 137,081 | 89,008 | 1,038 | 13,401 | 35 |
| dj | w_grec | 1 | 138,505 | 75,912 | 3,390 | 11,289 | 13 |

`w_ppp`'s lookups that only GS memory could key go to 0 on both routes (#406 left tt 1,603, dj 90). The key also
reaches the other ops: textures over stored or never-written blocks outside PPP's slots. Lookups keyed with a kept or
never-written block: tt 120,495, dj 26,143. The check mode (`texkept=2`): dj 26,060 keys compared again, 0 differ;
tt 95,087 compared, 0 differ (that run hit Vita3K's 900 s limit at about 9,000 `w_ppp` lookups, because the check
decodes every such texture). The pictures at fixed frames (`texkept=0` against `1`) are still owed: the Mac's screen
was locked, so the window grabs would have been transparent.

#### The send-side block map (#423, 2026-12-16)

Step 2 above. **`smap=`** (`gsimage.c`, config key in `keys_gs.c`; 0 the default, 1 the map kept, 2 the check mode)
keeps a map of the 16,384 GS blocks on the game thread, written at each upload's send (`PlatGsExecLoadImage`), in the
order the sends are made. A block an upload binds to its kept copy (`load_kept`: the copy is `own`, and the rectangle
is whole blocks of CT32, T8 or T4 that `kh1_gsmem_image_src` would bind, `kh1_gsmem_src_bindable`) takes the identity
`sb_tex_multi` takes from a waiting block: the copy's address; its size, PSM and row length; its sample and
generation; the block's place in the rectangle. It keeps that identity until another upload reaches the block. That is
#419's kept state: on the worker the block waits in the copy, is stored from it and keeps the identity while
`blk_wst` stands. A block an upload stores (the ring's small loads, a part-block rectangle, a copy that is not `own`)
has no identity. A block no upload has reached since the reset is never written (one constant). `gsmem.c` gives the
map the rules and the addresses (`kh1_gsmem_blk_at`, `kh1_gsmem_blk_wh`, `kh1_gsmem_src_bindable`); the map reads no
worker state.

The check (`smap=2`): the load ops carry the map's change (two words more) and the worker writes it into a mirror in
the GS queue's order, so at each `w_ppp` op the mirror is the map as it was when that op was sent. At each `w_ppp`
texture lookup (`kh1_gsmem_tex_src` with `kh1_dma_opk` 2) `gsmem.c` compares every block the texture reads, the
worker's identity (`tk_peek`: waiting, kept or never written) against the mirror's. The `smap=` watchdog line counts
the lookups both key the same, both key otherwise (differ), the map only (differ), the worker only (missed), neither,
and targets (a draw mark, which only the worker sees).

Measured in Vita3K (`lkop=2 gsprov=1 snd=0 smap=2`, a `make vpk` of this branch, #406's routes;
`runtime/autopilot/runs/issue-423-1/first/v3k-{tt,dj}-s2`, totals by `sum.py`):

| route | w_ppp lookups checked | the same | differ | map only / missed / neither / targets | blocks compared / differ |
| --- | --- | --- | --- | --- | --- |
| tt | 9,567 | 9,543 | 24 | 0 / 0 / 0 / 0 | 685,920 / 384 |
| dj | 2,216 | 2,215 | 1 | 0 / 0 / 0 / 0 | 429,760 / 16 |

A lookup is checked once while nothing moved: the texture cache's ask and the lkop census's ask of one lookup count
as one. Every differing lookup is one texture, TEX0 `9d30ba00` (0x3A00, TBW 2, T8 128 x 64), whose blocks from 14864
wait in a source the map never saw: an address in the game's memory, not a kept copy. That is the GIF path's own
bound upload (`dmawalk.c` `img_piece` under `w_block_ref`, `kh1_gsmem_image_src` on the game's data), #406's
`gauge.nostrict.c` `func_00242c08` block. The map has the kept copy's identity there on tt and the never-written one on
dj. So the map is right wherever `gsimage.c` is the last writer, and wrong where the GIF path's uploads meet PPP's
slots. Those uploads are sent on the game thread too (the DMA send of the gauge's packet), so noting their IMAGE
packets in the map at the send is `dmawalk.c`'s work, outside #423's files. Until then `smap` stays 0.

The cost on the game thread (`kh1_gs_smap_n`, one upload in 8 timed): tt 150,811 uploads mapped (136,280 bound),
14.7 M blocks written, 3.87 s over 95 windows (~41 ms a window); dj 84,155 (70,724 bound), 12.3 M blocks, 4.32 s over
67 windows (~64 ms a window). That is Vita3K's clock, not the console's, but it is too much: most uploads are the same
copy over the same rectangle again. Leaving such a repeat unwritten while its blocks still hold its write (a writer
and a count per kept copy) cut the blocks to 8.1 M / 5.8 M. Its own check (each repeat left unwritten was also
written into a scratch map and compared) found 81-237 repeats on tt and 28-213 on dj whose blocks no longer held
them. The first one seen: a 512 x 192 CT32 large load and a block some other upload had stored. That attempt is not in
the branch (its runs: `second/`, `third/`, `final/`; the diagnostic: `smapdbg.patch`). #427 found the reason, below:
the check was wrong, not the skips.

#### The GIF path's uploads in the map (#426, 2026-12-16)

`dmawalk.c` now notes the GIF path's IMAGE packets in the same map at their DMA send, on the game thread, with no new
switch (they are noted whenever `smap` is on). The game thread's GIF streams carry no register state, so `sm_skim`
reads each block's A+D writes of BITBLTBUF, TRXPOS, TRXREG and TRXDIR before `skim_block` counts it, and follows the
transfer the GS model will start. Each IMAGE piece is then noted by `img_piece`'s rule:

- **bound**: the packet whole in one piece, from the game's own words (`w_block_ref`'s gifref blocks, `p2ref`'s
  PATH2 runs, objtex's uploads), word aligned, the transfer's first pixels, and a rectangle and size that
  `kh1_gsmem_src_bindable` accepts. The blocks take the identity the worker's binding gives them: the words' address;
  the size, PSM and row length; their sample (`kh1_gsmem_trust_sample`; the GIF path has no generation tag); the
  block's place in the rectangle.
- **stored**: anything else (copied blocks, a packet in pieces, a part-block rectangle). It covers the rows the piece
  reaches. A local copy (TRXDIR 2) is stored over its destination rectangle.

`gsimage.c` takes the notes (`kh1_gs_smap_gif`). In check mode the notes also go to the worker as an op after the
data's (`w_smn`, which objtex's guard lets pass), and it writes them into the mirror in the queue's order. A PATH2
packet's notes go once the packet has ended, because an op between its pieces would end p2join's hold. Objtex's
uploads are noted at the chain's send. The worker does them later, but before any op that is not a draw, so before
each `w_ppp`. An upload it drops is covered by a later one's rectangle.

Not seen by the map: PATH1 (the worker's VU1 kicks), natgrid's and natmap's own DIRECT ops, and the walker thread
(`dmaasync`, off by default). With `dmaasync` on, the GIF notes would be written from the walker.

Measured in Vita3K (`lkop=2 gsprov=1 snd=0 smap=2`, a `make vpk` of #426's branch, the same routes;
`runtime/autopilot/runs/issue-426-1/v3k-{tt,dj}-s2`, totals by `sum.py`):

| route | w_ppp lookups checked | the same | differ | map only / missed / neither / targets | blocks compared / differ |
| --- | --- | --- | --- | --- | --- |
| tt | 9,567 | 9,567 | 0 | 0 / 0 / 0 / 0 | 685,920 / 0 |
| dj | 2,252 | 2,252 | 0 | 0 / 0 / 0 / 0 | 434,560 / 0 |

The gauge's texture (TEX0 `9d30ba00`) now keys the same on both sides. The map writes more with the GIF path's
notes: tt 187,690 uploads mapped (173,047 bound), 18.1 M blocks; dj 94,677 (81,244 bound), 12.8 M blocks. Cutting
the map's cost is #427's work (below), and `smap` stays 0 by default.

#### Repeats left out of the map (#427, 2026-12-24)

**Why #423's skips looked wrong.** They were right; the check compared the wrong blocks. It wrote each skipped repeat
into a scratch map and listed the blocks that write reached through `sm_rec`, one static pointer read by every
`sm_apply`. Under `smap=2` the GS worker runs `sm_apply` too, for the mirror (`sm_mirror`), so an upload mirrored during
the check put its own blocks at the head of the game thread's list. The evidence:

- `smapdbg.patch`'s first case: index 0 of the list held block 14581, while the load (0x2600, TBW 8, 512 x 192 CT32)
  covers blocks 9728-11263. Its count was whole (1536 of 1536) because none of its blocks had been stored over.
- #423's runs: the build before `sm_rec` (8ffe441d, `second/`) checked 88,838 and 51,113 skips, 0 wrong. The builds with
  it (3fbdf580, fb962591) reported 28-237.
- One Vita3K run with both checks on the same skips (`issue-427-1/diag.patch`): #423's reports 174 wrong of 63,721 on dj
  and 436 of 110,650 on tt; the check in place reports 0 and 0.
- `gsimage_test.c` holds the worker at a gate and lets it mirror one small upload between that check's write and its
  compare: the wrong skip appears each time, and names the small upload's block. With nothing to mirror it does not.

**`smapskip=`** (`gsimage.c`, config key in `keys_gs.c`; 1 the default, 0 every write made; it acts only with `smap` on).
Each write is known by all its words: the rectangle, the kind and, when bound, the size, address and sample. 1,024 of
them are kept (`sm_wr`, sets of four), each with the number of its blocks that still hold it; a later write over a block
takes it away. A write whose blocks all still hold it is left out. This covers the kept copies' loads, the stored ones
and the GIF path's notes. A rectangle that reaches a block twice is always written. With the walker on (`dmaasync`) the
notes come from its thread and nothing is left out.

The check (`smap=2`) compares every write left out with the map in place, with no list, and every 512 uploads the whole
map with one written every time (`sm_r`, a hash a block). The `smap=` line has the counts. The host test's mutant (a
store over a bound block not taken from its count) is caught at each of its 5 wrong skips.

**Threads.** `PlatGsExecLoadImage` was called from one thread, and the same count holds for every write of the game
thread's map (`smap=2` counts thread ids; tt and dj). The game's own threads are coroutines on that thread
(`host/null/threads.c`).

Measured in Vita3K (`lkop=2 gsprov=1 snd=0`, the same routes; before: develop's b1ef219f; `runs/issue-427-1`):

| route | blocks written before | after | uploads left out | wrong / whole-map blocks differing | w_ppp lookups checked / differ |
| --- | --- | --- | --- | --- | --- |
| tt | 18.18 M | 6.39 M | 110,620 of 188,391 | 0 / 0 | 9,580 / 0 |
| dj | 12.72 M | 2.01 M | 62,883 of 91,983 | 0 / 0 | 2,114 / 0 |

The map's time in Vita3K does not resolve the change (its clock reads are a large part of a sampled upload); the console
is to say. A host loop with tt's and dj's shares of repeats took 41 % and 74 % less time on a loaded Mac.

**The heap on tt.** newlib's heap is about 160 MiB and tt's effects fill it to within a few hundred KiB (163,387-163,826
KiB in use, develop's build too). A small load whose kept copy then finds no room goes through the ring and is stored,
so its texture has no key on either side ("keyed by neither": 4 lookups in one of develop's three check runs). A first
version of this check took 278 KiB of heap and raised that to 55-111 in some runs, so `sm_r` is static.

#### Step 4's plan: ops that carry keys, the caches on the consumer (#424, 2026-12-16)

The plan, written in #424's first attempt (the line numbers are from before step 4a). Step 4a, the palette half, is
done (next section); the texture half is #432.

**Where the answers are made and used today.** Everything that answers a texture or a palette is in `pipes.c`, on the
GS worker: `tex_lookup` calls `kh1_texcache_get` (`pipes.c:1094`); `on_clut_do` (`:700-930`) runs the memos
(`palcycle`, `rp_same`, `clutmm`), then `clutpeek` or `kh1_gsmem_clut`, then `pal_get` (`:322`, the palette cache);
the palette half of a lookup (`:1150-1200`) runs `clutpeek` or `pal_of` (`kh1_gsmem_clut`) and `pal_get`. The answers
(slot numbers, fills) go into the recording queue's ops `r_clut`, `r_palette` and `r_texture` (`pipes.c:249-266`).
Those ops run on the recording queue's consumer (`gsqueue.c` `q_run` of `recq`: the GPU frame's thread, or
`kh1_recq_thread`'s thread), where `cmdbuf.c` turns the slots into commands for `vitagl.c`. `vitagl.c` itself looks
nothing up. So "resolved on the GPU thread" means resolved inside these ops, on the recording queue's consumer. The
caches (`pipes.c`'s `tex` and `pal`) are then touched only there and by the frame op (`kh1_texcache_frame` /
`kh1_palcache_frame` at `:4535` and `:5152`, the snap's `fr_tex` at `:5091`).

**What w_ppp still asks of gsmem.c** (#426's runs, `runtime/autopilot/runs/issue-426-1/v3k-{tt,dj}-s2`, whole
routes, `lkop=2`, every default on):

| route | CLUT loads | memo (rp_same, clutmm) | to `gsmem.c` | of them clutpeek (no copy) | copied (`kh1_gsmem_clut`) | lookups' palette by buffer read |
| --- | --- | --- | --- | --- | --- | --- |
| tt | 218,460 | 211,051 | 7,409 | 5,504 | 1,905 | 398 of 10,751 |
| dj | 53,438 | 49,953 | 3,485 | 2,529 | 956 | 1,256 of 8,938 |

`lkop`'s `by source` and `by hash` columns are 0 on every op. The counters they compare (`kh1_gsmem_clutsrc_n`,
`kh1_gsmem_cluthash_n`) move in `clut_kept`, inside the load (`kh1_gsmem_tex0`), and that runs before
`kh1_gsmem_clut_hook` calls `on_clut`. So "GS memory" means "not left out by a memo". None of these loads reads GS
memory: `clutpeek` and `kh1_gsmem_clut` read the CLUT buffer's state (`clut_ver`, `clut_src`, the kept conversions).
That state is ordered by the worker's loads, though, and that is what keeps them on the worker. `clutmm` found no
entry for 14,730 loads on tt (every op) and 16,777 on dj; another key of the same TEX0 was kept for 1,692 and 2,660 of
them. Most of the rest are first sightings of a key, or keys the 16-entry ring pushed out.

**The design.**

- *4a, the palette half.* A CLUT load with a source key (`kh1_gsmem_clut_srckey`: `clutsrc`'s or `cluthash`'s) puts
  an `r_clut` op carrying the key: TEX0, TEXA, `k[0..3]`, and on the first sighting of the key the kept entries
  (`clut_k[i].v`, 16 or 256 words in the op's data). The consumer converts them (`rgba16` with TEXA for CT16; CSA's
  16 for 4-bit) and keeps the palette slot in an index keyed by (key, how, TEXA) in the palette cache. The worker
  reads neither `clutpeek` nor `kh1_gsmem_clut` nor `pal`. The worker's memos must then key by the source key instead
  of the slot or the cache's use count: `rp_same`, `clutmm`, `palcycle`, `clutskip` (`oc_*`) and `clutbound` all read
  `pal->slot[]` or `pal->use` today. A load with no source key (by its address alone) and the lookups' `pal_of`
  (an indexed draw with no load before it) keep today's op, with the slot answered on the worker. That needs a fence:
  the cache is the consumer's now. Or the worker converts the entries and the op carries them (a copy of 64 bytes or
  1 KiB).
- *4b, the texture half.* A lookup that `kh1_gsmem_tex_src` keys (one binding, a view, `texmulti` / `texbig`, #419's
  kept blocks) puts an `r_texture` op with the key and, for a decode, each binding's source pointer and generation.
  The consumer runs `kh1_texcache_get_key` with a fill that decodes from the source (objtex's `ot_fill` path,
  `pipes.c:2166`, is the pattern). A kept copy's release (`gsimage.c` `w_big_drop`, put on the GS queue after the
  ops that read it, `gsimage.c:533`) must move to the recording queue, behind the ops that name it, so the buffer
  lives until the consumer has decoded. A lookup with no key (a target; GS memory only: on tt with `texkept=1` still
  12,684 for other ops and 40,940 for `w_grec`, #419) decodes on the worker as today, and the op carries the texels or
  a fenced slot.
- *Switches.* `srcop=` (4a) and `srctex=` (4b) in `keys_gs.c`: 1 the default, 0 today's path, 2 the check mode (the
  worker also answers the old way, and the consumer compares the slot's colours or texels: `differ` must be 0).
- *Done when* (#424's): `w_ppp`'s loads to `gsmem.c` near 0 (`lkop=2`), 0 differ in check mode, fixed-frame pictures
  equal against the switch off, on tt and dj in Vita3K.

**Files.** 4a: `host/null/pipes.c` (`on_clut_do`, the lookups' palette half, `r_clut` / `r_palette`, the memos),
`host/port/palcache.c` and `host/include/platform/palcache.h` (the key index), `host/null/gsmem.c` (the kept entries
by key), `host/vita/keys/keys_gs.c`, and the host's `KH1_HOST_*` variables (`pipes.c`). 4b: `pipes.c` (`tex_lookup`,
`r_texture`), `host/port/texcache.c` and `host/include/platform/texcache.h`, `gsmem.c` (the bindings' pointers and
generations), `host/null/gsimage.c` (`w_big_drop` on the recording queue), `host/null/gsqueue.c` (a release op), and
`keys_gs.c`. #424's list has neither `pipes.c` nor `palcache.c` nor `gsimage.c`, and every answer above is made in
`pipes.c`.

#### Step 4a: the palette ops by source key (#424, 2026-12-16)

**`srcop=1`** (the default; `pipes.c` `so_take`, `r_kclut`, host `KH1_HOST_SRCOP`; config keys `srcop=` and `srcopn=`
and the `srcop=` line in `host/vita/keys/keys_gs.c`). It changes how `w_ppp`'s CLUT loads are answered. It applies to
a load with a source key (`kh1_gsmem_clut_srckey`: `clutsrc`'s or `cluthash`'s) whose CLUT pages no draw has marked.
For such a load, the GS worker no longer reads the palette cache or the CLUT buffer.

- **The worker keeps keys.** A table of 512 keys, direct-mapped, holds the source key, how the load reads the buffer
  (CPSM, 8 or 4 bits, CSA) and TEXA as `kh1_gsmem_clut` masks it. A key's index is its *kid*.
- **The op.** The load puts an `r_kclut` op with TEX0 and the kid. The first time a kid names its key, the op also
  carries the palette, from `kh1_gsmem_clut_keyed`. That converts the entries the load's key found (`clut_k`'s `v`,
  read the way the CLUT buffer gives them back: an 8-bit load's swizzle, a 4-bit load's CSA), and no CLUT buffer read.
- **The consumer owns a palette cache.** The recording queue's consumer has its own cache (`kpal`), using the last
  `srcopn=` slots (32 by default since #466, 96 before) of the GPU's 256 palette slots. The worker's cache keeps the
  first 224 (`kh1_palcache_range`). The consumer keeps each kid's palette and slot, and binds it (`kh1_cmd_clut`).
- **Fills reach the hook.** A fill's words go into the consumer's copy for that frame (three frames deep), which
  `kh1_pipes_frame_pal` hands to the frame's hook (`so_rd`: `w_submit`, `w_hook` and the hooks run in place).
- **The memos are keyed by kid.** The worker's memos for these loads (`rp_same`, `clutmm`, `palcycle`, `clutskip`) do
  not run. The same kid again, still bound, with the same TEX0 and in the same frame, puts nothing.
- **Lookups need no palette check.** A lookup that reads the bound kid's palette (the same CPSM, size, CSA and TEXA)
  skips the palette check. In a new frame it puts the kid again as a palette op, so the consumer's cache marks the
  slot used.

Everything else goes as before: other ops' loads, loads with no key, drawn CLUT pages, and lookups that read the
buffer another way.

`srcop=0` is the old path. `srcop=2` is the check mode: the old path runs, every such load is also keyed, and the
consumer compares the kid's kept palette with the palette the old path bound (`differ`). The worker compares the keyed
conversion with that palette too (`conversions differ`).

Measured in Vita3K (`lkop=2 gsprov=1 snd=0`, a `make vpk` of this branch, #406's routes, whole runs;
`runtime/autopilot/runs/issue-424-2/v3k-{tt,dj}-s{0,1}-shot`, totals by `sum.py`). w_ppp's CLUT loads:

| route | srcop | loads | memo | by source key | to `gsmem.c` | copied (`kh1_gsmem_clut`) | lookups' palette by buffer read |
| --- | --- | --- | --- | --- | --- | --- | --- |
| tt | 0 | 218,440 | 211,031 | 0 | 7,409 | 1,625 | 1,737 of 10,731 |
| tt | 1 | 218,483 | 0 | 218,483 | 0 | 0 | 0 of 10,774 |
| dj | 0 | 52,412 | 49,091 | 0 | 3,321 | 384 | 0 of 8,844 |
| dj | 1 | 53,424 | 0 | 53,424 | 0 | 0 | 0 of 8,937 |

With `srcop=1`:

- tt: 16,827 ops put and 201,656 loads left out (the bound kid); 856 palettes sent; 446 kids taken over by another key.
  The consumer filled 27 palettes.
- dj: 6,531 put, 46,893 left out, 150 sent, 40 filled.
- No load lacked a source key or had drawn CLUT pages, and neither palette cache was ever full.
- No lookup needed a new frame's palette op.

Before #433, `lkop` counted every load taken by `srcop=1` under "by source", including hash keys.
On the ordinary path it sampled counters after `clut_kept` had updated them, so "GS memory" also included
both kinds of keyed loads. The tables above retain those historical counts.

Since #433, memo and natra answers take precedence. For every other load, including those taken by `srcop`,
`lkop` reads the last matching TEX0 load's key from `kh1_gsmem_clut_srckey`. Block bindings count as "by source",
content hashes as "by hash", and loads without a key as "GS memory". These five columns sum to the load count.
"Peeked" overlaps them and counts loads answered without copying the palette.

The check mode (`srcop=2`, `v3k-{tt,dj}-s2`): tt compared 218,461 loads and dj 52,077. In both, 0 kept palettes
differed and 0 conversions differed, and every such load had a palette bound to compare with.

Fixed-frame window grabs (`CAPTURE=1` with `hold=`, the screen unlocked), `srcop=0` against `1` on the same VPK: tt
1501 / 3001 / 4501 / 6001 and dj 3001 / 3501 / 4001, 7 of 7 byte-identical.

What stays on the worker:

- **`kh1_gsmem_tex0` still runs each load.** It keeps the CLUT buffer for the loads and lookups the key does not answer.
  It also finds the key, because `clut_kept` keys the entries.
- **The kept entries come from `gsmem.c`.** They are in `clut_k`, written by the load on the worker. For #326 (PPP
  recorded on the game thread), the first sighting's entries would have to come from the source itself (the kept
  copy's bytes, `clutsrc`). A `cluthash` key reads GS memory's blocks.
- **The draw-mark test.** `kh1_gsmem_drawn` on the CLUT pages, the same test `clutskip` makes.

`cmdbuf.c`'s atfree reads the worker's cache (`kh1_pipes_palcache_if`), so it would find no palette for the consumer's
slots. It loses nothing by that: those draws (`w_ppp`'s) have no alpha test to drop (#447: 0 of 19,680 on tt, 0 of
18,325 on dj).

#### The consumer's slots: 32, not 96 (#466, 2026-12-18)

The worker's cache and the consumer's cache split one slot numbering (the GPU's 256 palettes). A slot the consumer
keeps is a slot the worker's cache cannot fill, and the worker's cache still answers every load srcop does not take:
no source key, drawn CLUT pages, other ops' loads, and the lookups' palette binds. With `srcopn=96` the worker had 160
slots. Busy frames bind more distinct palettes than that. The worker's cache then ran full: `kh1_palcache_get` returned
-1, and the draw went out with no palette. In the `srcop=` line that is `palette caches full: worker N`.

What it looked like: in Traverse Town's hotel (world 3 room 5, owner's card, `tt_hotel_talk_vita.txt`), Yuffie's speech
window and its text were not drawn (the window's state was right) and the HP gauge was not drawn. This happened with
the scene before it skipped, chained or played in full. `srcop=0` drew both. In batch 110's `tt2` route (second
district) the worker's cache was also full (34,752 loads with no slot over the run), with no grab to show what was lost.

The consumer needs few slots: its cache holds the kids' palettes, and it filled at most 8 in a watchdog window on batch
110's routes (14 in a whole `tt2` run with 16 slots, 33 in the hotel route). So `srcopn=` is now 32 by default, and the
worker's cache has 224 slots. `srcopn=` (16 to 128) and `srcop=0` stay as switches.

Measured in Vita3K, the same VPK (`runtime/autopilot/runs/issue-466-1/`, `t11-*`, `t12-*`):

| run | worker full (loads) | consumer fills | consumer full | speech window / HP gauge |
| --- | --- | --- | --- | --- |
| hotel, `srcopn=96` | 40,587 | 33 | 0 | not drawn / not drawn |
| hotel, `srcopn=32` | 0 | 33 | 0 | drawn / drawn |
| hotel, `srcopn=16` | 0 | - | 0 | drawn / - |
| `tt2`, `srcopn=96` (batch 110) | 34,752 | - | 0 | - |
| `tt2`, `srcopn=32` | 0 | 14 | 0 | - |

`tests/host/cmdbuf_test.c` `palroom` loads 200 distinct 16-entry CLUTs in one frame and checks that each gets a slot.
With `srcopn=96` it fails: 160 filled, the rest with no slot.

#### The lookups' palettes by source key (#459, 2026-12-24)

**`palsrc=1`** and **`palhold=1`** (both the default; `pipes.c` `pk_track`, `pk_key`, host `KH1_HOST_PALSRC` and
`KH1_HOST_PALHOLD`; config keys and the `palsrc=` line in `host/vita/keys/keys_gs.c`). They change the palette half of
the GS worker's texture lookups, which for `w_grec` is the HUD.

**What the lookups did.** A HUD quad loads one 256-entry CLUT (a T8 TEX0) and then draws T4 textures with CLD 0, each
reading 16 of those entries by its CSA (sampled: TEX0 `dec09500 0307fb05`, CSA 3). `clutpeek` only knows the last
load read the way it was loaded, so each such lookup converted the entries from the CLUT buffer and searched the palette
cache. The load had also just bound its 256 entries, which no draw read, so the lookup bound the same 16 again. The
"no entry" (render target) lookups #449 pointed at are not part of this: they are not indexed, and their "buffer read"
returns at once.

**`palsrc`: the source key names the entries.** The worker follows, for each 16-halfword row of the CLUT buffer, the
source key (`kh1_gsmem_clut_srckey`) of the load that wrote it. A lookup whose rows all come from one load, read in the
CPSM it was loaded in, is keyed by that load and by how it reads (CPSM, count, CSA, TEXA). A table of 512 keys gives the
palette slot, while the slot's `gen` says it still holds that palette. Anything else reads the buffer as before.

Why a kept answer cannot be stale:

| what changes | what happens |
| --- | --- |
| the CLUT's memory is overwritten, no new load | the buffer keeps the old entries on the GS too, so the key stays right |
| the CLUT's memory is overwritten, then loaded | the load's key is made from the new contents (or binding), so it is another key |
| a draw into the CLUT's pages | as an overwrite for the worker's model, which reads the buffer the same way; the GPU's readback belongs to the load's op, which is put as before |
| a 4-bit load over part of a 256-entry one | its rows take its key; a lookup over rows of two loads has no key |
| loads replayed with no hook (`rac_sync`), a reset | the buffer's version moved unseen: every older row is dropped |
| the palette slot is refilled | its `gen` moved: no entry |
| TEXA, for a CT16 CLUT | in the key |

The key is the one `clutsrc` / `cluthash` already choose the buffer's entries by, so it adds no new assumption about it.

**`palhold`: a load no draw reads is not put.** A `w_grec` load whose palette is known (nothing to fill), with no drawn
page, is not put when another palette is bound this frame by its own colours. The bound palette stays and the lookup is
armed as before, so it binds what the draw reads if that is another. A palette bound by a load of drawn pages may be the
GPU's readback, so a load after one is put as before (`pk_col`). `palcycle`'s memo is kept for such loads.

0 is the old path for each. 2 is the check mode: `palsrc=2` reads as before and compares the slot and its colours
(`differ`, must stay 0); `palhold=2` puts the loads and counts the rebinds they made needless.

Measured in Vita3K on the room 8 route (`di8_darkside_win_vita.txt`, `lkop=1`, 7 windows, frames 4,530-5,400;
`runtime/autopilot/runs/issue-459-1/base` and `v1`):

| `w_grec` | before | now |
| --- | --- | --- |
| lookups | 29,435 | 29,490 |
| CLUT buffer reads | 21,935 | 1,983 |
| of them for an indexed texture | ~20,000 | 3 |
| palettes put by lookups | 18,251 | 9,982 |
| other palettes put by CLUT loads | 28,544 | 9,898 |

So the palette commands fall from 46,795 to 19,880. The lookups' puts alone fall by 45 %: the rest are real changes of
palette between two draws. More quads join too: `w_grec`'s recording runs go from 3,263 to 2,243 in a window near
frame 5,050.

Checked in Vita3K (`runs/issue-459-1/`):

- **Check mode** (`palsrc=2 palhold=2`), whole runs: room 8 65,983 lookups compared, dj 75,547, tt2 55,909; 0 differ.
- **The check sees a wrong key.** With the source left out of the key 15,786 of 66,069 differ; with the CSA left out
  10,714 of 66,768 (`mutant-src.patch`, `mutant-csa.patch`).
- **Pictures**, both switches 0 against the default, `natvbjoin=0`: dj 8 of 8 byte-identical. Room 8: 4 of 8, but two runs
  with the switches off differ from each other in 5 of 8 (~1,000 scattered pixels), and each of the default's 8
  pictures is byte-identical to one of those two runs'.
- **Host digests** (ARM host build, room 8 to frame 4,400, every 25 frames): with the switches at 0 / 0, 1 / 1 and
  2 / 2 the 176 digests and 30 picture hashes are equal; the default's lines differ only in their command counts (fewer).
  Check mode: 41,068 compared, 0 differ.

On the console such a lookup cost ~15 us (0.8.310: `read, palette got`, e.g. 892 ms over 38 windows on dj, up to 117-129
ms in a fight window), against ~1.6 us for a known slot. Those times include the sampling's own clock reads. This change
has not run on a console.

#### Step 4b: the texture ops by source key (#432, 2026-12-17)

**`srctex=1`** (the default; `pipes.c` `st_take`, `r_ktex`, host `KH1_HOST_SRCTEX`; config keys `srctex=` and
`srctexn=` and the `srctex=` line in `host/vita/keys/keys_gs.c`). It changes how `w_ppp`'s texture lookups are
answered. It applies to a lookup that is not a target's, whose texels a source key names (`kh1_gsmem_tex_src`), and
that the sources can give whole. For such a lookup the GS worker no longer reads the texture cache or GS memory.

- **The worker sends where the texels lie.** One binding that is exactly the texture is one rectangle: the key's
  first word is its source address. A texture over several bindings (texmulti, texbig) or with never written blocks
  is a list of its block-sized cells: for each, the source address of the cell's top left texel and the source's row
  length (`kh1_gsmem_tex_src_cells`, a weak symbol; see "What needs `gsmem.c`" below). Every cell's binding must read
  its bytes in the texture's own PSM (CT32, T8 or T4). A view in another PSM, a block stored since (#419's kept
  blocks, whose source may be freed by then) and a block a draw marked leave the lookup to the worker.
- **The op.** The lookup puts an `r_ktex` op with TEX0, the key and the cells (two words a cell, 1,024 at most;
  256 K texels at most).
- **The consumer owns a texture cache.** The recording queue's consumer has its own cache (`ktex`), the last
  `srctexn=` slots (32 by default) of the GPU's 256 texture slots, with a budget of its own (1 M texels at most, a
  quarter of the worker's at most) taken off the worker's (`kh1_texcache_range`). It resolves the key with
  `kh1_texcache_get_key` and fills a new entry from the cells (`st_fill`, objtex's `ot_fill` pattern), then binds it
  (`kh1_cmd_texture`).
- **Fills reach the hook.** A fill's texels go into the consumer's copy for that frame (three frames deep, srcop's
  rotation), which `kh1_pipes_frame_texels` hands to the frame's hook.
- **Kept copies are freed after the consumer.** A kept copy given up (`gsimage.c` `w_big_drop`) gives its bindings up
  on the worker as before (`kh1_gsmem_src_forget` with no free), then goes through the recording queue (`r_kdrop`).
  The consumer hands it back once every op put before it has run, and the worker frees it as `gsmem.c` frees a copy
  given up (after the frame copy whose notes may point into it; `st_drain`).

Every other lookup goes as before: other ops, targets, lookups with no key, and keyed lookups the sources cannot give
whole. `lkop`'s `no entry` column counts the lookups the consumer answers (the worker's cache did nothing for them).

`srctex=0` is the old path. `srctex=2` is the check mode: the old path runs, and every lookup `srctex=1` would put is
also put with the hash of the worker's answer. The consumer fills from the cells and compares (`fills differ`), and
compares its cache's entry for the key (`entries differ`). Since #511 it also checks the worker's share of the texture
budget ("The worker's share", below).

**What needs `gsmem.c`.** The cells of a texture over several bindings are `gsmem.c`'s state (`sb_of`, `sbd`,
`sb_xy`, `tk_ok`), so `kh1_gsmem_tex_src_cells` is in `gsmem.c`. `pipes.c` names it as a weak symbol: a build without it
sends only one-binding textures (the key's first word is the source) to the consumer.

Measured in Vita3K (`lkop=2 gsprov=1 snd=0`, a `make vpk` of this branch with the `gsmem.c` patch applied, #406's
routes, whole runs; `runtime/autopilot/runs/issue-432-1/v3k-{tt,dj}-s{0,1,2}`, totals by `sum.py`). w_ppp's texture
lookups:

| route | srctex | lookups | the last one's | worker cache: stamp | source key | GS contents | decoded | put by key | one binding | by cells | not taken: no cells |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| tt | 0 | 10,760 | 2,054 | 2,633 | 5,510 | 542 | 20 | 0 | | | |
| tt | 1 | 10,759 | 2,054 | 561 | 2,627 | 541 | 12 | 4,964 | 1,260 | 3,704 | 3,741 |
| dj | 0 | 8,944 | 6,364 | 1,676 | 882 | 1 | 21 | 0 | | | |
| dj | 1 | 8,864 | 6,363 | 648 | 223 | 0 | 9 | 1,621 | 225 | 1,396 | 880 |

With `srctex=1` the consumer answered tt's 4,964 by its cache 4,950 times and filled 14 entries; dj's 1,621, 1,608
and 13. No lookup lacked a source key, none was too large, the consumer's cache was never full and never left a lookup
with no slot. Kept copies through the consumer: tt 1,416 given up, 1,416 freed after it; dj 230 and 230; none left.
The worker's cache was full 260 times on tt with either setting (0 on dj).

The check mode (`srctex=2`): tt compared 4,917 lookups and dj 1,562. In both, 0 fills and 0 cache entries differed
from the worker's answer, and the worker had a texture for every one.

Fixed-frame window grabs (`CAPTURE=1` with `hold=`, the screen unlocked), `srctex=0` against `1` on the same VPK: tt
1501 / 3001 / 4501 / 6001 and dj 3001 / 3501 / 4001, 7 of 7 byte-identical.

What stays on the worker: about half of the keyed lookups that are not the last one's again (tt 3,741, dj 880) have
no cells. Their texture has a block stored since its binding (#419's kept blocks: the identity keys it, but the source
may be freed before the consumer runs) or a binding read in another PSM. The consumer could answer those by key while
its cache holds the entry, if the worker knew it did; a key with no entry there still needs the worker's decode. The
key itself (`kh1_gsmem_tex_src`) is still made on the worker from `gsmem.c`'s bindings. `cmdbuf.c`'s atfree reads the
worker's cache only; the draws of the consumer's textures have no alpha test for it to drop (#447, above).

**The lookups with no cells, measured (#446, 2026-12-23): left on the worker.** On batch 115 (#448 in) tt still has
~3,740 (some runs ~3,160) and dj 880; #448 did not change them. Most read a view: of tt's 3,736, 2,386 read bindings in
another PSM, 447 kept blocks, 903 both; of dj's 880, 849, 29 and 2. Answering them on the consumer was not built:

- *The most it could save is small.* All of their worker time, the key included, is 0.43-0.65 % of the GS worker's
  busy time on tt and 0.11-0.27 % on dj. The key (`kh1_gsmem_tex_src`) would stay on the worker.
- *On tt many keys are new.* The no-cells lookups name 550 distinct keys, and 541 of them were answered by version or
  signature (the same bytes under a new key), so a cache by key alone misses there; only 12 needed a decode.
- *The keyed path costs the worker more than the old one.* The lookups `srctex=1` puts took 19.5-28.5 us each on tt and
  42-89 us on dj; the same class with `srctex=0` 8.9-11.7 us and 11.4-12.3 us. The key and the cells' walk run at
  every such lookup, where the worker's cache answers ~2,075 of tt's ~4,950 by the pages' stamp with no key.

Three Vita3K runs a side, two routes, a temporary timer (`runtime/autopilot/runs/issue-446-1/`, `diag.patch`, `dg.py`).
Vita3K's times are not the console's: the last point needs a console pair, `srctex=0` against `1`.

##### A repeated lookup (#492, `srckeep=`, 2026-12-25)

**`srckeep=1`** (the default; `pipes.c` `st_take`, host `KH1_HOST_SRCKEEP`; counts at the end of the `srctex=` line). The
last point above, on the worker's side: what `st_take` found is remembered, so a repeat costs neither the key nor the
walk. Two small tables:

- *By TEX0* (`sk_t`, 64): the stamp of the texture's pages and the answer, put or not put. The same stamp: no key, no walk.
- *By TEX0 and source key* (`sk_p`, 32, up to 256 cells each, 66 KiB in all): the cells. Textures that share a slot in
  turn move the stamp each time but come back under the same key: the key is made, the cells are not walked.

What each remembered answer depends on, and how it dies:

| what made it true | when it stops | what happens |
| --- | --- | --- |
| the pages' bytes and bindings | an upload, a copy, a store of other bytes, a draw: each moves the page stamp | the stamp differs: the key is made again |
| TEX0's TBP, TBW, PSM, TW, TH | another texture in the table's place | compared whole; the rest of TEX0 is not remembered, the op carries the lookup's own |
| TEXA, the CLUT | never: neither changes a texel of CT32, T8 or T4, the only formats put (the palette is looked up apart) | nothing |
| a kept copy the cells point into | it is given up (`kh1_pipes_st_drop`): the buffer is freed after the ops put before | `sk_drop` drops every entry with a cell in it, at that moment |
| each block waits in its source | it is stored from the source or leaves it (no stamp moves; the source may change after) | `sk_epoch` (`kh1_gsmem_src_stored` + `kh1_gsmem_srchash_skip`) differs: the cells are walked again |
| the consumer's cache entry | dropped or trimmed (its budget, its slots) | nothing to forget: every op still carries the key and the cells, so the consumer fills it again |
| "not put" | a block is put back to wait (`kh1_gsmem_src_wait[2]`) | looked at again; a stale "not put" only leaves the lookup to the worker, which is always right |

With `srctex=2` each remembered answer is also found afresh and compared (key, cells, put or not: `check: .. differ`), beside
the consumer's texels against the worker's. `srckeep=0` makes the key and the cells at every lookup, as before.

Measured in Vita3K, one VPK, three interleaved runs a side (`runtime/autopilot/runs/issue-492-1/`, `diag-2.patch`,
`dg.py`; a lookup's whole time, repeats of the last one and decodes left out). Lookups put by key, us each:

| | `srctex=0` | `srctex=1 srckeep=0` | `srctex=1 srckeep=1` |
| --- | --- | --- | --- |
| tt (~4,970) | 12.6 / 7.2 / 7.0 | 26.2 / 10.7 / 14.7 | 14.5 / 11.4 / 8.3 |
| dj (~1,650) | 12.1 / 10.2 / 13.0 | 45.2 / 42.1 / 36.2 | 19.6 / 15.7 / 14.1 |
| tt, share of the worker's busy time | 0.32-0.45 % | 0.71-0.91 % | 0.41-0.53 % |
| dj, share of the worker's busy time | 0.24-0.27 % | 1.01-1.02 % | 0.38-0.40 % |

- *dj is a gain:* no run of one side reaches the other. *tt's times overlap* (the Mac's load fell during the first runs);
  only the share of the busy time, which moves with the load too, separates the sides.
- *It still costs more than `srctex=0`* on dj, and by the medians on tt (the runs overlap). What is left is the key, made at
  every lookup whose stamp moved, and the op with its cells.
- *What answered tt's ~4,980:* 2,036 by the stamp, ~2,490 by the key's cells, ~450 walked. dj's ~1,660: ~900, ~655 and ~100.
- *The lookups not put did not get cheaper:* 554 of tt's ~3,740 and 646 of dj's 880 are now remembered (no key, no walk), but
  the times do not separate from `srckeep=0`'s (tt 11.3-20.5 us against 7.9-19.3, dj 5.0-7.3 against 6.2-6.7). The others
  come under a new stamp and make the key here and again in the worker's cache.

`srctex=2` compared 5,078 remembered answers on tt and 2,174 on dj: 0 differ, and 0 of the consumer's texels. Mutants on
tt: without the stamp 811 differ (and 811 fills); without `sk_epoch` 4. Without `sk_drop` none does on the route itself
(a copy given up is followed by a new upload there, which moves the stamp), so a test build gave a one-binding texture's
bindings up under it at every 16th such lookup: 0 differ with `sk_drop`, 35 without.

These are an emulator's times on a shared Mac. The console pair owed is `srctex=0`, `srckeep=0` and the default.

##### The worker's share (#511, `kh1_texcache_lend`, 2026-12-25)

`srctex=1` splits the texture budget: the consumer's cache gets a quarter of it (1 M texels at most), the worker's the
rest. A frame that draws more of the worker's own textures than its share had the last ones refused, though `srctex=0`
keeps them all. A refused texture is a loose one: the GPU's side reads its texels from GS memory as the frame *left* it, so
a texture whose slot was uploaded again later in that frame shows the later one's bytes.

*Seen on* the ARM host's tt route, whose budget is 4 M texels (the worker's share: 3 M). The first wrong texture is at frame
4232: TEX0 `213138c0 00000006` (TBP 38c0, T8, 256 x 256), refused with 3,115,008 texels held, all drawn that frame. GS memory at the
lookup hashes to `018cc78d`, what `srctex=0` binds; the loose texture had `58731c2a`. The picture stayed equal there. The first
picture that differs is frame 4244, when TEX0 `9d30b980 00000005` (TBP 3980, T8, 128 x 64) is refused too: `da89a21f` in GS memory
and with `srctex=0`, `bcc31dc5` loose. In the scene the town's lamps and light strings are missing. Refusals in frames
3576-3656 showed the right bytes: nothing was uploaded over that texture. `srctex=0` is right.

**`kh1_texcache_lend=1`** (the default; `texcache.c` `take`, host `KH1_HOST_TEXLEND`; 0 refuses as before). When every entry the
worker's cache holds is drawn this frame, it keeps the texture past its share, up to the whole budget. The next decodes drop
older entries until it is back at its share. So the two caches can hold a quarter more than the budget (4 MiB of texels at
most), and only in a frame that would have had loose textures.

*The Vita's* budget is 12 M texels (`texcachemb=48`), so the share is 11 M: tt refuses nothing there. `texcachemb=16` gives it the
host's budget and the same refusals.

**`srctex=2` did not see it** because its worker's cache has the whole budget and answers every lookup as `srctex=0` does; it
compared only the texels of lookups put by key. It now counts, at each frame's end, the entries the worker's own lookups drew
(those put by key left out) against the texels and slots `srctex=1` leaves it (`kh1_pipes_sh_n`; `the worker's share .. check` at
the end of the `srctex=` line: `past its texels` and `past its slots` must be 0). Its consumer's cache now has `srctex=1`'s slots
too, so a consumer with no slot shows as `entries differ`. Since #517 a frame past the share is not refused either way: with
`texthin=1` the two numbers say how often the next section's rule is what answers.

##### A frame past the budget (#517, `texthin=`, 2026-12-27)

The share was one way to a refused texture. A frame that draws more than the whole budget, or more than the consumer's part of
it, still had its last textures refused, and a refused texture is a loose one: what is uploaded over it later in the frame
shows.

*Seen in* Vita3K's tt route with `texcachemb=16 texlend=0`: the "Traverse Town" title at frames 4300-4544 has a brick texture in place of its
string of lamps, no lamps at its sides, and a sign's glow over it.

**`texthin=1`** (the default; `texcache.c` `thin_one`, host `KH1_HOST_TEXTHIN`; 0 refuses as before). The cache keeps a decoded texture's texels
to compare bytes with. The GPU has its own copy from the end of the frame that decoded it. So when every entry that holds texels is
drawn this frame and the next texture does not fit, the least recently drawn entry whose upload is behind it gives its texels and
raw words back (`free`) and stays an entry: its slot, its hash, stamp, version, signature and source key stand, and a lookup that
matches one of them binds the slot as before. What such an entry cannot do is compare bytes: the same bytes under a new stamp that
nothing else recognises are decoded and uploaded once more, into a new entry.

*Memory.* Nothing past the budget is kept and nothing new is allocated: the bookkeeping is about 11 KiB of static memory.
`texthin=2` alone allocates, once, 4 MiB to read textures into.

*With no memory left* (an allocation fails although the budget has room) older entries are dropped first, then this frame's
give theirs back in the same way, and only then is the texture refused.

*The consumer's slots* (`srctex=1`, 32): a texture it had no slot for was refused there, and read from pages the frame copy may
have left out (the lookup had been put, so the worker did not ask for them). The worker now counts the textures it puts in a
frame (`st_admit`) and answers those past the consumer's slots itself, from its own cache.

**What is still refused**, and read as the frame left GS memory:

| | on the default routes |
| --- | --- |
| a TEX0 with TW or TH over 10 (read as 1024 texels, `texclamp`) | tt 260, dcscene 848, di3scene 647, di 2,226 (once a frame each); none stored to after its lookup. 194, 599, 530 and 1,856 of them name a format the GS has not, so they have no texels to follow |
| a frame that decodes more than the budget in textures new to it | none |
| a frame that draws every slot of the worker's cache | none |
| no memory, with every other entry's texels given back | none |

Each is counted in the `texthin=` line, with those whose pages were stored to between the lookup and the frame's end (`stored
to after their lookup`): 0 there says the loose texture showed the lookup's bytes. A page, not the texels: it can count one whose
bytes did not change. `texthin=2` compares the texels too. It also hashes GS memory's texels at each lookup that an entry without
its texels answers against that entry's hash, and the hash of what the GPU's side was given for the slot.

*The refusal's reason.* `texrefuse=`'s line worked the reason out from the whole budget and all 256 slots, so a refusal at the
worker's share (`texlend=0`) or at its 224 slots (`srctex=1`) was reported as "no memory for the texels". The cache says it
itself now (`full_why`), and the `texthin=` line has the share's part of the budget's refusals.

`atfsafe=0` and `2` (not the default) read the entries' texels on the recording side while the worker runs, so no entry gives
its texels back there and `texthin` counts as 0 for them.

*Measured* (Vita3K, tt, the eight pictures held at 4300-4544, compared pixel by pixel with the default budget's):

| `texcachemb=` (with `texlend=0`) | `texthin=0` | `texthin=1` |
| --- | --- | --- |
| 16 | all 8 differ (287,148-539,368 pixels); 976 lookups refused, all at the worker's share; 969 refused textures besides the large ones, 427 stored to after their lookup | all 8 identical; none refused, 4 entries gave their texels back and answered 6,445 lookups |
| 8 | differs (4300 alone held: 450,708 pixels, by up to 253) | all 8 differ (79,004-407,228 pixels, by 33 of 255 at most): *Open*, below |

`texthin=2` at 16 MiB: 5,077 lookups compared with GS memory and with what the GPU was given, 0 differ. At 8 MiB with `srctexn=8`:
92,703 and 92,702 compared, 0 differ; 26 textures were still refused (frames that decode more than 8 MiB), 10 of them
stored to after their lookup and shown with other texels. The check
catches a build that gives back texels decoded in the same frame (52,160 of 93,956 differ from what the GPU was given) and one
whose entries without texels answer any stamp (7,124 of 10,536 differ from GS memory). With the budget at its default and every
allocation past 14 MiB failing, the 8 pictures are the same too.

*The consumer's slots*, with a test build that allows `srctexn=2` (seven pictures held at 3960-4320): 293 lookups found no slot. With
`texthin=0` they are refused and the pictures at 4260 and 4320 differ from the 32 slots' (463,216 and 470,204 pixels); with
`texthin=1` the worker's cache answers them and all 7 are identical. With 32 slots no route's frame has run out of them.

At the default budget no route gives any texels back (tt, dj, gummi, di3scene, di, dcscene: 0 entries, 0 refusals).

*Open:* at 8 MiB the town's roofs were black with `texthin=1`. The texels, palettes and lookups were right: `vitagl.c`
`tile_texture` keeps a tile copy's GL texture when the source slot's new texture has the same byte count, and a slot that held
256 x 256 P8 and then 512 x 256 P4 (64 KiB both) went on being sampled as P8. Any slot reused so shows it, whatever the budget;
with the size and format compared too, all 8 pictures at 8 MiB are the default budget's.

#### atfree on the lit object draws (#470, `atfobj=`, 2026-12-23)

`atfstat=1` counts what atfree would find for the native draws it did not ask about (Vita3K, `atfstat` lines). Area is in
screens over the whole route: clipped triangles, back faces left out, hidden ones counted, so an upper bound.

| skin | tt: asked | cannot fail | area asked / cannot fail | dj: asked | cannot fail | area asked / cannot fail |
| --- | --- | --- | --- | --- | --- | --- |
| 3 (lit) | 80,187 | 57,098 (71 %) | 603 / 531 | 57,457 | 31,395 (55 %) | 518 / 286 |
| 1 | 8,436 | 3,910 | 53 / 38 | 0 | | |
| 2 | 4,998 | 4,947 | 31 / 31 | 0 | | |
| 5 | 1,503 | 1,503 | 13 / 13 | 0 | | |
| 0 | 4,406 | 89 | 716 / 0 | 2,951 | 209 | 623 / 0 |

Every skin 1, 2, 3 and 5 draw that cannot fail is blended and writes depth, so the drop brings no hidden-surface removal
back; what it can save is the discard's own cost, which only the console shows. `atfobj` takes skin 3's. A lit draw's
vertex alpha is its colour block's ambient A.

**Only where it adds no program change** (attempt 2). Dropping every one of them (`atfobj=3`) raised `prog.binds` and
`pipe.sets` 3-18 % (tt frames 6000-6900: 20.7 to 24.4 `pipe.sets` a frame), because a draw without the test needs another
program than the draws beside it with it. `atfobj=1` therefore chooses when the frame is done and its order
final (`cmdbuf.c` `atf_obj_frame`): of every way to drop or keep, the ones with the fewest program and pipeline changes,
and of those the one that drops the most indices. The order never changes. In Vita3K, whole route:

| | tt | dj | di3scene | po7 |
| --- | --- | --- | --- | --- |
| lit draw commands that cannot fail | 56,826 | 29,699 | 12,061 | 81,607 |
| of them drawn with no discard | 8,188 (14 %) | 8,283 (28 %) | 3,788 (31 %) | 14,006 (17 %) |
| screens that cannot fail / with no discard | 528 / 185 (35 %) | 292 / 146 (50 %) | not measured | not measured |
| `pipe.sets` a frame, `atfobj=0` / `1` (benchmark frames) | 20.712 / 20.712 | 34.853 / 34.853 | 15.548 / 15.548 | 16.000 / 16.000 |

`prog.binds` is equal in the same way. The rest shares its pipeline with neighbours that can fail the test. The console's
numbers follow.

**Off by default since the console runs** (0.8.310, 2026-12-23, `gputime=1`, one run each, dj's `atfobj=1` twice). A
picture's times in ms; tt is the hw_routes pad on a Wonderland newest save (world 3 room 0, then room 9; #484):

| stretch | `atfobj` | GPU busy | 3D target | recording thread | pictures/s |
| --- | --- | --- | --- | --- | --- |
| tt, frames 4500-6000 | 0 | 18.61 | 7.47 | 19.42 | 30.65 |
| | 1 | 18.05 | 7.46 | 27.47 | 30.21 |
| | 3 | 18.19 | 7.43 | 27.34 | 30.30 |
| tt, frames 6000-7000 | 0 | 18.23 | 8.43 | 19.78 | 32.87 |
| | 1 | 17.11 | 7.96 | 26.37 | 33.12 |
| | 3 | 17.15 | 7.86 | 26.62 | 32.93 |
| dj, frames 3020-3390 (before the fights differ) | 0 | 15.82 | 6.27 | 13.56 | 29.22 |
| | 1 | 15.23-15.49 | 6.08-6.27 | 14.12-14.53 | 29.22-29.38 |
| | 3 | 15.14 | 5.95 | 14.22 | 29.21 |

So it saves at most about 1 ms of GPU time a picture and costs the recording thread up to 8 ms, with the same
pictures/s. In tt's last windows the worker was a frame ahead for 1,808-1,825 of 2,340 asked draws, so most of that work
is thrown away. `atfobj=1` and `3` stay as switches.

`atfobj=2` checks and changes nothing; with `atfstat=1` it only counts, without the guard below (reading every vertex
keeps the recording behind the worker, and the guard would refuse nine draws in ten). The screens above are from that.

For #480: a native lit command that had the test keeps its fragments' alpha range in `KH1Cmd.atlo` / `athi` (`atlo >
athi`: not known), the runs joined into it included. Both 0x80 is a draw whose alpha is 0x80 throughout. A lit draw with
no alpha test is not asked, so its range is not known.

**Which target** (#480's count, Vita3K, whole route): what `atfobj=1` drops is almost all in the other targets, not in the
3D one. In the 3D target every lit draw that cannot fail shares its pipeline with a neighbour that can.

| | tt | dj |
| --- | --- | --- |
| 3D target: commands that cannot fail / dropped | 48,902 / 0 | 21,810 / 52 |
| other targets: the same | 8,088 / 8,088 | 8,326 / 8,326 |
| screens of the 3D target: cannot fail / dropped | 343 / 0 | 146 / 0.3 |

So the 35 % and 50 % above are screens of the smaller targets, and `atfobj=1` can save next to nothing of the 3D pass.

#### Lit draws at alpha 0x80 drawn opaque (#480, counted, not built, 2026-12-23)

At a fragment alpha of 0x80 or more the shader writes alpha 1.0, so `ONE x source + (1 - source alpha) x target` is the
source: such a draw needs no blend. By the code the source and the written alpha stay the same; no picture was compared.
On tt every lit draw into the 3D target that cannot fail its test is one (alpha exactly 0x80, ALPHA 0x44, depth tested and
written), on dj 21,726 of 21,810. No lit draw is without an alpha test. But a blend change is a pipeline change, and with no more
program and pipeline changes than before **none** can be drawn opaque. What more changes would buy (`price`: the screens
one change must bring; frames with a lit draw into the 3D target: tt 2,116, dj 852):

| price | tt: changes | commands | screens | hides at most | dj: changes | commands | screens | hides at most |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| no change allowed | 202,727 | 0 | 0 | 0 | 92,688 | 0 | 0 | 0 |
| 0.02 | +1.8 % | 18,397 | 281 | 135 | +1.7 % | 5,647 | 89 | 50 |
| 0.005 | +4.4 % | 30,865 | 327 | 157 | +5.5 % | 13,155 | 125 | 77 |
| every one | +13.2 % | 48,902 | 343 | 165 | +19.7 % | 21,726 | 146 | 92 |

"Hides at most" is what hidden-surface removal could then skip, on a 64 x 36 grid: opaque pixels already drawn there
with no blended or discarding draw on them since, and the draws' own layers. Depth is not looked at (every draw as if in
front) and the pass starts as if opaque everywhere, so it is an upper bound. For every one it is 0.08 (tt) and 0.11 (dj)
of a screen a frame, about 3 % of the native draws' area. The order costs the rest: nearly always some blended draw comes
between the last opaque map draw and the lit ones, and wherever it covers them the pixels behind are already shaded.

Not built. It would be worth another look only if `atfobj=3` gained clearly on the
console, since it pays the same changes; it did not (#470 above).

The recorder reads the GS worker's cache entries, and the worker does not wait for it (`recframe=1`, #471): once a frame
op is put, the worker may refill an entry the recorder still names. `atfobj` therefore counts a read only when the
worker's frame count is the recorder's before and after it, and keeps the test otherwise. That is `atfsafe=0` only.

**`atfsafe=1` (#471, the default): no entry is read.** What atfree needs of an entry goes with the recording op that
uploads it: the set of values the texture's texels take (256 bits, `texcache.c` `kh1_texcache_alpha_set`) and the
palette's alpha bytes. The recorder keeps them by slot (`cmdbuf.c` `kh1_cmd_atf_tex` / `kh1_cmd_atf_pal`). The queue's
order is then the only order that matters: a slot refilled later changes nothing for a draw recorded before that op. No
draw keeps its test because the worker is ahead, for the map, the GS path and the lit draws alike. The worker pays one
pass over a texture's texels when it is decoded and 256 bytes when a palette is filled; most frames have neither.
`atfsafe=0` reads the entries as before (the map's and the GS path's with no guard); `atfsafe=2` compares one range in 8
with the entries and counts the ranges asked while the worker was a frame ahead. `tests/host/atfree_test.c` forces the
refill with the recording thread held.

### One-pixel specks where the map changes path (#483, 2026-12-24)

**Cause.** A cut P2 / P3 batch that the walk gives to the VU1 program (a vertex behind the eye) has its X / Y truncated
to 1/16 pixel by the program's FTOI4, and the GS path draws those integers. Its neighbour, drawn from natmap's room, is
transformed by the GPU and not truncated. The two sides of one shared edge then lie up to 1/16 pixel apart, and a pixel
centre between them is in neither triangle: what is behind the map shows through. New vertices of a clipped edge are not
the cause: in the traced frame each speck's edge joins two of the map's own vertices.

**Which picture is wrong.** Ours, when it mixes the two paths. In Vita3K, 100 Acre Wood (po7) frame 3318, `natvbjoin=0`:

| setting | map drawn by | the frame's 5 specks |
| --- | --- | --- |
| `natmap=0 natgrid=0 natp23=0 natp0=0 natp4=0` | the program only (every corner truncated, as on the PS2) | none |
| `natmapc5=1` (the default) | the room only (no corner truncated) | none |
| `natmapc5=2` | both | 5 |
| `natmap=0` alone | both (P2 / P3 natively, cut batches by the program) | the same 5: the picture is `natmapc5=2`'s, pixel for pixel |

The frames po7 3210 (6 specks with 2) and di3scene 4210 (6) go the same way: none of them in the program-only picture or
with 1.

The host's software picture (`KH1_HOST_SHOT`) cannot answer this: its GS model does not draw the 3D.

**One speck traced** (window pixel 374, 277; pixel 264, 195 of the 678 x 384 target, centre 264.5, 195.5), from a dump
of every corner handed to the GPU in that frame:

| side of the edge | its two corners on the target | the centre is |
| --- | --- | --- |
| the cut batch, GS path | (274.6250, 198.5625), (261.8125, 194.6875) | 0.0003 px outside |
| the neighbour, from the room | (274.6608, 198.5818), (261.8722, 194.6888) | 0.0108 px outside |

The first pair is the second truncated to 1/16. With both sides truncated the centre is 0.0003 px inside the
neighbour, with neither truncated 0.0108 px inside the cut batch. The frame's other four specks are the same case on
two more edges (one of them within the GPU's own 1/256 pixel rounding on the room's side).

**The default has none of these.** With `natmapc5=1` no cut batch was walked in the po7, tt and di3scene runs of #411
(`natmapc4=1: ... cut batches walked in them 0`), and the dumps of po7 3300 / 3318 / 3330 and tt 6460 hold no GS-path
triangle. The six places #411 counted against 1 there are not holes: po7's three are single steps of an outline, and
tt 6460's three are one faint dark line, about 15 target pixels long at the right edge, where a wall's foot passes just behind a ledge
(at most 20 of 255 levels). In Vita3K the line appears with the default setting and disappears in the program-only
picture and with `natmapc5=2`. The ledge's triangle crosses the screen's edge (one corner is at x = 25,973 on the 678-pixel target), and its exact
depth is only 0.000002 to 0.000014 nearer than the wall's there, so lost depth precision on a triangle drawn whole is the
likely cause; that is not proved.

**Traverse Town on Vita (#503, 2027-01-01).** The line did not reproduce on 0.8.328. Run
`tests/host/pads/tt_vita.txt` with `mc=ux0:data/kh1/mc-autopilot saveslot=1 goto=3,0,0 wide=1 skipscenes=1 cdasync=0 snd=0`
and compare `natmapc5=1` with `2`. Both runs must enter area 2 at frame 2836. Loading the newest save instead
reached area 5 on this card, so that run was excluded.

The console captured the request for frame 6460 at 6461. We also compared the four rendered pictures on each side.
Of the nine main targets (6453 to 6469, step 2), 6463 most closely matched the archived Vita3K hold at 6460
by mean absolute RGB difference after sampling the window at 678 × 384 pixel centres. The pose and wall edge
match. In that capture the two console modes differed at just six pixels in the right ledge region
(x 648–677, y 293–318), by at most one level per channel. Both gave RGB (36, 24, 21) at (667, 304)
and (40, 27, 26) at (672, 307). The maximum difference in that region across all nine pairs was three levels.
The emulator's depth precision remains a possible explanation. No renderer change is needed on this evidence.

Local captures and logs are under `runtime/hw-20270101/{bracket,matched,follow}/tt-{1,2}/`.
Use `shot=6453,2,4`, `shot=6460,1,1` and `shot=6463,2,4` respectively, with `frames=6570` for the four-picture
runs and `frames=6550` for the single picture. Compare the files ending in `-3.ppm`.

**No fix.** Drawing the cut batches from the room is the fix, and it is the default. Truncating the room's corners in the
vertex shader instead would cost a divide and two floors a vertex on the whole map. A speck can still appear by default
where a batch past the far plane, which C5 leaves to C4, also has a vertex behind the eye; none was seen.

`natmap_test`'s `crack_test` puts 4,000 made-up shared edges through both paths: 0 of 3.9 million pixel centres are in
neither triangle with both sides on one path, about 24,800 with a side on each. Nearly all of those holes have the program's
side on the left, because truncation moves an edge left and up. Not checked on the console.

### 3d. Counters (perfcount) for the emulated work

Phase 7's card asks for `vpk_perfcount` counters of the emulated work first. What `host/vita/perfcount.c:38-41`
registers today ([perfcount.md](perfcount.md)):

| exists | counts |
| --- | --- |
| `vu1.runs`, `vu1.native`, `vu1.kicks`, `vu1.interp` | VU1 runs (translated or native), native draws, XGKICKs, interpreter runs |
| `gs.stores`, `gs.store.qw` | IMAGE pieces stored into the GS memory model (StoreImage) |
| `tgt.uploads`, `clut.readbacks` | the GPU thread's uploads into targets and CLUT readbacks |
| `tex.uploads`, `tex.kib` | texture uploads and KiB converted (conversions from GS memory among them) |

Missing (each is already a running total for a watchdog line, so none adds a hot-path cost):

| counter (proposed name) | from | for |
| --- | --- | --- |
| `dma.v1.walked`, `dma.v1.native`, `dma.gif.sends` | `walk split` (sends by channel); natmapcall / raset / natobj taken counts | 3b: channel-1 sends still walked against those taken at the send |
| `vu1.paid`, `vu1.replayed` | `kh1_dma_ra_n[2]` (set-ups paid), `kh1_dma_bo_n[3]` / `[4]` (B pays, programs replayed) | 3a / 3b: VU runs that exist only to keep the model's state |
| `natobj.native`, `natobj.chain`, `natobj.built`, `natobj.resets` | `kh1_natobj_drawn` and the `[O4]` totals | 3a |
| `natfar.walked` | natfar's "key changed" | 3b |
| `gum.walked`, `gum.replayed` | gumcall's totals | 3b (Gummi) |
| `gs.blocks`, `gs.ppp`, `gs.loads`, `gs.load.kib`, `gs.cluts`, `gs.copies` | `gs blocks`, `w_ppp_ref`'s count, the image loads, `gs worker's CLUT loads`, `lzcopy` | 3c: the worker's ops by kind |
| `gs.snap.pages` | `gpu thread: N GS memory pages copied` | 3c: the frame copy |
| `gpu.gsreads` | `vitagl.c`'s `gs_read_block` / `gs_read_rect` blocks and the uploads into targets' blocks | 3c: what still reads GS memory |
| `vu0.translated` | the `vu0r=` line's calls of `ab0e0`, `b6910` and the three never seen | 3b |
| `vu1.p17`, `vu1.p19`, `vu1.p20` | `vu1.c`'s `tr_runs[]` by program | 3a: whether any route reaches them |

The IOP and SPU2 stay by design; an `iop.insns` counter is optional (a floor, not a target).

### 3e. GPU time by pass (#434, 2026-12-17)

**Why.** The owner's 0.8.303 play log (`runtime/hw-0.8.303/play-2158/kh1.log`) has two Destiny Islands stretches at
13-19 pictures/s with every CPU thread under ~40% of its window: the end of the Secret Place event (world 1 room 7,
`di08_n011.evm` from frame 26,634, slow from ~27,480 to the room change at 27,874) and the end of the storm night's
last event (room 8, `di09_n021.evm` from 37,474, slow from ~37,820 to Traverse Town at 38,748). In both, `gpu
waits ... at the frame's start` go from 0 to 1.1-1.7 s a window (one wait a picture, ~45-65 ms each; `framewait=0`:
every frame submitted with the frame before still drawing), while the 3D pass has 24-70 draws a scene and its
submission takes 2-25 ms. So the GPU chip takes ~50 ms a picture there. Room 8's play between the two events (frames
29,063-37,474) holds 27-30 pictures/s: the cost is the events' own drawing, not the room. The off-screen and slot
capture passes cannot carry it: window 329 (38,085) has them in 6 of its 39 frames and still waits 1,529 ms. Nothing
in the log names the pass.

**Vita3K cannot reach those frames.** `goto=1,7,18` (the card's day-one save, `di3_scene_vita.txt`'s load) puts Sora
in the Secret Place's tunnel. No event follows, because `di08_n011` needs the second day's end. `goto=1,8,20` plays
room 8's arrival event (`di09_n011`, frames 2,858-3,944 in Vita3K) and then starts the Darkside fight. `di09_n021`
comes only after the fight is won, and no pad script plays it. No card save holds either point. The owner said no
save-based route (2026-12-16), so the evidence has to come from the next console play log. Vita3K's timings are not
evidence anyway.

What Vita3K does show (#434's relinked build, `passinfo=1 gputime=1`; runs/issue-434-1/v3k-r7pi and v3k-r8pi):
every target's colour and every textured draw's texture is in CDRAM there, because the card's load starts from a
fresh heap. The passes are display 678 x 448 (one full-screen copy), 3D 678 x 384, slot capture 256 x 192 and
off-screen 256 x 256. The 3D pass has one near full-screen draw a scene that samples a target. The tunnel draws
~63 draws a 3D scene. The Darkside fight draws ~220 a scene (11,814 a window, 94% blended, half with a discard), and
on the console it held 27-30 pictures/s. So draw count is not the events' cost: whatever the events add has to show
in the console's lines.

**The opt-in lines** (both off by default; neither changes what is drawn):

- `gputime=1` (keys_debug.c; a 0.1 ms fence poll on its own thread, so a run with it is a little slower). The `gpu
  time` line splits the GPU's busy time by target kind from the scene fences vitaGL writes when a scene's fragments
  are stored. Since #434 each kind also gives its longest scene of the window (seen done alone: a poll that finds
  several scenes done splits the interval evenly, and those are left out) and that scene's draws: `3D target 1500 ms
  (52 scenes, the longest 61.3 ms, 24 draws)`.
- `passinfo=1` (keys_gpu.c, vitagl.c). The `passinfo=1: by pass` line and one line a pass:
  - the scenes and the target's size, and how many scenes had their colour in main memory rather than CDRAM;
  - the draws, split as drawn by the GPU's transform, blended, frame reads (the shader reads the target), with a
    discard (the GPU's hidden-surface removal cannot drop what they cover), sampling a target or its snapshot, and
    near full-screen (a screen-space box over 90% of the target);
  - the textured draws by where vitaGL put the texture: CDRAM, main memory, or not known;
  - the pixels the screen-space draws' boxes cover in a scene (cut to the scissor), all, blended, and textured from
    main memory.

  Draws by the GPU's transform (the native map, models and effects) have no screen box, so their fill is not counted.
- Always on: `kh1-vgl: target made in main memory, not CDRAM` (the first 16), when vitaGL's allocator puts a render
  target's colour in main memory. It falls back there when CDRAM has no free block big enough (`utils/gpu_utils.c`
  `gpu_alloc_mapped_aligned_for_gpu_inner`). The passinfo header line gives the running count.

**Candidates the lines decide between.** (1) A target, or the snapshot a DATE draw samples, made again in main memory
by an event's new size while CDRAM is in pieces (largest free block 110-450 KiB by then, #435): every scene drawn into
it writes main memory. (2) A large texture the event samples placed in main memory. Twice in the run, `bigpool` found
its 4 MiB block full, and one 4 MiB loose texture failed outright at frame 3,031. (3) A full-screen effect: few draws
covering the target many times, blended, or with a discard or a frame read. (4) Something outside the port's draws,
such as the shared depth buffer, which vitaGL grows on its own (`vglBindSharedDepthBuffer`). The first three show in
`passinfo` and the 3D or display pass's longest scene in `gpu time`. If (1) or (2), the fix is placement (the CDRAM
allocator or a reserve, #435). If (3), the fix is in the pass: vitagl.c draws it.

**For the owner's next play** through those events, add `passinfo=1` and `gputime=1`. `gpuprobe=` (natra-8,
keys_debug.c) can then cut a class of draws to measure its cost on the console.

### 3f. CDRAM in pieces (#435, 2026-12-17)

**Why.** The owner's 0.8.303 play log (`runtime/hw-0.8.303/play-2158/kh1.log`) failed to make a 1024 x 1024 loose
texture (4 MiB) at frame 3,031 with 4,260 KiB of CDRAM free (largest block 448 KiB) and at 22,666 with 8,728 KiB free
(largest 263 KiB in 618 blocks). vitaGL's heap (`utils/mem_utils.c`, `HAVE_CUSTOM_HEAP`) is first fit over a free
list that puts each freed block at its head: a small texture made after a large block was freed is cut from that
block, so the cache's long-lived small textures end up spread through every hole.

**Measured (Vita3K, `cdramprof=1`, this build; `runtime/autopilot/runs/issue-435-1/`).** `cdramprof=1` (opt-in,
`keys_gpu.c`) walks the CDRAM heap at each room change, 300 frames into a room and at a failed creation, puts each
used block to its owner and logs, per owner, its blocks, its KiB and the largest free block if its blocks were free;
the free blocks by size; and, since the start, each owner's creations by size and their lifetimes at the free.

- The port's fixed blocks (the 256 palettes of 1 KiB, the vertex rings, natvb) are 265 blocks and 8.5 MiB, made at
  the start; their alignment leaves ~280 free blocks under 4 KiB that never matter. vitaGL's own blocks grow from 16
  (16.3 MiB) to ~30 (18.6-19.1 MiB) over a route.
- tt route, 300 frames into the First District (frame 3,011, `texarena=0`): 6,413 KiB free, the largest 2,289 KiB;
  cache textures 158 blocks / 6.9 MiB, tile copies 42 / 2.7 MiB, loose 6 / 1.2 MiB, targets 8 / 4.3 MiB. The cache's
  blocks pin the heap most (the largest free block with them free: 3,392 KiB). Here the total is short, not only the
  pieces. Cache textures: 171 made, sizes 16-64 KiB mostly (62 up to 16 KiB, 94 up to 64 KiB, 13 up to 256 KiB),
  long-lived. Tile copies: 102 made (all 64 KiB), 60 freed within 150-1,000 frames: the churn.
- di route (the Dive) at its room change (frame ~7,200): `texarena=0` 11,969 KiB free in 435 blocks, the largest
  5,514 KiB.

**The switch: `texarena=N` (vitagl.c, keys_gpu.c; default 0 = vitaGL's heap as before).** The port's textures up to
256 KiB (cache slots, the consumer's, tile copies, loose) go into 1 MiB chunks taken from vitaGL's CDRAM heap as they
are wanted, N MiB of chunks at most. Each chunk is a buddy allocator (the textures are powers of two); a block is
taken from the fullest chunk that has one of the smallest fitting size; a freed block is reused once the scene
recorded at its free is done; an empty chunk goes back to vitaGL (one kept); at a room change the idle tile copies in
chunks are given back (made again at their next bind, the same texels). vitaGL's heap then holds few, large blocks.
A first form (one 16 MiB arena taken at the start) left vitaGL's heap 1.3 MiB free at di's room change while the
arena held 4.8 MiB, and was dropped.

| route, point | `texarena=0` free / largest (KiB) | `texarena=16` (chunks) free / largest + chunks used |
|---|---|---|
| di room change (~7,200) | 11,969 / 5,514 | 11,884 / 9,537 + 4,084 KiB in 5 chunks |
| tt room change (2,711) | 10,079 / 9,584 | 9,704 / 8,640 + 9,352 KiB in 10 chunks |
| tt 300 frames in (3,011) | 6,413 / 2,289 | 2,632 / 1,024 + 9,785 KiB in 14 chunks (4.5 MiB free in them, in pieces) |

No texture creation failed and no texture went to main memory in any of these runs, with either setting. The tt
pictures (holds at 2,500 / 4,500 / 6,500) are byte-identical with the switch on and off; the di route's are not
frame-deterministic in Vita3K (two runs with the same setting differ as much).

**The committed policy, and moving textures (#460, 2026-12-24).** The table above is the first policy (earliest chunk).
The committed one (fullest chunk, idle tile copies given back at a room change) was run on both routes, twice a side,
with the develop VPK of batch 118 by config lines alone (`runtime/autopilot/runs/issue-460-1/`); vitaGL's free CDRAM /
its largest free block, KiB:

| route, picture | `texarena=0` | `texarena=16` |
|---|---|---|
| tt room change (2,711) | 10,591 / 10,096 | 9,704 / 8,640 (9,352 used in 10 chunks) |
| tt 300 pictures in (3,011) | 7,173 / 3,137 | 3,400 / 1,311 (9,793 used in 13 chunks) |
| di room change (~7,206) | 12,877-13,101 / 7,773-7,789 | 12,140 / 10,049 (4,478 used in 5 chunks) |

So di gains and tt still strands memory (3.5 MiB free in pieces in its chunks). The pieces are not there at the room
change (the chunks are 91 % full): they come as the tile copies age in the pictures after it, and a move at the change
alone would find nothing to do on this route.

`texmove=N` (vitagl.c `ta_move`; default 0 = off, 64 the trial value; needs `texarena`) empties a sparse chunk
whenever the chunks' free space would hold a whole chunk and 512 KiB more: the emptiest chunk whose textures all fit in
the others' free blocks has them copied there, at most N KiB a frame but at least one texture, and goes back to vitaGL.
A texture the GPU may still read is safe: its old block is only read, then freed as a deleted texture's is (used again,
and its chunk given back, only when the last scene begun at the move is done); the new block has had the same wait; and
the move runs at a frame's start, before any of its draws, so later draws name the new block.

`cdramprof=N` with N over 1 also logs the heap every N pictures. With `cdramprof=100` on one build, same scene:

| | `texarena=0` | `texarena=16` | `texarena=16`, `texmove=64` |
|---|---|---|---|
| tt from 2,700 (23 points), free: least / mean | 4,844 / 7,266 | 2,696 / 4,728 | 3,720 / 6,420 |
| tt, the largest block: least / median | 640 / 960 | 1,024 / 1,024 | 3,583 / 3,583 |
| di from 1,500 (86 points), free: least / mean | 10,284 / 13,684 | 9,580 / 12,923 | 9,580 / 13,134 |
| di, the largest block: least / median | 7,789 / 8,063 | 8,192 / 9,537 | 7,617 / 10,561 |

The work, tt in 7,000 frames: 73 textures, 2,888 KiB, over 43 frames, the most 128 KiB in one (a single texture); di 0
to 6 textures. No creation failed and no texture went to main memory on any side. The tt window grabs at 8 frames are
the same in the three runs of this table; over all the runs frames 6,500 and 6,900 come in two variants, each seen with
the switch on and off.

**Status: both stay 0.** `texarena=16` alone loses on tt. With `texmove=64` the largest free block grows on both routes
(tt's from under 1 MiB to 3.5 MiB for most of the room), but vitaGL has less free in all (tt's mean 12 % lower, its
least 23 %; di's mean 4 %), no run had a failure for it to prevent, and the copy reads CDRAM with the CPU, whose cost
Vita3K cannot show. The console pair that decides: Destiny Islands rooms 2 and 3, `cdramprof=1`, `texarena=0` against
`texarena=16`, then `texarena=16 texmove=64`: failed creations, the largest free block, the `texmove=` line's most
microseconds in one frame, and the frame rate in the 600 frames after a room change.

**Always on (#435).** The watchdog's `port's GPU memory` line now gives the failed creations of the window and the
port's textures vitaGL placed in main memory (that window, and held now), and with `texarena` on, a `texarena=` line
(chunks, used, given back, the textures that found no chunk).

## 4. The root cause

What keeps the emulation is mostly the **data**, not the code. The models, maps and textures on the disc are in the
PS2's formats (VIF packets, PSMT4 / PSMT8 textures with CLUTs), and the game still builds packets from them. The pieces
that left the emulated path read the files directly and take the game's draw call: natmap (the map's room, 2026-11-15)
and natobj (renderer B's parts at the call, 2026-11-17 to 11-23). What remains is (a) the last of renderer B, (b) the
state the walk keeps for the few senders still walked, and (c) the GS worker, which every GIF packet, upload and
native op still passes through.

## Keeping this current

When a piece changes state (a switch on by default, a translated program given a native form, the worker retired),
update its row in section 1 and its inventory row in section 3 with the switch, its `file:line` and the console run
that measured it. Costs come from console runs only; the step order and the per-scene rates are in road-to-30.md.
