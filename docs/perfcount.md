# Per-frame work counters (perfcount)

Issue 168. The port autopilot (phase 8) compares runs by how much work a frame does, not by how long it takes:
Vita3K's timing is not evidence, but the work is the same in Vita3K and on the Vita. The Vita build links the kit's
`vpk_perfcount` (`third_party/vita-port-kit/vita/runtime/perfcount/`, vendored from the kit at `31295be`) and writes
one line to `kh1.log` every 300 game frames:

    vpk-perfcount: w FIRST LAST FRAMES draws=N verts=N scenes=N ...

`FIRST` and `LAST` are the window's game frames (`main.c`'s `frames`, the number the `frames=` stop and the
`kh1-vita: N frames: stop` line use). The kit's `vita/tools/perf_report.py` reads the lines:

    python3 $KIT/vita/tools/perf_report.py kh1.log --min-frame 4800 --max-frame 6000
    python3 $KIT/vita/tools/perf_report.py base/kh1.log new/kh1.log --min-frame 4800 --max-frame 6000

The first prints each counter's per-frame mean over the windows wholly inside the range, the second compares two runs
(a counter more than 2% higher is worse; every counter counts work, so lower is better). For the `di` benchmark route
(`distart=1`, `frames=6000`) the windows 4801-5100 ... 5701-6000 fall inside 4800-6000.

## Switches

- `perfcount=1` (the default) in `config.txt`: the lines are written. `perfcount=0`: none (the counters are not
  registered and the per-frame sample returns at once).
- The window is 300 frames; the line's prefix is the kit's default, `vpk-perfcount`.

## How it counts

`host/vita/perfcount.c` adds nothing to a hot path. Each counter is a running total the port already keeps for its
watchdog lines (an increment where the work happens, on whichever thread does it). Once a game frame, on the game
thread (`main.c` `vblank_tick`, once `frames` has moved on), the change of each total since the last frame goes to
`vpk_pc_add`, then `vpk_pc_frame(frames)` ends the frame. The totals are 32-bit words other threads write; a read sees
a whole value and a count made while the sample runs lands in the next frame, so a window's sum is exact over a run
and a frame's share can move by one frame at the edges (the GPU thread submits a frame's commands after the game thread
has started the next one).

- `main.c` `main`: `kh1_vita_perfcount_start()` after `config.txt` is read and before the worker threads start:
  the counters are registered and the totals so far are the baseline (the boot's work before frame 1 lands in frame 1).
- `main.c` `vblank_tick`: `kh1_vita_perfcount_frame(frames)` once a game frame.
- `main.c` `kh1_host_vblank`: `kh1_vita_perfcount_flush()` before the `frames: stop` line (the last window when
  `frames=` is not a multiple of 300).
- `main.c` `put_frame` (#310): after the frame's op on the GS queue, a mark op (`w_pc_mark`) when
  `kh1_vita_perfcount_gs_put()` says so; on the GS worker it calls `kh1_vita_perfcount_gs_mark(frame)`. Before the stop's
  flush, `kh1_gsq_sync()` so the last frames' marks are passed. The watchdog's `[O4]` line calls
  `kh1_vita_perfcount_natobj_window()` before it zeroes `kh1_natobj_drawn`.

## The counters

The names are stable across builds so runs compare; a new counter goes at the end of the list (`perfcount.c` `names`).
"Pass" sums are over `vitagl.c`'s `kh1_vita_pc[9][PC_N]` rows (the scene kinds plus row 8, outside any scene), whose
columns are named in `host/vita/vgl_pc.h`.

| Counter | What one unit is | Where it is counted |
| --- | --- | --- |
| `draws` | a GL draw call (native, ring or line/point draws) | `vitagl.c` the `KH1_GXM_DRAW` case, `PC(PC_DRAWS)`, GPU thread |
| `verts` | a vertex those draws drew | `vitagl.c` the same place, `kh1_vita_pc[..][PC_VERTS] += c->nv` |
| `scenes` | a GXM scene begun | `vitagl.c` `KH1_GXM_BEGIN_SCENE`, `PC(PC_SCENES)` |
| `vtx.kib` | a KiB of the frame's vertex ring copied to GPU memory (vertex upload) | `vitagl.c` the frame's ring `memcpy`, `kh1_vita_vcopy_kib` |
| `attr.sets` | a vertex attribute (pointer) set | `vitagl.c` the attribute setup, `PC(PC_ATTR_SET)` |
| `uni.uploads` | a draw that uploads its uniforms | `vitagl.c` the draw's `uni_dirty` branch, `PC(PC_UNI_UP)` |
| `tex.uploads` | a texture upload operation | `vitagl.c` the command loop, `kh1_vita_op_n[KH1_GXM_TEX_UPLOAD]` |
| `tex.kib` | a KiB of texels converted into GPU textures | `vitagl.c` the texture conversion, `kh1_vita_tex_kib` |
| `prog.binds` | a shader program bound (`glUseProgram` on a change) | `vitagl.c` the draw's program switch, `PC(PC_PROG)` |
| `pipe.sets` | a pipeline (blend / depth) state set | `vitagl.c` the draw's `pipeline()` call, `PC(PC_PIPE)` |
| `tgt.uploads` | an upload into a render target (a GS store into a drawn buffer) | `vitagl.c` `KH1_GXM_TARGET_UPLOAD`, `PC(PC_TU)` |
| `clut.readbacks` | a CLUT read back from a render target (a GS readback) | `vitagl.c` `KH1_GXM_PAL_READBACK`, `PC(PC_RB)` |
| `gs.stores` | an IMAGE piece stored into the GS memory model | `host/null/dmawalk.c` the image store, `kh1_dma_img_n` |
| `gs.store.qw` | a quadword of those pieces | `host/null/dmawalk.c` the same place, `kh1_dma_img_qw` |
| `vu1.runs` | a VU1 program run (a kick of a translated or native program) | `host/port/vu1.c` `tr_runs[]`, summed through `kh1_vu1_prog_stats` |
| `vu1.native` | a VU1 run the native renderer drew instead of running (most are in `vu1.runs` too) | `host/port/vu1.c` `kh1_vu1_drawn` |
| `cd.reads` | a disc read | `main.c` the disc reader, `kh1_host_cd_reads` |
| `cd.sectors` | a 2 KiB sector of those reads | `main.c` the same place, `kh1_host_cd_sectors` |
| `vu1.kicks` | a VU1 XGKICK (GIF packets handed on from VU1 memory; any program: interpreted, translated or native) | `host/port/vu1.c` `kick()`, `kh1_vu1_kicks_total` |
| `vu1.interp` | a VU1 run on the interpreter (no translated program, an entry with no C, or the rest of a run that lost its way) | `host/port/vu1.c` `interp()`, `kh1_vu1_interp_total` |
| `ppp.steps` | an effect (PPP) step: one run of an effect's programs (`func_00183840`), once for every 2 vblanks of game time | `host/ovr/pppstep.c` `func_00183840`, `kh1_ppp_steps_total` |
| `ppp.effects` | a live effect stepped, once a pass of the stepper (`func_00181738`) however many steps it took | `host/ovr/pppstep.c` the same place, `kh1_ppp_effects_total` |
| `ppp.parts` | a particle in a stepped effect's slots after the step (the particles `func_00182ec0` ran its frame functions over) | `host/ovr/pppstep.c` the same place, `kh1_ppp_parts_total` |
| `ppp.ffwd` | an effect fast-forwarded in a cutscene's skip run (`pppffwd=1`): stepped once in a pass of the stepper, its later steps left out; once a pass | `host/ovr/pppstep.c` `func_00183840`, `kh1_ppp_ffwd_total` |
| `ppp.ffwd.steps` | an effect step left out by that fast-forward (about 63 for each `ppp.ffwd`) | `host/ovr/pppstep.c` the same place, `kh1_ppp_ffwd_steps` |
| `gpu.gsreads` | a GS memory block the GPU thread read (loose textures, uploads into targets) | `vitagl.c`, `kh1_vita_gsreads` (#328) |
| `dma.v1.walked` | a VIF1 send walked tag by tag (`kh1_dma_walk`'s VIF1 sends less the ones taken at the send and the `skipmap=` / `skipobj=` cuts) | `host/null/dmawalk.c` `kh1_dma_ch_sends[1]`, less `dma.v1.native`, `kh1_dma_skip_n` |
| `dma.v1.native` | a VIF1 send taken at its send without the walk: renderer B's header / program owed or handed over (bowe, natbsend, bcall), renderer A's set-up (raset), a shadow END block (natp1call), a map chain (natmapcall) | `dmawalk.c` `kh1_dma_bo_n[0]` + `[1]`, `kh1_dma_bs_n[0]` + `[1]`, `kh1_dma_ra_n[0]` + `[5]`, `kh1_dma_nmc_n[0]` |
| `dma.gif.sends` | a GIF (channel 2) send walked | `dmawalk.c` `kh1_dma_ch_sends[2]` |
| `vu1.paid` | an owed set-up run on the VU only to keep the model's state (renderer A's set-ups, renderer B's pays) | `dmawalk.c` `kh1_dma_ra_n[2]` + `kh1_dma_bo_n[3]` |
| `vu1.replayed` | of renderer B's pays, a program replayed on the VU | `dmawalk.c` `kh1_dma_bo_n[4]` |
| `natobj.native` | a renderer B part drawn natively (natobj=2, P13 included) | `host/port/natobj.c` `kh1_natobj_drawn.drawn` (+ the watchdog's windows) |
| `natobj.chain` | a part sent as before (every `[O4]` "sent as before" reason) | `natobj.c` `kh1_natobj_drawn.no[0..7]` |
| `natobj.built` | a mesh built | `natobj.c` `kh1_natobj_drawn.built` |
| `natobj.resets` | a reset of the mesh reserve | `natobj.c` `kh1_natobj_drawn.resets` |
| `natfar.walked` | a renderer A far block walked (not ready, refused, key changed, room pending, across a plane) | `host/port/natmap.c` `kh1_natfar_stats` |
| `gum.walked` | a Gummi batch's CALLed chain walked by gumcall (recorded, recorded again or not recordable); 0 with `gumcall=0` | `dmawalk.c` `kh1_dma_gc_n[1]` + `[2]` |
| `gs.blocks` | a GIF block on the GS worker (`w_block`, `w_block_ref`, `w_ppp`'s), W | `dmawalk.c` `kh1_dma_blk_n` |
| `gs.ppp` | a PPP batch put on the GS worker (by reference, or copied when its segment was busy); 0 with `pppref=0` | `host/port/ppp.c` `kh1_ppp_ref_batches` + `kh1_ppp_ref_busy` |
| `gs.loads` | an image load (LoadImage), large or small | `host/null/gsimage.c` `kh1_gs_loads` + `kh1_gs_small_n[]` |
| `gs.load.kib` | a KiB of those loads (the remainder carried) | `gsimage.c` `kh1_gs_load_bytes` + `kh1_gs_small_bytes[]` |
| `gs.cluts` | a CLUT load on the GS worker (repeats left out by `clutskip` included), W | `host/null/pipes.c` `kh1_pipes_clut_n` |
| `gs.copies` | a local-to-local copy in GS memory (texanim's), W | `host/null/gsmem.c` `kh1_gsmem_cp_n` |
| `gs.snap.pages` | a GS memory page copied by the frame copy, W | `gsmem.c` `kh1_gsmem_snap_pages` |
| `vu0.translated` | a VU0 builder call that ran the translation (on in `vu0r=`, not native C in `vu0rnat=`) | `host/port/vu0r.c` `kh1_vu0r_calls[]` by the masks at each frame |
| `vu1.p17`, `vu1.p19`, `vu1.p20` | a run of VU1 program 17, 19 or 20 (no native draw yet: `vu1.c` has no `nd_*` case) | `host/port/vu1.c` `tr_runs[]` by program number |

Issue 173 added `vu1.kicks` and `vu1.interp`. The watchdog's VU1 line reads `vu1.c`'s stats struct, which
`kh1_vu1_stats` resets on each read; the two counters read separate running totals (`kh1_vu1_kicks_total`,
`kh1_vu1_interp_total`) incremented next to that struct's `kicks` and `in_runs`, so the watchdog's numbers do not
change. A run the interpreter finishes after a translated program lost its way is in both `vu1.runs` and `vu1.interp`.

Issue 187 added the three `ppp.*` counters, for stalls in the effect system: #180's Destiny Islands room 3 skip run
stepped every live effect 64 times a game step (a skip-run step is 128 vblanks of game time,
`docs/di-room3-game-stall.md`), which shows here as `ppp.steps` about 64 times `ppp.effects` a frame where a normal
room has about one step per effect. The PPP code is the game's C (`src/ppp/`, the `decomp` submodule), so the counts
come from two entries of the port override table (`host/ovr/overrides.tsv`, no `neon=` bit: always on in the Vita and
ARM Linux builds): `func_00181738` (the stepper's pass over the 256 effect slots, once a game step) and
`func_00183840` (one effect's step). Each runs the game's own C (`kh1c_<name>`) and adds to running totals in
`host/port/ppp.c` with plain increments; an effect counts once a pass (the step override compares it with the
previous effect stepped, which the pass override clears). `ppp.parts` sums the effect's slots' particle counts (a
loop over its slots, a few per effect) and includes particles `func_00182ec0` skips (their `+0x9c` byte set). The x86
host build has no override table: its totals stay 0, and only the Vita writes the lines.

Issue 199 added `ppp.ffwd` and `ppp.ffwd.steps`, #186's skip-run fast-forward (`config.txt pppffwd=`, 1 the default;
`docs/di-room3-game-stall.md`): in a skip run's pass of the stepper each live effect is stepped once and its later
steps are left out. The two totals in `host/port/ppp.c` were on the watchdog's line and the host summary only; here
they show on the `di3skip` route as `ppp.ffwd` near `ppp.effects` and `ppp.steps` about one per effect in the skip
run's frames, where `pppffwd=0` has both new counters at 0 and `ppp.steps` about 64 times `ppp.effects`. Outside skip
runs both stay 0. Like the other `ppp.*` counters they come from the override table, so the x86 host's stay 0.

Issue 310 added the 22 counters after `gpu.gsreads`, phase 7's counters of the work still emulated
(`docs/emulation-map.md` section 3 (d)); `gum.replayed` from that list was left out (the issue's list has only
`gum.walked`). Each reads running totals the watchdog's lines already keep, so nothing is added to a hot path; the
watchdog's own numbers do not change.

- **The GS worker's counters (W in the table) are counted in the frame that submitted the work**
  (`packs/ps2/docs/ps2-ports.md` section 1). `put_frame` puts a mark after the frame's op on the GS queue; the worker
  reaching it has done the frame's ops and its frame copy, and snapshots its totals with the frame's number. Each game
  frame's change of the other counters is kept in `perfcount.c` until the frame's mark is passed, then the frame goes to
  `vpk_pc_frame` with the worker's change up to its mark (a frame of several vblanks has its mark on the last; the
  others count no worker work). The lines come a frame or two after their last frame; their numbers do not move. A
  frame waits at most 32 frames (then the worker's totals as they are, `kh1_vita_perfcount_forced`), and the stop syncs
  the GS queue first. Without a GS queue, or with the walker (`dmaasync=`), there are no marks and every frame is
  counted at once, as before #310. The counters registered before #310 are sampled at the frame as they always were
  (`gs.stores` and `gs.store.qw` are the worker's too, but stay as they were so the baseline compares).
- `natobj.*`: `kh1_natobj_drawn` is zeroed by the watchdog's `[O4]` line each window; the line first adds its numbers
  to bases in `perfcount.c`, so base + the struct is a running total. A total read lower than the last (a read
  between the add and the zeroing, or between two threads' counts) counts nothing until the total passes it again: a
  run's sums stay exact.
- `dma.v1.walked` + `dma.v1.native` is every VIF1 send; the native ones are the sends taken at the send. Renderer B's
  parts natobj draws send no packet at all: they are in `natobj.native`, not in the `dma.v1.*` counters.
- The old paths are one config line away and show here: `raset=0`, `natp1call=0`, `natmapcall=0`, `bowe=0`,
  `natbsend=0` move sends from `dma.v1.native` to `dma.v1.walked`; `vu0rnat=0` moves every builder into
  `vu0.translated`.

The kit's table held 32 counters (`VPK_PC_MAX`); the 48 need its 64 (`third_party/vita-port-kit/.../vpk_perfcount.h`,
to change in the kit and re-vendor).

### Which counters depend on timing

The game thread's counters (the walk runs there with `dmaasync=0`, the default) count the game's own work, the same
in two runs of one route: `dma.*`, `vu1.paid`, `vu1.replayed`, `natfar.walked`, `gum.walked`, `gs.ppp`, `gs.loads`,
`gs.load.kib`, `vu0.translated`, `vu1.p17` / `p19` / `p20`. The W counters are by their marks. Expected to move
between runs: `natobj.resets` and the "reserve full" part of `natobj.chain` / `natobj.built` (the reserve's refills
wait on the GPU: `natobj.c` `no_res_ready`), and any W counter in a window where a frame was forced
(`kh1_vita_perfcount_forced`). `gpu.gsreads` is counted on the GPU thread when it reads, as the GL counters are.

## Tests

`make test` (`tests/port_selftest.sh`): the kit's `perfcount_test` and its mutant (totals kept after a line, must
fail), then `perfcount.c` on stand-ins for the port's totals: three windows (300, 300 and the flush's 50 frames) of
each total's change, every pass row summed, the totals before the start left out, and `perfcount=0` writing nothing.
#310: the 48 counters, natobj's struct zeroed between windows, and the GS worker's totals moved a frame late with the
marks (`lag`), which must give the same lines, while the same lateness without marks (`lagnomark`) must not.

The kit's `vpk_perfcount.c` is C99; `tools/vita/build.py` compiles that directory with `-std=gnu99` (the port's own
files and the other kit modules stay gnu89).
