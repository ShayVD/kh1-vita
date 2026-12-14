# Native code: audit and evidence-based plan (2026-12-13)

Read-only audit of the port at `eaaf2279` (main, v0.4.0 plus PRs #391/#392) with the owner's uncommitted work
in the tree (`scenetime.c`, `hudicons.c`, `vitagl.c`, `pad.c` and others, not read for costs). Nothing was built
or run. The starting point was [native-status.md](native-status.md) (v0.3, VPK 0.3.1). Every row below was checked
against the code. Costs come from the docs named in each row, or from the two Vita logs in `logs/0.4.3/`.

**The rule for a plan item.** Section 3 lists a change only when another port demonstrably does that thing better
than our code does today, shown by a linked primary source (code or a measurement). Ideas without such proof are in
section 4.

## 0. What the 0.4.3 logs say (the newest console figures)

`logs/0.4.3/kh1.log` and `kh1.log.1` are both from world 8 (rooms 8:0, 8:1, 8:2, 8:5, 8:7 and 8:18), not Destiny
Islands. Each figure is the mean over that room's 2 s watchdog windows with more than 40 pictures. They were worked out for
this document from the `watchdog`, `split:` and `threads:` lines.

| room (log) | windows | pictures / 2 s | game thread | GS worker | GPU thread | game's own code (`split:` "the rest") | game waited for GS worker |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 8:0 (.1) | 79 | 59.0 | 1,284 | 763 | 1,189 | 1,204 | 133 |
| 8:0 | 73 | 61.2 | 1,320 | 732 | 1,073 | 1,256 | 70 |
| 8:1 (.1) | 68 | 58.8 | 1,139 | 853 | 1,227 | 1,117 | 107 |
| 8:2 | 58 | 56.8 | 914 | 865 | 1,329 | 957 | 256 |
| 8:5 (.1) | 68 | 62.4 | 1,048 | 857 | 1,291 | 1,063 | 173 |
| 8:18 (.1) | 28 | 60.6 | 781 | 1,266 | 1,489 | 735 | 542 |
| 8:7 | 8 | 65.5 | 476 | **1,521** | 1,058 | 357 | **1,147** |

What this says:

- The rooms run at about 30 pictures a second. Where they fall short, it comes from two sources: the game's own
  (native) C, at 1.0-1.25 s a window, and in 8:7 / 8:18 the GS worker, which the game waits on for up to 1.1 s a window.
- On the GPU thread, recording takes about 415 ms a window and the submit 200-230 ms (`rec/submit` lines around
  `kh1.log:34500-35100`).
- The clocks are already at their maximum: `clocks: ARM 444 MHz (was 333), bus 222, GPU 222, GPU crossbar 166`.
- In 0.4.3, `texoom=1` reports 0 failed allocations in both logs, even when CDRAM was fragmented ("1472 KiB free in
  685 blocks, the largest 63 KiB", `kh1.log.1:45567`).
- Destiny Islands' heavy beach stretch is about 28.5 pictures a second ([releases/v0.4.md](releases/v0.4.md)
  "Performance").

## 1. Inventory

### What changed since native-status.md (v0.3)

The doc is accurate in structure. v0.4.0 (`20a7840c`) moved natrec-1..8 to on by default:

- `kh1_dma_natrec = 1` (`host/null/dmawalk.c:1673`);
- `kh1_gsmem_sigany = 1` (`gsmem.c:3738`);
- `kh1_gsmem_snapage = 1` (`gsmem.c:3863`);
- `srcany`, `smlsrc` and `snapver` are on too.

The frame copy is down from about 500 pages to about 190 a frame. `ldsrc` stays off (`kh1_gs_ldsrc = 0`,
`gsimage.c:99`): with it on, Destiny Islands falls to about 26 fps (v0.4.md). The GS worker is still on core 1 by
default (`use_gsworker = 1`, `host/vita/main.c:281`). `recthread = 0` (`main.c:270`): recording and submit run in
series on core 2. `overrides.tsv` holds 35 game functions with a hand-written form (the uncommitted tree adds to
it).

### (a) Emulated today and worth making native

| subsystem | code | cost (source) | why it is worth it |
| --- | --- | --- | --- |
| GS worker: GIF blocks from the GIF senders (2D, HUD, menus, gspkt) | `w_block` / `w_block_ref` / `w_qwords` in `host/null/pipes.c`, `gsregs.c`; senders `func_00237018` (gspkt), `func_001f94f0` (menus), HUD `func_00242c08` | 130-418 ms a window (emulation-map.md 1a, 0.8.282); worker total 732-1,521 ms in 0.4.3 | the worker is the only thread the game still waits on for long (8:7: 1,147 ms a window) |
| GS worker: `w_native_dir`, `w_path1` | `gsregs.c`, `pipes.c` | part of 1b, 105-373 ms (0.8.282) | their state still comes from GIF A+D register writes (native-status step 3) |
| `w_nmap` the GS way in Deep Jungle | `gsregs_nmap.h`, raclut in `dmawalk.c` (`kh1_dma_raclut = 1`) | 5:11: 15,246 fast against 406,932 failed groups (0.0.265-266 logs) | raclut's "CLUT pages" test fails on almost every group there |
| Image loads and texture slots stored into GS memory | `w_load_gen`, `w_load_big`, `w_objtex`, `w_qwords_p2ref`; `gsimage.c` | 83-140 ms (1d, 0.8.282) | `ldsrc` failed for the shadow captures' palette slots, so the large uploads still go through GS memory |
| Gummi flight C0/C1/C3 | `dmawalk.c` `kh1_dma_gumcall = 3`, `kh1_dma_gumfast = 24` | 0.8.261: walks 1,597 of the game's 1,909 ms, 20.2 pictures/s; **not measured since gumcall/gumfast** | the largest walked sender left; see item 3 |
| Renderer B per-part VU state and header owed then paid | `kh1_vu1_obj_draw`, `kh1_vu1_obj_x13` (`host/port/vu1.c`); `func_0015f798`, `func_0015fc00` (`bowe=2`) | not separated on the console | small, but it keeps the VU model alive on every B chain |

### (b) Emulated or modelled and fine to leave that way

| subsystem | code | cost | why it stays |
| --- | --- | --- | --- |
| IOP sound driver (translated LIBSSL.IRX) and SPU2 | `host/port/iop.c`, `spu2.c` | ticks 91-110, mix 185-263, out 43-44 ms a window, on cores 0-2 (0.4.3 `threads:`) | owner's decision (2026-11-24). Gitaroo Man native also keeps an IOP emulator and SPU2 (`external/PS2Recomp/ps2xRuntime (... IOP emulator, ... SPU2 ...)`, [README](https://github.com/erinxocon/gitaroo-man-native)) |
| DMA + VIF1 walk and VU1 model as the fallback | `host/null/dmawalk.c` `kh1_dma_walk`, `host/port/vu1.c` | VU programs 5-31 ms a window (0.8.282) | owner's decision (no step 5) |
| Translated VU1 P17, Gummi C2/C4, VU0 `b6910`/`ae010`/`afac0`/`b1ab8` | `out/gen/vu1_tr.c`, `host/port/vu0r*.c` | 0 runs on every measured route | dead on the routes |
| VU0 `ab0e0` with VU flag emulation | `vu0r_fast.c` (`kh1_vu0r_fast = 1`) | ~35 calls a window (Traverse Town), time not measured | too rare to matter |
| VU0 macro mode | `platform/vu.h`, `PlatVu0` (C/NEON) | inline in game code | already native C |
| Texanim local copies | `lzcopy`, `cpfast` | 0-2 ms a window (emulation-map.md 1g) | too cheap to move |
| CLUT loads with source memo | `kh1_gsmem_clut` (`gsmem.c:3221`), `clutsrc` / `cluthash` / `clut_done` skips (`gsmem.c:2869-3160`) | 35-76 ms a window (0.8.282) | already skips repeated loads, as PCSX2's `GSClut::WriteTest` does |
| Texture cache keyed by layout + page stamp, texel hash on a miss | `host/port/texcache.c` (`kh1_texcache_capacity = 256`, indexed) | lookups 76-135 ms (0.8.282) | same design as PCSX2's hash cache; no faster design found for this hardware |
| VBlank / INTC, SIF RPC | `tasks.c`, `kh1_iop_rpc` | thin models | cheap |
| The 2D / debug GIF path, if the GS worker can absorb it | `w_block` | see (a) | OpenGOAL keeps a GIF decoder ("DirectRenderer") for its sky, HUD, fonts, screen filter and debug buckets ([DirectRenderer.h](https://github.com/open-goal/jak-project/blob/master/game/graphics/opengl_renderer/DirectRenderer.h) lines 12-20; [OpenGLRenderer.cpp](https://github.com/open-goal/jak-project/blob/master/game/graphics/opengl_renderer/OpenGLRenderer.cpp) `init_bucket_renderer<DirectRenderer>` for "hud-draw-hud-alpha", "screen-filter", "sky"). 2D through a GIF decode is an accepted design. The cost here is the worker's place in the pipeline, not the decode itself |

### (c) Native already, but in need of improvement

| subsystem | code | cost | what is wrong |
| --- | --- | --- | --- |
| The game's own C | decomp, `tools/vita/build.py` (`-O2`, per-unit `-O3` on motion/mdlgs/vu0/mapcoll, lines 83-91) | 1.0-1.25 s a window in 8:0/8:1/8:5 (0.4.3 `split:` "the rest") | the largest single cost left; no external comparison applies (section 4) |
| GPU thread: recording + submit in series | `host/null/pipes.c`, `host/port/cmdbuf.c`, `host/vita/vitagl.c`; `recthread=0` | 1,058-1,489 ms a window; recording ~415, submit 200-230 | per-draw CPU cost (vita-gpu-draw-submission.md: 11.9 µs port + 7.4 µs vitaGL a draw, 0.0.140) |
| vitaGL fork behind upstream | `third_party/vitaGL` at `0d5dd9e` (fork ggdrn/vitaGL-KH1) | see item 1 | upstream performance commits of 2026-11-16 to 11-26 are missing |
| Render-target sampling ignores PSMT8 / CLUT | `vitagl.c` `SET_TEXTURE` with `c->src` (gs-clut-readback.md:453) | correctness (Stealth Sneak cloak colours) | see item 2 |
| Renderer B refusals (over 31 bones, reserve full) | `host/port/natobj.c` | 0-4 ms a window (0.8.282, 2d) | a second path kept alive for a near-zero share |
| natfar's key-changed blocks walked; DIRECTs and inline IMAGEs through GS memory | `host/port/natmap.c` (`kh1_natfar = 2`, `natfar_key = 1`) | 6-57 ms a window (0.8.282, 2b) | duplicate path; native far textures were measured and judged not worth it (~13 ms) |
| natmap recognised at the send, not at the game's call; P2 list still a chain | `natmap.c`, `host/ovr/grideff.c`, `natch.c` | P0 70-106 / P3 61-69 ms (tt, 0.8.282 2a) | the chain is built only to be recognised again |
| `shcopy` off | `host/port/cmdbuf.c:3314` (`kh1_cmd_shcopy = 0`) | 3D pass split into ~15 scenes in the cloak fight | no gain measured where the GPU thread is the limit (0.0.158) |

## 2. External comparison (primary sources)

| project | part | what the code does | URL |
| --- | --- | --- | --- |
| vitaGL (upstream, Rinnegatamante) | per-draw CPU cost | `6647b18` "Optimize vertex program cache MRU comparisons": the MRU check in `patch_vertex_program` compares 4/8/16-byte attribute and stream records with inline word compares instead of `sceClibMemcmp` calls. `53cc00f` "Optimize vgl_uniform_copy": the size switch is inlined, with no `noinline` call. `d48d0a0` "Avoid memset/memcpy function calls where possible". `f9990d6` "Make the garbage collector queue double buffered". `9da8357` "Make the unsafe allocator fully drain garbage collector" | https://github.com/Rinnegatamante/vitaGL/commit/6647b18 , /commit/53cc00f , /commit/d48d0a0 , /commit/f9990d6 , /commit/9da8357 |
| vitaGL (upstream) | depth store/load | `89b4ed1` adds `vglSetFramebufferStoreLoadMode`. Our fork already has its own (`kh1_depth`, `third_party/vitaGL/source/gxm.c:565-585`): **no gain for us** | https://github.com/Rinnegatamante/vitaGL/commit/89b4ed1 |
| vitaGL (upstream) | textureSize uniforms | `12f2867` touches only `HAVE_GLSL_TEXTURE_SIZE`. Our build uses Cg and does not enable it (`scripts/prepare_vitagl.py:53-55`): **no gain** | https://github.com/Rinnegatamante/vitaGL/commit/12f2867 |
| vitaGL (upstream) | precomputed draws | used only for glClear, scissor updates, blits and the splash screen (`e762aea`, `aef603d`, `d58138b`, `1ae86f6`); no game-draw use or measurement. These are already in our fork | https://github.com/Rinnegatamante/vitaGL/commit/d58138b |
| PCSX2 | PSMT8 / T4 sampled from a 32-bit render target | `convert.glsl` `ps_convert_rgba_8i` rewrites an RGBA8 target into an 8-bit index texture with the PSMT8 column swizzle (input 8x2 RGBA columns → 16x4 indices, page-pitch compensation through SBW/DBW). `tfx_fs.glsl` `sample_4_index` + `sample_4p` (`PS_PAL_FMT` 1/2 for 4HL/4HH) then look the indices up in the palette | https://github.com/PCSX2/pcsx2/blob/master/bin/resources/shaders/opengl/convert.glsl , https://github.com/PCSX2/pcsx2/blob/master/bin/resources/shaders/opengl/tfx_fs.glsl |
| OpenGOAL (Jak 1/2/3 PC) | skinned models | `Merc2.cpp`: model vertices and indices come from the level's FR3 file, uploaded once by the loader (`lev->merc_vertices`, `lev->merc_indices`). Per frame only the bone matrices are packed for many draws into one uniform buffer (`alloc_bones`, `glBufferSubData(GL_UNIFORM_BUFFER, ...)`), plus the few "mod vertices" the game changes; up to 128 bones a model | https://github.com/open-goal/jak-project/blob/master/game/graphics/opengl_renderer/foreground/Merc2.cpp |
| OpenGOAL | GIF-direct 2D | `DirectRenderer` decodes GIF tags for the HUD, fonts, sky, screen filter and debug, with "all the math on the EE" | see (b) above |
| Gitaroo Man native (PS2Recomp-based) | VU1, GS, IOP | VU1 mesh renderer native C++, the rest of the microprogram lifted to C++. GS drawn with OpenGL, with GS memory kept as the source of truth: a GPU copy of all 4 MiB as an R32UI texture updated per dirty 8 KiB page, decoded in the shader. CLUTs are 256-entry palette textures. Render targets are synced through GS memory by page. Keeps the IOP emulator and SPU2. "The guest thread (EE + VU1, about 30% of it VU1) is now the limit". Its next step is native GPU meshes built from the game's uploads | https://github.com/erinxocon/gitaroo-man-native (README, docs/gpu-renderer.md) |
| ico-recomp (PS2Recomp-based) | VU1, GS | the five VU1 microprograms statically recompiled; GS through paraLLEl-GS (Vulkan compute) | https://github.com/nathanialf/ico-recomp |
| PS2Recomp | runtime | EE recompiled to C++; the runtime emulates IOP, VIF/GIF/GS, VU1, SPU2 | https://github.com/ran-j/PS2Recomp |

None of these is a Vita port of a PS2 game: no open PS2 → Vita port was found. The recompilation projects target PC
GPUs and keep more emulation than we do (GS memory as the source of truth, VU1 lifted rather than replaced). They
are not proof of a faster GS path on Vita-class hardware.

## 3. The plan

Three items qualified: one with a measured cost to remove, one correctness fix and one conditional on a first
measurement.

### Item 1: bring the vitaGL fork up to upstream's 2026-11-16..26 performance commits

- **Evidence.** Upstream commits `6647b18`, `53cc00f`, `d48d0a0`, `f9990d6` and `9da8357` (links in section 2).
  Checked with `git cat-file` in `third_party/vitaGL`: none of the five is in the fork. The fork already has the
  upstream commits up to `7fac544` (2026-11-16), plus the KH1 commits.
- **Our code and cost.**
  - Every packed draw goes through `vglDrawElementsPackedKH1` (`third_party/vitaGL/source/custom_shaders.c:1891`).
  - That calls `patch_vertex_program`, whose MRU test `vertex_program_is_mru` (`utils/gxm_utils.c:90-96`) still calls
    `sceClibMemcmp` twice.
  - Uniform writes go through the `noinline` `vgl_fast_uniform_copy` (`gxm_utils.c:265-305`).
  - Measured: the submit is 200-230 ms a window; the sampled `gpu ops` show programs 5-7 ms (1,215-1,558 binds),
    uniforms 1 ms, draw 69-70 ms (0.4.3, `kh1.log:34500-35100`).
  - `unidedup=1` already keeps ~18,000 uniform sets a window and sets ~11, so the uniform change matters little.
- **Change.** Merge upstream `master` up to `86a0c90` into the fork, or cherry-pick the five commits. Then reconcile:
  - `9da8357` with the fork's own `b359e85` (wait for the GC instead of sleeping);
  - `f9990d6` with the fork's `HAVE_GC_ON_FINISH` use.

  Keep the KH1 entry points unchanged.
- **Expected gain.** Small: a few ms a window on the GPU thread (core 2), mostly from the per-draw MRU compare.
  Not a step to 30 on its own.
- **Risk.** Low to medium: conflicts in `gxm.c` (`kh1_depth`) and in the GC code that the fork's #7/#8 changed.
  A GC regression would bring back the 0.0.201 alloc stalls.
- **Confirmation.** The same route twice, before and after, with `drawsplit` (the `KH1_SPLIT` buckets in
  `vglDrawElementsPackedKH1`). The vertex-program bucket (split 2) should fall per draw; the `rec/submit` "submit"
  ms per frame too. Then one run past a room change with `heapinfo=1`: no new `gpu_fail`, no wait over 50 ms.

**Done 2026-12-13 (uncommitted, fork branch `kh1-upstream-1127` in `third_party/vitaGL`).**
- `d48d0a0`, `6647b18` and `53cc00f` are applied. `d48d0a0`'s conflict was in the `STRICT_DRAW_COMPLIANCE` path,
  which our flags do not build; the fork's code is kept there, with `__builtin_memset`.
- `9da8357` and `f9990d6` are left out. They build on upstream's GC rework (`garbage_collect(slot)`,
  `HAVE_GC_ON_FINISH`, 152805b and others), which the fork does not have, contrary to this item's first draft. The
  fork's `b359e85` already ends the 4 s allocation stalls.
- A full merge of upstream `master` was tried and aborted: upstream replaced `framebuffer.depthbuffer_ptr` with an
  embedded `depthbuffer`, and the fork's shared depth (`vglBindSharedDepthBuffer`, `kh1_depth`) is built on the
  pointer.
- `make deps` builds. Not yet measured on the Vita (0.4.4).

### Item 2: PSMT8 / T4 reads of a render target through an index conversion

- **Evidence.** PCSX2's `ps_convert_rgba_8i` plus `sample_4_index` / `sample_4p` (section 2) reproduce the GS's
  reinterpretation of a CT32 target as 8-bit indices, with the PSMT8 column swizzle, and then the CLUT lookup.
- **Our code and cost.** Draws that sample a target bind its RGBA texture (`SET_TEXTURE` with `c->src` in
  `host/vita/vitagl.c`) and ignore PSMT8 and the palette. Known gap in native-status.md section 3 and
  gs-clut-readback.md:453 (renderer B's default TEX0 0x3600 PSMT8 / CLUT 0x3700 holding a slot capture: the Stealth
  Sneak cloak). Cost: correctness only.
- **Change.** When a draw's TEX0 is PSMT8 (or PSMT4 HL/HH) and its TBP lies in a live CT32 target:
  1. run one GPU pass shaped like `ps_convert_rgba_8i` into a single-channel 8-bit target of the PSMT8 layout;
  2. sample it through the CLUT. Either bind it as a GXM P8 texture with the palette (vitaGL has paletted textures,
     fork commit `dca4b9d`), or look the index up in a 256x1 palette texture.

  Make it on by default, with an off switch (`rtpal=0`).
- **Expected gain.** The cloak colours as the PS2 draws them. No speed gain; one extra pass per such draw.
- **Risk.** Medium: GXM's 8-bit colour target format and the Cg fetch of exact texels must be checked. The owner
  asked for a PS2 or console picture before changing the look (gs-clut-readback.md:455).
- **Confirmation.**
  - Host: decode the target's bytes as PSMT8 on the CPU (the gsmem path) and compare with the conversion pass's
    output, aiming for 0 differing texels.
  - Vita: a picture of the cloak phase compared with a PS2 or PCSX2 capture; the `natp-rest` and `gpu waits` lines
    unchanged.

### Item 3: Gummi flight from GPU-resident meshes (only if the first measurement says so)

- **Evidence.** OpenGOAL's Merc2 draws from level data uploaded once, packs only bone matrices per frame for many
  draws, and uploads only the vertices the game changes (section 2). Gitaroo Man native names the same move as its
  next step. Our own natobj / natmap already show it works on the Vita.
- **Our code and cost.**
  - Gummi C0/C1/C3 are replayed from records (`gumcall = 3`, `gumfast = 24` in `host/null/dmawalk.c:3697-3716`) and
    still feed VIF1 and VU memory.
  - Last console figure (0.8.261, gummi-flight-profile.md): the walks were 1,597 of the game's 1,909 ms, at 20.2
    pictures/s.
  - Since gumcall (#280) and gumfast (#295): **no console figure**.
- **Change.** Step 0 measures. Act only if the game thread in the flight is still over ~1,400 ms a window with
  `gum.walked` / `dma.v1.walked` a large share. Then: build each Gummi batch's mesh once into GPU memory at its CALL
  (as natobj does), and per frame write only its matrices and changed vertices.
- **Expected gain.** Ceiling: the flight's walk + VU feed time as step 0 measures it. None if gumfast already removed
  it.
- **Risk.** High: wm.x / gb.x overlays, three programs, and the walk kept as the fallback.
- **Confirmation.** Step 0: one flight on the console with `perfcount=1` (`gum.walked`, `dma.v1.walked`,
  `vu1.runs`, the `threads:` game ms). After: the same flight, the game thread under 1,000 ms a window and the
  pictures at 30.

## 4. Not proved, not planned

| idea | why not |
| --- | --- |
| Retire the GS worker (`gsworker=2`) or record the GIF builders' primitives directly | no port shows it faster. OpenGOAL keeps a GIF decoder for 2D, and the PS2Recomp ports keep GS memory as the source of truth. Our worker is still the limit in 8:7 (game waited 1,147 ms a window), so it stays in inventory (a) without an external proof |
| GS memory on the GPU, decoded in the shader (Gitaroo's R32UI page copy) | PC OpenGL with integer textures. No Vita/GXM proof, and our frame copy is already down to ~190 pages a frame (`snapage`) |
| Texture surface pool across cache slots (PCSX2's `GSDevice::FetchSurface`) | 0 failed allocations in the 0.4.3 logs; no cost to remove |
| Animated textures on the GPU (OpenGOAL TextureAnimator) | `lzcopy` 0-2 ms a window |
| Raise renderer B's 31-bone limit (Merc2 allows 128) | the refused parts cost 0-4 ms a window |
| Raw GXM precomputed draws for game draws | upstream vitaGL uses them only for clears and blits; no measured game-draw gain anywhere |
| Core 3 for the sound or the log | refused with 0x80028025 (`kh1.log` start); no open-source Vita project found using it |
| Higher clocks | already ARM 444 / bus 222 / GPU 222 / crossbar 166 |
| A native sound driver instead of IOP + SPU2 | stays by the owner's decision; Gitaroo Man native also keeps them |
| Faster game C (the 1.0-1.25 s a window of "the rest") | native already; no external port compares. Our own `fnprof` / `pcprof` per-unit `-O3` work is the route, not a port comparison |
| vitaGL `89b4ed1` (selective depth store/load), `12f2867` (textureSize) | the fork already has its own (`kh1_depth`); the other is GLSL-only |
| P17, Gummi C2/C4, VU0 `ab0e0` native forms | 0 runs, or ~35 calls a window |
