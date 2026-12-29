# What is still not native (2026-12-09, after v0.3, VPK 0.3.1)

This is the short answer to "what still goes through the PS2 path?". It lists every component, function and data path
of the port that still runs on a PS2 model (DMA/VIF walk, VU1 / VU0 model, GS register and memory model, IOP/SPU2)
rather than as native Vita code calling the GPU directly. The per-switch `file:line` details and the older cost
tables are in [emulation-map.md](emulation-map.md) (2026-11-24); the renderer A steps are in
[native-renderer-a.md](native-renderer-a.md). Update this file when a row changes.

Words: **native** = the Vita's own code calling vitaGL / the OS. **model** = the port keeps a PS2 component's state
and feeds it the game's packets. **fallback** = the model is kept only for exceptions (the owner's decision of
2026-11-23: the DMA+VIF1 walk and the VU1 model stay as the fallback; no "step 5").

## The frame today

```
game code (6,982 of 6,988 EE functions + 12 overlays, byte-matched C compiled for ARM)   NATIVE
 |- renderer B (characters, mdlgs): natobj draws parts from GPU meshes at the game's call  NATIVE (+ fallback)
 |- renderer A (map, natmap / natch / natfar / rasmall / rafar)                            NATIVE at the send (+ fallback)
 |- Gummi, effects P6-P8, menus                                                            WALKED (DMA/VIF + VU1 model)
 |- GIF (channel 2) packets: B textures, menus, 2D, PPP                                    WALKED -> GS worker
 |- GIF one-END sends (gspkt, any one END tag + data): taken before the walk (gspktrec=1)  NOT WALKED -> GS worker
 v
GS worker (core 1): GS registers + 4 MB GS memory model                                    MODEL (largest left)
 v
GPU thread (core 2): recorder -> vitaGL -> GPU                                             NATIVE, still reads GS memory
sound: LIBSSL.IRX translated + SPU2 model                                                 MODEL, stays by design
```

The game code itself is native. What keeps the emulation is the **data path**: the game still builds PS2 packets
(DMA chains, VIF codes, GIF packets, GS-format textures with CLUTs), and the GS worker still decodes most of them.

## 1. Stays emulated by design

| piece | where | note |
| --- | --- | --- |
| IOP sound driver (LIBSSL.IRX) | `host/port/iop.c` (translated to C at build time) | owner's decision 2026-11-24 |
| SPU2 | `host/port/spu2.c` (C / NEON) | same |
| SIF RPC | `kh1_iop_rpc` in `host/port/iop.c` | thin model |

## 2. The GS worker (the largest piece left)

`host/null/gsregs.c`, `gsmem.c`, `gsimage.c`, `pipes.c`, on core 1 (`gsworker=1`, `host/vita/main.c`). Every GIF
packet, image upload and native op still passes through the GS register model. Worker ops still doing PS2 work:

| op | what it still does | next native step |
| --- | --- | --- |
| `w_block`, `w_block_ref`, `w_qwords` | 2D, HUD, text, GS-path primitives decoded from GIF packets | record the builders' primitives directly |
| `w_nmap` | `natrec=1` (0.3.1): a material's groups go to the recorder with the registers and marks owed and settled once per op (gs-worker-ops.md "The map's ops straight to the recorder"); left: the draw record per payload (from the material), groups whose DIRECT goes the GS way (new materials; Deep Jungle's CLUT pages, below) | the draw list kept per material and frame; raclut for Deep Jungle's CLUTs |
| `w_native_dir`, `w_path1` | native payloads' GS side (PRIM, `gs_find` on registers the GIF senders wrote); PATH1 marks outside the map (order only) | needs the GIF senders recorded from their builders (step 3): their registers come from GIF A+D words |
| `w_ppp_ref` | PPP particles (GS side native since `pppnat=1`, still queued on the worker) | pppgpu runs straight to the recorder |
| `w_load_gen`, `w_load_big`, `w_objtex`, `w_qwords_p2ref` | image loads and texture slots stored into GS memory (natfar's inline IMAGEs too) | bind uploads to their EE source, no GS store unless read back |
| CLUT loads, texture lookups | `kh1_gsmem_clut`, texture cache keys (`clutsrc`, `texsrc` do part) | key by source only |
| texanim local copies | `lzcopy`, `cpfast` | GPU copies |
| `w_gpu_frame` frame copy | GS memory pages copied for the GPU thread | goes when the GPU thread stops reading GS memory (section 3) |

Retiring the worker (`gsworker=2` puts the ops on the game thread) is the next big step; it was not started.

## 3. The GPU thread's reads of GS memory

`host/vita/vitagl.c`: `gs_read_block` / `gs_read_rect` (loose textures), `pend_src` / `pend_write` (uploads into
targets written by the CPU; `pendkeep` / `pkmemo` keep most), `KH1_GXM_TEX_UPLOAD`, `KH1_GXM_PAL_READBACK`,
`KH1_GXM_TARGET_UPLOAD`. CLUT readbacks from GPU-drawn targets are now taken from the GPU's buffer for every target kind
(`rbgpu`, `rbgall`, 0.0.266), so no wait is left there; the frame copy itself is still made.

Known gap: draws that sample a render target ignore PSMT8 / CLUT indexing (the target is sampled as colour).

## 4. DMA + VIF1 walk and the VU1 model (kept as fallback)

`host/null/dmawalk.c` `kh1_dma_walk` and `host/port/vu1.c`. Senders still walked or paid through the model:

| sender | functions | state |
| --- | --- | --- |
| Gummi flight C0 / C1 / C3 | wm.x / gb.x chains, `nd_gum` | replayed from records (`gumcall`, `gumfast`), still feeds VIF1 / VU memory; the largest walked sender |
| ~~HUD VIF1~~ | `func_00242c08` (gauge.c), dmgnum.c | not a channel-1 sender (#472, docs/emulation-map.md): the HUD sends on channel 2 only |
| Effects P6-P8 | `nd_rest` (`vu1_draw_rest.h`) | drawn natively, data still unpacked into VU memory |
| ~~grideff~~ | `func_00106e18` | not a channel-1 sender (#472): it sends on channel 2 only |
| Renderer B refused parts | over 31 bones, mesh reserve full | go on their chain to the walk |
| Renderer B header / program | `func_0015f798`, `func_0015fc00` | owed (`bowe=2`, `bcall=1`), paid on the VU before a walked B chain; P13 programs still paid |
| Renderer B per-part VU state | `kh1_vu1_obj_draw`, `kh1_vu1_obj_x13` | TOPS swaps / slot loads replayed per packet |
| Renderer A far blocks whose key changed | natfar (`natmap.c`), `ra_send` | walked |
| Map P2 list (clipped cells) | grid P2 | still a chain (natch did P0 / P3 only) |
| Map chains' set-up | P0 / P3 set-up tags | read from the chain's head; natmap taken at the game's draw task since #318 (`natmapcall=3`) |
| Channel 2 (GIF) | B textures `func_0015ff78` / `func_0015f388` (`objtex`), menus `func_001f94f0` (items.c), PPP `func_001aa650` | walked as GIF onto the GS worker |
| Channel 2 (GIF), one-END sends | gspkt `func_00237018` and any other send of one END tag with its data | taken before the walk (`dmawalk.c` `gpk_take`, #321): the same GS worker ops, not counted in `dma.gif.sends`; `gspktrec=1` the default, `gspktrec=0` walked as before ([dma-vif-native.md](dma-vif-native.md#channel-2-the-one-end-sends-before-the-walk-321-2026-12-08-gspktrec1)) |

## 5. Renderer A (map and scenery): what is left

Done and on by default: natmap (P0/P2/P3 from the room), natmapcall / natmapop, natch (P0/P3 lists from the cell table,
no chains), natfar=2, raset=4, rasmall, rafar, nmat / nmap2, raclut, natjc*, atfree, atorder.

Left:
- the P2 list's chain and the set-up tags read from the chain head (section 4);
- `w_nmap`: `natrec=1` owes its registers and marks; the draw record per payload and the GS-way DIRECTs are left
  (section 2). Deep Jungle rooms 5:0 / 5:1 / 5:2 / 5:11 / 5:12 fail raclut's "CLUT pages" test on almost every group
  (0.0.265-0.0.266 logs: 5:11 15,246 fast against 406,932 failed), so there `w_nmap` still runs the GS way;
- natfar's hand-over through `kh1_vu1_far_draw` / `kh1_vu1_map23_draw`, and its DIRECTs + inline IMAGEs through GS
  memory (`p2ref`). Native far textures were measured and judged not worth it (~13 ms a window);
- `atorder=1`: on by default, the gxm frame-by-frame check in Deep Jungle was not finished.

## 6. Renderer B (characters): what is left

Native: natobj=2 with P18 / P11 / P15 / P10 / P13 (skinned), natobjpack, natobjvu, natobjf, natobjfd, rbtex, ikpf, mopf.
Left: parts over 31 bones, reserve refills, per-part VU state replay, P13's programs paid on the VU, header/program
owed-then-paid (section 4); B textures sent as GIF (section 4).

## 7. VU1 programs

| program | state |
| --- | --- |
| P0-P8, P10-P16, P18, Gummi C0 / C1 / C3 | native GPU draws (`nd_*`) |
| P19, P20 (object scripts: tz12 Stealth Sneak cloak, he03 / he07, pc05 / pc15) | native since 0.0.266 (`natp19=1`, `natp20=1`; the cloak's grabs joined by `grabjoin`; the grab's alpha read back by `tgtalpha`, by `cloakalpha` with `tgtalpha=0`) |
| P17 (renderer B: skinned, flat colour, full clipping) | **translated** VU1 microcode (`out/gen/vu1_tr.c`), never seen running on any route |
| Gummi C2 / C4 (P102, P104) | translated; dead code on the disc |
| set-up runs (MSCAL 0 of P0-P4) | C (`natsetup=1`) |

## 8. VU0 builders (`host/port/vu0r.c`)

| builder | state |
| --- | --- |
| `func_001b8198` (trails, sprites), `func_001b3870` (models) | native C; b3870 projected on the GPU |
| `func_001ab0e0` | translated with VU flag emulation (`vu0r_fast.c`); ~35 calls a window in Traverse Town |
| `func_001b6910`, `func_001ae010`, `func_001afac0`, `func_001b1ab8` | translated; 0 calls on the measured routes |
| VU0 macro mode (inline COP2) | C / NEON through `platform/vu.h` with a modelled register file `PlatVu0` |

## 9. Effects (PPP)

The GS side is native (`pppnat=1`). PPP still costs on the game thread in `func_00181b30` (the game's own C stepping
the effects: programs 68 %, texture reloads 25 %), and its packets are still queued as `w_ppp_ref` on the GS worker.
Details: [ppp-natively.md](ppp-natively.md) "What is left".

## 10. Other models

| piece | state |
| --- | --- |
| VBlank / INTC | model (vblank hook with `gametime`) |
| EE kernel threads, semaphores | native (`tasks.c`, `threads.c`) |
| CDVD, IPU / movies, memory card, pad, display | native |
| Sony SDK (`src/sdk`) | replaced by `host/port/sdk_host.c` |

## Order, if work resumes

1. GS worker: map / native ops straight to the recorder. `w_nmap`: done for raclut's materials (`natrec=1`);
   `w_native_dir` waits for step 3 (its state comes from GIF register writes).
2. Uploads bound to their EE source; then drop the frame copy once nothing on the GPU thread reads GS memory.
3. GIF senders (menus, gspkt, HUD) recorded from their builders.
4. Gummi batches from GPU meshes at their CALL.
5. P17 and `ab0e0` native forms only if a route reaches them.
