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

## Tests

`make test` (`tests/port_selftest.sh`): the kit's `perfcount_test` and its mutant (totals kept after a line, must
fail), then `perfcount.c` on stand-ins for the port's totals: three windows (300, 300 and the flush's 50 frames) of
each total's change, every pass row summed, the totals before the start left out, and `perfcount=0` writing nothing.

The kit's `vpk_perfcount.c` is C99; `tools/vita/build.py` compiles that directory with `-std=gnu99` (the port's own
files and the other kit modules stay gnu89).
