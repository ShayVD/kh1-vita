# vita-port-kit (vendored)

Since 2026-11-05 the port takes its game-free Vita code from vita-port-kit (github.com/ShayVD/vita-port-kit,
private, MIT): a copy of only the modules used, in `third_party/vita-port-kit/`, with `VENDORED` naming the kit
commit. Do not edit those files here: change the kit, then re-vendor from a kit checkout with
`tools/vendor.sh ../kh1-decomp` (it refreshes the paths `VENDORED` lists).

| Kit module | Replaces | Used by | How it is wired |
|---|---|---|---|
| `vita/runtime/ucontext` | host/vita/context.S, host/vita/include/ucontext.h | host/null/threads.c, host/port/tasks.c on the Vita and in `make vita-armcheck` | tools/vita/build.py: `-I.../ucontext/std` (the `<ucontext.h>` those files include) and the directory in both targets' platform dirs |
| `vita/runtime/costack` | host/port/costack.c | the coroutines' stacks on every port platform (host runner, ARM Linux, Vita) | tools/host/census.py `KIT_COSTACK` in `PLATFORM_DIRS` (a platform dir under third_party/ is built from there); include/platform/costack.h maps the kh1_ names |
| `vita/runtime/ring` | host/port/ring.c's ring (kh1_ring_init / alloc / frame) | host/port/cmdbuf.c's vertex and uniform rings on every port platform | tools/host/census.py `KIT_RING` in `PLATFORM_DIRS`, tools/vita/build.py's two targets, tests/selftest.sh and tools/host/drawpipes.py; include/platform/ring.h maps the kh1_ names (KH1_RING_FRAMES slots); the sizes and kh1_ring_vertex_bytes stay in host/port/ring.c |
| `vita/runtime/procparam` | host/vita/main.c's `_newlib_heap_size_user`, `sceUserMainThreadStackSize`, the main stack handed to costack | main.c (`VPK_PROCESS_PARAMS`, `vpk_main_stack_to_costack(MAIN_OWN)`) | tools/vita/build.py: the kit's runtime dirs in the Vita target (compiled like host/vita, with the SDK's short enums) |
| `vita/runtime/log` | main.c's log_out / log_write / funopen redirect / printf, vprintf, puts | main.c (`vpk_log_open`; `kh1_vita_log` forwards to `vpk_logv`); vpk_log_stdio.c supplies printf / vprintf / puts | as above |
| `vita/runtime/config` | main.c config()'s line reader | main.c (`config_key` keeps every key) | as above |
| `vita/runtime/clocks` | main.c's clock block | main.c | as above |
| `vita/runtime/watchdog` | main.c threads_line, kh1_vita_thread_note's table | main.c (the watchdog loop itself stays: its window is all game counters) | as above |
| `vita/runtime/discimage` | host/port/cd_image.c's reader (layout probe, 64-bit reads, ISO9660 lookup) | cd_image.c's kh1_cd_image_* on every port platform (straight reads, no windows); `kh1_lang_detect` after an open stays here | tools/host/census.py `KIT_DISC` in `PLATFORM_DIRS`, both tools/vita/build.py targets |
| `vita/runtime/audioout` | host/vita/audio.c's ring (ring / ring_head / ring_tail) and output thread (out_thread, the port and its volume) | audio.c: the mixer pushes into the plain ring (`rate_control 0`) while its level is under the lead; `vpk_audio_out` runs the output thread with `out_pulled` counting short buffers and waking the mixer | tools/vita/build.py: the kit's runtime dirs in the Vita target (the ARM Linux check has no sceAudio, as before) |
| `vita/tools/vpk_pack.py` | tools/vita/build.py's package() (vita-elf-create, make-fself, mksfoex with ATTRIBUTE2=12, pack-vpk, the plain LiveArea art) and its process-parameter check | tools/vita/build.py (`vpk_pack.check_procparams`, `vpk_pack.placeholder_livearea`, `vpk_pack.pack`) | imported from third_party/vita-port-kit/vita/tools; the work files (kh1.velf, eboot.bin, param.sfo, sce_sys/) stay in out/vita/ |
| `vita/runtime/touch` | host/vita/pad.c's rear-quarter loop and sampling start, host/vita/menu.c's tap() | pad.c: `vpk_touch_quarters` split at (960, 500) as L2 / R2 / L3 / R3; menu.c: `VpkTap` with 0.6 s, under 41 half-size pixels, a second finger allowed | tools/vita/build.py: the kit's runtime dirs in the Vita target (the ARM Linux check leaves pad.c and menu.c out, as before) |
| `vita/runtime/modmenu` | host/vita/menu.c save()'s line rewriting | menu.c's save(): `vpk_config_rewrite` in place with the `widescreen` alias; the file I/O (a temporary file, then a rename), the rows and the vita2d panel stay (rows with behaviour the kit's table has no field for) | tools/vita/build.py: the kit's runtime dirs in the Vita target (vpk_menu_panel.c links in unused) |
| `vita/tools` | tools/vita/hw_run.sh, hw_ftp.py (and adds hw_check.sh, hw_mock.py), get_vitasdk.sh | tools/vita/hw_run.sh, hw_check.sh, hw_ftp.py are wrappers with this game's settings in tools/vita/hw.game | the wrappers set HW_GAME |

The VPK's param.sfo values and file contents are the same as before the swap (vpk_pack.py `show` on both, same
ELF; only the zip's timestamps differ). The check now wants the two process parameters defined: a check of the names
alone took newlib's undefined weak `_newlib_heap_size_user` for the symbol.

Visible differences: the line when the stack pool runs out starts `vpk-costack:` (was `kh1-port:`); hardware runs
now take a lock in ~/.cache/vita-port-kit (one run at a time across games and clones), fetch any new crash dump into
the run's folder, and install the whole app with vitacompanion's promote when its sce_sys/ changed.

The PS2 build does not compile `host/` or `third_party/`; it is unaffected. Which kit modules come next and the
checks each swap needs: the kit's docs/roadmap.md ("kh1-decomp consuming the kit").

## Re-vendored 2026-11-16 (kit `92fbaf62`, was `4c46886`)

The same 14 paths, refreshed with the kit's `tools/vendor.sh`. What arrives:

- **`vita/tools`**: `hw_ftp.py` refuses (exit 3) while another live process holds the run lock, so a hand-run fetch
  can no longer touch the Vita during another session's run; `hw_check.sh` doesn't probe while the lock is held;
  `hw_run.sh --put-eboot`, `HW_KEEP_APP=1`, the build's SHA-1s in `hw-run.txt` / `hw-run.env`; new `psp2dmp.py`
  (crash-dump reader) and `livearea_png.py`. **This project's rule is that the owner installs every VPK**; at
  this kit commit `hw_run.sh` still uploaded `eboot.bin` on every run (the next re-vendor, below, fixes that).
- **`vita/runtime/log`**: the kit took this repo's in-place edit (`vpk_log_sink`, `vpk_log_write_now`, kh1-vita
  `24183b08`) unchanged and added an optional writer thread (`vpk_log_start_thread`, `vpk_log_flush`). This repo's
  `host/vita/log_async.c` keeps using the sink; moving to the kit's thread is a separate change, measured on the
  Vita.
- **`vita/runtime/watchdog`, `discimage`**: additions only (the kit's newer watchdog loop, sector sources and cue
  sheets); nothing this repo calls changed.

Not vendored: `vita/runtime/vcount` and `pacing`. `host/vita/main.c` already takes 16-bit differences of
`sceDisplayGetVcount` (`(short)(vc - vcount)`) on the timed path, so the counter's wrap (kit gotcha 13) does not
freeze it. The vendored `vita/runtime/test/run_host_tests.sh` names those two modules and so does not run here; the
kit's CI runs it.

Before the next re-vendor: the kit's `tools/vendor.sh --check .` must say "unedited" (a local edit is refused
unless `--force`).

## Re-vendored 2026-11-16 again (kit `ae8c3140`, was `92fbaf62`)

The same 14 paths; only `vita/tools` changed: **`HW_NO_INSTALL=1`**, which `tools/vita/hw.game` now sets. A run
installs nothing (no `eboot.bin` upload, no promote, no `--put-eboot`); it fetches the installed
`ux0:app/KHDC00001/eboot.bin` into the run's folder and goes ahead only when its SHA-1 is the `eboot.bin` inside
`VPK=` (the `build/VPK/` package the owner installed; default `out/vita/kh1-decomp.vpk`) or `HW_EBOOT_SHA1`, else
it stops with "NOT RUN". So `tools/vita/hw_run.sh` can be used here again, with the owner's yes for each run as
before: it still writes the run's `config.txt` (and pad script) to `ux0:data/kh1` and puts the owner's files back.

`vendor.sh --check` before this refresh reported the empty `vita/runtime/*/test/` directories a checkout leaves
behind as edits; the copy was otherwise the commit `VENDORED` named, so the refresh used `--force`. The kit's
check skips empty directories from its next commit on.

## Agents install builds (2026-11-16)

The owner lifted the AGENTS.md rule that only the owner installs VPKs. `tools/vita/hw.game` now sets
`HW_NO_INSTALL=0`, so a run uploads the VPK's `eboot.bin` again and `hw_run.sh --put-eboot` installs one and checks
the read-back. `HW_NO_INSTALL=1` in the environment still gives the check-only run described above.
