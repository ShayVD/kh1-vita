# The first Vita build

Written 2026-10-25 (phase 5, after session 122); first run in Vita3K on 2026-10-26 (below, "In
Vita3K"). What it is, how to build it, what it does and does not do.

## What it is

`make vita` (tools/vita/build.py) compiles the same files as the host runner (`make host-census`) for
the Vita's Cortex-A9 with vitasdk and packs `out/vita/kh1-decomp.vpk`:

- all 519 game C files and the 7 drafts of the unmatched functions, unchanged (`-DKH1_VITA`,
  `-fsigned-char` as on the EE, `-ffp-contract=off`, gnu89, `-O2`; `--opt` picks -O3 / LTO, measured no
  faster: "Clocks and compiler flags" below);
- src/data/*.s's pieces (the user's ELF bytes, cut by the PS2 `make`), assembled for ARM;
- the null platform's GS memory model, register file and DMA chain walk (host/null/ but main.c and
  pad.c), the shared port code (host/port/), and the Vita platform (host/vita/):
  - `main.c`: the entry, the data directory, the log, the frame pacing on the Vita's vblank, the
    overlay stub (below);
  - `display.c`: the GS model's display buffer after each frame copy (the host's `KH1_HOST_SHOT`
    present, 4:3 pillarboxed; since 2026-10-30 16:9 by default, "Wide screen" below), plus a status strip; since session 135 drawn by the GPU through
    vita2d (one bilinear textured quad, "Speed" below);
  - `pad.c`: sceCtrl in libpad2's layout (Vita L / R are L1 / R1; L2 / R2 / L3 / R3 are the rear touch
    pad's quarters: upper left, upper right, lower left, lower right; circle confirms);
  - `context.S` + `include/ucontext.h`: the four ucontext calls threads.c / tasks.c use, as an ARM
    switch of the callee-saved registers (newlib has no ucontext);
  - the disc: host/port/cd_image.c reads the user's image with sceIo (64-bit seeks: the image is
    larger than 2 GiB).

**Since 0.3.9 the VPK holds no bytes of the disc** (docs/disc-support.md): the data pieces and defs_host.c's
blocks are zeros loaded from the user's disc at boot, the VU1 programs are known by hashes, and every Vita build
checks the package against the whole ELF, LIBSSL.IRX and the overlays (tools/vita/nodata_check.py). Before 0.3.8 it
held your ELF's bytes, as out/host/kh1-host still does (`KH1_EMBED_PIECES=1` builds that way). Never commit it
(.gitignore has `*.vpk`, `*.velf`, `eboot.bin`). The disc image is never in it.

## Build

1. vitasdk: on a Mac / Linux desktop the usual install (https://vitasdk.org, vdpm), or in a container
   `third_party/vita-port-kit/vita/tools/get_vitasdk.sh` (the vitasdk/vitasdk image's two toolchain layers from mirror.gcr.io,
   sha256-checked, channel 2026.08, gcc 15.2; no docker daemon needed). `export VITASDK=...`
   (default /usr/local/vitasdk).
2. The PS2 build first (`make`: the data pieces and out/gen/symbols.ld), then `make vita`.
   About a minute on 4 cores. Prints `vita: out/vita/kh1-decomp.vpk (... KiB)`.
   For the world map's speed, put your disc's `wm.x` and `gb.x` in out/overlays/ (or `$KH1_OVERLAYS`) first:
   without them the Gummi programs run on the interpreter ("The world map's Gummi programs as C" below).
   Since 0.3.8 (2026-12-11, docs/disc-support.md) `make vpk RELEASE=x.y.z` builds **one VPK for every supported
   disc** (Japanese retail, the English fan patch, PT-BR, Spanish): no `LANG=` any more. It reads one supported disc image
   (`KH1_ISO=/path/to/x.iso`, else the first of runtime/iso/*.iso, runtime/ux0/data/kh1/kh1.iso, out/en.iso) for
   what is translated at build time (SLPS_251.98's VU1 programs, LIBSSL.IRX, wm.x / gb.x into out/overlays), and
   stops if no image is found or tools/vita/discs.tsv does not know its ELF. The data pieces are zeros in the VPK and
   are loaded from the user's disc at boot (host/port/lang.c).

   Since 2026-11-23 (#282) the host's ARM build (`python3 -I tools/vita/build.py --linux-arm`, out/armlinux/kh1-arm,
   in kh1-armx) checks the same: an English build that finds no wm.x / gb.x in `$KH1_OVERLAYS` (or out/overlays)
   stops before it compiles. It used to build silently with the Gummi programs on the interpreter (`no translated
   program`), and Gummi profiles and digests from it were wrong (#277). Give it the overlays, for example
   `mkdir -p build/overlays-en && cp <a folder with wm.x and gb.x>/{wm,gb}.x build/overlays-en/` and
   `-e KH1_OVERLAYS=/w/build/overlays-en` on the `docker run`, or set `KH1_ALLOW_NO_GUMMI=1` to build without them
   (a warning). A host Gummi flight profile also needs `KH1_HOST_TRACE=2 KH1_HOST_VU1=1 KH1_HOST_NATIVE=1` (with the
   threads' `GSQ` / `GPUQ` / `RECQ`): `KH1_HOST_VITALIKE=1` alone draws no Gummi batch (`natgummivb=1: 0 Gummi
   batches`), so a profile of that run is meaningless (docs/gummi-flight-profile.md, #277).

   Since 2026-11-23 (#283) `tools/vita/build.py` run on its own for the Vita (`python3 -I tools/vita/build.py`,
   without scripts/build_vpk.py; `make vita` goes through `make vpk`) checks wm.x / gb.x the same way: it stops
   before it compiles, or warns with `KH1_ALLOW_NO_GUMMI=1`. Under build_vpk.py, which checks them itself, it
   doesn't check again: build_vpk.py always sets `KH1_VITA_DEPS` and `KH1_APP_VER`, and build.py skips the check
   when both are set. The `--linux-arm` build now also requires `SLPS_251.98` and `LIBSSL.IRX` in the repo root,
   as the Vita build has since 2026-11-01: without them every VU1 program (Gummi included) and the sound driver
   ran on the interpreter. It stops with `linux-arm: refusing to build a slow kh1-arm`; `--allow-interpreter`
   (or `KH1_VITA_ALLOW_INTERP=1`) builds anyway, with a warning, but only for a missing `LIBSSL.IRX` or an
   `SLPS_251.98` that is present and doesn't translate. A missing `SLPS_251.98` stops the build before it compiles,
   even with the opt-out (#285): `Error: SLPS_251.98 (from your own disc's root) is not in the repo root.
   --allow-interpreter does not cover it: the ARM data map (out/gen/data.tsv) and the link read it.`

## Run (on a Vita with HENkaku / Ensō, or Vita3K)

1. Install out/vita/kh1-decomp.vpk with VitaShell (title id KHDC00001, "Kingdom Hearts - VITA REMIX x.y.z").
2. Copy your own disc image to `ux0:data/kh1/kh1.iso` (2048-byte sectors; a raw 2352-byte image as
   `kh1.bin`). Without one the app shows a red screen until START. The English fan patch's ISO works
   too: the app sees the patch's ELF on it and runs in English (docs/english-patch.md).
3. Optional `ux0:data/kh1/config.txt`, `key=value` lines:
   - `iso=ux0:...` another image path;
   - `title=N` the game state asked for at the title overlay's first call (default 2: a new game,
     Dive to the Heart; `-1` stays in the title state);
   - `frames=N` exit after N frames (0, the default: never);
   - `mc=ux0:...` memory card 1's folder (default `ux0:data/kh1/mc0`);
   - `mcauto=0` does not create that folder when it is missing (0.4; the default 1 makes it, and its parents, as an
     empty, formatted card on the first launch: `kh1_mc_prepare` in `host/port/mc_dir.c`; an existing folder is never
     touched, and a failure logs one `memory card 1: could not create` line and runs with no card, as before);
   - `vu1=0` skips the VIF1 / VU1 path (session 137v, "The 3D path" below; 1, the default, runs it).
   - `awake=1` (the default, 2026-11-14): the console is kept awake while the game runs (a `sceKernelPowerTick` a
     second from its own thread): no screen dimming, screen-off or auto-suspend, with or without button presses.
     `awake=2` only stops the auto-suspend (the screen may go off); `awake=0` leaves the system's idle timers alone.
     docs/native-plan.md "The Vita kept awake".
   - `logkeep=N` (default 3, #212): the earlier launches' logs are kept. At start, before the log opens, `kh1.log`
     becomes `kh1.log.1`, `kh1.log.1` becomes `kh1.log.2` and so on up to `kh1.log.N`; the oldest is dropped. After
     three launches `kh1.log` is the last, `kh1.log.1` the one before, `kh1.log.2` the one before that. `logkeep=0`
     overwrites `kh1.log` as before and leaves any numbered copies alone; values above 9 count as 9. main.c reads this
     key on its own before the log opens (`logkeep_read`), so it takes effect on the launch whose config.txt has it.
   - `rcam=1` (the default): the right stick's left / right turns the camera. The game itself, Final Mix
     included, turns the camera with L2 / R2 only and gives the right stick the d-pad's command-menu
     cursor, so host/vita/pad.c sends the stick's x past half way as R2 (right) or L2 (left), held while
     pushed (never pulsed: each L2 / R2 press also steps the lock-on target), and centres the x; the y is
     unchanged. `rcaminvx=1` turns the other way, `rcam=0` sends the stick as the PS2 did.
   - `snd=0` keeps the game silent (the null server); 1, the default, plays the sound through the disc's
     own driver ("Sound" below). `sndcore=N` pins the sound's tick and mix threads to core N (0-2); 3 asks for the
     system's core (granted only with the CapUnlocker kernel plugin); -1 lets them run on any of cores 0-2. With no
     `sndcore=` line the port asks for core 3 and, refused, pins them to core 1 (since 0.7.10; before, any core:
     `sndcore=-1` is the switch back). docs/sndcore-default.md.
   - `wide=1` (the default since 2026-10-30): the picture fills the 960 x 544 screen as a true 16:9 view ("Wide
     screen" below); `wide=2` stretches the 4:3 picture to fill the screen; `wide=0` keeps the 4:3 picture in black
     bars, as before (`widescreen=` is read the same). `strip=1` keeps the status strip over a full-screen picture.
   - `renderer=native` (off by default, 2026-10-30): the native renderer's first stage, Sora's VU1 program (P18) drawn from its records by the GPU's vertex shader instead of run on the CPU (docs/native-renderer.md); `natcull=0/1/2` picks its back-face cull (none / CCW, the default / CW).
   - `fps=1` shows the FPS counter, `swapox=1` swaps circle and cross,
     `reartouch=0` turns the rear pad's L2 / R2 / L3 / R3 off, `volume=N` sets the sound's level (0-100). All four
     are the mod menu's ("The mod menu" below), which also writes the keys above it changes.
   - `scenepause=1` (the default since 2026-12-03): START during an event scene or a movie the event script plays
     pauses it and opens the port's "Pular cena / Continuar" menu (docs/port-menu.md); `skipscenes=1` now only
     makes a pad script's START skip at once ("Skipping cutscenes" below). `menuopen=` picks how the port menu opens.
   - `pad=ux0:data/kh1/dive.txt` replays a host pad script (the format of `tests/host/pads/*.txt`, frame numbers counted the same way) in place of the Vita buttons, so an unattended run gets past the title into Dive to the Heart (the movies play from the disc image, which would put the scripts' frames out of line: with `pad=` they stay off unless `movies=1` is given). A file that fails to load leaves the real pad in charge. Its `waitplayer` / `waittitle` / `waitcard` / `waitslots` lines (2026-11-03 / 11-04) hold the script's clock until the field has a player / the title menu takes CIRCLE / the load screen has seen the card / its slot list is open, so a script's later lines count from those points whatever the Vita's load times (tests/host/pads/gbx_en.txt reaches gb.x in Vita3K that way).
   - `padlog=LO-HI` (2026-11-03) logs every 16th frame from LO to HI: the game's pad reads and decoded buttons, the player's position and facing, each command object's range test (cmdmenu.nostrict.c func_0012cd10) and the command menu's top list (the 4th slot's id: 0x36 Save, 0 "?"). For a pad script that goes wrong on the Vita but not on the host (docs/native-overlays.md "The Vita's save-point route").
4. `ux0:data/kh1/kh1.log` gets what the host runner prints, a line every 60 frames and, from a
   watchdog thread, a line every 2 s of wall time (frame, disc reads, DMA sends, frames shown). It is
   written through sceIoWrite (a funopen FILE): newlib's own fopen'd / freopen'd log stayed empty in
   Vita3K. Send it back after a run, with `kh1.log.1` .. `kh1.log.3` for a session over several launches
   (`logkeep=` above; the log's `logkeep=` line says how many are kept).

On screen: the GS model's picture in the middle, and in the left bar a square that changes colour
every 30 frames (the frame loop is alive), a green bar that grows per 256 disc reads and a blue one
per frame copy shown.

## What works and what does not (be direct)

Checked here:

- 519 / 519 game files compile, the link has no undefined name, vita-elf-create / make-fself /
  mksfoex / pack-vpk accept it.
- **The ARM code behaves as the x86 host's**: `make vita-armcheck` builds the same objects (the same
  overlay rewrite, the same context switch) for 32-bit ARM Linux, run under qemu-arm with the fake
  disc (tests/host/fake_disc.py): 600 frames at `KH1_HOST_TRACE=5` (every GS state value, draw-list
  node and vblank) give the x86 run's 22,857 log lines exactly, but for the overlay-call count line
  (the x86 stub counts in main.c, the ARM one in host/armlinux/ovl.c); with `KH1_HOST_OVL=stub:2`
  both end at the same place (func_00132790, the fake disc's missing room file).
- The PS2 build is byte-identical and `make test` passes.

Not checked (needs the device or Vita3K, and the user's disc): that it boots, the framebuffer and
the controls, the speed, the memory budget (160 MiB newlib heap, 37 MiB .bss, `ATTRIBUTE2=12`).

What a run can show, at best:

- **Session 132: the title overlay is native C** (docs/native-overlays.md): when the game loads the
  pinned dktitle.x, `kh1_ovl_entry` runs its C instead of answering 0, so a Vita build made now
  (tools/vita/build.py takes it through census.py's link step) should reach the title screen on the
  real disc; `title=N` only applies when the file is not the pinned one. Not built or run here (no
  vitasdk in the container). The older note:
- **No title screen.** The title is the overlay dktitle.x (MIPS code the game loads from the disc to
  0xF20000 and calls); no overlay is decompiled yet (vita-port-plan 5.2). tools/vita/build.py routes
  every call of the overlay entry (29 in 13 files, found in the preprocessed C) to
  `kh1_ovl_entry`, which answers 0 like the host's `KH1_HOST_OVL=stub`, and at the title's first
  call asks for game state 2 (new game). So the boot loads its files and goes straight to Dive to the
  Heart's room loads, which the host has never run past on a real disc: expect it to stop there or
  soon after (the log's last lines say where).
- **3D since session 137v** ("The 3D path" below), slowly. Before it: **No 3D.** The VIF1 / VU1 path (renderer A / B, PATH1) is not replaced: chains are walked but
  their models are not drawn. The picture is the GS model's 2D: clears, fades, uploads, sprites,
  copies (whatever the boot draws on PATH3).
- **Not the GXM renderer** (before session 136; now it is, "The GPU renderer" below). The picture was software (the model's display buffer; since session 135
  shown as one GXM textured quad through vita2d, "Speed" below). The port code from sessions 116 to 122 (palette and texture
  caches, texture formats, TFX, sampler, blend, alpha / destination-alpha tests, depth, fog, primitive
  assembly) is linked and feeds the model's present, but nothing draws with GXM yet.
- **Sound since 2026-10-29** ("Sound" below; before it the null server kept the status the game polls), **movies**
  (decoded on the Vita from the disc image's own files: README "Movies", native-plan.md "Track B"). **Saves** (session 140): memory card 1 is the folder
  `ux0:data/kh1/mc0` when it exists ("Memory card" below); card 2 is always empty.
- gumisave.c's func_001b9c60 keeps the overlay entry as a pointer and calls it later: on the Vita
  that jumps into data (the Gummi ship editor; not reachable before the world map anyway).

## Wide screen (2026-10-30)

config.txt's `wide=` picks how the picture covers the Vita's 960 x 544 (16:9) screen; the log says which
(`kh1-vita: screen: ...`).

- **`wide=1`, the default: a 16:9 view.** The renderer-spec 5.3 step 2 / 5.4 design (sessions 90-100), written and
  checked for the host's null model as `KH1_HOST_WIDE` but never turned on for the Vita, now runs there. main.c calls
  `kh1_view_init(960 / 544)` (host/port/view.c: the culls' frustum and the markers' bounds widen by 1.3235, hor+: the
  vertical view stays) and `kh1_null_hud_wide` (host/null/plat_null.c: the HUD's anchors, the full-screen packets'
  stretch, the scissor rule, and now the GPU recorder's view, `kh1_pipes_view`), and display.c draws the GPU's
  display target over the whole screen. The 3D sees more at the sides; the command menu, the gauges and the other
  parts of renderer-spec 5.3.1's table sit at the screen's edges; menus, text windows and the title's art stay in
  the centred 4:3 canvas (the title's white backdrop and the menus' bands are full-screen passes, so they fill the
  sides; since #465 the menus' header, footer and backdrop panels too, `widemenu=` below). Needs the GPU picture: with the software picture (`gpu=0`, or no shader compiler) it falls back to 2.
- **`wide=2`: the 4:3 picture stretched** to the whole screen (everything 1.33 x wider). Works with either picture.
- **`wide=0`: the 4:3 picture pillarboxed**, as before; the GPU's output is bit-identical to before the change
  (gxmcheck's `KH1_HOST_GXM_HASH` over 7,000 frames of dive_en.txt on the English disc: all 56 hashes equal).
- In 1 and 2 the status strip (the alive square, the read and frame bars) is drawn only while no picture is shown
  (the boot), or always with `strip=1`.

What the GPU path needed beyond the host's design (host/null/pipes.c, host/port/cmdbuf.c, host/port/target.c,
host/vita/gxm.c):

- **The targets take the view's width.** pipes.c's recorder made every pass with the PS2's 4:3 canvas; under the
  wide view the 3D, display and Z-colour targets are the view's 678 x 384 (448), canvas x -82.8 .. 594.8, and a
  capture slot half of that (target.h's `wide`), drawn with the existing `ox` margin.
- **A wide target is sampled its whole width.** A texture read from a target was a TW-wide (512) window of it, so
  the frame copy, whose u the full-screen stretch carries to 0 .. 678, clamped at 512 and smeared the right sixth
  of the screen. Now a draw that samples a target whose last pass had the margin (cmdbuf.c `tsw`, `KH1Cmd.wtex`,
  gxmrec's SET_TEXTURE `wtex`) has its s taken over the target's width and gxm.c binds the target that wide.
  Target texels keep the convention of platform/view.h (a copy of the target is addressed from the view's left
  edge), and GS uploads into a target keep their pixel x, so the title's layers (uploaded into the Z-colour target,
  drawn back at u 0 .. 512) land centred.
- **A slot draw away from the canvas's origin is not a capture.** The shadow copies its 256 x 256 window into the
  0x3600 slot with XYOFFSET 0x7800 (shadow.c func_00128738); taking the view's margin there moved Sora's shadow
  off his feet and smeared the floor. target.c gives the slot the margin only at XYOFFSET 0x7000 (the menu and depth
  blur captures).

**Checked** (host, `KH1_HOST_WIDE=1` with tools/vita/gxmcheck.sh's binary, gxm.c on the mock sceGxm, the English
disc, dive_en.txt, `KH1_HOST_VU1=1`): the title, the new-game menus, Dive to the Heart's stations and the first
battle to frame 24,000 draw 16:9 with the 3D wider at both sides, Sora's shadow under him, the command menu at the
left edge and the HP / MP gauge at the right; `KH1_HOST_GXM_PPM` writes the whole wide target now (gxm_mock.c
`gpu_wide_*`). The ARM build under qemu-arm gives the x86 log exactly with `KH1_HOST_WIDE=1` (2,500 frames at trace
5). **Not checked**: a real Vita or Vita3K; the pause menu's blur and the depth blur under the GPU path (no run
reached them); a target sampled with a shader REGION_CLAMP under the wide view (the clamp's texels are still TW's).

### After 0.2.0: the gauges' corner and the held frame (2026-11-11)

The user's 0.2.0 run (`wide=1 renderer=native`) showed two faults: the HP / MP gauge not in the bottom-right
corner, and sometimes the right side of the picture stretched or smeared.

**The gauges stayed at their 4:3 place.** On the host's GPU stand-in (`KH1_HOST_WIDE=1`, shop_en.txt from the
memory card, Agrabah's storage room at frame 3,199) the command menu sits 16 pixels from the view's left edge
but Sora's gauge ends at texel ~586 of 678: canvas 503 plus the 82.8 margin, i.e. not moved; the party's gauges
neither. The anchor code (host/null/dmawalk.c `hud_send`) keys each send by the environment sent before it, and
any send that is neither an anchored environment nor the staging buffer resets the shift to 0. Before each gauge
gauge.nostrict.c's `func_0023d698` loads the gauge's TIM2 (timload.c `func_00249a48`), which ends with a packet of
its own on the stack holding only TEXFLUSH: that send dropped the gauges' shift before their staging sends. Now a
TEXFLUSH-only send (`hud_texflush`) keeps the shift in force. The face in each gauge (`func_00242c08`) is a send
of its own too, from a scratch buffer right after the gauge's staging send (its TIM2 to 0x3A00 / 0x3C00, then one
sprite with TEX0_1 0x20078005A1313A00): such a send right after a staging send keeps the shift (`hud_face`); the
shop's faces (`func_00242ef8`, the same TEX0) follow no staging send and stay where they are. Pictures:
[before](img/wide-hud-before.png), [after](img/wide-hud-after.png). tests/host/gsregs_test.c checks both rules
(they fail on the old dmawalk.c). The anchor table itself (5.3.1) was right.

**The held frame.** Before every room change (and the fade, the save's load, the field menu's background) the
game stores the 3D target to main memory (capture.c `func_00109d98` / `func_0010a058`, screen.c `func_001e1480`:
512 x 384 from 0x1A00; the menu's half-size capture `func_0010a3e8`: 256 x 192 from 0x3600), loads it back into
the Z area (`func_00109cd0` / `func_00109f88`) and draws it with the full-screen packets "stored frame",
"stored frame back" and the cross-fades, whose u fullscreen.h stretches to the view (0 .. 678). The user's log has
such a 512 x 384 store before each of its room changes. Two faults under the wide view:

- the Vita's store hook (0.0.72, main.c `gs_store` / vitagl.c `kh1_vita_gxm_store`) read target texels 0 .. 511,
  which are the view's left 512 columns (texel 0 is the view's left edge, not canvas 0): the stored frame was the
  picture cut and moved;
- the frame loaded back is 512 texels wide in GS memory (an upload: cmdbuf.c samples GS memory, not the target),
  but its u was stretched to 678 for a target's width, so the sampler clamped at 512 and smeared the right sixth.

Now a store of a wide target's whole GS width (x 0, w = SBW x 64) stores the whole view squeezed into its columns
(each the box average of the target texels it covers, at any `rscale`); a narrower store (the menu gradient's two
pixels) reads the canvas's pixels (texel x + the margin). The recorder learns when a full-screen packet's u
stretch is in force (gsregs.c `kh1_gs_ustretch_of`, carried in the state op by pipes.c, cmdbuf.c `kh1_cmd_ustretch`)
and, for a draw whose texture is not a target with the margin, divides s by the stretch (`KH1Cmd.sk` = 8192 /
the view's width; `wtex`'s 2^TW / tsw is the same field now): the 512 squeezed texels span the view again. A
shader REGION_CLAMP / REGION_REPEAT on u is scaled with s (`sk_region`; a MAXU past TW, the lens grid's, is the
target's edge). The host cannot show the held frame (its GS model has no 3D and its store reads the model),
so that half needs the Vita: VPK 0.2.10's hardware run (tests/host/pads/tt_vita.txt, `shot=` over the save's
load) did not get past frame 4, as no run on the test Vita did that night (vu1-rest's 0.2.50 and dma-walk's
0.2.20 stopped at the same read, amusic/se000.dat): **not checked on hardware yet**.

`wide=0` is unchanged by construction: the anchors, the stretch and the store's view width are all 0 there, the
state op's new word is 0 as before. Checked with gxmcheck's hashes (`KH1_HOST_GXM=250 KH1_HOST_GXM_HASH=1`,
dive_en.txt to 3,000 frames, no `KH1_HOST_WIDE`): all 24 hashes (the display and 3D targets at 12 frames) equal to main's.

### #540: effects and munny up to the wide view's edges (2026-12-28)

The owner's report (`wide=1` on the Vita): fire, munny and other effects disappear past the 4:3 part of the screen.
Nothing cut them (the scissors cover the view) and the effect system's own cull was right (ppp's `func_001812d0` tests
an effect's box against `D_002BBFA0`, wide since session 90). The bound was one level lower, in the data of the seven
VU0 packet builders every effect's sprites, trails and models go through (vu0r.c: `func_001b8198`, `func_001b3870`,
`func_001ab0e0` and the four beside them). They test each sprite, triangle or quad on the screen before they write it,
against `D_003730A0`'s rows 3 to 5: the centre (2048, 2048), then |x| and |y| <= **256**, the 4:3 screen's half
width, then the guard band's 1536. A primitive wholly past 256 is never written, so each one vanished whole as it
crossed canvas x 0 or 512, while the characters and the map went on for 82.8 pixels more.

`kh1_view_init` (host/port/view.c) now writes that limit with the others: 256 + the margin, 338.8125 at 960 x 544.
Every path reads the word at run time, so one write covers them all: the C and NEON builders, the translations
(`vu0rnat=0`, `vu0rfast=0`), `func_001b3870`'s GPU form (b3870mesh.c's uniform row, tested in shadergen.c's vertex
shader) and the port menu's `wide=` while playing. At 4:3 it writes 256, the game's own value, so `wide=0` and
`wide=2` do not change. No config key: it is the wide view's own size, like the two frustums. A primitive past the
wide view's sides is still dropped.

The word serves y too, and the wide view has no more rows than the 4:3 one. The native builders take the margin off
again for y (vu0r_native.c `N8_ROWS`), so what lies above or below the picture is dropped at the game's own 256 rows.
The translations and the GPU form keep one limit for both: off the screen, so the picture is the same. Counted on the
host (`KH1_HOST_WIDE=1`), primitives a frame:

| scene | written before | newly seen at the sides | off screen in y, dropped by `N8_ROWS` | dropped either way |
| --- | --- | --- | --- | --- |
| Deep Jungle fight (`goto=5,2,6`), frames 3374-3974 | 264.2 | 9.4 | 2.6 | 43.9 |
| Traverse Town (`goto=3,0,0`), the event, 3624-5724 | 92.8 | 20.2 | 2.0 | 50.2 |
| Traverse Town, the walk, 6024-6954 | 47.6 | 12.0 | 12.4 | 25.2 |

**Checked in Vita3K** against batch 134's and 135's VPKs, the same frames of the same pads, `wide=1`. No pixel between
the 4:3 edges differs in any pair; past them these are new: HP balls, prize balls and sparks in the Deep Jungle fight
(11 of 16 frames), the TOWN sign's light, lamps and the ITEMS sign's bulbs in Traverse Town (6 of 8), the falls' spray
and mist at the Destiny Islands pool (`goto=1,0,2`, 7 of 8), a save point's rings (1 of 8). `wide=0` and `wide=2`: no
pixel differs (the fight, 4 frames each).

Those pairs have view.c's change alone. With `N8_ROWS` as well, the eight Traverse Town frames are the same pixels as
without it, and the four `wide=0` frames are batch 135's but for the grab's top line (row 1 of 1,088: about 1,000 of its
1,920 pixels, by 1 or 2 levels of 255). That line is the Mac window's edge: #414's pictures differ there too, between
two builds in a room its change cannot reach. `wide=2` was not photographed again with `N8_ROWS`: its margin is 0, as
at `wide=0`.

Work a frame in Vita3K (perfcount), batch 135's run and then #540's:

| scene | draws | verts | vtx.kib | gs.blocks | gs.cluts |
| --- | --- | --- | --- | --- | --- |
| Traverse Town, the event, 3600-5700 | 76.7, 77.2 | 36,702, 36,782 | 21.6, 24.1 | 125.4, 131.7 | 132.0, 144.7 |
| Traverse Town, the walk, 6000-6900 | 67.3, 67.6 | 24,735, 24,812 | 17.4, 19.8 | 97.6, 103.2 | 112.7, 125.0 |
| Deep Jungle fight, 3300-3900 | 90.1, 91.1 | 32,618, 32,717 | 39.1, 39.6 | 99.1, 100.6 | 197.9, 200.5 |

`ppp.steps`, `ppp.effects` and `ppp.parts` are the same and `gs.ppp` is within 0.1 %: the same effects run and send,
with more of their primitives in the packets. In the walk gs.cluts rises by 12.2 a frame, the host's 12.0 newly seen
primitives; without `N8_ROWS` it was 25.8.

tests/host/vu0r_native_test.c puts one known sprite or quad at 13 places across the edges and 7 rows, through the
three builders and their three forms, under 4:3, 16:9 and 4:3 again (36 wrong without view.c's line, 12 without
`N8_ROWS`); canvas_test.c checks the word against the margin.

Still bounded at 4:3: the lens flares' own test (kelnscls.nostrict.c `func_00192958` clamps the light's box to the 3D
packet's 512 columns), so a flare dims at the 4:3 edge and is out half a box past it.

None of this has been run on a Vita yet: the pictures and counts above are Vita3K's and the host's.

### #465: the menus' panels fill the wide screen (2026-12-18, `widemenu=`)

The owner's 0.8.307 run (`wide=1 renderer=native`): the field menu and the save / load menus looked "stuck at the
smaller view". Vita3K grabs with tests/host/pads/menus_wide_vita.txt (save 07 from the card's copy `mc-autopilot`;
the Load Menu at 2,250, the field menu at 3,900, Items at 4,300) showed what stayed 4:3: not the 3D capture or
blur (neither menu draws one: the field menu's backdrop is opaque) but the menus' **window fills**: the header
(MENU, the place's name), the footer (munny, time, the help line) and the Load Menu's
dark veil over the title. Under `wide=1` the sides showed the near-black backdrop (field menu) or the
title's white (Load Menu, pixels (245, 245, 245) at x 100 and 1,800 of the 1,920-wide window), while the rules
between the panels already ran edge to edge (session 101).

Those fills are window-relative (winpart.nostrict.c `func_00205938` flat, `func_00205e30` gradient, from the
window's `xb0` / `xb8`) and the menus' panel windows sit at canvas 0, 512 wide. Off the PS2 a fill that covers
the whole canvas now runs to the view's edges (renderer-spec 5.4 "#465"); text, boxes, lists and narrower
windows stay in the centred canvas, unstretched. **`widemenu=1`** (the default) does this; **`widemenu=0`** keeps
the fills 4:3 for comparisons (host: `KH1_HOST_WIDEMENU=0`). The log says which (`kh1-vita: widemenu=1 ...`,
under `wide=1` only). `wide=0` and `wide=2` have no margin, so nothing changes there. tests/host/winfill_test.c
links the two functions and checks the wide, narrow, `widemenu=0`, 4:3 and zoomed cases (it fails before #465).

**Checked in Vita3K** (VPK 0.8.307 + #465 against 0.8.307, the same pad): under `wide=1` the header, footer and veil
reach both edges (the Load Menu's sides now the veil's grey over the title's white, the field menu's the header's
and footer's blue), the panels' text and boxes in the same place; `wide=2`, `wide=0` and `wide=1 widemenu=0`
give the old picture at every sampled pixel. The tt route (goto=3,0,0, tt_vita.txt, 7,000 frames): every
vpk-perfcount counter within 2 % of batch 110's but gs.snap.pages (0.746 to 0.766 a frame, +2.7 %, a different
base commit), and the HUD grabs at frames 4,600 and 6,600 byte-identical to 0.8.307's. Not checked on the Vita.

Note for Vita3K pad runs: Encore's v3k_run.sh does not add `skipscenes=1` for a pad (hw_run.sh's hw.game hook
does), so pass it.

### #414: the underwater rooms fill the wide screen (2026-12-28)

A player's report: from entering Atlantica on, with `wide=1`, the 3D of scenes and play was 4:3 and moved right, under
a HUD that was still 16:9, with graphical artifacts over the left bar.

**Why.** The room table has a bit for a slow underwater sway (roomload.c sets D_002BC734 from it). It is set in the 17
rooms of Atlantica and in Agrabah's room 17, and nowhere else. In those rooms sceneeff.c `func_001032b0` copies the 3D
target into the Z area each frame and draws the copy back as 16 swaying columns. The columns come from C and already
span the view. The copy is a static packet (D_002A5CE0, 16 strips), and it stayed 512 wide: it took the left 512 of the
view's 678 columns and put them where the 4:3 canvas lies, 83 columns from the view's left edge. So the picture moved
right by the margin, lost its right quarter, and both sides showed what the copy had not written. Those bars were plain
black in our runs. The player's artifacts are most likely older contents of that buffer: not reproduced, but the copy
now writes every column the sway reads.

The packet was missed because it has no send of its own. The sway builds a chain at run time and queues the packet in
it by reference (dmapool.c `func_00106cd0`, a REF tag), while host/null/dmawalk.c matched host/port/fullscreen.c's rows
against the start of a send only. The lens grid sends the same data by a tag of its own (D_002A5FD0), which had a row.

**What changed.** A row can now name data that a chain queues by reference (`KH1_FS_REF`, platform/fullscreen.h). The
walk stretches those qwords alone, not the chain round them, and only in a send that has no row itself, so the lens
grid is drawn as before. The row also keeps the packet's own offset: its strips lie 1.5 pixels left of their texels,
and stretching that offset too would have made it 1.985 pixels, which blends every pixel from two texels and leaves the
last column the sway reads unwritten. With the offset kept, each pixel of the copy is one texel, as on the PS2 (to a
sixteenth of a pixel, by which the stretch rounds a strip's edge).

It follows `wide=`; there is no switch of its own. With `wide=0` and `wide=2` the table is not in use, so nothing
changes there. The rows' check, tools/host/fscheck.py, now also walks the packets queued by reference (19 of them, all
the sway's) and fails on the table without the new row. tests/host/fullscreen_test.c runs the real table under the walk
with the sway's chain and the lens grid's send.

**Checked in Vita3K** (this fix against batch 135's build, the same pad and frames; the window is 1,920 wide, so the
margin is 234). Atlantica's rooms 1, 0 and 15 (`goto=9,1,51;9,0,2@4350;9,15,49@5550`) under `wide=1`: the bars were 216
to 232 pixels at each side and the picture 236 to 240 too far right; now there are no bars, and the middle of the
picture is where `wide=0` has it, to the pixel. Two pictures 63 frames apart, half the sway's period, still show it: the
walls at the two sides move opposite ways, by 6 to 10 pixels. Under `wide=0` all five pictures are the old build's at
every pixel. Agrabah's room 17 (`goto=8,17,57`) had the same bars and shift and has neither now, as far as its dark
walls show it. Deep Jungle's room 2, which has no sway, is the old build's picture at every pixel. Not checked: a real
Vita, and Atlantica's other rooms, which take the same path.

### #546: a pixel of the wide picture is one texel again (2026-12-29)

With `wide=1`, the default, every picture was a little soft from side to side, against `wide=0`'s.

**Why.** The 3D picture reaches the display through one copy, the packet D_002A6890: 16 strips, X 0 .. 512, u 0.5 ..
512.5, filtered. The half texel is there so that a pixel reads the middle of its own texel. The wide view's stretch
(host/port/canvas.c, x 1.3235 at 960 x 544) took that u as a whole, so the half texel grew with the distance: 8
sixteenths became 10 or 11. Each pixel then read 0.125 to 0.19 texel too far right, and the filter mixed that much of its
right neighbour in. On console pictures (0.8.325's `sd` run, the display fitted against the 3D target) a pixel was 0.849
of its texel and 0.150 of the next; `wide=0` gives 0.985 and 0.011.

**What changed.** A row of host/port/fullscreen.c says how far its packet's X and u lie apart on purpose (`off`, in
sixteenths; #414 had it for the sway's copy only), and the stretch takes the distance alone: the offset is taken off
before it and put back after it (canvas.c `kh1_canvas_stretch_x_off`, `kh1_canvas_stretch_u_off`). X and u then go
through the same rounding, so u - X is the packet's own at every edge of every strip, with nothing left over. The frame
copy's offset is u's, so its X does not move and the view's first and last columns stay covered. #414's sway takes the
same way now, and is exact too where it was up to a sixteenth out.

Every row with a u, at 960 x 544; the numbers are where a pixel reads, in texels from its own texel's left edge (0.5 is
the middle; 1.5 the middle of the next one, for a copy that lies a column to the left on the PS2 as well):

| row | packet | 4:3 | wide, before | wide, now |
|---|---|---|---|---|
| frame copy | D_002A6890 | 0.5 | 0.625 - 0.69 | 0.5 |
| copy into the Z area (lens grid) | D_002A5FD0 | 1.5 | 1.94 - 2 | 1.5 |
| copy into the Z area (sway) | D_002A5CE0 | 1.5 | 1.44 - 1.5 | 1.5 |
| spin copy | D_002A4ED0 | 1 | 1.31 | 1 |
| stored frame back | D_002B66B0 | 0.5 | 0.69 | 0.5 |
| spin strip (turned; X from C) | D_002A4FC0 | u's half texel | 0.69 | 0.5 |
| stored frame, cross-fade, zoom, tint | D_003DAE30, D_002B65E0, D_003DAF60, D_003DB050 | 0, not filtered | the same | the same |
| menu capture, depth blur captures | D_002B6760, D_002A5A90, D_002A5620 | half size, on purpose | the same | the same |
| menu blur, depth blur | D_002A4B60, D_002A5AC0 | spread, on purpose | the same | the same |

The spin copy (the script's screen spin) reads half way between two texels on the PS2 too, so that stays. The spin strip's
0.5 is its u's own half texel: C makes its corners as whole pixels, so at `wide=1` its pixels still read 19 to 29 sixteenths
in (22 to 32 before, 16 on the PS2), during a screen spin only. The lens grid's copy and the stored frame also gain the last
column they lost to the stretched offset.

**Switch.** `widecopy=1` is the default (host/vita/keys/keys_gpu.c); `widecopy=0` gives the pictures as before, #414's
sway included. The host reads `KH1_HOST_WIDECOPY`. The log has a line a window, `kh1-vita: widecopy=1: N full-screen
copies, their own half texel kept`. With `wide=0` and `wide=2` nothing is stretched, so the switch changes nothing.

**Checked.** tests/host/fullscreen_test.c sends each row's packet shape through the walk and asks every pixel column of
the view which texel it reads: the packet's own place, at every strip's edge. It refuses the five changed rows as they
were before, and ten other faults put in on purpose.

In Vita3K, `widecopy=0` against `widecopy=1` on the same frames at `wide=1`. In a scene the held window pictures give the
display's own 678 x 448 pixels back (the window shows them with the nearest texel), so the old picture can be fitted as a
mix of the new one's columns. The field menu reaches the window through a linear filter, so its row is rougher:

| place, frame | own column | right neighbour | rms left (old - new itself) | step from a column to the next |
|---|---|---|---|---|
| Traverse Town, 3600 | 0.839 | 0.161 | 0.45 (1.69) | 10.9 % more |
| Traverse Town, 4000 | 0.836 | 0.162 | 0.47 (1.19) | 13.0 % more |
| Atlantica 9:3 (underwater), 3690 | 0.844 | 0.155 | 0.80 (2.23) | 7.1 % more |
| Accessory Shop, 3590 | 0.844 | 0.156 | 0.49 (2.40) | 9.5 % more |
| field menu, 3640 | 0.866 | 0.127 | 0.81 (2.11) | 8.6 % more |

The neighbour's share changes from strip to strip as the arithmetic says (0.125, 0.156 or 0.188; correlation 0.95 and
0.96 at Traverse Town's 3600 and 4000, 0.62 at 3001). Against `wide=0`'s picture of the same frame, the step from a column
to the next was 90 to 97 % and is 99 to 103 % now. The first and last columns stay covered.

Against the build before the change (94bf26a4): with `wide=0` ten pictures (Traverse Town 3001, 3600, 4000 and 4500, its
second district 3600, 3900 and 4500, Deep Jungle 3300, 3600 and 3900) are the same files; with `wide=1 widecopy=0` so are
Traverse Town's four.

**Not checked:** a real Vita; and on screen, the fade of a stored frame, the script's screen spin and a menu's blurred
background (whose rows are unchanged). Vita3K shows a stored frame black, so that row rests on the test and on the packet's
own numbers.

## The mod menu (2026-10-31)

**2026-12-03: superseded by docs/port-menu.md.** The menu now has three tabs (Settings, Gameplay, Debug), opens by
the centre tap or L + R + START (`menuopen=`), no longer has the Renderer and 3D internal resolution rows, and asks
for a second press on Restart / Quit. START in a cutscene opens the cutscene pause menu instead of skipping
(`scenepause=1`). The text below is the history of the 2026-10-31 to 2026-12-02 menu.

A tap in the middle of the front touch screen (the middle third each way, let go within 0.6 s) pauses the game and
opens the port's options (host/vita/menu.c). The PS2 had no touch screen, so the game never reads the front one.
D-pad up / down picks a row, left / right / circle / cross change it, Start or Triangle closes; on the screen a tap
on a row changes it (its left third steps back) and a tap outside the panel closes. Closing writes config.txt: each
key the menu owns (`wide rcam rcaminv fps swapox reartouch volume latewait renderer strip skipmovies distart skipscenes rscale`) is
rewritten in place, every other line (comments included) kept as it was.

0.0.45: the menu has two tabs, **Main** (the rows below but the last) and **Debug**, and L / R (or a tap on a tab's
name) go from one to the other; each tab keeps its selected row. Since 0.0.60 "Skip cutscenes" is in the Debug tab.

| Row | config.txt | Live? |
| --- | --- | --- |
| Widescreen: 16:9 wide view / 4:3 stretched / 4:3 black bars | `wide=1/2/0` | yes (the wide view needs the GPU picture) |
| Right stick camera: free / left-right only / off | `rcam=1/2/0` | yes |
| Camera left / right: normal / inverted | `rcaminvx=1` | yes |
| Camera up / down: normal / inverted | `rcaminv=1` | yes |
| FPS counter: off / on | `fps=1` | yes |
| Swap circle / cross | `swapox=1` | yes |
| Rear touch as L2 / R2 / L3 / R3 | `reartouch=0` turns it off | yes |
| Volume, 0-100% in tens | `volume=N` | yes (sceAudioOutSetVolume) |
| Frame catch-up | `latewait=1` turns it off | yes |
| Renderer: GS path / native | `renderer=gs/native` | after a restart |
| Status strip | `strip=1` | yes |
| Debug tab: Skip cutscenes: off / START skips | `skipscenes=1` (host: `KH1_HOST_SKIPSCENES=1`) | yes |
| Restart game / Quit game | | sceAppMgrLoadExec("app0:eboot.bin") / exit; unsaved progress is lost |
| Debug tab: Skip movies (CGs) | `skipmovies=1` | yes: every movie (the opening, the title's demo, the endings) ends as it opens, as `movies=0`'s stub does, so a new game goes from the title straight to the Dive's first room; turned on while a movie plays, that movie ends when the menu closes (host/port/movie.c `kh1_movie_skipall`, `kh1_movie_skip_now`) |
| Debug tab: Destiny Islands: debug choice scenario | `distart=1` | from the next boot (the tab's Restart game applies it): title and New Game by themselves, then (0.0.47) a jump straight into the Dive's Destiny Islands room after the door, sword kept and shield given up, ~2 minutes from the boot, then your controls (main.c `di_start`, host/null/room.c, the save image `app0:data/di_start.sav`; without it the whole route, ~15 minutes) |
| Debug tab: 3D internal resolution: Current / SD 448p (PS2) / qHD 544p (Vita screen) / HD 720p | `rscale=` (1, 1.2143, 1.6071; 0.25-2) | from the next boot (the tab's Restart game applies it): the 3D, display and Z-as-colour targets are made at that size against the PS2's 448 rows (pipes.c `kh1_render_scale`, target.c); "Current" keeps the boot's value. Above 1 the targets take more GPU memory and the GPU more time a pixel; the CPU threads' work is the same |

Skipping cutscenes (`skipscenes=1`, host/port/sceneskip.c): START during an event scene (the script VM's event,
`D_0037A378` bit 1, which also gives the game's tinted event pause) sets bit 0 of `D_0037A378`, Final Mix's own skip
run: the frame's time is 128 instead of at most 5, so the script's waits, moves and tweens end at once, its message
windows, voices, sounds and effects are left out and the screen stays black; the script still runs every
instruction, so the flags, items, party, room and positions are those a full play leaves. The script's lib 477
(`func_001d87d8`) or the next room's script load ends the skip run; if the event ends with it still on, the port
clears it. When the skip run ends the port also resets the message windows' bookkeeping (`func_001caae0`): a skip run
takes windows down without their close callbacks, so a window open at the START would otherwise block the next event
that uses its template (in Vita3K the Dive's sword pedestal hung). START is not taken while a choice waits for its
answer or comes up; a skip run that reaches a question ends there, so the player sees it and answers it
(`skipguard=1`, docs/skip-run-windows.md, #536). Checked in Vita3K on the Dive route
(tests/host/pads/dive_en.txt to frame 34,000): the intro and the second station's landing skipped, every later event
and the room change to dh00_03 as in a full play. START during a movie
the event script plays (the opening, the endings) fades it out and ends it as the stub's movie ends; the title's
attract demo and FFX-2 trailer keep the game's own skip. A START that skips is kept from the game until let go;
in the event pause, menus, battles and choice screens START is the game's as before.

How the pause works: main.c's vblank (`kh1_host_vblank`) polls the tap once a frame; on one it waits for the GS
worker, the recorder and the GPU frame's thread to finish their queues (`menu_pause`), then the game thread stays in
`kh1_vita_menu_run`, which draws the last picture with the menu over it (display.c's draw) each vblank. Everything
the options change is then the game thread's to change. The sound's threads keep running. After closing, the
menu's buttons are kept from the game until every button is let go (pad.c), so Start or circle does not reach it.

The wide view live: `kh1_view_init`, `kh1_null_hud_wide`, the full-screen stretch and the recorder's view margin
are parameters read each frame or send (host/port/view.c, host/null/plat_null.c), so the menu sets them again
(4 / 3 and margin 0 for the 4:3 modes, the identity stretch). Not yet checked on a Vita.

The FPS counter counts whole pictures (a frame copy, the GPU path's latch or the software present) each half
second.

**The free camera** (`rcam=1`, the default from 2026-10-31). The game turns its field camera with L2 / R2 only
(fieldcam.c `func_00178e10`: `D_00362680.y`, the yaw, 2 degrees a time step) and never lets the player pitch it:
`D_00362680.x`, the pitch, is the room's (`D_00362660.x`), raised by the wall / ceiling checks in `func_00177ef8`
and pulled back to the room's 3 % a step. On the port (`#ifndef KH1_PS2`, so the PS2 build is unchanged),
`func_00178e10` asks `PlatCamStick` (platform/pad.h) for the right stick's turn: x turns the yaw (full tilt 2
degrees a step, the L2 / R2 speed), y the pitch (1.5 a step, between -20 and 80 degrees). The pitch is kept as an
offset from the room's, which the pull-back then returns to instead (so the camera stays where you put it), and
reset with the camera. The stick is kept from the game, so it no longer moves the command menu's cursor (the
d-pad still does). It works wherever the game's own L2 / R2 turn does (not during lock-on or events: the same
gates). `rcam=2` keeps the older L2 / R2 emulation, left / right only.

Not added: a frame-rate cap (the game's logic is one vblank a frame, so a cap would slow the game down rather than
smooth it; frame catch-up is the related switch). `sndprio=` stays a config.txt key for now. With `present=1`
(the default), display.c's draw skips frames with no new picture; while the menu is up
(`kh1_vita_menu_overlay()`) it draws every vblank instead. The FPS counter alone needs no extra draws: it is drawn
again with each new picture.

## Memory card (session 140)

host/port/mc_dir.c answers include/platform/mc.h from a folder: memory card 1 is
`ux0:data/kh1/mc0` (config.txt `mc=`), the host runner's is `KH1_HOST_MC=DIR`. A save is what the PS2
card holds, one directory per save: `BISLPS-25198-NN/` with `BISLPS-25198-NN` (the 0x16c00-byte
image), `system.bin` (the 60-byte head the load screen lists), `icon.sys`, `mc_icon.bin`,
`mc_copy.bin`, `mc_del.bin`. The game's own src/memcard/ steps read and write them, so saving in the
port writes the same files (run on a copy of the saves you care about). No folder: no card, as before.

**Your PS2 saves**: `python3 -I tools/host/ps2mc.py list Mcd001.ps2` lists a PCSX2 card file
(`~/Library/Application Support/PCSX2/memcards/` on a Mac), `extract Mcd001.ps2 mc0` copies every
`BISLPS-25198-*` save into `mc0/` with the card's times (the load screen opens on the newest). A
PCSX2 folder card needs no tool: copy its `BISLPS-25198-*` directories. Only Kingdom Hearts Final
Mix (SLPS-25198, the English patch included) saves load: the US / European Kingdom Hearts
(`BASLUS-20370`, `BESLES-...`) is another game build with its own directory names and save version
(the head's 0x01317F14), which this one's load screen does not list.

**Checked (2026-10-27)** with the user's card (kh1-test/memcards/KH1_FM_save.ps2: saves 04, 05, 06,
level 100) on the English disc: tests/host/pads/load_en.txt picks LOAD, slot 1 lists the saves with
the newest (06) under the cursor, and it loads into the field (party HUD; the host draws no 3D); the
run reads but writes nothing. **In Vita3K** (the same day, the VPK installed as KHDC00002 beside the
main install, the saves in ux0:data/kh1/mc0, the Japanese ISO): kh1.log says `memory card 1:
ux0:data/kh1/mc0 (found)`; at the title DOWN, CIRCLE (LOAD), CIRCLE (slot 1), CIRCLE (the newest save)
loads into the field at 27-60 fps: the command menu (Attack / Magic / Items / Save) draws, the party's
portraits and the HUD panels are garbled textures, and the Load Menu's windows and text do not draw
(the GPU path's 2D, not the card). *2026-11-08, vitaGL:* both draw right now (native-plan.md "Playthrough status"). The world map (wm.x) and the gummi ship (gb.x), the summons (xs_*.x)
and limits (xl_limit.x) are overlays with no native C yet, so a save there or a call into one still
stops the port.

**The packager's segment pad** (session 140): vita-elf-create puts ~3 KiB of import / export tables
after the code segment; when the code ended 1,168 bytes short of the data's page it failed ("segment 1
overlaps"). tools/vita/build.py now links a `.rodata` pad when less than a page is left.

## In Vita3K (2026-10-26)

Vita3K v0.2.1 4232-92bda548 on an M3 Mac (macOS 14.6.1, MoltenVK), firmware 3.74, the Japan Final
Mix ISO, `Vita3K --frontend sdl -r KHDC00001`, log level ERROR (its TRACE default filled the disk).

- **First runs: a crash in the first second**, in the sound update (sndctl.c vd01 through
  func_0011d7e0, a slot whose position pointer was 0x14). The host runner on the same ISO crashed in
  the same place: the real disc's first room-independent load had never run on any host.
  func_0010fc98 (framectl.c) copies allarea.nam (6112 bytes) to D_004D6B10, whose PS2 extent runs
  through D_004D6B20's table to 0x4D8E40; bss_004D.c defined only its first 16 bytes, so on the host
  the copy ran over the sound slots (D_004E3458). D_004D6B10 is now the whole 0x2330 bytes and
  D_004D6B20 a name inside it (portability.md's rule); kh1.elf is byte-identical. layoutcheck /
  relcheck could not see it: the length comes from the file. Also: the 32-bit host's fopen refuses
  the 3.3 GiB image, so host/port/cd_image.c uses fopen64 / fseeko64 there.
- **After the fix: no faults.** `title=-1` (stay in the title state) and the default (a new game)
  both run with no fault for 30 to 75 s. The new game reads 34 files (3225 sectors) by frame 60 and
  then runs its frame loop: about 22 DMA sends and one frame copy shown a frame. The host runner
  does the same on the ISO for 5000 frames, x86 and ARM (qemu) alike.
- **About 10 frames a second** in Vita3K on the M3 with the new game, 20 at the title: the software
  present (a GS model read per pixel) and the chain walk, emulated. Not a measure of a real Vita.
- **The picture is black**, as expected: no title (the overlay), no 3D. The status strip moves.

## Speed (session 135, 2026-10-26)

Vita3K showed the title at ~20 frames a second, ~6.5 once the large art was up. The game itself is
not the cost: the host runner takes 0.05 s for 600 title frames without the picture. All of it was
the software GS model drawing each frame (host/null/gsmem.c) and the present:

- **Every pixel's address through the swizzle, and two divisions** (the DDA's `lerp_floor`, a
  library call on the Cortex-A9, which has no divide instruction). Each frame draws the frame copy
  (16 strips of 32 x 448 from the 3D target, CT24, bilinear in TEX1 but point-sampled here), the
  3D target's clear (16 strips of 32 x 384) and the art, then the present read 512 x 448 pixels
  again one by one. Now each sprite builds two short tables: the frame's addresses as a column
  part plus a row part (`addr_split`: the CT32 / CT16 / CT16S block and in-block numbers are bit
  fields of x and y that do not overlap, so the address is a sum while the block number does not
  wrap at 0x4000; T8 / T4 and the Z formats keep the per-pixel swizzle), and each column's and
  row's texel. The tables are kept per rectangle, so the 16 strips reading one texture build its
  table once.
- **Three loops of their own** in kh1_gsmem_flat_sprite for the title's shapes, into a CT32 / CT24
  frame with no FBMSK: an unblended untextured fill (the clears), an unblended texel-for-pixel
  copy from a CT32 / CT24 texture with DECAL or MODULATE by 0x80 (the frame copy), and a cached
  texture or an untextured fill with any blend and the alpha test (the art and the fades; the
  texture cache's copy is taken before the draw, as the general loop reads it).
- tex_scan (a textured draw's page stamp, asked twice a draw) remembers its last answer until a
  page mark moves.
- **The log**: the chain walk prints a "dma ch" line per send, ~7 a frame. dmawalk.c's
  `kh1_dma_quiet` drops that line; the Vita sets it unless config.txt says `trace=2` or more (the
  host: `KH1_HOST_QUIET=1`). In Vita3K no printf reaches kh1.log at all (session 134: only main.c's
  `vlog` lines do, the funopen'd stdout never writes), so today this saves only the formatting; it
  is needed before printf is routed to the log.
- **The present is drawn by the GPU** (host/vita/display.c): the display buffer read once with
  `kh1_gsmem_read_rect` into a 512 x 512 GXM texture and drawn as one bilinear quad through the
  canvas map by vita2d (vitasdk's 2D library, whose shaders come compiled; the port's own Cg from
  shadergen.c still has no compiler in vitasdk, docs/vita-port-plan.md). Before, the CPU wrote all 960 x 544 pixels
  point-sampled. The status strip is drawn with it (and redrawn with the last picture when no frame
  copy came for 30 vblanks).

Measured on the fake disc with the user's dktitle.x (the title's frame loop without its art):

| | before | after |
|---|---|---|
| host runner, 600 title frames, KH1_HOST_SHOT=64:36 (x86, -O1) | 9.5 s | 0.77 s |
| one title frame's GS work (clear, copy, present read), ARM -O2 under qemu-arm | 130 ms | 4.7 ms |
| the same plus a full-screen blended T8 art layer (after: through the caches) | ~205 ms | ~16 ms |
| ARM runner under qemu-arm, 600 frames | | 4.3 s, every shot equal to the old x86 code's |

The pixels do not move: tests/host/gsfast_test.c draws 600 random sprites (the title's shapes and
every other) from the same memory with the fast paths on and off (`kh1_gsmem_fast(0)`) and compares
all 4 MB, the answer and the counters, plus kh1_gsmem_read_rect against kh1_gsmem_read_pixel and the
memo against a write and a draw (three deliberate breaks caught). Outside the repo, ~25,000 random
sprites gave the same memory as the session 133 gsmem.c linked side by side (its symbols renamed),
with and without the caches. **Not measured in Vita3K or on a Vita yet**: qemu's numbers are only
relative, the real art's sprites are unknown here (the fake disc has none), and the frame pacing
still waits for the Vita's vblank after each game vblank, so the title reaches 60 only when a
frame's work fits in 16.7 ms.

**In Vita3K** (the same Mac and disc as session 133, two minutes each, frames a second from the
watchdog lines):

| title stage | session 133 VPK | session 135 VPK |
|---|---|---|
| the logo (to frame ~960) | ~20 | ~60 |
| the art starting to fade in | ~8.5 | ~21 |
| the art up (steady) | ~6.7 | ~13 |

No crash in either. The art stage is still far from 60: its draws are not the fake disc's, so they
need profiling on the real disc. The watchdog line now also gives, of each 2 s, the ms spent in the
vblank wait and in the present; the rest is the game and the chain walk (the GS model's drawing).

**On the real disc** (the host runner with the user's image, START at frame 1300, 2000 frames,
KH1_HOST_SHOT=640:362; callgrind over frames 1700-1800, the menu up over the art):

- **The menu text was never drawn.** dktitle.x's menu lines (func_00f201c8: a 4-vertex TRISTRIP, the
  alpha fading to the right) and their bars (func_00f203a8) give TEX0 CPSM 1 (CT24), which the GS
  model refused as a CLUT format. The entries hold the glyphs' coverage in their alpha (CBP 0x38F5:
  black, alpha 0 .. 0x80), so CPSM CT24 is now read as CT32 (`cpsm_of`, gsmem_test checks it), and
  the strips' rectangles fill through gs_quad (gsregs.c) with each pixel's colour between the four
  corners'. NEW GAME / LOAD / SPECIAL MOVIE now show.
- **Every texture and CLUT is uploaded again each frame** with the same bytes (~800,000 pixels:
  two CT32 512 x 192, a T4 512 x 384, the menu's eight 512 x 32, two CT24 512 x 192 into the 3D
  target, the CLUTs). Each moved the pages' stamps, so the present's texture cache read 2.7 million
  texels back a frame to hash them. A write that stores the bits already there now keeps the stamp
  (`mark`): the run's 13,318 textured draws became stamp hits, 0 texels hashed after the first.
  The uploads keep each rectangle's addresses (`trx_addrs`, a 4 MB store) and write CT32 / PSMT8 /
  PSMT4 pieces in one loop (`trx_bulk`).
- One full-screen blended layer reads a render target's CT24 texels (not cacheable) and went through
  the general loop; the art loop now reads CT32 / CT24 texels in place, takes the quads (weights a
  column / row instead of two divisions a pixel), and the art's own blend ((Cs - Cd) x As + Cd from
  a palette or CT32 texels) has a loop of its own.

| real disc, frames 1700-1800 | instructions a frame (callgrind, x86 -O1) |
|---|---|
| before (no text drawn) | ~570 M |
| text drawn, stamps kept | ~277 M before the last two items |
| host run, 2000 frames with shots | 61 s -> 39 s -> 29 s |

Every one of the 1991 shots is byte-identical through each step (old against new binary), and
gsfast_test now also covers quads, uploads in random pieces over drawn pages, and denser texels
(each deliberate break tried is caught). What is left is mostly the four full-screen blended art
layers (~785,000 blended pixels a frame) plus the frame copy and clear: the CPU model's floor. The
real fix for that is the GXM renderer, not more of this model. Not yet measured in Vita3K.

## The GPU renderer (session 136, 2026-10-26)

Since session 136 the picture is drawn by the SGX543 (host/vita/gxm.c), not by the GS model on the CPU.
The recorder (host/null/pipes.c) takes each GIF kick and transfer, include/platform/gxmrec.h turns a
frame of them into GXM calls (scenes on each render target, texture and palette uploads, programs,
uniforms, draws), and gxm.c runs them with sceGxm on vita2d's context; the display target is then drawn
as one quad into vita2d's scene. The GS model keeps GS memory (uploads, page bookkeeping) but draws no
pixels. `gpu=0` in config.txt brings back the software picture.

**Shaders are compiled on the device.** vitasdk has no shader compiler, so the Cg that host/port/shadergen.c
writes is compiled at run time by Sony's SceShaccCg through vitaShaRK (libvitashark, already in vitasdk).
It needs **`ur0:data/libshacccg.suprx`**, which is not in this repository and must never be committed
(Sony's binary). Get it as the PSM runtime's module, decrypted: see
[AnimMouse/SceShaccCg](https://github.com/AnimMouse/SceShaccCg) (thanks) or the ShaRKBR33D plugin. In
Vita3K on a Mac the folder is `~/Library/Application Support/Vita3K/Vita3K/fs/ur0/data/`. Without it,
only shaders already in the cache can be used, and the app falls back to the software picture when the
vertex shaders are missing.

- **The cache**: each compiled program is kept as `ux0:data/kh1/shaders/<FNV-64 of its source>.gxp`, so
  a shader compiles once (the first sight of a new one is a frame hitch, ~0.4 s in Vita3K).
- **vitaShaRK's size argument**: `shark_compile_shader_extended(src, &size, ...)` reads `*size` as the
  source's length (0 gave "fatal internal error" in s136a). The host mock enforces it.
- **Frame reads** (programmable blending: a FETCH blend or a per-bit FBMSK, renderer-spec 4.13 "Session
  128"): SceShaccCg's own diagnostics give the form, `__nativecolor void main(...)` with
  `__regformat unsigned char4 dst : FRAGCOLOR` and `out __regformat unsigned char4 ocolor : COLOR`
  (bytes, not / 255). The `__nativecolor` keyword needs SceShaccCgExt's extensions: gxm.c tries
  `shark_init` (the extensions) first and `shark_init_simple` after (`shacc_ext=0` skips the first).
  When a frame read's shader still fails, it draws a stand-in (FBMSK written whole, and the
  fixed-function blend when blend.h has one); only a true FETCH blend with none (e.g. ALPHA 0x4D,
  Cd x As + Cd) is skipped.
- **The log**: the watchdog's `gpu:` line (ms in gxm.c, frames, scenes, draws, skipped) and `cpu:` line
  (ms recording kicks, building and submitting the frame's commands, presenting, and the slowest frame
  of the 2 s with its vblank wait left out). The rest of the 2 s, less the vblank wait, is the game and
  the chain walk.
- **The host check**: `tools/vita/gxmcheck.sh [ISO] [FRAMES] [EVERY]` builds gxm.c with vitasdk's headers
  against a mock sceGxm (tests/host/gxm_mock.c: shaders run with kh1_shader_run, a software rasteriser
  with GXM's rules) inside the host runner, and compares the display and the 3D target with the GS
  model every EVERY frames. Fake disc, 1500 frames: 15 checks; the 3D target matches on all, the display
  differs in one row (y 1, up to 88 levels) on 3 of them, the same with gxm.c and shadergen.c as of
  0432040 (so not from the changes below; not traced yet).
- **Skips are logged**: each reason's first case in full (`kh1-gxm: first skip, ...`: the ring, the
  target, the depth buffer, the scene, the pipeline, the texture, the range, the state) and the counts
  every 600 frames (`skipped so far`).
- **Memory**: surfaces (targets, depth) take CDRAM's 48 MiB first and LPDDR's 32 MiB when no CDRAM block
  is large enough (the new game's 768 x 1135 depth found none: 3% of draws were drawn, 93% after).
  Render target objects are kept for up to 32 sizes, the least recently used one dropped, never one
  used this frame.
- **Whole pictures only**: the GPU draws a frame's calls at the next vblank, so the display target can
  be shown half drawn (the new game's text flashed). At each frame copy (the game's DISPFB switch,
  display.c's `kh1_vita_frame_copied`) the display target is copied by a GPU scene into a target of its
  own (`kh1_vita_gxm_latch`), and only that one is presented.
- **Palettes at the draw's CSA**: a 4-bit draw reads the CLUT buffer at its own CSA whether or not its
  TEX0 loads (CLD 0 reuses the buffer). The recorder bound only the last load's palette, so the new
  game's menus showed valid but wrong kana; pipes.c now compares each indexed draw's entries
  (kh1_gsmem_clut) with the bound slot's and binds theirs (`kh1_cmd_palette`, a CLUT command never
  read back), as present.c's `pal_for` does for the software picture.

In Vita3K (M3 Mac): the title and its menus hold ~60 fps (slowest frames ~15 ms; was ~20 fps with the
software picture); the new game's settings menus (difficulty, camera, vibration, sound, the summary)
show the right text at ~50-60 fps, and the new game runs on, black where its 3D would be (the VU1 path
is not replaced). The remaining skips (~5% of draws in a 7,000-frame run) are mostly textured points with the "region t"
sampler (no shader yet), a target sampled while drawn into, and one 0-wide target. **Not checked yet**: a real Vita; whether the
frame-read shaders compile with the extensions; colour load behaviour between scenes, the region clip's
granularity, a CT32 target sampled as a texture (its alpha read back doubled; since 2026-12-29 the shader
reads it on the PS2's scale: `tgtalpha=`, docs/target-snapshots.md), points and lines. Vita3K logs one `sceGxmTextureSetMinFilter` UNSUPPORTED and an
`EXC_BAD_ACCESS` a frame that it handles itself (its own memory tracking, the game runs on).

## The 3D path (session 137v, 2026-10-27)

The game's 3D (the rooms' meshes, the characters, the lens grid) reaches the GS only through VU1: the
channel 1 chains carry VIF codes that fill VU1's data memory and start its microprograms, which
transform, light, cull and clip and XGKICK GIF packets (PATH1). host/port/vu1.c now runs that machine:

- **VIF1** keeps its registers across sends (CYCLE, MODE, MASK, ROW, COL, BASE / OFST / TOPS / TOP /
  ITOP / DBF) and runs UNPACK in every format (masks, offset and difference modes, skipping and filling
  writes, FLG / USN; V2 sets z = x and w = y, V3's w is the next element), MPG, MSCAL / MSCALF / MSCNT
  (TOP = TOPS, ITOP = ITOPS, DBF toggled, TOPS = BASE or BASE + OFST). The programs are the user's own
  bytes (uploaded by the chains), never this repository's.
- **VU1** is an interpreter with the timing the hand-scheduled programs rely on: a pair a cycle, a
  stall when a VF field written less than 4 cycles before is read, MAC and clip flags seen 4 cycles
  after issue (a FIFO), Q 7 cycles after DIV / SQRT (13 for RSQRT), P 18, a branch on a VI that an
  integer instruction in the pair before it wrote sees the old value, the lower instruction reads the
  registers before the upper one writes, VU floats (no inf / NaN / denormals). vf00 is (0, 0, 0, 1)
  from the start (without it every Q was 0 and every vertex landed at 0, 0).
- **XGKICK** copies the whole packets (to EOP) out of data memory; host/null/dmawalk.c hands them to
  the same GIF reader PATH2 / PATH3 use, so the register file, the GS model and the GPU recorder see the
  meshes as any other draw. `KH1_HOST_VU1=1` turns it on in the host runner (N > 1: verbose levels,
  `KH1_HOST_VU1_FRAME=F` dumps frame F's kicks, `KH1_HOST_VU1_SNAP=R` writes run R's start state to
  vu1_snap.bin), the Vita's `vu1=` (default 1).

Findings, each found on the real disc in Dive to the Heart's first station (frame 6399 of
tests/host/pads/dive.txt; the game draws on odd frames only, 30 fps):

- **The walk padded DIRECT and MPG data to a qword.** Room meshes put DIRECT anywhere (e.g. the code at
  0x95e9808, its data at 0x95e980c): padding desynced the stream ("not a VIF code", runaway programs).
  VIF data follows its code with no padding; the walk no longer pads.
- **The VI backup is for integer instructions only.** PCSX2's rule (a branch reads a VI as it was
  before the pair just before it) applied to FCAND / FCOR / FMAND as well culled nearly every
  triangle: P0 (the stations' floors) tests backfaces with `fmand vi13, vi13` then `ibne vi13` in the
  next pair, and clips with chains of `fcor vi01` / `ibne vi01`; every Dive program has the pattern
  (P0, P1, P2, P3, P4, P6, P7, P11 ... P20). With the flag instructions' VI seen at once the floor,
  Sora, the sword and the effects come out where the GS shows them.
- **Visible vertices have w > 0**: P0's CLIP is against |w|, and a vertex with w < 0 sets -z, so a
  floor strip behind the camera is (correctly) all ADC.
- **Sora's textures stream into the slot capture's pages** (TBP 0x3600, CLUT 0x3700, PSMT8 128 x 128,
  uploaded before each part), the GS memory the shadow's capture pass renders to. The recorder sampled
  the target's pixels (a garbled rainbow) and read the palette back from it; host/port/cmdbuf.c now
  marks GS pages an upload writes after the target's last draw and takes those textures and CLUTs from
  GS memory (the caches).
- **The GPU mock scribbled an unstored depth buffer.** A scene that only tests depth (the walls, ZTST
  ALWAYS) neither loads nor stores it; on the GPU the memory keeps the earlier store, which the next
  scene loads. tests/host/gxm_mock.c now leaves it (it made the platform fail its depth test).
- Program use per drawn frame (frame 6399): 730K instruction pairs (794K VU cycles, 2.6 ms of the PS2's
  VU1): P0 268K (the floor), P18 222K (Sora), P4 86K (the walls, clipped into fans), P11 84K, P10 42K,
  P1 21K, P2 8K. No skinning programs (P13 / P14 / P17) run in Dive.

**Speed: too slow for the Vita as it is.** The interpreter costs ~435 host instructions a pair (callgrind
over P0 / P4 / P18 snapshots; 30 ns a pair on the x86 host), ~0.3 s of CPU a drawn frame on the
Vita's A9 by that count. The plan: (1) VIF1 / VU1 and the GS feed on a second core (the game thread then
only queues the chains), (2) the programs translated to C at build time from the user's own ELF (keyed
by a hash of micro memory at MSCAL, the interpreter as the fallback and the reference that the
translation is checked against, bit for bit, on snapshots). Until then the Vita build shows the 3D at a
few frames a second.

**Vita3K, 2026-10-27** (branch at c53bb99, Japanese disc, `vu1=1`, `pad=ux0:data/kh1/dive.txt`,
`frames=8000`): the first Dive station draws, Sora on the stained-glass platform with both
pedestals and the dialogue. The title and menus run at about 56 fps; the 3D from frame 5000 at
about 11.5 fps, slowest frame 176 ms (189 ms recording, 169 ms the frame's commands). Found there:
the REGION_REPEAT fragment shader read `u_c` without declaring it, so Vita3K's compiler refused it
and its draws were skipped ("no pipeline"); fixed, with a shadergen_test check. Still open: up to
77k "no texture" skips (the first, target 1 sampled by its own scene), one "no render target"
skip (target 5, rt 7, 0 x 448), and Vita3K's write-protect / EXC_BAD_ACCESS messages, which do
not stop the game. Building the VPK needs `out/gen/data.tsv` from the PS2 build, so a Mac without
ee-gcc builds it in a Linux container.

**The programs as C (session 137v).** tools/vu/vu1_translate.py reads the 22 VU1 programs out of the
user's own ELF (tools/vu/find_vu1.py) at build time and writes out/gen/vu1_tr.c (never committed),
which host/port/vu1.c includes under `KH1_VU1_TR` (tools/host/census.py regenerates it when stale).
The interpreter's timing is resolved statically: each node of the generated code is a pc plus an
abstract pipeline state (pending VF writes, the flag FIFO, Q / P and their latencies, the VI backup,
the branch delay and the E bit), with pending writes nothing reads before they land dropped, dead
values forgotten, the MAC flag computed only by the FMACs whose flag a later FMAND / FMEQ / FMOR reads,
and JR targets taken from BAL links and `IADDIU r, vi00, addr` constants. 20 of the 22 programs
translate (P9 and P21 jump outside themselves and stay on the interpreter; 2026-11-11: all 22 translate,
native-plan.md "VU1: the last programs"). At MSCAL micro memory is
matched against each program's words (cached until the next MPG), so a program the chains change is
never run as C. `vu1tr=` (`KH1_HOST_VU1TR` on the host): 0 the interpreter, 1 the C (default), 2 both,
each run compared register for register and memory for memory (`tr_check`): 0 differences over ~800K
runs to frame 8000 on the host. The four lanes of an FMAC are one NEON operation on ARM (`vu_op`; the
scalar code elsewhere), 0 differences over 757 dumped runs under qemu-arm (`KH1_HOST_VU1DUMP=DIR:N`).
On x86 a pair costs ~5 ns translated against ~35 interpreted; i386 builds take `fpmath=sse` for
vu1.c so both paths round as IEEE single.

**Vita3K, English disc, 3d-e (NEON):** 23 to 24 fps from frame 6400 (the interpreter's was 11.5): of
each 2 s, ~515 ms in VU1 programs (~245 of it handing kicks to the recorder), ~600 ms in the frame's
GXM commands, ~140 ms recording, ~500 ms waiting for vblank. Texture skips fell from ~134K to ~1K
(the loose texture slots raised from 8 to 32). One fragment shader (P8, modulate, ST/Q, REGION_REPEAT
on both axes, fog, discard where GREATER fails) stops SceShaccCg with "fatal internal error" at every
optimisation level (~4,900 skipped draws); `shadertest=1` bisects it, and meanwhile its draws use the
plain wrap.

**3d-f to 3d-i (Vita3K, English disc).** `shadertest=1` showed the "failing" shader compiles at start: the 18
fragment shaders SceShaccCg refused later (all "uv discard-fail greater pre 320 as" plus the region one) were
a heap the English disc's stale frees had corrupted (host/null/pipes.c's caches from malloc, PR #153); with
that fix 0 invalid reads / writes and 0 refused shaders, and every texture of the first station is right.
Restarting the compiler after a failure (`shacc_restart=1`, off) hangs Vita3K (a NULL read in the reloaded
module). Uploads into a target are now written once before the target's next use (GS memory is read as the
frame left it, so each upload of a frame wrote the same bytes and waited for the GPU), and a scene that
neither loads nor stores its depth runs on the spare depth buffer. Still open in Vita3K: the stained-glass
floor (the region shader's draws) is black on every other drawn frame (the cause: one-byte enums, "The
flashing floor" below), with the interpreter as with the
translated programs, while tests/host/gxm_mock.c (now running scenes late, at sceGxmFinish, on memory as it
is then) draws it every frame; and ~310 ms of each 2 s in the frame's transfers (texture and palette uploads,
which Vita3K's texture cache watches). Both are to be checked on a Vita.

**Session 140 (Vita3K, English disc, 2026-10-28; branch at 384164c, main with PR #150 merged).**
config.txt `pad=ux0:data/kh1/dive_en.txt` (the host's own English route: its `goto` lines work here too,
since the Vita plays scripts through host/null/pad.c), `frames=91000`. The run was stopped by hand at
frame 75,283 (4,055 s, ~18.6 game frames a wall second), still advancing: Dive to the Heart played
through and Destiny Islands reached on the Vita build, no stall or crash from the game (two earlier
attempts were cut off by the Mac-side watcher, not by the game). 186 disc reads. Each 2 s window: ~1,100
to 1,350 ms in the DMA walks (VU1 and recording), 280 to 460 ms in the frame's GXM commands, 70 to 90 ms
the game's own code, ~330 ms the vblank wait; slowest frame 723 ms (waiting on the GPU). Shay saw the
**low frame rate and flashing ground and scenery** on the island. The likely cause of the flashing:
257,849 draws skipped for "no texture" by the end (of 4,574,777): 140,064 a palette texture with no
palette, 107,522 a 512 x 256 texture whose slot holds another (slot 10), 5,025 a scene sampling its own
target, 4,125 a target used as a texture before it was made, 1,113 a 2 x 8192 texture (too big or no
format). A draw skipped one frame and drawn the next flickers. xl_limit.x loaded 7 times with no native C;
opn.dat ended at once (no movie decoder). Vita3K repeats one `handle_access_violation` write-protect line
(Address=0x61501400, 973 times) and `Unhandled EXC_BAD_ACCESS` (62,064 in its console), one page every
time, the game unaffected. Logs kept on the Mac in ~/Downloads/kh1-test/vita3k-s140/.

**Session 141: the flashing ground (host gxmcheck with dive_en.txt to 33,000 on the English disc).** Both
big skips of the Vita3K run reproduce on the host's gxm_mock from the same frames (the palette one from
~28,500, as in Vita3K's log), and both were the recorder's tables, not the GPU:
- **"no palette (slot -1)"** (tex0 ...665423600, a 512 x 512 T4 at 0x3600 read from the "slot capture"
  target's memory): the island loads a new 4-bit CLUT (CBP 0x3FDC, CLD 1) for each ground and scenery
  draw, up to 105 distinct palettes in one frame (frame 30,712, with the command cap below lifted). The
  palette cache had 64 slots and never refills one a draw of the frame reads, so every draw past the 64th
  got slot -1 and gxm.c skipped it; which draws those were changed from frame to frame (the flashing).
  include/platform/palcache.h has 256 slots now (256 KiB of LPDDR for gxm.c's palettes). Also: a draw
  that rebinds the slot bound from an earlier frame's load (CLD 0, the same entries) did no lookup, so
  the slot was not marked used and a later miss of the frame could refill it under a draw the GPU had
  still to read (wrong colours for a frame); `kh1_palcache_use` marks it (tests/host/palcache_test.c).
- **"the slot holds another" (slot 10, 512 x 256 T4 at 0x3300)** and draws missing with no skip line
  at all: from ~30,700 a frame has up to 1,435 commands, and cmdbuf.h's `KH1_CMD_MAX` was 1,024: the host
  run lost 174,639 commands by 33,000 (~400 a frame), draws and the TEXTURE uploads among them (the
  texture cache counted a decode as uploaded whose command never reached gxm.c, so the GPU's slot kept
  the old texture). Now 4,096 commands, gxmrec.h's 16,384 calls, ring.h's 512 KiB of uniforms (a slot
  for each command and pass). The run's summary line (`commands: ... N lost`) is the check: 0 lost to
  33,000, and 0 "no palette" skips (18,628 before).
Left: 2,808 "target 6 as a texture: not made", 604 "2 x 8192 too big", 185 "the scene's own target"
by 33,000. Not checked yet in Vita3K or on a Vita (VPK s141a).

## On a real Vita: the white screen (session 137v, 2026-10-27)

Vita3K reached the title; a real Vita stopped on the white copyright screen after 10 disc reads and
crashed at frame ~960 (C2-12828-1, a data abort in dktitle_00f20a78 unpacking an unfilled buffer).
Logged step by step (builds 3d-l to 3d-p; the game's printf now writes the log itself, host/vita/main.c,
since pointing newlib's stdout at it never took): the title's code ran and queued its loads, but every
load it queued had an empty file name, so KINGDOM.IDX found nothing and no read was made.

The cause: the Vita loads the data segment away from its link address (seg 2 at 0x81300000, linked at
0x811c0000; Vita3K loads it where linked). The functions.tsv / defs_host.c / native-overlay aliases
(`PROVIDE(X = sym + off)` in aliases.ld) were absolute symbols, because ld makes an expression outside
SECTIONS absolute, and the relocatable link then kept no relocation to them: 217 names (dktitle's
strings among them) pointed 0x140000 off on hardware. tools/host/census.py now heads aliases.ld with
`LD_FEATURE("SANE_EXPR")`, which keeps them section-relative; `readelf -s` shows no absolute symbol
left in the image's range. **Anything tested only in Vita3K can hide this kind of bug**: run on hardware.

## On a real Vita: speed (session 137v, 2026-10-28)

Build 3d-r on a Vita reached Dive to the Heart at ~2 fps, with the title's menus at 4-5 fps. The
watchdog's "split" line (host/vita/main.c) divides each 2 s into DMA walks / the frame's commands /
present / vblank wait / the rest (the game's code, gsimage.c's uploads included).

- **Menus**: the rest took 1.2-1.6 s of every 2 s. dktitle uploads its backdrops through
  PlatGsExecLoadImage every frame, ~840,000 pixels: two 512 x 192 CT24 (into the Z buffer's memory,
  which the frame's Z writes), two 512 x 192 CT32, a 512 x 384 T4 and T8 / CLUT pieces. CT24 had no
  bulk path, so every pixel went trx_pixel -> put_at -> wr32 -> mark (48% of the main thread, profiled
  in Vita3K with -finstrument-functions; 36% of the host's instructions a menu frame). Two changes in
  host/null/gsmem.c, each pixel's stored bits and marks as before (the gxmcheck run to the Dive gives
  the same log, host pointers aside):
  - `trx_bulk24`: CT24 / Z24 three bytes a pixel against the kept addresses, a pixel split across
    two pieces too.
  - `kh1_gsmem_image_same` / `kh1_gsmem_image_kept`: a LoadImage of the bytes the same rectangle's
    last one brought, none of its pages written since (page_seq no newer than that upload's end) nor
    drawn (page_drawn clear), would store nothing, so it is counted and skipped. The T4 / T8 / CT32
    backdrops hit; the CT24 pair never does (the Z writes mark their pages drawn).
  On the host a menu frame went from 91M to 46M instructions. Next there: tex_scan's one
  kh1_gsmem_addr a block (10%), kh1_texfmt_convert (11%), the present's read_rect.
- **Dive**: the DMA walks take 1.3-1.7 s of every 2 s (VU1 ~0.7 s, then recording), the commands
  0.4-0.6 s. Done so far: target_upload in 32-row chunks through kh1_gsmem_read_rect, whose T8 / T4
  rectangles now go block by block. Next: the walk itself (vif_word, unpack, the VU1 programs' fin /
  fo, which the Vita's NEON helpers already shorten), then a second core for VIF1 / VU1 and the GS feed.

## GS memory upkeep in GPU mode (session 141, 2026-10-28)

With the GPU drawing (gxm.c), the GS memory model still takes every upload, because the texture and
palette caches, the "loose" textures and the target uploads read their texels from it. A callgrind
profile of the Dive (frames 5000-5060, dive.txt, 4.95G instructions) had about a quarter of the frame
there: kh1_gsmem_image 9.3% inclusive (T8 streams, mark per pixel), pend_flush 12% (target_upload's
read_rect, and the mock's sceGxmFinish; on the Vita the 324 GPU waits were ~90 ms in all), the texture
cache's reads 4.9%, CLUT loads 2.3%, kh1_gsmem_addr 2.8%. Changes:

- **gsmem.c, same output** (gsfast_test compares each with the fast paths off):
  - `addr_rect`: a new upload rectangle's addresses from each block's start plus a per-PSM table of
    the places inside a block (kh1_gsmem_addr is block number x block size + place, each from its own
    coordinates), not the swizzle for every pixel. AT_KEYS 64 -> 256.
  - `scan_pages`: tex_scan takes a texture of whole pages page by page (a page's 32 blocks are 32
    consecutive block numbers, so they lie in two pages at most); it falls back to the block scan when
    two drawn pages name different targets, since the block order picks the first.
  - T8 / T4 upload pieces mark pages inline, `marks` moved once a piece.
  - An 8-bit CLUT load reads its 16 x 16 through kh1_gsmem_read_rect.
- **gxm.c, a fix**: a pending target upload was a rectangle read in the upload's own layout and
  written at BITBLTBUF's (DSAX, DSAY) of the target. Right only for an upload at the target's own FBP
  in CT32 / CT24. The Dive streams T8 textures and CT32 CLUTs at 0x3700-0x3980 into the pages of
  targets at lower FBPs (256 x 192 and 256 x 256, ~40 uploads a frame), so each landed at the target's
  top left, read as CT32. Now each upload's written words are kept per block (a 64-bit mask, the
  target, CT24 or not) and, at the flush, written to the pixel that holds that word in the target's
  CT32 layout (FBP / FBW from the recorder's target key), whole blocks without a swizzle per pixel.
  `kh1_gsmem_read_block` gives a block's 64 words.
  The first version marked each word with a call and flushed one target whenever a block moved to
  the other (the two Dive targets overlap): +4%. Now a whole block is one mask write, an edge block's
  pixels one mask, and a block both targets wait for is written to both.
- **Measured** (real-disc gxmcheck, dive.txt, callgrind frames 5000-5060): 5.51G -> 5.34G with the
  gsmem.c changes (the log identical apart from host pointers), 5.15G with the target uploads too
  (-6.5% in all; kh1_vita_gxm_frame 608M -> 412M). Three display lines' "pixels differ from the GS
  model" counts drop by 1-2; draws, triangles and pixels drawn are unchanged. Left: pend_flush's
  sceGxmFinish in the mock (small on the Vita: 324 waits, ~90 ms in all, 3d-t), the texture cache's
  T8 reads, and the model's upload stores themselves.

### The GS side on a second core (session 141)

host/null/gsqueue.c runs the GS side on a worker thread: the GIF decode (dmawalk.c's gif_block / gif_qword),
the register file (gsregs.c), the GS memory model (gsmem.c) and the command recorder (pipes.c, cmdbuf.c).
The game thread, which still runs the game's code, the DMA walk, VIF1 and the VU1 programs, puts ops into one
ordered ring (an op is a function, its argument words and a copy of its data qwords: a kick's packets, a
GIF chain's blocks, PATH2's DIRECT qwords, the send's start, the HUD shift / stretch, MSCAL's path1 mark), and
the worker runs them in order. On the Vita the worker is pinned to the second core, the game thread to the
first, the watchdog to the third (config.txt `gsq=0` turns it off; it runs only with the GPU renderer).

- **Sync points**: kh1_gsq_sync waits until every op put so far has run. It is called before anything on the
  game thread reads or writes the model: PlatGsExecLoadImage / StoreImage (gsimage.c), the vblank's
  kh1_pipes_frame (the GPU frame, gxm.c's reads of GS memory), kh1_null_hud_wide, the host's summary, and after
  each send when its line or hook reads the model (`!kh1_dma_quiet`, trace 4 / 5, KH1_HOST_TEXDUMP, an
  after-send hook with `kh1_dma_after_send_reads`; the Vita's GPU hook only counts the send, so it sets 0).
- **The send's line and problem bits** come from a count the game thread keeps of each GIF stream (skim_qword /
  skim_block: the packets and where the stream stands, without the writes), so the walk never waits for that;
  when it syncs anyway it checks its count against the worker's (`kh1-host: gsq: ... differs` if not).
- **Ops are never split or joined differently**: each chain block is its own op (gif_block's whole-IMAGE skip
  depends on the blocks), each kick its own (a kick starts a fresh stream), only PATH2's qwords join (gif_qword
  per qword either way). An op larger than half the ring runs on the game thread after a sync.
- **Checks** (host, title-menu fake disc with the user's dktitle.x, 1500 frames): `KH1_HOST_GSQ=1
  tools/vita/gxmcheck.sh` gives the same log as without it (host pointers aside; trace 5 syncs after each send,
  so this checks the ops and copies); `KH1_HOST_GSQ_CHECK=10` (trace 2, quiet, the Vita's frame order) prints a
  digest of the register file, all 4 MB of GS memory and the frame's commands every 10 frames, the same with
  the worker running alongside the game (KH1_HOST_GSQ=1, and with a 64 KiB and a 4 KiB ring) as without.
- **The frame and the uploads on the worker too** (after Vita3K showed the game waiting ~270 ms per 2 s at
  the vblank's sync): the vblank puts the frame's GPU work (kh1_pipes_frame, gxm.c's commands, the latch, the
  present) as the worker's last op of the frame and goes on with the next frame, waiting only for the frame
  before (`kh1_gsq_wait`, one frame in flight). Every GPU call (gxm.c, vita2d) is then the worker's; its
  stack is 2 MiB for SceShaccCg. PlatGsExecLoadImage copies its bytes into the ring (`kh1_gsq_put_bytes`) instead
  of syncing; StoreImage still syncs. The host's KH1_HOST_GSQ_CHECK runs the same order; the digests are the
  same as single-threaded (title fake disc, 1500 frames, 4 MiB and 64 KiB rings).
- **Large uploads back on the game thread** (3d-w on the Vita): with every upload in the ring, the title
  menus' backdrops (two CT24 512 x 192 and two CT32 512 x 192 a frame, 288-384 KiB each) put their copy,
  compare and pixels on the worker on top of the frame's GPU work; the worker was busy the whole 2 s and the
  game waited ~1.6 s of it, the menus at ~12 fps against ~25-30 in 3d-v. An upload of 64 KiB or more
  (`LOAD_HERE`, gsimage.c) now syncs and runs on the game thread as before; smaller ones still go in the ring.
- **The watchdog** adds `gs worker: N ms busy; the game waited M ms for it (K waits)`. The `cpu: ... recording`
  ms are the worker's now, and `vu1: ... passing their kicks on` is the copy into the ring.

## The VU1 feed's speed (session 141, 2026-10-28)

On a Vita (3d-t, 444 MHz) the Dive ran at ~3.4 fps with ~80% of a frame in VU1 and the chain walk
that feeds it, on one core. This pass makes that work cheaper without changing what it produces (the
second core and the VRAM copy are separate threads):

- **Already in main (session 137v's VIF1 feed):** VIF1 data in blocks (`kh1_vif1_data_n`), UNPACK
  fast paths and XGKICK without the copy. This branch first did the same independently; on the merge
  with main main's versions were kept, and tests/host/vu1feed_test.c now checks main's block reader.
- **The GIF reader.** `gif_qword`'s register index went through `% nreg` every qword, a library call
  on the A9 (it has no divide instruction); it now wraps a counter. A quiet walk (the Vita's) no longer
  keeps the list of distinct state values nor writes the send's text.
- **Draw states by hash.** host/null/gsregs.c's `gs_kick` searched every draw state of the send
  with memcmp after each state write (every VU1 packet's PRE PRIM is one); the states now sit in an
  open-addressed table keyed by a hash of the same bytes, the same index coming out.
- **More of the programs on NEON.** The FMACs out/gen/vu1_tr.c still ran field by field (those whose
  MAC flag a later FMAND / FMEQ / FMOR reads, and OPMULA / OPMSUB) go through `vu_ope` / `vu_opbe`:
  four lanes, exact against the scalar form. Where NEON's flush to zero could differ (a result of 0
  with the MAC flag, which the scalar form may flag U; a MADD / MSUB product of 0 from two non-zero
  factors) they answer 0 and the scalar form runs.

Checked: tests/host/vu1feed_test.c (the block reader against the old word reader, kept verbatim in
the test, 40 random streams with every format, masks, modes, filling and skipping writes, MPG, data
split at random points) and tests/host/vu1neon_test.c (vu_ope against the scalar form, 2M random
operand sets weighted to zeros, denormals and the extremes; it runs under qemu-arm when
arm-linux-gnueabihf-gcc is there, in tests/port_selftest.sh). Outside the repository, as scratch: the walk
with VIF1 / VU1 over random VIF1 chains (UNPACK, PACKED / REGLIST / A+D packets kicked by a small
program, some wrapping VU1 memory, DIRECT, chains cut at random, TTE on and off) gives the same
primitives, state values and counts before and after (x86: 8.7G instructions to 2.1G on that mix, the
draw-state search most of it); and the translated programs from every entry on 3,480 random states,
old and new translation under qemu-arm with NEON, give the same memory, registers, flags and kicks.
**Not yet checked on the disc**: a host run with `KH1_HOST_VU1TR=2` and the gxmcheck log against the
last one, and the frame rate on a Vita (the split line's DMA-walk share).

## The GS worker's own work (session 142, 2026-10-28)

On a Vita (3d-x) the Dive's GS worker was busy ~1.65 s of every 2 s at ~12 frames per 2 s: ~0.7 s recording
(us_record), ~0.47 s the frame's commands (of them ~0.2 s gxm.c's submit, half of that GPU waits), the rest the
GIF decode, the register file and the GS memory model's upload stores; the game waited ~1 s for it. A host
profile of the worker thread alone (callgrind `--separate-threads=yes` on the gxmcheck binary in the Vita's
order: `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=1000 KH1_HOST_GXM=1000000 KH1_HOST_VU1=1
KH1_HOST_VU1TR=1 KH1_HOST_PROF=5000:60`, en.iso, dive_en.txt; the worker's file is `cg.PID-02`, and as the
binary's symbols do not load, addresses map back with `nm -n`) gave 1,978M instructions over frames 5000-5060:
gs_kick 730M (kh1_pipes_prim 595M, of it the texture cache 244M), the frame 583M (gxm.c 412M, the mock's
sceGxmFinish 239M of it, which the Vita does not pay; kh1_cmd_frame 137M), kh1_gsmem_image 332M. Two changes,
the output the same:

- **Clears** (host/port/cmdbuf.c `cover_cmd`): each rectangle of a pass's leading draws marked its cells by
  testing every cell of the target's 8 x 8 grid; now only the cells from its own corner on. 133M -> 6M.
- **Texture re-checks** (host/port/texcache.c, `KH1TexRaw`; host/null/gsmem.c `kh1_gsmem_tex_raw`): the Dive
  streams a few T8 textures through one slot every frame, so each lookup was a stamp miss that read all the
  texels back through kh1_gsmem_read_rect, hashed and compared them (a hash hit). An entry now also keeps the
  raw words of the pages its texels lie in; on a stamp miss an entry of the same layout whose pages hold the
  same words is the hit (the texels are read from those words only), and only otherwise the old read. The
  slot found is the one the hash would find (one entry per layout and texels). tests/host/texcache_test.c
  runs a second port cache with it beside the first: the same texels and counts on every case. 244M -> ~12M.

Worker 1,978M -> 1,619M (-18%). Checked on the English disc to frame 6500 (dive_en.txt): the gxmcheck log at
trace 5 (host pointers and paths aside) and its 4,758 shots byte-identical; the GSQ_CHECK digests every 50
frames the same with and without the worker, and the same as before. Left on the worker: the upload stores
(kh1_gsmem_image, ~20%: T8 at ~12 instructions a byte, CT32 pieces of ~8 words), the GIF decode and the
recording's vertex work. The next step is a third core: the frame's GPU work (gxm.c, the latch and the
present) behind the worker, which needs the GS memory it reads (pending target uploads, loose textures) and
the caches' new entries handed over as of the frame's end.

### The GPU frame on the third core (session 142)

3d-z (the changes above) on a Vita: the Dive at ~7.8 fps (14-18 frames per 2 s, from 12), the worker ~1.2 s busy
per 2 s, recording ~0.29 s, the frame's commands ~0.29 s, the game waiting ~0.4 s for it. The frame's GPU work
(gxm.c's commands, the latch, the present) now runs on a thread of its own on the third core (gsqueue.h's
`kh1_gpuq`, with the watchdog, which sleeps), while the worker records the next frame:

- **What it reads is a copy of the frame** (host/null/pipes.c `snap_frame`, at the worker's frame op once the
  last job has ended): the commands, passes and targets; the rings' slots stay, since the next frame writes the
  other and the one after waits for this job; the texels of the frame's texture uploads and the palettes of its
  palette fills (`kh1_pipes_frame_texels` / `_pal`: gxm.c read them from the caches at the frame's end, and the
  worker may now drop or refill those entries); and GS memory (host/null/gsmem.c `kh1_gsmem_snap_take`: the
  pages any store reached since the last copy, `dirty_pg`, and every page's stamp; gxm.c's pending target
  uploads, loose textures and their stamps read the copy through `kh1_gsmem_snap_read_block` / `_read_rect` /
  `_tex_stamp`, which share nothing with the live model). gxm.c read GS memory only as the frame left it (its
  first pend_flush too: the last frame's leftovers as this frame left them), so the copy gives the same bytes.
- **Order**: the worker waits for the last job before it copies, so one frame is on the GPU thread while the
  worker records the next and the game runs the one after (the vblank still waits for the worker's frame op).
- config.txt `gpuq=0` keeps the frame on the worker. The watchdog adds `gpu thread: N ms busy; the GS worker
  waited M ms for it (K waits); P GS memory pages copied`; `cpu: ... the frame's commands` and `present` are the
  GPU thread's now, and kh1_cmd_frame (the passes' loads and stores) stays on the worker.
- **Host**: `KH1_HOST_GPUQ=1` runs the recorder's hook (gxmcheck's stand-in) the same way on a POSIX thread, `=2`
  from the copy on the same thread. `KH1_HOST_GXM_HASH=1` makes the stand-in print a hash of the GPU's display
  and 3D targets at each Nth frame instead of comparing with the model (which is a frame ahead with the thread).
- **Checked** (en.iso, dive_en.txt, to frame 6500): gxmcheck at trace 5 with `KH1_HOST_GPUQ=2` gives the same
  log (host pointers aside) and the same 4,758 shots as without; with the worker in the Vita's order
  (`KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50 KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1`) the GPU targets' hashes at every
  50th frame (123 of them, to frame 6150) and the GS digests are the same with `KH1_HOST_GPUQ=1` as without,
  and without the worker too.

## The game thread's walk (session 143)

3d-za on a Vita (the Dive, ~8.4 fps): of each 2 s the game thread spent ~1.36 s in the DMA walks, of them only
~0.32 s in the VU1 programs (`vu1:` line); the GS worker was busy ~1.16 s and the GPU thread ~0.29 s. Two findings
and four changes, the output the same:

- **Broken VIF1 chains, printed from the walk.** The log had ~900 sends with a problem in the Dive (~8 a second):
  `N words no VIF code` after a ref list whose first ref (qwc 2) has nonzero upper words, and a `refe qwc 49154`
  chain (786 KB) whose data is ASCII. dma_walk printed each one's whole tag list (~20 lines) through the unbuffered
  log, one sceIoWrite a line, inside the walk's time. The same disc and dive_en.txt give none on the x86 host and
  none on the ARM Linux build under qemu to frame 5060, so the game built or pointed at a wrong chain only on the
  Vita: the one-byte enums ("The flashing floor" below); with that fix a Vita log of the Dive has none. A quiet walk (the Vita's) now prints the first
  `KH1_DMA_BAD_SHOWN` (16) bad sends in full and counts the rest (`kh1_dma_bad_sends`); the host prints all as
  before. The watchdog adds `log: N writes, M ms in them; K bad DMA sends (T so far, ...)`, every log write timed.
- **An ARM profile.** The x86 callgrind profile is no guide here (fin / fo are scalar there, NEON on the Vita), so
  `make vita-armcheck` now builds with `-mfpu=neon` as vitasdk's gcc does by default, and the walk was measured
  under a qemu-arm 8.2 built with `--enable-plugins` and a small plugin counting each thread's executed
  instructions per translation block (frames 5000-5060 as the difference of a run to 5000 and one to 5060, en.iso,
  dive_en.txt, `KH1_HOST_GSQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`). The game thread: 1,110M instructions (the spin of
  its waits aside): the translated programs ~555M (P0 255M, P12 140M), clipw 115M, unpack 106M, vif_word 94M,
  kh1_gsmem_image 84M (the large LoadImages, LOAD_HERE), the ring's put and copies ~90M, kh1_vif1_data 43M.
- **clipw on integers** (host/port/vu1.c `fkey`): fin()'s values are finite and never denormal, so a sign and
  magnitude integer orders as the float does; no VFP compare (each a flag transfer on the A9). 115M -> 75M.
- **UNPACK per format** (`unpack_run`): when every element read is in the data (always but a V3's last w), one
  loop per V1-V4 x 32 / 16 / 8 bits with no test of the format or the data's end per element. 106M -> 46M.
- **DIRECT's data in runs** (dmawalk.c `vif_block`, `direct_qwords`): PATH2's words went through vif_word and
  kh1_vif1_data one at a time and into the ring one qword a put; now a run's whole qwords are counted and put
  together (1,024 at most an op; w_qwords decodes them one at a time as before) and kh1_vif1_data_n takes
  DIRECT's words at once. vif_word 94M -> 6M, kh1_vif1_data 43M -> 8M, put 47M -> 4M.

The game thread: 1,110M -> 772M (-30%) on that profile. Checked: the gxmcheck log at trace 5 to frame 6500 on
the English disc (dive_en.txt, `KH1_HOST_GXM=100`) the same as main's, host pointers aside, and its 4,758 shots
byte-identical; the worker-order digests (`KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50`, 130 of them) and the VU1
counts the same; the ARM build's digests and VU1 counts the same under qemu. tests/host/vu1feed_test.c also
compares clipw with the float form it replaced over 2M operand sets weighted to zeros, denormals, Inf / NaN and
equal magnitudes (a deliberate break of each change is caught). Left on the game thread: the programs themselves
(their FMACs' operands go through memory: `u32 u[4]` then a field copied out, a NEON store and a core load the
A9 pays for), the large LoadImages, and the ring copy of the kicks.

### The GS worker after the enum fix (session 143)

3d-zc on a Vita (the enum fix and the walk above): the Dive at ~11.4 fps, up from ~7.8; the game thread's walks
~0.71 s per 2 s, and the GS worker now the limit, busy ~1.8 s of every 2 s (~0.4 s of that waiting for the GPU
thread), the game waiting ~0.8 s for it. Each log write took ~6 ms (`log:` line, ~90 ms per 2 s, mostly the
watchdog's own lines on the GPU thread's core). The worker under the qemu instruction counter (as above, its
thread's file): 1,199M over frames 5000-5060 (its idle spin aside): kh1_gsmem_image 355M, ~266M of it the T8 loop
of trx_bulk (~425,000 T8 pixels a frame in ~28 uploads, 88% of them changed bytes: the streamed textures land in
pages the targets draw into, so kh1_gsmem_image_same never holds), libc's memcmp / memset / memcpy ~190M,
kh1_pipes_prim 107M (73M of it prim_sig's FNV a byte), gs_kick 95M, gif_qword 73M. Two changes:

- **T8 uploads a run at a time** (gsmem.c trx_bulk): a row's pixels inside one 16-wide block column are one block,
  so one page; each pixel is stored without a test (an equal byte stored again changes nothing) and the page's
  stamp, dirty bit and marks are set once a run, as the per-pixel tests left them. 8 ARM instructions a pixel.
  tests/host/gsfast_test.c's uploads (every PSM, random pieces, over drawn pages) are the same with the fast
  paths off; dropping the run's stamp is caught.
- **prim_sig a word at a time** (pipes.c): only equal signatures matter to batch.h's column groups.

The worker: 1,199M -> 1,002M (-16%; kh1_gsmem_image 355M -> 210M, kh1_pipes_prim 107M -> 56M).

## The frame pacing: the game, the worker and the GPU thread (session 145)

A Vita log of 3d-zd (the Dive, ~15 vblank calls a second, the game drawing on every other one) per 2 s: the
GS worker busy ~1.7 s (~0.28 s of it waiting for the GPU thread, in ~15 waits), the game waiting ~0.6 s for the
worker, the walks ~0.76 s, the vblank wait ~0.33 s. Those numbers hid a serialization, not a slow function: on
the host (`KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=..`, frames 5000-5060) each drawn frame puts ~390,000 words in the
queue and the vblank call after it none (`0 cmds 0 passes`). host/vita/main.c's vblank waited for the last frame
op, so at that empty call the game waited for the worker to finish the whole drawn frame; and the worker, at that
empty frame's op, waited for the GPU thread to finish the drawn frame's job before it could copy the (empty)
frame. The game's next frame and the worker hardly overlapped. Three changes, the GS side's output the same:

- **The vblank waits for the frame op before the last** (host/vita/main.c `frame_end[2]`; the host's
  `KH1_HOST_GSQ_CHECK` order in host/null/main.c the same): at the empty call the game goes straight on, and at
  the drawn one it waits for the drawn frame before (two frame ops in flight, ~3 MB of the 8 MB ring in the Dive).
- **An empty frame's job is posted without waiting** (host/null/pipes.c `empty_frame`, `w_hook_empty`): a frame op
  with no commands, no passes, nothing in either ring, no frame copy and GS memory as the last copy has it
  (gsmem.c `kh1_gsmem_snap_same`: no page stored to, no stamp moved) is copied into a small KH1CmdRec of its own
  and posted behind the drawn frame's job, which may still run. That job reads nothing the worker changes after
  it: no commands means no texels or palettes, the GS memory copy is not retaken until the next op, which waits
  for both jobs; and the rings now move to their other slot only after a frame that wrote them
  (host/port/ring.c `kh1_ring_frame`), so the next drawn frame writes the slot the empty frame names (empty), not
  the one the drawn frame's job reads. gsqueue.c's `kh1_gpuq` holds two jobs (`kh1_gpuq_put` waits only when two
  are posted and not ended; `kh1_gpuq_wait` for all).
- **A late frame skips the vblank wait** (host/vita/main.c): when a vblank has begun since the last wait ended
  (`sceDisplayGetVcount`), the frame goes on at once; at most one frame a vblank still. config.txt `latewait=1`
  waits for the next vblank always, as before.

Checked on the English disc to frame 6500 (dive_en.txt), against #170's head: the worker-order run with the GPU
thread (`KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50 KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1 KH1_HOST_GPUQ=1`,
the gxmcheck binary) gives the same 130 GS digests and the same GPU target hashes; empty frames take the new path
(~1,000 of them by frame 5100); the gxmcheck log at trace 5 is the same but for host pointers (`node draw ... arg`)
and its 4,758 shots byte-identical; tests/host/ring_test.c checks the kept slot. **Not yet measured on a Vita**
(3d-ze): the `split` line's wait for the GS worker and the `gpu thread` line's waits should fall.

## The title's backdrop on the GPU thread (session 146, 2026-10-29)

A Vita log of #171's build (Shay's, English disc): the title ran at 60 fps until the art came up (frame ~1160),
then at ~13 (~30 frames per 2.3 s). The GPU thread was busy the whole window (~2,230 ms of ~2,250), ~1,705 ms of
it in gxm.c's draw part (programs, textures, sceGxmDraw) for only ~57 draws a frame, with 0 GS memory pages
copied (nothing the frame stored changed). The cost was `tex_loose`: the title's full-screen CT24 layer at
0x0E00 lies in the depth buffer's pages, which the frame's Z target marks drawn every frame, and a draw's mark
moves a page's stamp (gsmem.c `kh1_gsmem_draw`). So each frame the loose entry's stamp missed and the layer was
read back from the frame copy and converted again, and `kh1_gsmem_snap_read_rect` had none of read_rect's fast
paths (kh1_gsmem_addr and a PSM switch a pixel: 1.56 ms for 512 x 256 CT24 on the x86 host against 0.10 with
the fast path, so ~25-30 ms a read on the Vita's A9). This came in with session 142's GPU thread: before it,
tex_loose read the live model through read_rect's fast path.

- **The copy's version** (gsmem.c `kh1_gsmem_snap_tex_ver`): each take numbers the pages it copies; a texture's
  version is the newest of its pages'. While it holds, the copy's bytes there are the same, so with the GPU
  thread gxm.c's `gs_tex_stamp` (only tex_loose uses it) keys on it instead of the stamp. Exact: the loose
  texels come only from the copy's bytes. Without the GPU thread (`gpuq=0`) the stamp as before.
- **The copy's read_rect through read_rect's fast paths** (gsmem.c `rect_in` from either memory, its own split
  slot `SPLIT_SNAP` and tables, the T8 / T4 in-block tables made by the GS side's thread before any copy is read).
- tests/host/gsfast_test.c: 200 random rectangles from the copy against the live read_rect (every PSM, the
  0x4000 wrap), and the version: a draw's mark keeps it, a write moves it only at the next take, a write
  elsewhere keeps it.

On a Vita (s146a): the GPU thread ~100 ms busy per 2 s (from ~2,230) and the draws column ~43 ms (from ~1,705),
but the title only ~15 fps (from ~13): the game thread now the limit, ~1.2-1.5 s per 2 s of "the rest" and
~0.8 s waiting for the GS worker (busy ~0.88 s; LoadImage syncs, two a frame).

### The CT24 backdrops' uploads (session 146)

A callgrind profile of the game thread (en.iso, the Vita's order `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1
KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, `KH1_HOST_PROF=1260:60`, the gxmcheck binary, `--separate-threads=yes`): 416M
instructions over the 60 frames, 80% kh1_gsmem_image and 12% gsimage.c's load_image: the two 512 x 192 CT24
backdrops through trx_bulk24 every frame (~200,000 pixels). They are the same bytes each frame, but
kh1_gsmem_image_same refused them: their pages are the Z buffer's, which the frame's Z target marks drawn (and
a draw's mark moved page_seq, which the check also read).

- `kh1_gsmem_image_same` now checks `wr_pg` (gsmem.c: seq at each page's last store, set wherever dirty_pg
  is; a draw's mark is not a store) instead of page_seq, and allows a draw's marks: on a skip it clears the
  upload's bits (psm_bits) on each page the rectangle's pixels lie in (`at_key.pg`, a page bitmap made with
  the addresses), with marks moved, as the pixels' stores would (mark with the bytes unchanged: the stamp
  stays). `kh1_gsmem_image_kept` moves seq after it stamps, so any later store is newer.
- tests/host/gsfast_test.c: random uploads (CT24 / CT32 / T8 / T4 / T8H / CT16) of kept bytes or changed
  ones, interleaved with draws over their pages and pixel writes, run with the skip and with every upload
  whole: the same pixels, drawn bits per page and PSM, textures' targets and stamp moves after every 8 ops
  (364 skipped, 92 over a draw's marks). Refusing marked pages (the old rule) or not clearing the marks is
  caught.
- Measured: the game thread 416M -> 40M over those 60 frames (left: libc's memcmp, the skip's byte
  compare of ~2.5 MB a frame). The worker-order run (`KH1_HOST_GSQ_CHECK=50 KH1_HOST_GXM=50
  KH1_HOST_GXM_HASH=1`, dive_en.txt) gives the same GS digests and GPU target hashes as main's.
- **On a Vita (s146b)**: the title with its art up at ~43 fps (~88 frames per 2 s, from ~15): the GS worker
  ~335 ms busy per 2 s (from ~880; its ~30 ms a frame before was not its own instructions, whose host profile is
  ~0.3M a frame, so most likely the game thread's uploads' memory traffic and the LoadImage syncs), the game
  waiting ~285 ms for it in ~175 waits, the GPU thread ~130 ms, no vblank wait: the game thread is still the
  limit (~1.75 s of "the rest" per 2 s, ~20 ms a frame; the skip's ~2.5 MB memcmp a frame is in it).

### The skip's compare on the A9 (session 147)

The x86 profile above showed the skip's compare as small because glibc's memcmp is vectorised. **vitasdk's
newlib memcmp is a C loop** (`arm-vita-eabi-objdump -d` of libc.a's lib_a-memcmp.o): a word every ~10
instructions when both pointers are word aligned, a byte every ~6 when either is not. On the title, the game
thread's large LoadImages (the two CT32 512 x 192, the two CT24 512 x 192, the menu's 512 x 32 strips: ~2 MB a
frame, each over gsimage.c's LOAD_HERE) are all compared that way, so ~5M+ instructions and ~4 MB of reads a
frame, most of the ~20 ms.

- **host/null/bytesame.h** `kh1_bytes_same`: equality only, on ARM with NEON 256 bytes a step (the two runs'
  XORs ORed into one register, moved to a core register once a step, since a NEON -> core move stalls the A9;
  prefetches 512 bytes ahead), the tail through memcmp; elsewhere memcmp itself. kh1_gsmem_image_same uses it,
  and same_pool's runs now start 16-byte aligned (the pool is aligned(16), each run's size rounded up).
  tests/host/bytesame_test.c checks it against memcmp (~200,000 cases: lengths 0-1,300 and ~288 KiB, both
  runs at every alignment mod 16, one byte changed anywhere, at a step's end and in the tail) on the host and,
  in tests/port_selftest.sh, under qemu-arm with NEON; reading one 16-byte piece of a step twice instead of the
  next is caught. Note that `gcc-multilib` (for the tests' `-m32`) and `gcc-arm-linux-gnueabihf` conflict on
  Ubuntu 24.04; the ARM test can be built with `clang --target=arm-linux-gnueabihf -mcpu=cortex-a9 -mfpu=neon
  -mfloat-abi=hard -fuse-ld=lld -static --sysroot=/usr/arm-linux-gnueabihf` (`libc6-dev-armhf-cross`
  installed), as session 147 did.
- **The watchdog's `large uploads:` line**: of "the rest", the game thread's time in those LoadImages (the sync
  before each is in "waiting for the GS worker"), how many, how many unchanged, their KiB (gsimage.c
  `kh1_gs_load_us` and the counts).
- Checked on the English disc (dive_en.txt to frame 6500): the worker-order run with the GPU thread
  (`KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50 KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1 KH1_HOST_GPUQ=1
  KH1_HOST_RECQ=1`, the gxmcheck binary) gives the same GS digests and GPU target hashes as main's. On x86 that
  checks only the pool's alignment (the compare is memcmp there); the NEON form rests on the unit test.
- **On a Vita (s147a)**: the title with its art up, before the menu, at ~58-60 fps (~126 frames per 2.1 s, from
  ~88), with 0.4-1.1 s of vblank wait per 2 s left. The `large uploads:` line: ~470-640 a window, all unchanged,
  ~1.1-1.5 s per 2 s, so the NEON compare still runs at only ~125 MB/s (~2.3 ms per 288 KiB): memory-bound on the
  game's source bytes and the kept copy, still the game thread's largest item. With the menu fading in and up
  (frames ~1400-2000): 27-47 fps (from ~25-28), the GS worker busy ~0.9-1.3 s per 2 s and the game waiting
  ~0.6-1.2 s for it: the worker is the limit there.

### The menu's palette loads (session 147c)

**On a Vita (s147b/c)**: with the menu up, the GS worker is busy ~1.2-1.3 s per 2 s and the game waits ~1.1 s
of it (~190 waits); the `gs worker ops:` line (gsqueue.c's per-op times, the watchdog's) puts ~940 ms of that in
w_block, the GIF decode. The one-frame send dump shows why: the menu's text is ~60 glyph sprites a frame, each
with a TEX2 of CLD=1, so each glyph reloads its 16-entry CLUT and runs the hooks behind it (pipes.c on_clut:
kh1_gsmem_clut, kh1_palcache_get, a recording op; pal_loaded; and pal_of per draw). The menu's own host profile
(callgrind on the gxmcheck binary, `KH1_HOST_PROF`, dive_en.txt frames 2050+, thread 3 the worker): 673M
instructions per 60 frames.

- **gsmem.c's CLUT cache**: kh1_gsmem_tex0 keeps the last 64 loads' source blocks (by CBP, CPSM and 4/8-bit),
  each with a copy of its GS memory words and its converted entries. A load whose blocks still hold the same
  words (kh1_bytes_same in place) takes the kept entries instead of re-reading the rectangle, and a load
  identical to the one already in the CLUT buffer (same entries, same CPSM / CSA) skips the copy. The reset
  drops them; a CLUT version moves with every real change for kh1_gsmem_clut's memo.
- **palcache.c's recent slots**: kh1_palcache_get tries the 4 most recently used slots before its scan; a
  hit updates the slot as the scan's would.
- Host worker on the menu: 673M -> ~233M instructions per 60 frames. What is left: kh1_gsmem_clut (~56M, its
  memo misses since the glyphs alternate palettes), memcmp (~25M), palcache (~21M).
- Tests: gsfast_test's CLUT section (6,000 loads over 4 CBPs, CT32 / CT16 / CT16S, 4- and 8-bit, random pixel
  writes between, repeated and alternated loads, two TEXAs) checks every fast load's kh1_gsmem_clut answers
  against a slow load's; palcache_test runs 200,000 random gets with and without the recent slots and
  checks the results and the cache state stay the same.
- Checked on the English disc (dive_en.txt to frame 6500, the worker-order run above): all 130 GS digests and
  260 GPU target hashes are the same as main's.

### The New Game pages (session 147d)

**On a Vita (s147d)**: the title menu at 60 fps (126-129 frames per 2.1 s, ~0.9 s of vblank wait per 2 s, the
worker ~0.34 s busy). After a choice, the New Game pages (still dktitle.x, nothing loaded until the opening at
~frame 2,500) at 32-53 fps: the worker busy ~1.0-1.3 s per 2 s, ~0.7-0.9 s of it in w_block, and the game waiting
~0.8-1.1 s for it; the game thread's `large uploads:` ~0.65-0.93 s per 2 s, all unchanged. The send dump: ~220
sends a frame, ~140 of them glyph sprites with a CLUT load each (dive_en.txt's frames 2,002-2,400 on the host,
which the 147c profile at 2,050 had already measured: it was this screen).

- **gsmem.c**: each kept CLUT also keeps kh1_gsmem_clut's converted answer (by how it was asked and TEXA), named
  by an id that is never reused (kh1_gsmem_clut_id); the glyphs' alternating palettes each convert once.
- **pipes.c / palcache.c**: the palette slot each id was got in, with the slot's gen (new at each fill, never
  reused): while the gen holds the slot holds those entries, so the lookup is `kh1_palcache_hit`, the state update
  the get's hit makes, without the hash, the 256 slots' scan or a compare; the per-draw check against the bound
  slot likewise.
- **cmdbuf.c cover_cmd**: a rectangle's covered cells by rows (the columns found once), not cell by cell.
- texcache.c's raw and texel compares and pipes.c's palette compare through kh1_bytes_same (NEON on the Vita).
- Host worker on those pages: 232M -> 158M instructions per 60 frames.
- **gsimage.c** (s147f): a large upload's compare (after the sync, the worker idle) shared: its first half on
  the worker, the rest on the game thread, then a sync for the answer. Replaced in s147h (below).
- Tests: gsfast_test checks that every id kh1_gsmem_clut_id gives back comes with the same entries (6,000 loads);
  palcache_test runs a third cache as pipes.c uses it (known slot and gen, kh1_palcache_hit) and checks its answers
  and slot states against the plain gets over 200,000 gets.
- **On a Vita (s147f / s147g)**: the menu at 60 fps with ~1.3 s of vblank wait per 2 s; the game thread's `large
  uploads:` ~0.64 s per 2 s (from ~1.0 s: ~280 MB/s for the two halves together, the worker's half ~0.7 s of its
  time). The New Game pages at 60 fps (126-131 frames per 2.1 s, ~1 s of vblank wait), but for the first ~4-6 s
  after the choice (51-58 fps: ~26,000 w_block a window against ~18,000 once the pages settle, the worker busy
  ~2 s per 2 s; Shay notes that stretch may have been the Load Game screen). The watchdog's new `gpu waits:` line (gxm.c's sceGxmFinish by where) puts all of the pages'
  GPU waits at the frame's start, none at target uploads, CLUT readbacks or blits.
- **The syncs before the large uploads (s147h)**: each of the ~5 a frame waited for the worker to empty its queue,
  so the game and the worker took turns (the game waited ~1 s per 2 s in them on the first New Game page).
  gsimage.c `load_big` now keeps each large upload's bytes on the game thread (8 kept, by BITBLTBUF, TRXPOS, TRXREG
  and size) with a generation. The same bytes again (compared there, no sync) go to the worker as an op naming
  the generation and the kept copy; kh1_gsmem_image_same matches the generation the rectangle's kept bytes came
  with (gsmem.c `kh1_gsmem_image_gen`, kept by kh1_gsmem_image_kept) instead of comparing. New bytes are copied in
  after a sync (no op reads a copy then), with a new generation, and the worker uploads them from the copy.
  gsimage_test loads 12 rectangles 400 times with the queue on (bytes the same, changed, changed after the call,
  pixels written into the rectangles between) and checks GS memory against the bytes loaded; matching any
  generation is caught.
- **On a Vita (s147h)**: the title, the menu and the New Game pages all at 60 fps (128-129 frames per 2.1 s), the
  first New Game page included (the worker busy ~2.0 s per 2 s there, the game waiting ~0.25-0.55 s, still 60).
  The one slow window was s147b's send dump itself (~1.6 s of log writes); s147i takes the dump out.
- Checked on the English disc (dive_en.txt to frame 6500, the worker-order run above), at s147e, s147f and s147h:
  all 130 GS digests and 260 GPU target hashes the same as main's each time.

## The recording on the third core (session 146)

A Vita log of 3d-ze (the Dive) per 2 s: ~18 drawn frames; the GS worker busy ~1.7 s, the game waiting ~0.6 s for it;
the GPU thread busy only ~0.45 s, so the third core sat idle ~75% of the time. An ARM profile of the worker (the qemu
instruction counter of session 143, `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=1000 KH1_HOST_GPUQ=1
KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, en.iso, dive_en.txt, frames 5000-5060 as the difference of two runs): 999M
instructions, of them the command recorder ~300M (kh1_pipes_prim and what it calls: the port draw state, the
primitive's GPU vertices, the batcher and the commands, ~3,100 kicks a drawn frame), kh1_gsmem_image 205M, the GIF
decode and register file ~260M, libc's memcmp / memcpy / memset ~190M. Three changes:

- **The recording on the GPU frame's thread** (host/null/gsqueue.h `kh1_recq`, host/null/pipes.c): a second ordered
  queue of the gsq's kind whose ops run on the GPU frame's thread between its jobs (a posted job first, so the frame
  before's GPU work is not held up). The worker's side of a kick (kh1_pipes_prim) builds the draw's registers and
  compares them with the last kick's as before; a change puts a state op (the registers, SCISSOR and XYOFFSET), then
  the kick puts a primitive op (PRIM, the vertex count and the queued vertices; the next kicks of the same PRIM and
  count join it). The recorder's side (r_state, r_prim) does what kh1_pipes_prim did after the compare: the port draw
  state and pass, primitive assembly, the GPU vertices, kh1_cmd_prim. What reads GS memory stays on the worker and
  hands the op its answer: the texture cache lookup (r_texture: the slot, decoded, the texel count), the palette cache
  (r_palette, r_clut, with the bound palette slot kept on the worker's side, `a_pslot`), the transfers (r_upload).
  The ops read only their arguments and the recorder. kh1_pipes_frame (and kh1_pipes_recorder / _batcher / _report)
  first waits for the queue (kh1_recq_sync), so the frame op, its copy and the reset see the recorder as before;
  the GPU frame's job runs on the same thread, so the rings' slots and the commands it reads are never written while
  it runs. gsqueue.c's ring is now a struct (KH1Q) both queues use; the GPU frame's thread sleeps on one semaphore
  for either work, the recording queue's producer on a third. config.txt `recq=0` keeps the recording on the worker;
  with the queue on, the kicks are not timed one by one any more (two clock reads a kick) and the watchdog prints
  `recording: N ms on the gpu thread; the GS worker waited M ms for it (K waits)` (the `cpu:` line's recording is
  then 0). Host: `KH1_HOST_RECQ=1` with `KH1_HOST_GPUQ=1`.
- **PATH2's IMAGE data in one piece** (host/null/dmawalk.c `w_qwords`): the Dive's texture streams come through VIF1
  DIRECT, whose qwords went through gif_qword one at a time, a kh1_gsmem_image call a qword (~285,000 calls a second
  of game); now a packet's IMAGE qwords in the op go in one call, as gif_block already did for the GIF channel.
- **The palette cache's hash a word at a time** (host/port/palcache.c): FNV a byte (1,024 multiplies for a 256-entry
  CLUT, ~22M); the hash only picks which slots `same()` compares.

The worker on that profile: 999M -> ~680M (its idle spin aside: it now waits for the game thread under qemu), the
GPU frame's thread +~270M. tests/host/gsqueue_test.c puts ops of random sizes through both queues (joined runs,
ops past half the ring, wraps, jobs between) and checks their order and data. Checked on the English disc
(dive_en.txt) against #171's head: the worker-order run with the GPU thread (`KH1_HOST_TRACE=2 KH1_HOST_GSQ=1
KH1_HOST_GSQ_CHECK=50 KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1 KH1_HOST_GPUQ=1`, the gxmcheck binary) to frame 6500 gives
the same 130 GS digests and GPU target hashes with `KH1_HOST_RECQ=1` and without, and the same run with
`KH1_HOST_VU1=1 KH1_HOST_VU1TR=1` (the Dive's 3D, where most kicks are) to frame 5600 the same with the queue as
main's without. **Not yet measured on a Vita** (3d-zf): the `gs worker` line's busy time and the `split` line's
wait for it should fall; the game thread (the VU1 programs, clipw, its LoadImages) is likely the limit next.

On a Vita (3d-zf, the Dive): the game's wait for the GS worker fell from ~740 to ~340 ms per 2 s, the recording
~400 ms on the GPU thread with the worker waiting ~12 ms for it; ~17-20 fps. The game thread is the limit: the VU1
programs ~0.9-1.2 s of every 2 s (`vu1:` line). Bursts of ~6 s at ~7 fps, the GPU thread's draw part ~1.7 s per
2 s for ~300 draws, were the title's loose-texture re-read ("The title's backdrop on the GPU thread", #173): a
count of `tex_loose`'s reads on the host (the gxmcheck binary, dive_en.txt) gives one every frame from the title
through the Dive's opening (frames ~1200-3000), none after.

## The VU1 programs' NEON forms (session 147)

The game thread under the qemu instruction counter (as in session 143, main after #173 and #174, frames 5000-5060):
tr_0 255M and tr_12 140M of its ~800M, most of them in arm_neon.h's `vand` / `vmin` (vu1.c's `vfin` / `vfo`, the
clamp on every operand and result). Three changes in host/port/vu1.c and tools/vu/vu1_translate.py, the output
the same:

- **The clamps in two instructions.** `vfin` (fin(): Inf / NaN patterns to the largest finite of their sign) is a
  signed minimum with 0x7F7FFFFF (the positive words) then an unsigned one with 0xFF7FFFFF (the negative); `vfo`
  is a float minimum and maximum with +-FLT_MAX, exact because its operands are finite (fin()'s, or what the VU
  wrote), so a result is finite or an infinity, never a NaN. Four instructions and a sign mask each before.
- **Results merged on NEON** (`vu_put`): an upper result with a partial dest, or one the pair's lower reads, went
  from the four-lane temporary into the register field by field through core registers; it is now one
  `vbsl` with the dest's lanes. The A9 is slow to read from the core a word NEON just stored.
- **Broadcast operands read by NEON** (`vu_opb` / `vu_opbe` take the field's address, `vld1q_dup`), not loaded
  into a core register and moved across.

The profile: tr_0 255M -> 233M, tr_12 140M -> 128M (qemu counts instructions; the two NEON-to-core changes save
stalls it does not count). Checked: tests/host/vu1neon_test.c now also compares vu_op / vu_opb against their
session 141 form (kept in the test verbatim) bit for bit on every lane over 2M operand sets weighted to the edges,
the operands a translated program passes without fin() made canonical, and vu_put against the field copy;
dropping either new clamp's second instruction is caught. The worker-order run with VU1 (`KH1_HOST_GSQ=1
KH1_HOST_GSQ_CHECK=50 KH1_HOST_GPUQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, dive_en.txt) to frame 6500 gives the same
130 digests and VU1 counts as main's, on x86 and on the ARM build under qemu. **Not yet measured on a Vita**
(3d-zh): the `vu1:` line's time.

On a Vita (3d-zh): the Dive at ~17 fps, stretches at 24-27; the GPU thread's draw bursts gone (#173); the `vu1:`
line ~1.2 s per 2 s, no better than 3d-zf's, so these forms did not measurably help on the A9. The log also had a
bad DMA send about every frame from frame 11 (the logos on): `tag at 84620c40 outside`. The ELF's bss ends at
0x8461e97c, so that is the next pages: the main thread's stack, whose lower part is the coroutines' pool
(host/port/costack.c). plat_null.c's `null_dma_where` only owned the stack above the walking coroutine's own
frame, so a chain on a lower coroutine's stack was refused and the rest of its send dropped (nothing visibly
wrong on screen). It now owns the whole pool too (`kh1_costack_owns`). Not seen on the x86 host or the ARM Linux
build, whose stacks are malloc'd. **Not yet checked on a Vita** (3d-zi): the `log:` line's bad DMA sends.

## The VU1 programs on the Vita, timed (session 147)

The watchdog now prints `vu1 programs:` (host/vita/main.c, from vu1.c's `kh1_vu1_prog_stats`): the four
translated programs that took the most of the window, with their runs, instruction pairs and time per pair.
3d-zj in the Dive, per 2 s: P0 ~420-530 ms at ~73 ns a pair (~32 A9 cycles), P11 / P18 ~160-260 ms at 33-52 ns,
P4 ~100 ms at ~52 ns; VU1 ~750-1,000 ms in all. P0 is over half of it, and twice the cost a pair of the others.

What the A9 pays for in P0's compiled code (`arm-vita-eabi-objdump` of tr_0): every FMAC stored its result with
`vst1q` and the next read it back with `vld1q` (a MULA / MADDA chain through ACC: the NEON load waits for the
store), and a broadcast field or CLIPw's fields were core loads of a word NEON had just stored. Three changes, the
output the same:

- **The registers as plain vector memory** (vu1.c `VU_LD` / `VU_ST`, a `uint32x4_t` with `aligned(4)` and
  `may_alias`) instead of the intrinsics, which gcc cannot see through: a value one FMAC writes stays in its NEON
  register for the next. tr_0: 9,700 instructions to 8,880, its NEON loads / stores of a whole register 1,113 to
  224, core loads 1,083 to 553.
- **A broadcast field from the vector** (`vu_opbl` / `vu_opbel`, `vdupq_lane`): the translator passes the VF and
  the field; Q and I, which the core writes, keep `vu_opb`.
- **CLIPw on NEON** (`vu_clipw`): fkey's magnitude compared unsigned with w's, the sign picking the bit, one
  transfer of the six bits to the core.

Checked: tests/host/vu1neon_test.c adds vu_opbl against the session 141 form on every lane and vu_clipw against
clipw (2M cases each, ties of w with a field among them); the worker-order run with VU1 to frame 6500 gives the
same 130 digests and VU1 counts as main's on x86 and on the ARM build under qemu. **Not yet measured on a Vita**
(3d-zk): the `vu1 programs:` line's ns a pair for P0.

On a Vita (3d-zk): P0 at 64-70 ns a pair, from ~73 (-10%); the Dive at ~17-20 fps as before (the scenes vary;
later in the run P13 takes most, ~740 ms per 2 s at 53 ns a pair). That run also had ~80 bad DMA sends late in
the Dive: `ref` data at 0x846a3c30, in the main thread's stack above the coroutines' pool (its own MAIN_OWN part).
The Vita now hands the whole stack to `kh1_costack_stack` and the walk owns all of it. **Not yet checked on a
Vita** (3d-zl).

### Round 2: moves and the MAC flag on NEON (session 147)

3d-zk's `vu1 programs:` line later in the Dive: P13 ~740 ms per 2 s at 53 ns a pair, P0 at 64 ns, P18 at ~48.
P13's loop (a 4-FMAC transform, an FMAC with the MAC flag, LQ / SQ, a JR table) still crossed between NEON and
the core every pass. Two changes, the output the same:

- **LQ / LQI / LQD, SQ / SQI / SQD and MOVE as one NEON merge** (vu1_translate.py emits `vu_put(dst, src,
  dest)`, a plain store for xyzw): before, a field-by-field copy through core registers, so an SQ of a VF an FMAC
  had just written read NEON's stores from the core.
- **The MAC flag summed on NEON** (vu1.c `vu_ek`): the O and S bits of the fields in dest, weighted, with a lane
  the scalar form must take as 0x10000, added across the lanes and moved to the core once; before, the result
  went to memory and four core loads built the bits.

Checked: vu1neon_test (the same 1,421,531 of 2M cases on four lanes as before, the MAC bits equal; dropping the
O term is caught); the worker-order run with VU1 to frame 6500 the same 130 digests and VU1 counts as main's
on x86 and ARM. **Not yet measured on a Vita** (3d-zm).

## The GS worker's VU1 kicks (session 147)

3d-zm on a Vita: P0 still 66-70 ns a pair, so round 2 of the VU1 programs' NEON forms gained nothing measurable.
The title thread's `gs worker ops:` line (3d-zn, the Dive, per 2 s; addresses mapped with out/vita/kh1.elf): the
worker busy ~1.45 s, of it w_kick (the VU1 programs' XGKICKs) ~750-835 ms in ~6,000-7,000 ops, w_load ~250-300,
w_block ~200-240, w_qwords ~120-150, w_gpu_frame ~50. Counted on the host (dive_en.txt to frame 5100): nearly
every kick packet is PACKED with PRE, NREG 3 and REGS ST, RGBAQ, XYZF2, about 4.4 vertices each (a strip a
packet). Two changes, the output the same:

- **A state write of the value it holds keeps the draw state** (gsregs.c `set`): each packet's PRE PRIM made the
  next vertex look its draw state up again (key, hash, memcmp, the scissor rule). Now it only redoes the render
  target check the lookup made (`relook`); a view change since (`kh1_gs_view`, `view_moved`) still looks again.
- **[ST, RGBAQ, XYZF2] vertices in one loop** (`kh1_gs_packed_stq_xyzf`, from gif_block when the walk keeps no
  values): the same register writes and kick as kh1_gs_packed's 2, 1 and 4, without gif_qword / gif_value /
  kh1_gs_packed / kh1_gs_write per qword.

The worker's thread under the qemu instruction counter (frames 5000-5060): 948M -> 743M; gif_qword, gif_value,
kh1_gs_packed, kh1_gs_write and gif_block (~145M) replaced by ~18M. Checked: the worker-order run with the GPU
thread and VU1 (`KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50 KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1
KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, the gxmcheck binary) to frame 6500 gives the
same 172 GS digests and GPU target hashes as main's, and the ARM build the same digests under qemu.
**Not yet measured on a Vita** (3d-zo): the `gs worker ops:` line's w_kick.

## The large uploads' syncs and the upload stores (session 148)

**On a Vita (3d-zo):** 3d-zo's log mapped to names with out/vita/kh1.elf: in the Dive, per 2 s, the GS worker's
ops were w_kick ~660 ms (7,700 ops), w_load ~320 (777), w_block ~190 (1,790), w_qwords ~160 (1,150), w_gpu_frame
~55; it was busy ~1.39 s. The game thread waited ~346 ms for the worker in **42 waits**, and the `large uploads:`
line had 42 uploads per 2 s on the game thread, none unchanged, ~267 ms. Counted on the host (dive_en.txt, a
temporary log of each upload's source op, frames 5000-5060): one 256 x 256 CT32 upload at 0x3600 per drawn frame
(the texture area, rewritten each frame by the T8 textures and CT32 CLUTs streamed after it: ~11 T8 128 x 128
through 0x3600 from the GIF channel, ~19 T8 of 32-256 pixels by PlatGsExecLoadImage, CT32 CLUTs and PATH2's
CT32 pieces). Each large upload with new bytes did a full kh1_gsq_sync before it overwrote its kept copy, so the
game thread waited for the whole queue every drawn frame. Two changes:

- **The large upload's copy without a sync** (host/null/gsimage.c `load_big`): new bytes go into the least
  recently used of the 8 kept copies; the game thread waits only until the worker has run the last op that reads
  that copy (`kh1_gsq_wait(pos)`, the position after that op's put), which is long done. The same rectangle's
  older copy, when another, is no longer offered for the compare but is left as it is for ops still in the queue.
  On the ARM profile (below) the game thread's spin in those waits (q_wait_tail, ~24M instructions over 60 frames)
  is gone.
- **T8 and CT32 / Z32 uploads a block at a time** (host/null/gsmem.c `band_t8` / `band_c32`, from trx_bulk): a
  band of whole blocks (16 rows of T8 or 8 of CT32 from a block's top row, the rectangle's x and width whole
  blocks) is stored block by block: a block is 256 bytes in one page, T8's four 64-byte columns each a fixed
  permutation of 4 rows x 16 pixels (two kinds by the column's parity), CT32's four 16-word columns each two rows'
  words interleaved in pairs. The permutations are read from kh1_gsmem_addr once (band_init); on NEON a T8
  column is 8 VTBLs over two rows each, a CT32 column 4 VCOMBINEs, with one compare of the old bytes a block and
  the page's stamp, drawn bits and marks set once a block (marks moved once, as the T8 run loop already did).
  Anything else (a part row, a rectangle not on block edges) goes through the pixel loops as before. gsimage.c's
  load_image now hands a word-aligned source to kh1_gsmem_image in one piece (it went in 256-byte pieces, two rows
  of a 128-wide T8, so no band was ever whole).

The ARM profile (qemu-arm with an instruction-count plugin, `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=1000
KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, en.iso, dive_en.txt, frames 5000-5060 as the
difference of two runs): the worker's kh1_gsmem_image 235M -> 37M instructions, the worker's work ~460M -> ~353M
(it now idles ~79M); the game thread 610M -> 572M. Checked: tests/host/gsfast_test.c's upload runs now include
whole-block CT32 / Z32 / T8 rectangles, some off the block edges, in pieces of up to 8 KiB or whole, against the
model with the fast paths off (and `gsfast_test up` under qemu-arm in tests/port_selftest.sh for the NEON forms; a
wrong VTBL index, a CT32 column swapped or the changed test dropped is caught); the worker-order run on the ARM
build under qemu to frame 6500 (`KH1_HOST_GSQ_CHECK=50`) gives the same 130 digests as main's; the x86 gxmcheck run
with the GPU thread (`KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1`) the same digests and GPU target hashes as main's.
**Not yet measured on a Vita** (3d-zp): the `gs worker:` line's waits (from ~42 per 2 s) and the `large uploads:`
time, the `gs worker ops:` line's w_load / w_block / w_qwords.

### The VU1 programs' result clamp (session 148)

The game thread is the limit once the large uploads stop syncing: in 3d-zo's log it spent ~1.28 s per 2 s in the
DMA walks, ~1.0 s of it in the VU1 programs (P0 ~640 ms at ~74 ns a pair). A dynamic instruction mix of tr_0 on
the ARM profile (each translation block's count times its instructions, from objdump): 22% `vldr`, 10% `vstr`,
~17% the clamps' `vmin` / `vmax`, ~5% the arithmetic. Of the `vldr`s, ~21.6M of tr_0's 225M were literal-pool
reloads of constants: gcc keeps rematerialising them under the function's register pressure (no -O level or
scheduling flag changed that). `vfo` (fout()'s clamp to +-FLT_MAX) used two float constants of its own; it is
now vfin's two integer minimums, which give the same bits for every result that is not a NaN (none is: the
operands are finite, so a result is finite or an infinity) and share vfin's constants. tr_0 225M -> 215M,
tr_12 119M -> 116M ARM instructions over frames 5000-5060. vu1neon_test compares vu_op / vu_opb / vu_opbl with
the session 141 form (kept verbatim) and still finds them equal (dropping the clamp is caught); the ARM build's
130 digests to frame 6500 are main's. What is left in tr_0 is mostly the VU registers' own loads and stores
(`vf` / `acc` in memory, ~19%): keeping them in NEON registers would need the translator to emit value-based
code (locals per VF), a larger change.

## Late frames make up the vblanks they lost (session 149)

Shay's 3d-zp log (the Dive, per 2 s): the game waited 0 ms for the GS worker, so the game thread is the whole
limit now. ~24 vblank calls a second in most of the Dive (the game draws on every other one), ~15 in the
heaviest scenes, with ~330 ms of vblank wait per 2 s in the 24-a-second stretches. A drawn frame takes ~4
vblanks; session 145 let it go on without waiting, but the empty frame after it (a few ms) then waited for the
next vblank, since only one frame a vblank could skip. Each game frame is one vblank of the game's time
(host/null/threads.c calls kh1_host_vblank once a frame, the game's vblank handler counts it), so that wait
only slowed the game.

host/vita/main.c now counts the vblanks the frames have used (`vcount`): a frame goes on without waiting while
the display's count is ahead of it, using up one vblank, and waits for the next vblank once it has caught up,
as before. At most `CATCH_UP` (4) lost vblanks are made up, so a long stall (a disc load) does not run the game
fast afterwards. A game faster than the display is paced as before (it is never ahead of the vblanks), and
`latewait=1` still always waits. **Not yet measured on a Vita** (3d-zq): the watchdog's `vblank wait` should
fall to near 0 in the Dive and the vblank calls a second rise by about as much (~24 to ~27-28 in the 24-a-second
stretches, a guess from the wait alone).

### The game's own count of late vblanks (2026-11-14, `gametime=`)

The paragraph above is the port's catch-up: it drops the waits after a late step, and each step is still one vblank
of game time (two in a 30 pictures/s room). So when the step itself is the slow part the game runs slow: 74 % of its
speed in Traverse Town's First District at 22 pictures/s, 53 % in its busier view at 16 (docs/native-plan.md "Game
speed when pictures are late" has the table). The game has the PS2's answer built in: its vblank handler counts the
vblanks of a step and the step's end scales the next step by the count (src/screen/display.c func_001104e0,
`D_002BBDFC`, up to 5). The port ran the handler once a hook, so the count never rose.

Now the hook gives the handler every vblank that began on the Vita's display during the step.

| config.txt | |
| --- | --- |
| `gametime=1` (the default) | the vblanks of each step counted: the game keeps its speed down to 12 pictures/s and only pictures are lost. **Off while a pad script plays** (`pad=`, `distart=1` until its end line), so scripted measurement runs are the same as before |
| `gametime=2` | on under a pad script too (the script then moves on one line a step after a late step, so a short press is still read; a scripted route will not walk the same path) |
| `gametime=0` | the code before: one vblank a hook and `latewait`'s catch-up |
| `gametimecap=N` | the most vblanks one step is given (5: the game's own clamp; 1-8). Lower bounds the size of a step at the cost of speed under 60 / N pictures/s |
| `scenetime=1` (the default) | while an event scene runs, the script VM steps at the room's own rate (2 vblanks a pass) however many vblanks the step took, and a hitch's vblanks over the cap are given to the script (not a load's): the scene's waits, moves and cuts keep their time against the voices and music (docs/game-time.md "Event scenes"). `scenetime=0`: the game's drivers as they are. `scenelog=1` prints each event's start and end and each voice clip's frame; `vbpatfrom=N` starts a `vbpat=` pattern at frame N |
| `vbpat=A,B,...` | a test pattern in place of the clock, for Vita3K and the host (`KH1_HOST_VBPAT`): the first hook of each step gives A vblanks, the next step's B, ...; 0 is what the game waits for |

`latewait=1` (the mod menu's Frame catch-up off) still waits for a vblank after every hook; with `gametime=1` that
vblank is counted too, so it costs pictures but not speed. `frames=`, `hold=`, a pad script's line numbers and the
log's `frame N` count vblanks given to the game (the same number as before with the count off).

The watchdog prints, each 2 s window: `kh1-vita: gametime=1: 120 vblanks given to the game in 53 hooks (2.26 a hook,
the most 3), 0 over the cap of 5 dropped`. A window is 120 vblanks of the display, so the first number / 120 is the
game's speed; under a pad script the line says `(off: a pad script plays)`.

### The VU1 FMACs: exact zeros and inlining (session 149)

With the game thread the limit, the VU1 programs are its biggest cost: in 3d-zp's log P13 ~975 ms per 2 s (the
24-a-second stretches), P18 ~1,046 ms and P0 ~440 ms (the 15-a-second ones). Measured offline: the host runner
dumps every Nth run's start (`KH1_HOST_VU1DUMP=DIR:N`, ~2,200 runs over frames 0-21,000 of dive_en.txt), and a
scratch replayer (it includes host/port/vu1.c and out/gen/vu1_tr.c, so it is never committed) runs each dump's
program translated and interpreted and compares the state and the kicks, or runs it N times. Compiled with
vitasdk's gcc (the Vita's code), linked against the Linux libc and counted under qemu-arm with a TB-count plugin.
Two costs stood out:

- **An exact 0 went to the scalar form.** An FMAC whose MAC flag some FMAND reads (vu_ope / vu_opbe / vu_opbel,
  `vu_ek`) answered 0 for any field that came out 0, because NEON's flush makes a denormal 0 where fout() flags U.
  P18's back-face test (an OPMSUB cross product, flagged) has many exact 0s: the scalar form with three fout()
  calls ran ~90 times a run. Now a 0 is told apart: x + y is exactly 0 when x == -y, x - y when x == y, x * y
  when a factor's exponent is 0, ACC + p / ACC - p when ACC == -p / p (p not flushed: a flushed p is bad already).
  NEON's compare reads a denormal as 0, as fin() does. Those get fout()'s Z (and S from the sign) on NEON; a 0
  from a flush still goes to the scalar form (never seen in the dumps after this).
- **The helpers were not inlined.** gcc kept `vu_opbl` / `vu_opbe` as out-of-line clones in tr_13 (tr_13 is too
  big for its inlining limits), each call passing the VF through memory. They are `always_inline` now (the code
  grows ~10 KB). vu_opbl / vu_opbel also take fin() of the whole register before the lane, so four FMACs that
  broadcast x, y, z, w of one register share it.

ARM instructions over the dumps (10 passes each, the replayer's own copying left out): P13 166M -> 98M (-41%),
P18 169M -> 111M (-34%), P0 250M -> 241M (-4%). All 10,090 runs of a second, denser dump set (every 331st run)
give the same state and kicks as the interpreter; vu1neon_test now makes a third of its cases cancel (b = +-a,
c = +-a*b, some a bit off) and catches the Z weights reversed or an "exact" claimed for every ADD or MUL.
**Not yet measured on a Vita** (3d-zr): the `vu1 programs:` line's P13 / P18 ns a pair (~49 / ~51).

## P18 as hand-written C (session 150)

The first step of running the VU1's vertex work natively: P18 (the 3D renderer's main vertex program, about a
third of the game thread's VU1 time in the Dive) written by hand as C, `host/port/vu1_nat.h`, included by
vu1.c after the FMAC helpers. It runs in place of the translation when the micro memory holds P18 and the run
starts at 007 (`vu1nat=0` on the Vita / `KH1_HOST_VU1NAT=0` on the host goes back to the translation; vu1tr=2
compares it with the interpreter as it does the translation).

What P18 does, from 007: it reads a record stream at TOP. Op 0 loads a matrix into one of three slots (vf05-08,
vf12-15, vf19-22). Op 1 is a GIF tag and z vertices, each a qword whose w picks the slot, the position and the
STQ. Anything else ends the stream. Each vertex: the slot's matrix times the position, Q = 1 / w, xyz and STQ
times Q, the screen edge from the last vertex, the z of its cross product with the edge before (the operands
swapped on alternate vertices) whose sign is the ADC bit, and XYZ to 12.4. Out at TOP + 0x1E0: the tag, then
STQ, RGBA (vf01) and XYZF2 per vertex; at the end the EOP word and the kick.

It is **bit-exact**, not an approximation: every FMAC is the same NEON operation with the same fin() / fout()
clamps as the translation's helper, Q is qop()'s, and the MAC flag is vu_ek()'s with the scalar form where that
answers 0. What it saves:

- The registers stay in NEON registers across a vertex instead of being stored and reloaded at every
  instruction (on the A9 a load of what NEON just stored waits for the store).
- Values the loop makes are already fout()'s (finite, no denormal), so fin() is applied only to what comes from
  VU memory or the registers the run starts with.
- The cross product's MSUB is needed in full only for the run's last vertex (its MAC flag and vf30 are what the
  run leaves behind). Every other vertex needs only z's sign, which NEON gives exactly unless z or its product is
  0; those go through vu_ek() as before. The last vertex is redone in full at the end.
- The VU's branches that pick the matrix, the per-instruction counting (the run's pair and cycle counts are
  added up per record instead, the same totals), and qop()'s call.

Checked offline with the session 149 replayer: all 3,397 dumped P18 runs (two dump sets) give the same
registers, VU memory, Q / MAC / I, pair and cycle counts and kicks as the translation. ARM instructions over the
2,790 runs of the denser set: translation ~50.7M, native ~31.4M (-38%). The bigger saving on the Vita should be
the memory round trips, which an instruction count does not show; the `vu1 programs:` line's P18 time per run
measures it (**not yet measured on a Vita**).

A full ARM build of the host runner (vitasdk-independent, `make vita-armcheck`) over 6,500 frames of
dive_en.txt under qemu-arm gives the same 130 frame digests as main, and the same VU1 run, pair, cycle, kick
and translated counts in every `vu1 frame` line. P18 runs from 000 (its setup) still go to the translation.

## P13 as hand-written C (session 150)

3d-zt (P18 native) measured on the Vita: P18 40 -> 25.5 ns a pair (-36%), close to its -38% in ARM instructions,
so the instruction count is a fair guide on the A9. The Dive's frame rate stayed ~14.6 pictures a second: P18 was
~3% of the game thread there, P13 and P0 most of the VU1 time. Keeping the translation's VFs in local variables
(a quick transform of vu1_tr.c in scratch) changed P0 and P13 by under 1%, so the programs get written by hand.

P13 (`nat_13` in vu1_nat.h) is the skinned renderer, from 006. Its records: op 0 a matrix (w 0: into slot z; w 1:
this record is the bone palette; else nothing), op 1 a GIF tag and z vertices, op 2 a stream of bone indices
(the x y z w words of its qwords, read one at a time through a JR whose target names the word), anything else the
end. A vertex is (-, -, -, n), n pre-weighted positions and STQ. Each position goes through its index's matrix
(0 / 1 the slots, 0x100 + k the palette's k-th, loaded into slot 2) and the products are summed in ACC, then
vf28 = ACC + vf00 * I with I 0 (a -0 in ACC becomes +0). Then as P18: Q, STQ, the screen edge, the ADC from the
cross product's sign, plus a guard band: CLIPW of (x, y, z / 4096 through 20.12) - 2046 against 2046, and the
ADC also when any of the last three vertices is outside it (FCAND 0x3FFFF).

The same savings as P18 (registers in NEON, fin() only on what comes from memory, the cross product's MSUB in
full only for the run's last vertex), plus the slot matrices fin()'d once until a load replaces them. All 2,035
dumped P13 runs (both sets) give the same registers, VU memory, Q / MAC / I / clip flags, pair and cycle counts
and kicks as the translation. ARM instructions over the 1,657 runs of the denser set: 41.8M -> 24.2M (-42%).

## P0 as hand-written C (session 150)

3d-zu (P13 native too) on the Vita: P13 37.3 -> 21.9 ns a pair (-41%); the Dive 15.7 pictures a second over frames
1,500-13,000 (zt 14.2, zr 14.9 over the same stretch). P0 is now ~25% of the game thread on its own.

P0 (`nat_0`, from 00c and from 04e, its branch there) is the map renderer: a strip of vertices (the position with
its flags in w, the colour as integers, ST in 20.12). It is software-pipelined: each pass takes one vertex into view
space (vf13-16), the one before into clip space (vf01-04), projects the one before that, and tests the triangle of
the last three view-space vertices. CLIPW of each against its w (each vertex's six bits are worked out once here
and shifted in, where the program does three CLIPWs a pass); the vertex's flags ANDed with the MAC flags of the
cross product's z times the flags word as a float; the ADC (XYZF2's w to vi12) for a back face, a vertex flagged 0,
or a triangle wholly outside one plane (the FCOR chain). It is written pass for pass in the translation's order.

A triangle that crosses a plane goes to the program's clipper (05e-111, `nat_clip`): the triangle cut against
five planes in turn (the polygon, up to nine vertices, between the buffers at 58 and 80; 11a an edge, 140 / 15b
where it crosses), then into clip space and kicked as a fan of its own at 30, the fan's triangles tested for a
back face as the strip's are. nat_0 puts its registers back into vf[] / vi[] / acc, runs the clipper on them
with the translation's own operations (vu_op() and the rest, in its order; only ~1.5% of triangles get here),
and takes them back. The clipper's MAC flag is that of its last FMAC whose flag the program can read (123 / 131,
15a / 175, 0fa); its stalls are 078, 0e8 (WAITQ), 7 for each crossing worked out, and 1 at 107 when the last
vertex skipped the back-face test (0fd's DIV still running).

All 4,467 dumped P0 runs match the translation (registers, VU memory, flags, counts, kicks); a 6,500-frame
qemu-arm run gives main's 130 digests and vu1 lines. ARM instructions over the 3,665 runs of the denser set:
108.2M (translation) -> 79.1M (native, the clipping runs given up and run again by the translation) -> 71.5M
(the clipper native too, -34% on the translation).

## P11 and P10 as hand-written C (session 151)

The zx log's `vu1 programs:` line after P18 / P13 / P0 went native: in the Dive's busy stretches P11 ~410-460 ms per
2 s (36 ns a pair), P0 ~330-590, P4 ~115-150 (45 ns), P10 ~40-50 (34 ns). P11 and P10 are now in vu1_nat.h too; P4 is not (below).

- **P11** (`nat_11`, from 007) is P18 with two more tests per vertex. After the matrix, SUB.w vf00 = w - 1 and an
  FMAND of its S bit: w < 1 culls the vertex (FCSET 0x3F, the ADC; no STQ or XYZ written, vf28 left unprojected,
  vf29 / vf30 the loaded qwords). Else as P18, plus vf29.w = 2048 (vf31.w + I), vf31.xy = xy - 2048 and a CLIPW of
  (x - 2048, y - 2048, 0) against 2048; the ADC when FCAND 0x3FFFF (any of the last three vertices off that guard
  band) or the cross product's z is negative. The run's MAC flag is the last vertex's: the cull's SUB.w, or the
  OPMSUB in full. The program has no stalls (every pair one cycle).
- **P10** (`nat_10`, from 006) is not a sibling of P13: a strip of positions only. Records: op 0 a matrix in the
  next four qwords (z the slot), op 1 a GIF tag and z positions (w the slot; the position's own w is not read:
  MADDw adds the matrix's w row times vf00.w), anything else the end. Software-pipelined three deep (transform,
  1 / w and project, ftoi4 and store with the ADC word 0). The program assumes z >= 3: with fewer its u16 count
  wraps and it writes 65,536 vertices round VU memory; nat_10 does the same. Stalls: 031 (1), 057 (1), each
  loop pass after the first (2 at 05c), 076 (1).

- **P11's culled run.** When every vertex of a run is culled, vf26 / vf27 keep what the run loaded, not fin()'d
  copies: the first nat_11 stored its clamped locals there and a disc run showed it (vf27.z ff7fffff for
  fff1ca69, a NaN pattern). It now stores them only when a vertex was not culled. The made-up streams never culled
  every vertex of a run, which is why the fuzzer missed it.

Checked with a scratch fuzzer (it includes vu1.c and out/gen/vu1_tr.c, so it is never committed): record streams
made up at random (matrices, positions and slots, a sixth of the floats from the edges: zeros, denormals,
Inf / NaN patterns, +-max; repeated vertices for zero edges), each run native and translated from the same state,
comparing every VF / VI, ACC, Q / I / MAC / clip, VU memory, the kicks' hash, pairs and cycles. 30,000 P11 and
20,000 P10 runs identical, built with vitasdk's gcc and run under qemu-arm (a one-cycle change in any of P11's
paths is caught). qemu-arm wall time, native against translated (P18's 67% measured -36% on a Vita): P11 67%,
P10 72%.

On the disc's own runs (the English disc, the Dive pad script, `KH1_HOST_VU1DUMP`): 24,116 runs dumped with
their state and replayed native against translated, every one identical (P0 11,118, P13 4,321, P18 2,876, P11
2,262, P10 999; the "given up" ones, entries a native leaves to the translation, compared as tr_go runs them).
The ARM build under qemu-arm, 6,500 frames of the Dive with the translation on, gives the same GS digests every
50 frames and the same `vu1` lines as the branch it builds on (the whole log is byte-identical).

On a Vita (a test build that still had the P4 main loop, through the Dive): P11 20-22 ns a pair (36 before), P10
23-24 (34). P4 stayed at 42-49 ns a pair (45 before), as the clipping count below predicts.

### P4 needs a native clipper first

P4 (from 00c, and 045 which branches there) is P0's main loop without the back-face test. A native main loop was
written and passed 20,000 fuzzed runs, giving up (answering 0 and letting the translation redo the run) when a
triangle reaches the clipper at 054. On the disc's runs that is most of them: 465 of 541, 408 of 527 and 118 of
131 P4 runs in three dumped stretches of the Dive clip, so a main loop alone would mostly add work. It was taken
out. Native P4 needs the clipper too: P0's (05e-111, `nat_clip`) with other registers (vi15 the link, vf06 / vf07
for vf23 / vf24, no stack saves of those), a SUB.xyz where P0 has SUB.xyzw in 12a / 145, and its own fan stage
without the back-face test. P4 is ~115-150 ms per 2 s in the busy stretches, so it is the next VU1 program worth
doing after this.

## P12 as hand-written C, and vu1nat=2 (2026-10-31)

P12 (renderer B's lit models, docs/renderer-spec.md 2.3) was the largest VU1 program still run as its translation
(~7% of the game thread's instructions on a Vita, "Clocks and compiler flags" above). `nat_12` in vu1_nat.h runs it
from 007 the way nat_11 / nat_13 do: P18's record stream, with matrix records of seven qwords (the slot's matrix and
then its three light rows, vf09-11 / vf16-18 / vf23-25) and per vertex:

- the light rows times the normal, w from vf04.w (MOVE.w), MAX 0 on all four fields; vf01-03 times that plus vf04
  (xyz), MINI 255 (I), FTOI0: the RGBA written after STQ;
- Q = 1 / w, STQ and xyzw times Q; the guard band vector (x + 0, y + 0, z through FTOI0 / ITOF12, then xyz - 2048)
  CLIPW against 2048 (vf29.w = vf00.w * I);
- the screen edge and the cross product's z sign as in P18; the ADC when FCAND 0x3FFFF (any of the last three
  vertices off the band) or that sign is negative; XYZ to 12.4.

The run's MAC flag is the last vertex's OPMSUB in full, CLIP the band bits, I 2048, vi07 0x20, vi09 the vertex's
count in its group & 3 (before vi10's increment), vi13 0x8000 once a vertex ran. Stalls: 19 cycles a vertex (05e,
063, 064, 06d, 06e, 06f and the OPMULA), none elsewhere.

**`vu1nat=2` / `KH1_HOST_VU1NAT=2`** (vu1.c `nat_check`, committed): every run that has a native form runs it and
then the translation from the same state, and compares the registers, Q / I / MAC / clip, VU memory, the kicks'
hash and also the pairs and cycles (the `vu1 frame` line's "checked (N differ)", `kh1-vu1: native P.. differs`
lines). The translation's run is the one kept. It needs a NEON build (the Vita, or `make vita-armcheck` and
qemu-arm; `apt install gcc-arm-linux-gnueabihf` gives the compiler); on x86 there is no native form to check.

Checked: the ARM Linux build under qemu-arm, the English disc's Dive (dive_en.txt), 7,000 frames with
`KH1_HOST_VU1NAT=2`: 608,784 native runs of all the native programs (P12 13,530 of them), none different. A build
with nat_12's cycle count off by one on runs of more than 40 vertices reports "differs ... cycles" (20 lines and the
counts), so the check sees a one-cycle slip. qemu-arm wall time of P12 over those frames (a timer around each run,
so its kicks are in it): 1.95 s native against 2.12 s translated (92%); P11 and P18 measure 90% / 89% the same way,
and they came out 20-36% faster on a Vita, so P12 is expected to be about as much faster there. P12 is a small share
of the Dive as a whole (2.0 s of ~75 s of VU1 run time on qemu over the 7,000 frames); the stretches with the lit
models are where it shows. **Not measured on a Vita.**

## The GS worker after the native VU1 programs (session 150)

zv on the Vita (P0's main loop native): 15.8 pictures a second over frames 1,500-13,000, flat on zu's 15.75,
though VU1 went from 14.7 to 13.0 ms a frame (P0 68 -> 46 ns a pair). The game thread's wait for the GS worker
went from 2.8 to 5.9 ms a frame: the worker (second core) is busy ~28 ms of each ~31 ms frame, so it sets the
rate now. Under qemu-arm (frames 5,000-5,060, `vcpu 2`) its time is per vertex and per triangle: gs_kick, the
prim hook's state compare (kh1_pipes_prim), draw_into's target search and page marking, the ring copies.

Cuts, each giving main's 130 digests and vu1 lines over 6,500 frames:
- `kh1_gs_gen` (gsregs.c) moves when set() changes a register's value; kh1_pipes_prim skips building and
  comparing KH1DrawRegs while it and PRIM are what they were at the last compare.
- draw_into: the last target found for a colour / a Z surface tried first; each target's page list kept for
  its columns and height (the Dive marks its targets again after each of its many uploads).
- kh1_gsmem_draw: the same registers again with no upload, copy or pixel write since only count (draw_into
  would return early for each target).
- kh1_gs_packed_stq_xyzf: a TRISTRIP's vertex past its first four, with the draw state found, does gs_kick's
  steps for that case only.

zx on the Vita: still 15.7 pictures a second; VU1 12.3 ms and the worker 26.9 ms a frame, but the three cores
are each ~27 ms busy now: the worker waits 5 ms a frame for the recording on the GPU thread, which waits ~7.5
ms a frame in sceGxmFinish before writing uploads into targets (pend_flush, one a frame in the Dive).
3d-zy: pend_add keeps only the blocks that land in the target's pixels (pend_write dropped the rest after the
wait), and marks the target pending only when one does; the log's `uploads into targets:` line counts both.
zy2 on the Vita (with main's sound fix): 15.7 again; 87% of the blocks land in the target's pixels, and the
wait stayed ~5 ms a frame. The GXM mock's calls for frame 4,999 of the Dive show why: the flush is at the
begin of the shadow pass (target 2, loaded, with CLUT-sized uploads into it), and neither target 2 nor 3
(the slot capture's, also pending) had been drawn or sampled by any scene of the frame yet. So each target
now keeps the last scene that drew or sampled it (`used`, from a count of scenes begun), and pend_flush
waits only when one of its targets was used by a scene sceGxmFinish has not yet covered; a CLUT readback
waits only when its target was. The log's line adds the flushes that needed no wait. The mock (scenes run
late, at sceGxmFinish) gives the same display and 3D target hashes every 50th frame over 6,500 Dive frames.

The worker's instructions in those frames: 336M -> 257M (-23%). A word-at-a-time copy for small ring ops was
tried and dropped: more instructions than the library's NEON memcpy.

## Waits for one scene, NEON unpacks, P4 native (session 151b)

Main 9c32dca on the Vita (frames 1,500-13,000): 15.7 pictures a second, as zy2. The upload wait was gone (5.1 ->
0.1 ms a frame) but the CLUT readbacks' waits grew from 1.8 to 7.3 ms: each still a sceGxmFinish, and the GPU
was now further behind when the frame's palettes were read (the Dive reads 14 back from a target its second scene
drew, after every 3D scene is sent). That wait runs down the chain: the GPU thread ~8.7 ms a frame in waits, the
GS worker 8.1 ms waiting for the recording (on the GPU thread), the game 5.3 ms waiting for the GS worker.

- **gxm.c `scene_note` / `wait_scene`**: each scene's sceGxmEndScene gives a fragment notification that writes
  the scene's number (word 400 of GXM's notification region) once it is done; a target's `used` is the last scene
  that drew or sampled it, and the readback, pend_flush and a blit wait only until that scene has written (a busy
  poll on the GPU thread; past 100 ms a sceGxmFinish, as before). The log's `uploads into targets:` line counts
  these waits (their time stays in `gpu waits`). The host's mock writes the notification when it runs the scene,
  and gxm.c there does a sceGxmFinish for an unfinished scene (the mock runs scenes only then).
- **vu1.c `unpack_run` on NEON**: a vector's elements in one load, widened, ROW added in a register (and the
  V4-32 copy without a memcpy call a qword). The game thread under qemu-arm (frames 5,000-5,060): 466M -> 440M.
- **P4 native** (`nat_4`, with `nat_clip`'s P4 form): the main loop as session 151 wrote it, and the clipper
  P0's with P4's differences (vi15 the link, vf06 / vf07 into the buffer, only vi3 / vi7 / vi10 on the stack,
  SUB.xyz at 12a / 145, and P4's own fan at 0cd-0ee without the back-face test). The dumped disc runs: 542 P4 runs,
  3,385 of their triangles clipped, every one the same as the translation (registers, VU memory, flags, kicks,
  pairs and cycles); P0's 4,467 the same as before.

Checked: the ARM build's 130 GS digests and vu1 lines to frame 6,500 identical to main; the GXM mock's display and
3D target hashes every 50th frame over 6,500 Dive frames identical to main's gxm.c. **Not yet measured on a Vita.**

## The VU1 strips in one piece (session 151)

The VU1 programs' kicks are PACKED [ST, RGBAQ, XYZF2] TRISTRIPs. Each vertex went through the GS model one at a time
(gs_kick, or session 150's shortcut past a strip's fourth vertex), and each drawn triangle was a prim hook call:
kh1_pipes_prim's compare, a recording op copying the three queued vertices (96 bytes), and on the GPU thread r_prim
assembling and converting all three vertices again (so each strip vertex went to the GPU's form three times).

- **gsregs.c `gs_strip`** (`kh1_gs_strip_hook` set): with the draw state found (each packet's first vertex too: its
  PRE PRIM's relook done once here), a TRISTRIP's vertices are taken together: the same register file, queue, extent,
  counts and session 135's quad as gs_kick leaves them, the draw bits collected, then one hook call for the strip and
  `kh1_gsmem_draw_n` for its triangles (the calls after the first only count, as before; split at the quad's draw so
  the order with gs_quad stays). Up to 128 vertices a call; a longer strip carries its queue into the next.
- **pipes.c `kh1_pipes_strip` / `r_strip`**: the state compare and texture lookup once (`prim_state`, shared with
  kh1_pipes_prim), one recording op of the draw bits and the vertices (32 bytes a vertex); on the GPU thread each
  vertex is converted once and each drawn triangle goes to kh1_cmd_prim exactly as r_prim gave it (the GS's order,
  IIP 0's colour, the same signature), so the commands and batches are the same.
- **Switch**: config.txt `gsstrip=0` (Vita; it needs recq=1) or `KH1_HOST_GSSTRIP=0` (host) goes back to a hook call
  a triangle. The Vita log's `the recording:` line says `, the VU1 strips whole` when on.

Under qemu-arm (en.iso, dive_en.txt, frames 5,000-5,060, the Vita's thread order, spin-waits and the host's digest
left out): the GS worker 285M -> 229M instructions (-20%), the GPU thread 266M -> 230M (-14%); the game thread is
unchanged. Checked: the ARM build's 151 GS digest and vu1 lines to frame 6,500 identical to the base; on x86 the
worker-order run's GPU target hashes and GS digests every 50th frame the same as the base to frame 5,550 (110 of
each; the runs were stopped there), and the trace-5 gxmcheck log to frame 6,500 the same but for host pointers
(`node draw ... arg`) with its 4,758 shots byte-identical.
`make test` PASS, kh1.elf byte-identical. **Not yet measured on a Vita.** Left on the worker: the upload stores
(kh1_gsmem_image ~37M), the library copies (~30M: the rings), the GIF decode of the other paths; on the GPU thread
the batcher's per-triangle key and compares (kh1_batch_key, memcmp: ~25M with their library share), which a
strip-level batch call could cut next.

## Clocks and compiler flags (2026-10-30)

**Clocks: already at their highest.** host/vita/main.c has set them since session 137v, before the display
starts: ARM 444 MHz (an application starts at 333), bus 222, GPU 222, GPU crossbar 166. The log's
`kh1-vita: clocks: ARM 444 MHz (was 333), bus 222, GPU 222, GPU crossbar 166` line says what the Vita
accepted. Nothing more to get here.

**-mcpu / -mfpu: already the A9's.** vitasdk's gcc 15.2 is configured `--with-arch=armv7-a --with-tune=cortex-a9
--with-fpu=neon --with-float=hard --with-mode=thumb` (`arm-vita-eabi-gcc -v`; `-Q --help=target` shows
`armv7-a+simd`, NEON, hard float, Thumb-2), so `-mcpu=cortex-a9 -mfpu=neon` change no instruction.

**`--opt` (tools/vita/build.py, or `KH1_VITA_OPT=`)** picks the optimisation; the default stays `o2` (o3lto measured no faster on a Vita, below):

| `--opt` | game files (src/, ovl/) | platform (host/null, host/port, host/vita) | link |
|---|---|---|---|
| `o2` (the default) | -O2 | -O2 | |
| `o3` | -O3 | -O3 | |
| `lto` | -O2 | -O2, LTO | -O2 -flto |
| `o3lto` | -O3 | -O3, LTO | -O3 -flto |

- **LTO is for the platform only.** The game's files declare a function as a variable where they take its
  address (`extern u8 func_x[]`, as the matching code needs), which is legal one file at a time but LTO's
  merge refuses ("function redeclared as variable", 10 of them in src/ and ovl/). The platform is where the
  hot code is anyway (the VU1 programs, the GS worker, the recorder): LTO lets gcc inline across its files
  (gs_kick into kh1_gs_write and the like).
- **host/port/memmap.c stays out of LTO**: it defines the fixed memory map's names in top-level asm
  (`.set`), which LTO's symbol table does not see (the link then misses D_00720000 / D_009A0000).
- **The SDK's named variables need `used`.** `sceUserMainThreadStackSize` (read by vita-elf-create for the
  process parameters) and `_newlib_heap_size_user` (newlib's sbrk) are never referenced by our code, so LTO
  dropped the first: the first o3lto VPK started its main thread with the default 256 KiB stack and stopped
  at launch on a Vita (the core dump: stack 0x40000; MAIN_OWN alone is 4 MiB). host/vita/main.c marks both
  `__attribute__((used))`, and build.py refuses a Vita link without them.
- **Fat LTO objects** (`-ffat-lto-objects`): census.py's nm reads each object's symbols before the link.
- No flag that changes a float result: `-ffp-contract=off` stays, no `-ffast-math`. The pictures must stay
  bit-identical.

Cost: the Vita build takes ~9 minutes on 4 cores (from ~5.5; the platform's files compile one at a time),
the code ~2.19 MB (from ~1.83 MB), and LTO dropped ~4 MB of unused platform .bss.

Checked: the ARM Linux build (`make vita-armcheck`, gcc 13, the same `--opt o3lto`) under qemu-arm over 6,500
frames of dive_en.txt (`KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50 KH1_HOST_GPUQ=1 KH1_HOST_VU1=1
KH1_HOST_VU1TR=1`, en.iso) gives the same 130 GS digests and the same `vu1 frame` lines as `--opt o2`, and the
same log but for host addresses. The ARM profile (qemu-arm 8.2 built with `--enable-plugins`, a per-TB
instruction count plugin, frames 5,000-5,060 as the difference of two runs, `KH1_HOST_GSQ_CHECK=1000
KH1_HOST_RECQ=1` added): the work without the queue waits' spin (q_wait_tail) ~1,327M -> ~1,256M ARM
instructions (-5%); the spin itself 570M -> 162M (the threads wait less, or wait faster: qemu's timing is not
the Vita's). An instruction count does not show what -O3 is mostly for (scheduling, unrolled loops on the
A9's dual issue) nor the cost of the larger code in the A9's 32 KiB I-cache, so **the Vita decides**: compare a
Vita log of the Dive (pictures a second, the `vu1 programs:` and `gs worker ops:` lines) against main's
9c32dca (15.7 a second).

**On a Vita (o3lto-b, Shay's, English disc, 2026-10-30): no measurable gain.** Pictures a second over frames
1,600-6,200 of the Dive (from the watchdog lines' frame and time, two game frames a picture): 16.1, against
15.5-16.3 for the day's other builds from main's code (main 9c32dca's own run 15.7). The per-window medians over
the same frames match main's run: P13 21 ns a pair (22), P4 45 (45), the GS worker busy 2,169 ms (2,184), the
GPU thread 1,311 (1,304), VU1 1,057 ms (1,060), the DMA walks 1,507 (1,486). The A9's time is in memory traffic
and the threads' hand-offs, which neither flag changes. So the default stays o2 (smaller code, half the build
time, no LTO surprises like the stack size below); `--opt` stays for later tries.

Where the instructions go in those frames (o2, the spin left out), for the hand-written NEON question:
P0 native (nat_0) ~11%, the translated tr_12 ~7%, the GS worker's kicks and GIF decode (gs_kick,
gif_qword, gif_value, gif_block, kh1_gs_packed, kh1_gs_write) ~21%, the recorder's vertices (r_prim,
kh1_vertex_of, kh1_pa_vertex, kh1_batch_*) ~8%, unpack 3.5%, kh1_gsmem_image (the uploads, already NEON)
under 3%; the libc (memcpy and the like, glibc's here, newlib's on the Vita) ~15%. The vertex transforms that
cost the most are the VU1 programs, already NEON (P0, P10, P11, P13, P18 native); tr_12 is the largest one
still translated, and a native form of it is the next NEON step of that kind (bit-exact, as the others). The texture and palette conversions
are not where the time goes in the Dive. The GS worker and the recorder are being reworked elsewhere (the GS
worker's speed, and a native renderer that would draw from the game's draw lists without them).

## Undefined return values fail the build (2026-11-16)

0.8.0 crashed in the Moogle's synthesis menu (docs/vita-run-2026-11-16.md): gamedata.c's item-name lookup, made
`u8 *` by decomp `6e7c76df` with its bare `return;` kept, returned the EE's v0 on the PS2 and 0 on ARM (GCC 15 wrote
`movs r0, #0`). The game's flags carry `-w` and `-Wno-error=return-mismatch` for the decomp's gcc 2.96 C, so gcc's
warning was never seen.

Since then `tools/vita/build.py` compiles the game files without `-w`, with `-Wreturn-type` (and `-Wreturn-mismatch`
on gcc 14 and later), reads both diagnostics from the compiler's output (`tools/vita/returncheck.py`) and **fails the
build** on any non-void function with a bare `return;` (`no-value`) or a fall off its end (`falls-off`) that
`tools/vita/return_allow.tsv` does not list. Each row there names why no caller reads the value; a function a
caller reads is fixed in the decomp instead (return what the EE's v0 holds), with its PS2 objects still matching.
A row nothing hits any more is printed as stale; delete it. The build's other output is unchanged (the
remaining warnings stay in the captured compiler output, unprinted).

`python3 -I tools/vita/returncheck.py` runs the same check without a build (every game file to /dev/null with
the Vita's gcc, ~6 min on a busy Mac), and `--lint` checks that each row's file defines its function (in `make test`).

On decomp `bf2bf0cd` it found 15: the five gamedata.c lookups of triage ticket 1 (the crash; fixed in the decomp,
`f35722c3`, the pin since ticket 1's PR) and ten fall-offs whose callers never read the value, the ten
`return_allow.tsv` lists (two called as `void`, six memory-card steps called through a `void` table, an object task, and the
Gummi editor's save, which falls off only for a slot past the ten). The `src/sdk` hit the triage named
(`func_002640f0`) is not compiled for the Vita (the port replaces src/sdk). The same check runs in
`build.py --linux-arm` (its gcc gives the same 15).

`tests/host/pads/itemnames_en.txt` opens every screen that draws an item's name through those lookups, with items
held: the field menu's Items, Equipment and Status pages and the Traverse Town Moogle's synthesis list
(`goto=3,11,52`, then `goto vm 4`). It passes only with ticket 1's decomp fix (`f35722c3`): without it the host
segfaults on the Items page and Vita3K logs `Invalid read of uint8_t at address: 0x0` (19,066 of them on 0.8.120,
none on 0.8.121, which carries ticket 1). Its header has the run lines and the GS digests on each screen.

## The flashing floor: one-byte enums (2026-10-28)

The Dive's stained-glass floor (and other grid-effect ground) was missing on every other drawn frame on a
Vita and in Vita3K, never on the host, the x86 gxm_mock run or the ARM Linux build under qemu-arm. The
lost draws were not the GPU's: on the bad frames the game's VIF1 stream itself was different (208 VU1
runs, 303 kicks and 29 program loads against 305 runs, ~586 kicks and 13 loads; 47 draws against 54), and
a real-Vita log (3d-za) had the walk's "N words no VIF code" lines with the chain dumped: the grid effect's
two DMA lists (D_004761A0 / D_0047A1E0, src/gfx/grideff.c, swapped by D_00351BD0) with a third tag of
`refe qwc 49154` in one and a `ref` to non-VIF bytes in the other. That tag is the header func_00106ed0
writes through `EntE` / `EntLb`, structs whose second field is `EN`, a one-value enum the matching code uses
for its alias set.

The cause: vitasdk's gcc (arm-vita-eabi, a bare-metal EABI) makes an enum as small as its values,
`-fshort-enums` by default, so `EN` was one byte and the structs' later fields moved; the EE's gcc and
every host compiler make it an int. Not the memory layout (the x86 runner with the Vita's misalignment and
the ARM build linked above 0x80000000 both draw the floor), not the GS worker's timing (an x86 worker
slowed by 30 µs an op), not the VU1 programs.

tools/vita/build.py now compiles the game's files (src/, host/null, host/port, the native overlays) with
`-fno-short-enums`, and host/vita's own files with `-fshort-enums`: SceGxm's and vita2d's structs are laid
out for one-byte enums, and no struct the two sides share has an enum field (include/platform's enums are
unnamed constants). The link takes `--no-enum-size-warning` for the mix; `readelf -A` on an object shows
`Tag_ABI_enum_size: int` for the game's and `small` for host/vita's.

## Sound (2026-10-29)

The game's sound plays through **the disc's own IOP sound driver** (LIBSSL.IRX, read from the image at the
game's sound bind; nothing of it is in the VPK), run by a small IOP and SPU2 in host/port/ (iop.c, spu2.c,
snd.c; docs/sound-spec.md section 6 has the details and what is not modelled). host/vita/audio.c runs it
on three threads. A tick thread runs the driver's 240 Hz ticks up to 33 ms ahead of a mixer, which applies
each tick's SPU2 writes and mixes 64 ms ahead into a ring; both run below the game's threads on any core.
An output thread hands the ring to sceAudioOut's main port (48 kHz stereo, 256-sample buffers) and plays
silence where the mixer has fallen behind. The game thread only copies its per-frame command queue into
a FIFO; the RPCs whose answer the game reads wait on the tick thread's lock.

- `snd=0` in config.txt turns it off (the null server, silence, as before). Without LIBSSL.IRX on the
  image (a wrong or partial image) the log says so and the game runs silent. `sndcore=N` pins the tick
  thread and the mixer to core N (0, 1 or 2); 3 puts all three sound threads on the system's core (CapUnlocker);
  -1 lets the two run on any of cores 0-2. The default asks for core 3 and, refused, uses core 1, the GS worker's
  (0.7.10: `kh1-vita: sound: core 3 refused (...), the sound on core 1`); `sndcore=-1` is the off switch, the
  behaviour before 0.7.10 on a console without the plugin.
- The log: `kh1-snd: sound driver LIBSSL.IRX (85501 bytes) running, tick 240 Hz`, `kh1-vita: sound: the
  disc's driver ticking and mixing on any cores ...`, and every 2 s a watchdog line, `kh1-vita: sound: K ms
  ticking, N ms mixing, B buffers played (S short), Q frames queued, T ticks, I IOP instructions, V voices
  on, R RPCs (F FIFO full)`. B is about 375 per 2 s (48,000 / 256 x 2). S counts the buffers the mixer had not
  filled in time (the sound breaks up). Q is how far ahead the mixer was (up to 3072). K or N over
  about 2000 means that thread needs more than a core (both count time they were preempted too).
- The first test (one thread on core 2, above the GPU thread) broke up and made the picture lag once
  the title music started: it needed about 80% of core 2 (sound-spec 6). Builds b and c (one mixer
  thread below the game's) stopped the lag but still fell short on the title's music and the New Game
  load; build d splits the ticks and the mix onto two threads.
- The SPU2 model has no core PCM input (BlockTrans); the movies' sound is the movie files' own, decoded and played by
  host/vita/movie.c on its own audio port (native-plan.md "Track B"). The real driver also changes timing where
  an event waits for a voice line, so host pad scripts drift when run with sound (sound-spec 6).
- 2026-10-30 (build snd-f): most of the room's and the events' sound effects were silent after the first
  room change, and the battle track never loaded: the IOP model's memory pool allowed only 64 blocks
  (sound-spec 6, "The pool's block limit"). Fixed, and the SPU2's noise generator added. With the SEs
  playing the driver does about 60% more work in Dive on the host (1.30 G IOP instructions over the first
  20,000 frames instead of 0.80 G); watch the "short" count on the sound line in busy rooms.


### The sound's priority (2026-10-31: sndprio=-4, the default)

With renderer=native the Dive keeps all three cores busy (the GS worker ~2.26 s of 2.4), and the sound's tick and
mix threads, below the game's threads, got too little: ~150 of ~450 buffers a window came out short (silence in the
gap), heard as garbled sound. config.txt `sndprio=N` sets their priority against the game's (0x10000100 + N).
Shay's Vita run with `sndprio=-4` (above the game) played clean, so -4 is the default; `sndprio=16` is the old
setting. The threads are paced by the output (the mixer stops 64 ms ahead), so above the game they take only the
time the sound needs. Its cost to the frame rate is not measured yet.

### The sound's driver as C and a cheaper mix (2026-10-31)

Build with `LIBSSL.IRX` (from your own disc's root) beside the ELF in the repo's root: the build translates the
driver to C (out/gen/iop_rec.c, never committed: code made from your disc's driver, addresses and C, no bytes of
the IRX since nodata_check covers it in 0.3.9). The log says `kh1-iop: the driver runs as C (93
functions translated at build time)`; without the file it runs on the interpreter as before. The mixer works in
passes with NEON for the volumes and sums. Output byte-identical on the host; about 2.5x fewer ARM instructions for
the two sound threads together (sound-spec 6, "The driver as C and the mix in passes"). Watch the sound line's
`ms ticking` and `ms mixing` (before: ~800 and ~630 per window in the Dive).

**0.0.47 (2026-11-09): measured, and cut by a third** (native-plan.md "Stage 8 on the Vita"). The log now says `263
functions translated` (the driver's table-called callbacks too); the mix's interpolation, reverb and master volumes run
in NEON. In the Dive the two threads took ~240 + ~450 ms a window before and ~165 + ~270 after; no short buffers either
way. Switches: `sndneon=0` (the plain C mix), `iopcb=0` (the callbacks on the interpreter), and `sndneonab=1` /
`iopcbab=1` to alternate each with its default every watchdog window (an A/B in one run; tools/vita/sndab.py reads it).
The sound line adds the interpreted instructions, the switches, and the tick thread's time waiting for the lock and in
the queued sends.

**The build now refuses to package without it (2026-11-01).** The natchain, pendgpu and main 9a95cf9 VPKs were
built without LIBSSL.IRX in the repo root, and their sound ran on the interpreter (~780 ms of ticks a 2.1 s window,
the log's `kh1-iop: 4 of the driver's functions run as C`); nobody noticed until a Vita log was read. tools/vita/build.py
now stops before compiling when LIBSSL.IRX (or SLPS_251.98, for the VU1 translation) is missing or fails to
translate; `--allow-interpreter` (or `KH1_VITA_ALLOW_INTERP=1`) builds anyway with a banner when LIBSSL.IRX is missing
or SLPS_251.98 is present but doesn't translate. A missing SLPS_251.98 stops the build even with the opt-out (#285):
build.py says `--allow-interpreter does not cover it`, since the ARM data map (out/gen/data.tsv) and the link read
the file. At run time the log also
says `kh1-iop: WARNING: the driver is NOT translated (...)` when the driver runs on the interpreter.
**Where the file is:** Shay's Mac, `~/Downloads/kh1-test/irx/LIBSSL.IRX` (85,501 bytes, SHA-256 5d69c946…, with the
disc's other IRX modules beside it). A cloud session stages it with the folder tools (a connect card, folder access on
`~/Downloads/kh1-test`, `device_stage_files`) and copies it into the repo root; `.gitignore` keeps it out of git.

**The GS worker's op times are sampled (2026-11-01).** gsqueue.c's `q_run` timed every op with two clock reads
(~0.68 us each on a Vita, ~80 ms of a fight window at ~60 K ops). It now times 1 op in 8 (picked by an LCG, so a
repeating op pattern cannot alias) and counts that op's time 8 times: the `gs worker ops:` line's call counts stay
exact, its ms are estimates (good for ops run hundreds of times a window, noisy for one run a handful of times).

## The GPU's work in the Dive (2026-10-31)

The Dive ran at ~15.7-16 pictures/s on a Vita, GPU-bound: ~31 ms of GPU a picture, every thread waiting on it
(the start-of-frame wait ~540 ms per 2 s; native-renderer.md "The GPU is now the limit"). This section is what the
GPU spends a picture on, measured on the host, and the three cuts that came out of it. **Everything here is
measured on the host's GPU stand-in (gxmcheck) with the English disc; nothing in it has run on a Vita yet.**

### Measuring: KH1_HOST_GXM_COST and gputime=1

- **Host: `KH1_HOST_GXM_COST=1`** (gxmcheck, tests/host/gxm_mock.c) prints each scene of each checked frame
  (`KH1_HOST_GXM_FROM=` / `KH1_HOST_GXM=`): its target and size, whether colour and depth are loaded and stored
  (an SGX scene loads and stores whole tiles: the "colour / depth KiB" columns are that traffic), draws,
  vertices, triangles, fragments, of them blended, textured and reading the frame, then a frame total. It
  counts what the mock rasterises, so it is the GPU's work, not its time.
- **Host: `KH1_HOST_CMDDUMP=A[:B]`** (host/null/pipes.c) prints the recorder's commands and passes for frames
  A..B (`kh1_cmd_str`, `kh1_pipekey_str`): which command split which pass.
- **Vita: `gputime=1`** (config.txt; gxm.c `kh1_vita_gputime_thread`). GXM has no timer queries, so a thread
  polls the scene notifications every 0.1 ms and gives each completed scene the time since the later of the
  previous scene's end and its own submit. Every 2 s the log has `kh1-vita: gpu time: N ms busy; 3D target N
  ms (S scenes), display ..., of them N ms in S scenes of 1-2 draws; P polls`. The scenes of 1-2 draws are
  where the time is mostly tile loads and stores. The vita2d scene (the present) is not tracked: its time
  lands on the next tracked scene. The poll costs some CPU, so such a run is for the split, not the frame rate.

### What a Dive picture cost (frame 5101, main 2f80e41)

21 scenes on the 3D target alone, for 41 draws: **19.9 MB of colour tiles loaded and 19.9 MB stored, 15.5 MB of
depth loaded and 14.5 MB stored** (678 x 384 x 4 bytes = 1 MB a full load or store). The fragments were
modest: 1.45 M (~5.6 times the target's 678 x 384), 650 K blended, 75 K reading the frame. ~70 MB of tile
traffic a picture is likely most of the ~31 ms (an estimate from the memory's bandwidth, not measured: gputime=1
on a Vita will say), so the scene count, not the shading, was the thing to cut.

**Why 21 scenes**: the fog and light particles upload a 128 x 128 T8 texture and its CLUT before each of their
draws, into GS pages that belong to other targets (the slot capture's 0x3600 and the off-screen buffer's 0x3A00).
cmdbuf.c `kh1_cmd_upload` set `split` for every upload that touched any target, and gxmrec.c ended the scene at
every upload, so each particle draw got a scene of its own on the 3D target: load the whole colour and depth,
draw ~20-100 fragments, store both. The draws read those texels from GS memory (cpu_pages marks the pages the
CPU's), not from the target, and gxm.c writes uploads into a target from the frame's end state between scenes
(`pend_add` / `pend_flush`), so nothing needed the split.

### Cut 1: an upload into another target does not end the pass (cmdbuf.c, gxmrec.c)

- `kh1_cmd_upload`: an upload (not a copy, not a read-back) into a target other than the open pass's own sets a
  bit in `pwrote` and counts `xfer_joins` instead of splitting. Into the open pass's own target it still splits
  (the pass's draws after it must see it).
- `new_cmd`: a draw in the same pass that samples a target in `pwrote` splits it (the GPU copy is stale until
  the upload is flushed). In practice such a draw reads GS memory instead (cpu_pages), so it does not happen in
  the Dive.
- gxmrec.c: an UPLOAD command ends the scene only when the next draw is not in the same pass.
- The transfers report (pipes.c) says `N uploads into another target inside a scene`.
- tests/host/cmdbuf_test.c `upload_join`: three draws on the 3D target with two uploads into the off-screen
  buffer between them stay one pass, the last draw reads the uploaded texels, and the list replayed gives
  gsmem.c's pixels.

Frame 5101: **21 scenes to 7; colour 5.7 + 5.7 MB, depth 3.3 + 2.3 MB.**

### Cut 2: the depth clear across the wide view's strips (cmdbuf.c `cover_cmd`)

The merged 3D scene still loaded depth: `zcleared` was false although the game clears depth over the whole
target first. The game clears in 32-pixel strips; the wide view scales them to 42.3 target pixels, and the
clear detection counted a cell of its 8 x 8 grid only when one rectangle covered all of it, so the cells
straddling two strips never counted (the first hole at cell (5, 0), x 40-47). Before cut 1 the clear happened to
sit in a scene of its own and the next scene loaded what it stored; with the scenes merged the load was the
whole depth buffer every picture. Each cell now keeps a bit per column (`cell[]`, the columns past the target's
edge set) and counts when all 8 are set, so strips add up wherever they meet. Rows still count whole cells (no
clear seen in horizontal strips off the grid). cmdbuf_test "passes": 12 strips of 42-43 pixels clear the target.

Frame 5101: **6 scenes; colour 4.7 + 4.7 MB, depth 1.3 MB loaded + 2.3 MB stored** (the 3D scene's depth no
longer loaded; what is left is the shadow depth and the 3D target's second scene after the slot capture
samples it, which must load). Over main: ~70 MB of tile traffic a picture to ~13 MB, the fragments unchanged.
The six scenes, in order: the 3D target's fade (1 draw), the display copy, the 3D scene (33 draws), the shadow
depth, the slot capture, the 3D target's last 3 draws.

### Cut 3: present each picture once, from the display target (gxm.c, display.c; present=1)

Before: every game frame (the Dive's empty every other frame too) ran a vita2d scene with a 960 x 544 clear and
the present quad, after a full `sceGxmFinish`, and each frame copy also copied the display target (678 x 448)
into `shown_tgt` so the present always had a whole picture. Now (config.txt `present=1`, the default):

- `kh1_vita_gxm_latch` only marks a fresh picture; `kh1_vita_draw` with the picture over the whole screen and no
  status strip draws only when there is one, and without the clear under the opaque quad. Between pictures the
  screen keeps the last one (no swap).
- The present reads the display target itself. GXM runs scenes in order on the one context (vita2d's), so the
  present sees the target as that frame left it, before the next frame's scenes draw into it.
- A frame with no GXM calls (the Dive's empty frame) returns before `finish_at(0)` and `pend_flush`: the next
  frame's start does both.

Per picture this saves the copy (~0.3 M fragments, ~2.4 MB of tiles), one 960 x 544 clear and present (~1 M
fragments, ~4 MB), the second clear, and one full sceGxmFinish on the empty frame. `present=0` is the copy and the
present every frame as before, the fallback if the picture tears or flickers.

### Cut 4: the shadow's passes drawn ahead of the 3D scene (cmdbuf.c `hoist`; hoist=1)

After cuts 1-3 a Dive picture was 6 scenes: the overlay band, the display copy, the main 3D scene (33 draws), the
shadow (256 x 256 into target 3, bp 3600), the 256 x 192 sprite into target 2, and a 3-draw tail on the 3D target
again. The shadow's two scenes split the 3D target, so its colour (~1 MB) and depth were stored and reloaded.

`hoist` (kh1_cmd_frame, before the loads and stores are worked out) moves passes G that sit between two passes of
the same target T (M, then a tail with matching target, size and a compatible depth) to before M, and joins M and
the tail. It moves them only when that cannot change a pixel:

- G draws into other targets only, samples nothing of T and transfers nothing to or from T; its depth buffer is
  not M's or the tail's.
- Nothing in M samples or copies from what G draws or samples. An upload in M into a target G draws (the Dive's:
  the shadow buffer's base image, 64 x 128 into bp 3600) moves ahead with G, in order; any other transfer into G's
  targets refuses the move.
- No texture slot or CLUT slot that G fills is read or refilled by M (`slot_clash`), and the gap before the tail
  touches nothing of T.

Frame 5101 (KH1_HOST_GXM_COST): 6 scenes to 5; colour 4,685 KiB loaded and stored to 3,668; depth loaded 1,273 KiB
to 256, stored 2,290 to 1,273: ~3 MB less tile traffic a picture. `hoist=0` (config.txt) / `KH1_HOST_HOIST=0`
turns it off. Checked: cmdbuf_test (a small pass between two 3D passes moves and the 3D target is one cleared
pass; one that samples the 3D target does not move; hoist=0 keeps 3 passes; the GXM calls match), every 50th
frame's targets hashed over 7,000 Dive frames identical to main's (280 hashes), and renderer=native's 84
pictures identical to the build before. Host only.

### Checked

- `make test`: cmdbuf_test 53 checks (the two new ones above), kh1.elf byte-identical.
- The picture: every 50th frame's targets hashed (`KH1_HOST_GXM_HASH=1`) over 7,000 Dive frames with main
  2f80e41, cut 1 (two versions), and cuts 1 + 2: identical (280 hashes each), and frames 5096-5103 of every
  build hashed alike. Cut 3 is Vita-only code (gxm.c, display.c); it compiles with vitasdk and is not exercised by the host.
- **Not checked**: anything on a Vita: the frame rate, gputime's numbers, present=1's picture (tearing, a stale
  frame).

### What to expect, and the next limit

The GPU's frame should drop from ~31 ms to well under the CPU's: the host shows ~4-6x less tile traffic and the
same fragments. The Dive is then CPU-bound. From the native1 log (2026-10-30): the game thread is ~84 % busy, ~51
ms of work a picture, which caps the Dive near **18-20 pictures/s**, not 30; the GS worker is busy ~2.2 s of
2.4 s (588 ms of it waiting on the recording) and the GPU thread ~1.4 s of frame jobs (546 ms of them GPU waits)
plus ~0.8 s recording. Reaching 30 needs the game thread's VU1 time cut (native P0, the map's strips, ~600 ms per
2.4 s; then P13) and the recording's per-vertex work, native-renderer.md's stages 2-5.

**Native P0 (later the same night, native-renderer.md "Stage 3 first")** takes P0's ~600 ms per 2.4 s off the game
thread (a ~0.1 of it parse instead, by the host's instruction counts), which would put the game thread near ~37 ms
a picture; the GS worker (~42 ms of work a picture in native1's log, less now its P0 kicks are gone) is then the
likely limit. That is an estimate from the host's counts and the old log, not a measurement: with
`renderer=native` the expectation is somewhere around 20-25 pictures/s.

**For the next Vita run**: `gputime=1` once (the split by target kind, and how much is in 1-2 draw scenes), and
one run without it for the frame rate; if the picture flickers or shows an old frame, `present=0`.

## The GS worker's upload stores (2026-10-31, step 3 of gpu-cut/plan-30fps.md)

Shay's renderer=native Vita log (frames ~5000-8000 of the Dive, per 2.4 s; addresses mapped with an
out/vita/kh1.elf of the same code, offset 0x5d000 from this build's): the GS worker was busy ~2.2 s, of it w_kick
~600 ms, w_gpu_frame ~440, **w_block ~385 (4,660 ops), w_qwords ~215 (1,700), w_load_big ~213 (71), w_load ~168
(1,450)**, w_native ~200. The upload side (the last four) is ~1.0 s.

**What the Dive uploads** (host, en.iso, dive_en.txt, a temporary log of every upload, CLUT load and texture
lookup in one drawn frame, 5001; the game draws on every other frame): ~950 KB stored a drawn frame, nearly all
into the slot capture's pages at 0x3600-0x3A00, where Sora's textures stream:

- PATH2 (w_qwords): CT32 pieces of 64-128 x 64-128 at 0x3600, each with a 16 x 16 CLUT at 0x3A00 (~200 KB);
- the GIF channel (w_block): ~11 T8 128 x 128 at 0x3600 bw 4, each followed by its CLUT load (0x3700) and a
  texture lookup (~180 KB);
- PlatGsExecLoadImage (w_load): ~18 T8 of 32-256 pixels at 0x3600-0x37e0 and 19 CLUT-sized CT32 (~230 KB);
- the large uploads (w_load_big), the frame's last: a 256 x 256 T8 at 0x3980 and **a 256 x 256 CT32 at 0x3600**
  (256 KB), the same bytes every drawn frame (the game thread's compare: the `large uploads:` line's "N of them
  unchanged" is all of them), into the pages the next frame's streams overwrite again.

Every streamed texture is read right after its upload (its CLUT load and texture lookup), so their stores are
needed as the model works now. On x86 (thread CPU time, frames 5000-5500) the stores (kh1_gsmem_image) are ~65% of
those four ops; the rest is the GIF decode, the compares and the copies kept for them.

**The change** (host/null/gsmem.c `kh1_gsmem_image_same`, `kh1_gsmem_image_kept`):

- **The same bytes again store only the pages written since.** kh1_gsmem_image_same refused an upload whose
  rectangle had any page stored to since its last upload (`wr_pg` newer than the kept stamp), so the frame-end
  CT32 and every texture streamed again into the same rectangle with the same bytes were stored whole. Now, when the
  bytes (or, for a large upload, the generation) match, only the rectangle's pages stored to since are stored (a
  page filter, `only_pg` / `SKIP_PG`, in every store path: the CT32 / T8 block bands, the T8 runs, the CT32 / T4 /
  CT24 loops and trx_pixel); the other pages still hold those bytes, and their drawn bits are cleared as before.
  The rectangle's stamp is then moved as kh1_gsmem_image_kept moves it. On the host, ~47 uploads a drawn frame
  take this path (`kh1_gsmem_part_pages` / `_skipped` count the pages stored and left).
- **A large upload's bytes are not copied a second time.** Its match is by the game thread's generation
  (session 147d), so kh1_gsmem_image_kept no longer copies its 256 KiB into same_pool (`nob`: an entry with no
  bytes kept, which a byte compare then refuses).

x86, frames 5000-5500, the four ops' CPU time: 357 -> 274 ms (w_load_big 52 -> 29, w_load 127 -> 102, w_block
126 -> 103, w_qwords 52 -> 40; the kept copies 20 -> 3). The large uploads were the slowest per byte on the Vita
(~3 ms each against ~0.12 on x86, memory-bound), so the Vita's gain may be larger than x86's. **Not yet measured
on a Vita**: the `gs worker ops:` line's w_load_big / w_load / w_block / w_qwords against the numbers above. My
guess is -0.15 to -0.3 s a window on the worker, less than the plan's -0.4 to -0.7: the streamed textures' stores
remain, since each is read right after its upload.

**Checked**: tests/host/gsfast_test.c's same-skip runs now take the odd rectangles as large uploads (by
generation) and check the pixels, drawn bits, stamps and targets after every op against uploads sent whole; part
stores happen there (~85 pages), and a filter that skips the wrong pages is caught; it passes on x86 and as ARM
NEON under qemu (`gsfast_test` and `gsfast_test up`). The gxmcheck run in the Vita's order (`KH1_HOST_TRACE=2
KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50 KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1
KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, en.iso, dive_en.txt, to frame 6500) gives the same 130 GS digests and 260 GPU
target hashes as before, with `KH1_HOST_NATIVE=1` and without.

**What would cut more** (not done): the streamed textures' stores, ~600-700 KB a drawn frame. Each is read only by
its CLUT load and the texture lookup right after it, and then by the frame's copy for the GPU (the slot capture's
pages are a target's, `uploads into targets:`). An upload could stay pending, its texture-cache entry found from
its own bytes (a texture whose rectangle is the upload's is those bytes in order), and be stored only when another
reader or a partial overwrite needs the pages, or at the frame op. That is a larger change of gsmem.c's readers.
A worker profile on ARM (qemu with an instruction-count plugin, as session 143) would show what else the GIF
decode costs; this container's qemu has no plugin support.

## The frame op on the GPU thread, and the native payload's copy (2026-10-31, step 2 of gpu-cut/plan-30fps.md)

Shay's renderer=native Vita log (PR 194's build, the Dive, frames 5000-8000): the GS worker was busy ~2.2 s of every
2.4 s, the limit. Its op times by function (the log's `gs worker ops:` addresses, mapped with that build's symbols:
a local build of the same commit sits 0x5d001 below them) were, per window: the frame op `w_gpu_frame` 350-590 ms,
`w_native` 160-520 ms, `w_block` 360-460, `w_load_big` 280, `w_load` 200-230, `w_qwords` 125-230, `w_kick` 45-700
(GS path). Of the frame op, "the passes" (pipes.c `frame_begin`: kh1_cmd_frame, its log, and a GXM call recording)
took 200-500 ms, the waits for the recording 30-250 ms.

**The frame op is a recording op now** (host/null/pipes.c `rq_frame` / `r_frame`, config.txt `recframe=1`, the
default; `KH1_HOST_RECFRAME` on the host). With the recording on the GPU frame's thread (recq=1), the worker puts one
more op on that queue at the frame's end; on the GPU thread it runs `frame_begin`, then the frame's GPU work (the
hook) straight on the recorder, then the recorder's reset. Nothing else writes the recorder while it runs, so the
commands, passes and targets are no longer copied. The worker keeps what it owns:

- It copies GS memory (gsmem.h's snapshot) and the texels and palettes the frame's commands name. It no longer reads
  the recorder's commands for that list: it marks each texture cache entry it hands on decoded and each palette slot
  it hands on filled (`fr_tex`, `fr_pal`), the same set the commands name.
- It waits for the last frame op only when it must change those copies (the frame wrote GS memory, decoded or filled
  an entry); a frame that did none (the Dive's every other frame) puts its op and goes on. It never waits for the
  frame's recording.
- The caches' frame counters (`kh1_palcache_frame`, `kh1_texcache_frame`) stay on the worker.
- gsqueue.h gains `kh1_recq_pos` / `_wait` / `_flush`; the frame op is published at once and never joined.

`recframe=0` keeps the old order (the passes on the worker, then the hook posted to the GPU thread from a copy).
On a copy failure (no memory) it falls back to the worker for good, as before.

**The Vita no longer counts GXM calls on the worker** (`kh1_pipes_gxm_count = 0`): `frame_begin` recorded the
frame's GXM calls (gxmrec.c) for the host's report only, and gxm.c records them again for the real calls. The host
keeps the count (its report prints it).

**The native payload's staging copy moved to the GPU thread** (pipes.c `r_nat_open` / `r_nat_rec` / `r_nat_end`):
the worker copied every record of a native run into `nat_op`, then `nat_op` into the queue, two passes over each
payload on the busiest core (the Dive's native runs are ~25 MB a window, estimated). Now it puts the op's start
(header and matrices), each record (joined into one queue op while unpublished) and the end; the GPU thread
assembles `nat_op` exactly as before and calls r_native, so the draws are the same. The worker still counts the
op's size (`nat_rq`), so an op ends where it did.

The watchdog line `gs worker's frame op:` gains `N the passes on the GPU thread` (kh1_pipes_frame_us[6]); with
recframe=1 "the passes" and "waiting for the recording" on the worker should read ~0.

### Checked (host only)

- The Dive on the English disc (dive_en.txt, 7,000 frames, `KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=50
  KH1_HOST_GXM=50 KH1_HOST_GXM_HASH=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1`, the gxmcheck binary), recframe 0 against 1,
  on the GS path and with `KH1_HOST_NATIVE=1`: all 140 GS digests and 280 GPU target hashes identical. The host's
  clock (`KH1_HOST_CLOCK=1`, native): the worker's "passes" 168 ms -> 2 ms, its copies 100 -> 54 ms; the passes on
  the GPU thread 174 ms.
- The w_native change: the same native run (7,000 frames) gives the same 140 GS digests and 280 GPU target hashes as
  both runs above.
- ARM (qemu-arm, `tools/vita/build.py --linux-arm --gxm`, native, before the w_native change): recframe 0 and 1 give
  the same digests and target hashes to frame 800 only (the title: qemu runs ~20 frames a minute with the GPU
  stand-in, so the Dive was out of reach in the session). Its memory order is the queue's own (the op is published
  after the copies; the worker's wait reads the queue's tail).
- `make test` passes (kh1.elf byte-identical); the Vita build compiles (out/vita/kh1-decomp.vpk).

**Not checked**: anything on a Vita. Expected there: the worker loses the passes (200-500 ms a window), most of the
recording wait (30-250 ms) and part of w_native (one of its two copies), so roughly 0.4-0.8 s of its ~2.2 s; the GPU
thread gains the passes less the GXM count (it had ~0.8 s free). If the GPU thread becomes the limit, `recframe=0`
gives the old split.

## The walk after the native programs (2026-11-01, native-plan.md stages 5 / 6, host-measured)

Where the game thread's time goes now that P0, P4, P10, P11, P13 and P18 are native (callgrind, game thread only,
`--separate-threads=yes`, renderer=native with GSQ / GPUQ / RECQ on, en.iso and dive_en.txt, 60 frames each; the host's
own trace-5 prints and per-send GS syncs left out, as a Vita at trace 2 does neither):

| Dive frames | game thread | VU1 programs | native parse | unpacks into VU memory | the rest of the walk |
|---|---|---|---|---|---|
| 5000-5060 (map, lit models) | ~1.0 G | P12 ~730 M, P2 ~50 M, P1 ~14 M | nd_0 62 M | 55 M | ~25 M (VIF codes, skim, ring puts) |
| 7000-7060 (Sora on P13) | ~0.33 G | P2 ~7 M | nd_13 113 M (~11.5 k a run, ~270 a vertex) | ~40 M | ~15 M |

So the tag / VIF code / ring work the plan's stages 5 and 6 would replace is under a tenth of the game thread on the
host; what costs is the unpack into VU memory, the native programs' parse and P12. The Vita's own split line read
~690 ms of walk outside the VU1 programs per 2.6 s (Shay's frame-op log), but that line also counted the waits for room
in the GS worker's ring inside the walk (the worker was the limit then); PR #203's `walk split:` / ring-wait lines
separate them.

Changes (all exact: VU memory, micro memory and every output the same):

- **Unpacks from the walk's own words** (host/port/vu1.c `ds`): an UNPACK whose data comes in one piece (renderer A's
  and B's mesh packets always) is unpacked straight from the packet, not copied to `dbuf` first; a V4-32 with CL == WL
  that does not wrap is one memcpy into VU memory. tests/host/vu1feed_test.c's random streams (data in random runs)
  cover it, now also on ARM under qemu-arm (tests/port_selftest.sh).
- **An MPG's words at once**: each object's chain sends its program again; the words are compared with micro memory
  as one memcmp and copied only when they differ (micro_gen still counts each changed word).
- Host, frames 7000-7060: unpack + the VIF data path 30 M -> 0 + one memcpy; the game thread 489 M -> 465 M (with the
  artefacts above). Frames 5000-5060: 1,179 M -> 1,155 M.
- **P0's parse on NEON** (vu1_draw.h `nd0_vert`): a vertex's colour (ITOF0, x vf31, FTOI0) and ST (/ 4096) in four
  lanes; a colour lane at or over 2^31 - 128 (where NEON's saturation and FTOI0's differ) goes the scalar way.
  vu1neon_test compares it with the scalar form on 300,000 weighted cases (0 differ; a broken threshold gives ~7,000).
  Not measurable on the x86 host (scalar there).
- **Two clock reads fewer per VU1 run** (vu1.c `start` / `start_run` share one start and one end), and the Vita's log
  starts with `kh1-vita: clock: N ns a read (sceKernelGetProcessTimeWide)`: the clock is read ~4 times a VU1 run (~15,000
  runs a window) and twice per GS worker op, so if it is a slow call its own cost is in every timed line.

Checked on the host: the GS path's 140 worker digests (`KH1_HOST_GSQ_CHECK=50`) and its whole log identical to main's
to frame 7000; renderer=native's GPU target hashes (gxmcheck, every 50 frames to 7000) identical to main's; make test.
Not checked: anything on a Vita.

**What would remove most of the rest** (stage 5 proper): P13's parse is per vertex every frame because the skinned
vertices with more than one bone are summed on the CPU. With the bone indices and weights in the vertex and the
palette in u_m (the GPU skinning that native-renderer.md "P13 too" chose not to do), a model's vertex records would be
the same every frame and could be cached by packet address with stage 1's static buffers, leaving only the matrices
per frame. That needs a new native vertex format (gxm.c, shadergen.c, the mock) and is best done with stage 1's cache.

## Uploads into a target its last scene still uses, written by the GPU (2026-11-01, pendgpu=1)

Shay's renderer=native Vita log from main 26b3b0b (the Dive to its fights, frames ~17,500-21,600): 13 pictures a second in
the fights against 22 before them, the GPU thread the limit at ~65 ms a picture. In one fight window (frames
17,500-18,090) `gpu waits: ... 1064 for uploads into targets (107)` and `427 waits for one scene`: ~3.6 ms a picture of
the GPU thread waiting in gxm.c's pend_flush, none before the fights.

**Which target** (host replay, gxmcheck binary, en.iso, dive_en.txt to 19,000, renderer=native, the Vita's queues;
`KH1_HOST_PENDLOG=1` prints each wait of a flush with the target waited for and what was pending): all 1,208 waits are
the **slot capture** (rt 4, bp 0x3600) waiting for **its own** last scene. A fight frame's passes (the host
log's pass list at frame 13,544): the slot capture drawn twice, one draw each (passes 3 and 6), with the fights' particle
textures and CLUTs uploaded into its pages between them.
The second pass loads the target, so the uploaded words must be in its pixels first, and the CPU may write them only
once the first pass's scene is done on the GPU, which in the fights is well behind. Flushing only the targets a scene
needs (tried first) changes nothing here: the pending target is the scene's own.

**The change** (host/vita/gxm.c `put_fill` / `put_draw`): when a scene begins on a target with pending uploads whose last
scene is not done, the pending words (pend_write's values: CT24's alpha 0x80, the rest on the 0x80 scale) go into a
staging atlas of 8 x 8 blocks, 64 to a 512-texel row, and the scene's first draws copy them in: one quad a whole block
inside the target, a one-pixel-high quad for each run of words in a partial or edge block, point-sampled, unblended,
depth ALWAYS / no write, stencil off, with a pair of copy shaders written in shadergen's statement forms (so the host's
stand-in runs them; on the Vita SceShaccCg compiles them at boot like the others). They draw after the scene's colour
load and before its own draws: the pixels the CPU path wrote before the load. The atlas (1 MiB) and the vertices
(1 MiB) are rings in LPDDR rewound at each frame's start (after its sceGxmFinish); no room, the copy shaders missing,
or the target's last scene already done: the CPU path as before. Uploads into other targets the scene samples still
go the CPU way (none waited in the replay).

- config.txt `pendgpu=0` is the old path (the A/B toggle); host `KH1_HOST_PENDGPU=0`.
- The Vita log's new line after `uploads into targets:`: `uploads into targets the GPU wrote (pendgpu=1): N (B blocks);
  the CPU's waits by the target waited for: ...` (kind, count, ms). With pendgpu=1 the fights' `waits for one scene` and
  `for uploads into targets` should drop to ~0.
- **The watchdog's priority** (main.c, `wdprio=`, default -20): it shared the third core with the GPU thread at the same
  priority, so it ran only when that thread blocked, and its 2 s windows stretched to 10-40 s in the fights (the log's
  windows, not the frame rate). Now above the game's threads; it is busy ~25 ms a window, mostly the log's writes.
  `wdprio=0` is the old priority.

Expected (an estimate): the fights' ~3.6-5.8 ms a picture of GPU-thread waiting goes, ~13 -> ~15-16 pictures a second;
the Dive before the fights unchanged (no such waits there). The GPU does a little more (a few thousand pixels a frame).

## The hang at the end of the Dive: a queue position over 2^31 words old (2026-11-02)

Seen in two Vita logs (Oct 30, frame 17042, before natvb; Nov 2, frame 24708, natvb=2), at the same point (88 disc
reads, last send 0x814016e0, just after dh_003's event): one last window with a long vblank wait, then every
window "no vblank since the last", the game thread at 0 ms, the GS worker and the GPU thread asleep with their queues
empty, sound still running. The watchdog's stall line had the answer: `gsq head a6d13ce0 tail a6d13ce0 wpos
a6d13ce0, waited for until 16e1d48` (Oct 30: tail bad0aac4, want 267d234). The game thread was asleep in
q_wait_tail for a position over 2^31 words behind the tail.

The waiter was gsimage.c `load_big`: before it overwrites the least recently used of its 8 kept copies it waits for
the last op that read that copy (`big[k].pos`). A copy last used early in the game keeps that early position; when
the copy is reused much later (here the end of the Dive, ~9 minutes and ~2.5 G words through the ring at ~12 M words
per 2 s), `(s32)(tail - want)` is negative and the wait never ends. Any wait on a saved position could do the same.

The fix (host/null/gsqueue.c `q_reached`): a wait's position is measured back from the producer's wpos, `wpos - tail
<= wpos - want` (unsigned). Every want is a position already put (<= wpos) and the tail is never more than a ring
behind wpos, so the test is right for any want up to 2^32 words old; an older one reads as recent and costs at most a
wait for the ops put so far, which always ends. tests/host/gsqueue_test.c waits on positions 0x90000000 and
0xFFFFFF00 words old with ops still queued (the old test hangs there; a 10 s alarm fails it). The pool's waits
(`pool_wait`) only ever ask for a position less than a pool behind, so they keep the signed form. The Nov 1 log
(40a5212a, frame 2982) that also stops with "no vblank since the last" has no stall line with a stale position and
is a different stop.

## The black Dive of #219: a matching draft's sinf / cosf in the link (2026-11-02)

Shay's merged VPK (3157883b) showed only text from New Game on: the title and menus were right, the Dive's 3D black on
both renderers (renderer=gs too). natvb, natchain, natdirect and clutskip off changed nothing. Bisected on the Vita
(shot= pictures fetched over FTP) and in Vita3K (window captures): main at ae762256 is right, 3f7cd337 (wm.x's native
overlay build, PR #219) black, and 3f7cd337 with the old tools/host/ovlnative.py (wm.x left out) right again.

The cause: nonmatchings/session141/wm/func_00f7ad38.nofill.c, one of wm.x's drafts linked natively, had
`CONTEXT_ONLY f32 sinf(f32 x) { return 0; }` and the same cosf (a matching round's ctx2.py experiment). Off the EE
CONTEXT_ONLY is a weak definition (include/common.h), "the real definition wins at link", but libm's sinf / cosf are
archive members, and the linker pulls no member for a symbol already defined: the game's every sinf / cosf returned 0
(kh1.elf's `W sinf`, 12 bytes), every rotation matrix lost its terms and the 3D left the screen. Text and 2D do not
rotate, so they stayed. Fixes: the two copies are under `#ifdef KH1_PS2`; tools/vita/build.py now fails a link that
keeps weak code (a CONTEXT_ONLY copy in place of a library's definition; the toolchain's `__aeabi_*div0` aside).

`shot=FIRST[,STEP[,COUNT]]` (gxm.c `shot`, new for this): at picture FIRST and every STEP after it the display and 3D
targets as PPMs in ux0:data/kh1/ (`shot-N-0.ppm` the display, `shot-N-3.ppm` the 3D target), read after the GPU is
done with them; fetch them with tools/vita/hw_ftp.py. In the Dive every other picture draws nothing, so a shot is the
first picture at or after the one due. Vita3K does not write GPU pixels back where the CPU reads them (all black
there): capture its window instead.

On the Vita build's renderer (2026-11-17, #146), `shot=` is `host/vita/vitagl.c`'s `shot`, not gxm.c's:
- **N is the game frame**, not the count of pictures shown. In a field room at 30 pictures/s these differ by
  about half.
- The files are `ux0:data/kh1/vgl-shot-N-K.ppm`. K is 0 for the display and 3 for the 3D target.
- `tools/vita/hw_run.sh` does not fetch them and does not delete them.
- To fetch them, hold the kit's lock: `mkdir ~/.cache/vita-port-kit/hw.lock`, write your PID to its `pid` file and
  export `HW_LOCK_HELD`. Then use `tools/vita/hw_ftp.py ls` / `get` with `HW_GAME=tools/vita/hw.game`.
- Every run and session writes into the same folder, and older runs' files stay there. Give each run its own shot
  numbers (for example a different offset), or a later run overwrites an earlier one's pictures under the same name.

## Bad DMA sends on some runs only: `end` is not moved with the data segment (2026-11-03)

A hardware run of main f8afa7e1 logged ~14,650 bad DMA sends by frame 23,000, every one `tag at 852e9ff0 outside`
from frame 8 (the title's loads) on; the texver build's run before it had none. Not a regression: the same build
gives thousands on one run and none on the next (texsame tv1 9,996 / tv2 0, gspkt c1 12,965 / c0 0, gs2d f-nat 9,954
/ f-gs 0). Between such a pair every buffer in .bss sits 0x100000 apart in the log (`loaded btltbl.bin ... at
0x81670a40` / `0x81570a40`): the Vita puts the data segment at a different address on different runs. The crash
dump of gspkt c1 has kh1.elf's seg2 at 0x81400000 (linked at 0x81250000), and that run's bad tag, 0x852e6e90, is
`D_0061E8B0`'s first byte (0x85136e90 linked) moved by the same 0x1b0000.

plat_null.c's `null_dma_where` owned `__executable_start` to `end`, and on hardware `end` does not move with the data segment
(gspkt c1's bad tag was past the linked `end` but inside the loaded seg2; why the relocation misses it is not known), so the top of .bss by the data
segment's displacement was "outside" and a chain built there (the game's `D_0061E8A0`-`D_0061E8B0` block, a
`kh1_hostblk_00595e40` buffer in another build) was dropped, about two sends a frame. Nothing visibly wrong on screen;
Vita3K loads the data where linked, so it never showed there. Fix: host/vita/main.c reads the module's two segments
(`sceKernelGetModuleInfo`, -lSceKernelModulemgr_stub) and hands them to `kh1_null_image`; the log's `image:` line
prints them with the linked `end`. Other platforms keep the `end` test.

Checked on hardware (fight_en.txt to 14,000): `image: code 81020000+2732ec, data 81300000+4070eec (linked end
852f0eec)`. That is the data linked at 0x81280000 but loaded 0x80000 higher, while `end` read at run time is the
link value (`nm`: 852f0eec): the real .bss ends at 0x85370eec. 0 bad DMA sends. That run's displacement was small
enough that the old test would also have passed `D_0061E8A0` (it fails from about 0x150000 on), so the run shows the
new check works, not the old failure; the check now uses the loaded ranges whatever the displacement.

## What next, in order

0. **The Dive's frame rate after the GPU cuts (2026-10-31, above)**: a Vita run with `gputime=1` and one without,
   then the same with `renderer=native` (native P0 since 2026-10-31, native-renderer.md "Stage 3 first": host-only
   so far; `natp0=0` turns P0 and P4 off). P12 is native on the CPU too ("P12 as hand-written C"). Next for the
   game thread: P13 on the GPU (native-renderer.md), then P1 / P2, the last programs run as their translation.
   With renderer=native P11 and P10 go to the GPU too (native-renderer.md "P11 too", "P10 too"; `natp11=0`,
   `natp10=0` turn them off), and P13, the skinned models, since later on 2026-10-31 ("P13 too", `natp13=0`).
1. Booted in Vita3K (above). Next real-disc checks: run the host runner on the ISO for longer and
   with pad scripts, and look for more overruns of the allarea.nam kind (a disc file's length
   copied into a name the host sizes from its PS2 neighbour).
2. **The GXM renderer** (done in session 136, above): next, the real-disc gxmcheck over the menus and
   the new game, the frame reads on a Vita, and the "Not checked yet" list.
3. **dktitle.x** (vita-port-plan 5.2): the inventory, the toolchain check, then its C, so the title
   screen and its menu run instead of the stub.
4. Renderer A / B on the CPU (vita-port-plan section 2 step 3). Sound: started 2026-10-29 ("Sound"
   above); next, its cost on a real Vita and the movies' PCM (BlockTrans).

## Hardware runs over vitacompanion (2026-11-02)

`tools/vita/hw_run.sh OUT_DIR [TIMEOUT_S] [config line]...` runs the build on a real Vita from a Mac / PC on the same
Wi-Fi and fetches `ux0:data/kh1/kh1.log`; `tools/vita/hw_ftp.py` is its FTP / command-port client. Both are cut-down
copies of the spyro-vita project's runner (its decision D77): vitacompanion (devnoname120/vitacompanion) on the Vita,
FTP on 1337, commands on 1338 (1.05's `kill` or 1.06+'s `quit`, `launch KHDC00001`). The Vita's address goes in
`VITA_IP` or tools/vita/hw.env (gitignored). The app must be installed once with VitaShell; each run uploads only the
VPK's eboot.bin (`VPK=`). The owner's config.txt and kh1.log are renamed to `*.hw-backup` for the run and put back at
the end (`--restore` for a run that was killed). The repo's wrapper starts the run's lines with `logkeep=0` (#212), so
a run's launch neither rotates nor touches the owner's `kh1.log.1` .. `kh1.log.N` (the kit sets aside only `kh1.log`);
a `logkeep=` among the run's own lines wins. `PAD=FILE` uploads a host pad script and adds `pad=`. Example:

    VITA_IP=192.168.1.4 VPK=out/vita/kh1-decomp.vpk PAD=tests/host/pads/dive_en.txt \
      tools/vita/hw_run.sh out/hw/j1 1800 frames=11600 renderer=native natvbjoin=1

Lessons from the first runs (vitacompanion 1.05):
- **No FTP while the game runs.** Polling the log every 10 s wedged vitacompanion's FTP at frame ~900 (the game kept
  running to 8,460, unseen); only a full restart of the Vita (Power > Restart) brought it back. The script now waits
  `HW_QUIET_S` (default 360 s; the Dive's 11,600 frames take ~5 min) before its first look. FTP also wedged once with
  the game closed after many connections in a few minutes: keep connections few.
- At `frames=` the app exits itself; on the screen that looks like a crash. The next launch can land behind
  LiveArea's "close the application?" prompt (the game then sits at frame ~540): the script sends kill first, and if it
  still happens, close the app on the Vita and run again.

## The world map's Gummi programs as C (2026-11-03)

The user's first hardware run of the world map (after PR #226) ran at ~3 pictures/s with the game thread busy
all of every window, VIF1's walk ~2,060 ms of it. The reason: wm.x's (and gb.x's) five VU1 programs, renderer C's
C0-C4 (renderer-spec 2.5), were not in out/gen/vu1_tr.c. tools/vu/vu1_translate.py only read SLPS_251.98, so the
map's 3D ran on the VU1 **interpreter**, one instruction pair at a time.

- **The build** (tools/host/census.py, so both the host and the Vita build): when out/overlays/wm.x / gb.x (or
  `$KH1_OVERLAYS`) are there, vu1_translate.py gets `--overlay` and adds their programs at micro address 0 as
  **P100-P104** (= C0-C4, numbered by their place in wm.x; gb.x's are the same words, taken once). The main ELF's
  output is byte-identical to before. Without the files the build still works and the map runs as before.
- **Their routine calls.** C0-C4 call the vertex and store routines through VIs loaded with MTIR from vf26
  (qw 1021 + m, written by the EE). The translator only followed jumps to links (BAL / JALR) and IADDIU constants,
  so every such call "lost its way". The set-up packet beside each upload (the UNPACK V4-32 to qw 1021 just before
  the program's MPG) holds those addresses (C0: 0xc8 / 0x216, 0xdf / 0x222; C3: 0xa2 / 0x105, 0xb8 / 0x10d);
  overlay_programs() reads them there and they become the cases of every JR / JALR through a loaded VI.
- **A miss is no longer silent.** A translated run whose JR goes outside its cases now finishes on the
  interpreter from that pair (vu1.c `run(tpc)`) and logs the target once (`lost its way (a JR to ...)`); before,
  the run just stopped there.
- **Switch**: config.txt `vu1trovl=0` leaves P100-P104 to the interpreter (A/B in one VPK). The `vu1 programs:`
  watchdog line shows them as P100-P104.

**Vita3K** (main 97133558 + this, wm_en.txt, the same VPK with vu1trovl=1 / 0; Vita3K caps at 30 pictures/s and is
not a hardware proxy):

| Part of the route | vu1trovl=0 (interpreter) | vu1trovl=1 |
| --- | --- | --- |
| Select World (frames ~6,400-7,000) | 12-15 pictures/s, VU1 ~1.9 s a 2 s window | **30** (the cap), VU1 0.2-0.3 s |
| After Depart (~7,120-7,400) | 2-5 pictures/s, VU1 ~1.9 s | 10-18, VU1 1.0-1.4 s (C0 and C1, ~20 ns a pair) |

**Host check**: `KH1_HOST_VU1=1 KH1_HOST_VU1TR=2 KH1_HOST_TRACE=5` with wm_en.txt to frame 7,600 (out/overlays as
above): every VU1 run from Select World through Depart compared with the interpreter from the same state, ~85,000
runs, **0 differ** (a lost JR counts as a difference there).

**Hardware** (the user's hand-played run, 2026-11-04, this branch's VPK with the defaults: save point, Gummi Ship,
Select World, a flight to Traverse Town; windows ~2.15 s):

| Part | Before (2026-11-03 run, interpreter) | Now |
| --- | --- | --- |
| Select World | ~3 pictures/s, game thread full, VIF1's walk ~2,060 ms | **~11 pictures/s**; VU1 (P100) ~330 ms, game thread ~1.0 s |
| The flight | not reached | 6-9 pictures/s; game thread full, VU1 1.2-1.4 s (P100 + P101, 30-45 ns a pair) |

On Select World the limit is now the **GS worker** (~2.1 s busy): `gs blocks` 1.7 s for ~1.9 M qwords and ~28 MB of
image pieces a window, nearly all in one op (the GIF block handler, 17,000 a window), and the game waits ~1.4 s
for it. Next for the map: find which sender streams those images every frame (the `gs senders` line) and whether
the texture cache can skip them; for the flight, C0 / C1 as native draws.

After Depart the clipped programs carry several times the map screen's runs (C0 ~8,000 runs and 37 M pairs a
window), so even translated they fill the game thread there. The next step for it is the same as renderer A / B's:
C0 / C1 / C3 as hand-written C (vu1_nat.h) or parsed into native draws (renderer-spec 2.5 notes the batches need
no rewriting: index buffers and per-vertex lighting, one fan per run).

## C0 / C1 as hand-written C (2026-11-04)

`nat_100` / `nat_101` in host/port/vu1_nat.h (one function, `nat_gummi`, with a table of what differs) run the Gummi
engine's C0 and C1 in place of their translation for every batch run (from 02c and from the program's own end + 2;
the set-up run from 000 stays translated). What they do is renderer-spec 2.5's description, in the translation's
arithmetic (the same fin() / fout() clamps, Q through qop(), vu_ek() where a flag is read):

- **The batch.** Every position through vf01-04 and 1 / w, its outcode (S bits of x, y, w against qw 1018 / 1019) in
  the w of its normal; the normals through vf05-08, MAX 0, the colour matrix. The positions are first worked out
  into a local array: a run whose routine addresses (qw 1021 + m) or counts the program was not written for (a 0 count
  is a u16 loop round VU memory; more than 64 positions; a fan under 3 vertices on the clipping path) answers 0 before
  anything is written, and the translation runs it.
- **Unclipped (0fa / 0ed).** Per group the UV slot (C0) or the material's colour (C1, qw 992 + m), the texture's two
  qwords; per run its GIF tag and fans; per vertex the vertex routine (untextured c8 / c3 with its WAITQ, textured df /
  d7, C0 adding the UV scroll) and the store routine (216 / 222, C1 209 / 215); the fan's first triangle's facing
  (OPMULA / OPMSUB, FMAND 0x20) unless double-sided.
- **Clipping (11e / 111: some position outside the box).** Per fan the outcodes ANDed / ORed: skipped when wholly
  outside one plane (unless behind the w plane), drawn as above when wholly inside (with 1fe's early kick when the
  buffer might not hold the next fan), else cut into triangles (v0, vk, vk+1), each through 290 against the w plane
  (which projects what it keeps), its facing, then x / y min / max where the polygon's outcodes cross them (edge
  routines 230 / 244 / 269), to integers and kept as a fan of its own. From 0fa on C1's code is C0's 13 pairs earlier.
- **Flags.** Only the FMACs whose MAC flag a FMAND reads (the facings' OPMSUB, the outcodes' SUBs) and the run's last
  (0b2's SUB, or the culled batch's last outcode SUB) keep theirs; every other flag is overwritten before anything
  reads it, so its value is computed the plain NEON way (the normals' MADDw falls back to vu_ek's scalar form where a
  product of non-zero factors flushed to 0, which the translation keeps as a denormal).
- **Pairs and cycles** are the translation's, per block. One correction found by the replay: the store routines do
  not stall after the untextured vertex routine on the unclipped path (the translation's 216 / 222 with 2 cycles are
  reached only elsewhere); the clipped triangle's stores of vf22 right after it (175 / 17b / 180) do.

**Checked** with `tests/host/vu1nat_replay.c` (new): runs dumped from a host run of wm_en.txt
(`KH1_HOST_VU1DUMP=dir:N`), each replayed under qemu-arm, native then translated from the same state through
vu1.c's nat_check (every VF / VI, ACC, Q / I / MAC / clip, VU memory, pairs, cycles, the kicks' hash). `-v` prints
the first fields that differ, `-s` the batches' paths (translation only), `-t` both forms' qemu time. It needs
out/gen's vu1_tr.c (a copy with only P100-P104 builds in ~80 s instead of ~10 min) and the dumps: neither is
committed. Every 97th run to frame 7,450: P100 461 / 461 and P101 197 / 197 batch runs identical (the other 164 are
the set-up runs from 000); every 31st run from Select World to frame 7,450: P100 1,465 and P101 632 batch runs identical; qemu time native / translated ~62-71% (P100) and ~46-74% (P101), noisy, and qemu is not
a Vita (P18 was 67% under qemu, -36% on hardware).

On the map ~30-40% of C0's pairs are batches that reach the polygon clipper, so the clipping path is worth having
native; C3 (P103) is rare on this route and stays translated. (2026-11-09: in the Warp Hole flight C3 is most of the 3D;
it is a native draw now too, native-renderer.md "C3 as native draws".)

**Hardware** (the user's hand-played run, 2026-11-04, this branch's VPK, the user's config with `renderer=native`; save
point, Gummi Ship, Select World, the flight to Traverse Town; windows ~2.15 s):

| | Before (PR #228's VPK) | Now |
| --- | --- | --- |
| P100 / P101 time a pair | 30-45 ns | **20-26 ns** (P103, still translated, 43-48) |
| The flight | 6-9 pictures/s, VU1 1.2-1.4 s a window | **7-11 pictures/s**; VU1 1.1-1.3 s for ~45-50 M pairs a window (was ~37 M) |
| Select World | ~11 pictures/s | ~11 (the GS worker is its limit, unchanged) |

So C0 / C1 cost ~35-40% less a pair, close to the earlier native programs' gain, but the flight is still VU1-bound
(the game thread ~1.8 s a window, VU1 ~2/3 of it): the faster frames simply ask for more batches. The next step for
the flight is native draws (renderer-spec 2.5: the batches as index buffers with per-vertex lighting, one fan per run,
the clipping left to the GPU), which removes the VU1 work instead of speeding it up.

## The world map's streamed T4 textures a block at a time (2026-11-04)

The map's Select World after PR #228 ran at ~11 pictures/s on hardware, with the GS worker the limit: ~28 MB of
IMAGE pieces a 2 s window took ~1.75 s of its time (`gs blocks`). The `gs senders` address is **func_00106b98**
(src/gfx/dmapool.c: the chain send queued by func_00106bd8, field.c's frame chains), not mdldraw's func_001606d0:
that build's code sat 0x3a000 above its link address on the device (w_block's op address in `gs worker ops` minus
the ELF's w_block gives the shift), which the first mapping missed.

**Why they come every frame.** The host with `KH1_HOST_IMGLOG=1` (a line per IMAGE piece: PSM, BITBLTBUF,
rectangle, its at_key entry, whether whole and skipped, a hash of the bytes; needs `KH1_HOST_TRACE=2`, the level
from which the host feeds its GS model at all) on wm_en.txt at frame ~6,600: 164 pieces, ~1.2 MB a picture, nearly
all from that one sender into one 128 x 128 slot at **DBP 0x3600** (T8 and T4 textures, their CLUTs at 0x3700 / 0x3680).
22 different textures go through it, each 2 to 4 times a picture, the same set every picture: the PS2's way of
drawing many textures through a small VRAM area (upload, draw, next). The "same bytes again" skip
(kh1_gsmem_image_same) only applies when the slot still holds those bytes, which it never does here (A, B, A).

**Where the time went.** T8 (~840 KiB a picture) and the CT32 CLUTs already store whole blocks at once (session
148's band_t8 / band_c32, NEON on the Vita). The T4 uploads (~315 KiB a picture, ~650,000 pixels) still went
through trx_bulk's loop a pixel at a time.

**The change** (host/null/gsmem.c): **band_t4**, a T4 block (32 x 16 pixels, 256 bytes) stored at once from a
table of each nibble's source pixel made from kh1_gsmem_addr in band_init (t4_src; refused, as the others are, if
the layout is not one block's own), for whole blocks of a band of 16 rows from a row start (band_blocks now takes
the block's height). The page stamp, drawn bits, stored block and block hash (bh_keep) end as the pixel loop
leaves them. Plain C, no NEON (a nibble permutation does not fit vtbl as T8's does). config.txt `t4band=0`
(host `KH1_HOST_T4BAND=0`) stores them a pixel at a time as before.

- tests/host/gsfast_test.c's block uploads now include T4 (x and width in 32s, sometimes not); it passes, and fails
  with a byte of band_t4's output flipped.
- Host A/B (wm_en.txt to frame 6,700 with KH1_HOST_TEXDUMP): the 1,012 textures drawn are byte-identical both ways.

**Hardware** (the user's hand-played run, same route as the PR #228 one: save, Gummi Ship, Select World):

| Select World | PR #228 (2026-11-04 morning) | band_t4 |
| --- | --- | --- |
| Pictures/s | ~11 | **~19.8** |
| Image pieces a window | 28.5 MB in 1,750 ms | 52 MB in 1,485 ms (2.1x the bytes a ms) |
| The game's wait for the GS worker | ~1,380 ms | ~810 ms |

The GS worker is still the limit there (~2.0 s busy, the block handler ~1.99 s of it). Left in the image pieces:
the T8 stores, the same-bytes compare and kh1_gsmem_image_kept's copy of every piece (each a miss here, as above),
the CLUT loads (~90 ms). A next step would be to remember each streamed texture's stored blocks by its bytes, so an
upload of a texture seen before copies those blocks instead of storing it again, or to let the texture cache take
the source bytes' hash as the key and leave GS memory to be written only when something reads it as memory.

## Streamed textures' blocks kept by their bytes (2026-11-04)

After band_t4 (PR #235) Select World ran at ~19.8 pictures/s on hardware, still GS-worker bound: the same 22 textures
go through the slot at DBP 0x3600 two to four times a picture (A, B, A), so the same-bytes skip never applies and
every upload stored every pixel again.

**The change** (host/null/gsmem.c `kb_*`, the stored-block cache). An upload whose rectangle is whole blocks (CT32 /
Z32 8 x 8, T8 16 x 16, T4 32 x 16, every block's pixels all inside it: checked a pixel at a time once per at_key
entry, `kb_ok`) leaves those blocks holding bytes that depend on its source bytes alone. So:

- Its source bytes are known by a 64-bit hash (`kb_hash`: eight lanes of `rotl((h ^ w) * k, 15)`, NEON 32 bytes a
  step, the byte count folded in). For such rectangles at_key keeps the hash (`hk`, `hs`) instead of copying the
  bytes into same_pool, and kh1_gsmem_image_same compares hashes.
- After a store, the blocks it left are copied into a 2 MiB pool (`kb_pool`, 8,192 blocks, 1,024 entries) under
  the rectangle and the hash, from the **second** upload of those bytes on (`kb_seen`), since most one-off uploads
  never come back. The pool starts again when full.
- The same bytes into the same rectangle again (`kb_try`, from kh1_gsmem_image_same when the plain same-bytes skip
  fails) copy the kept blocks in. Each block's stamp, version, drawn bits and content hash (blk_h0 / blk_h1, so the
  texture cache's signature hits need no lazy hashing) end as band_mark leaves them; a block whose known hash already
  matches is left alone. The at_key entry then holds that hash, as kh1_gsmem_image_kept would leave it.

config.txt `texblk=0` (host `KH1_HOST_TEXBLK=0`) turns it all off. The Vita watchdog logs a `texblk=` line a window:
uploads from kept blocks, blocks copied, misses, entries kept, pool resets, and (second build) the image pieces' time
split into from-cache, other same-bytes skips and real stores (dmawalk.c `kh1_dma_img_kb_*`, `kh1_dma_img_same_*`).

**Checks.** tests/host/gsfast_test.c streams eight textures through two slots (CT32 / Z32 / T8 / T4, one slot
misaligned in some runs) with draws, pixel writes and new bytes in between, cache on vs off: pixels, drawn bits,
stamps, targets, content signatures and versions agree after every few ops (both the NEON and the plain C forms, run
natively on an arm64 Mac with clang). It fails with a byte of a copied block flipped, or with the drawn bits left set.
Host A/B (wm_en.txt to frame 6,700, KH1_HOST_TEXDUMP): the 1,012 textures drawn are byte-identical both ways; 111,913
uploads came from kept blocks, 168 entries kept, one pool reset.

**Hardware** (hand-played, save -> Gummi Ship -> Select World, two runs):

| Select World | band_t4 (PR #235) | texblk=1 (run 1) | texblk=1 + prefetch (run 2) |
| --- | --- | --- | --- |
| Pictures/s | ~19.8 | ~24.5 (23.7-25.5, 30 windows) | **~29** (27.4-30.4, 9 windows) |
| Image pieces a window | 52 MB in 1,485 ms | 67.6 MB in ~1,415 ms | ~74 MB in ~1,200 ms |
| Uploads from kept blocks a window | - | ~6,000 (~207,000 blocks) | ~7,200 (~247,000 blocks, ~47,000 already holding the bytes) |
| Misses / pool resets a window | - | ~210 / 0 | ~250 / 0 |

Run 2 is the second build: `__builtin_prefetch` 512 bytes ahead in kb_hash and two blocks ahead in kb_try's copies,
and the time split. Its split for a Select World window (frame ~2,978): **from kept blocks 62 MB in 827 ms, other
same-bytes skips 11 MB in 313 ms, stored 4 MB in 70 ms**; GS worker 2.13 s busy, the game waiting 760 ms for it.

What is left there, and the lead for a next step: both cached paths run at only ~40-75 MB/s of source, though
neither stores a pixel. The other same-bytes skips (mostly whole-block rectangles whose hash now replaces the byte
compare) do nothing but hash the source and walk the pages, so the cost is reading the source bytes (the game's
texture data, sent by reference) on the worker's core. Worth checking next: whether those reads miss all the way to
memory (a larger or earlier prefetch, or hashing on the game thread at send time, where the bytes were just read or
written, and passing the hash with the op as gsimage.c's large uploads pass a generation), and the worker's
preemptions by the sound threads on core 1 (~300 a window), which the per-piece clock counts as image time.

**2026-11-07**: the kept blocks' copies now wait until something reads or stores those bytes (`kblazy=1`), and PATH2's
IMAGE packets reach the worker whole so these paths apply to them too (`p2join=1`); see docs/native-plan.md "PATH2's
split images joined, and kept blocks copied when read".

## The depth blur's capture (0.0.225, 2026-11-25)

The 0.0.224 hardware run (Traverse Town's events, rooms 3:0 .. 3:2, `build/prints/0.0.224/`) showed the
depth-of-field blur (sceneeff.nostrict.c `func_00103058`) wrong: the blurred copy of the scene behind the sharp
characters sat about 117 screen pixels to the right (a ghost of each character), the left ~117 columns were black,
and a block of rainbow garbage showed at the left edge. Section "Wide screen" had left this path unchecked ("the
pause menu's blur and the depth blur under the GPU path"); it is not caused by 0.0.224's `hudskip` (which only
answers repeated CLUT loads; the blur's capture and copies are CT32 textures with no CLUT).

**The cause: the view's margin was applied twice to the slot's captures.** Under `wide=1` the capture slot target
(target.h `KH1_RT_SLOT`, FBP 0x1B0, at XYOFFSET 0x7000) is half the view wide: 339 pixels. The capture's X already
run from that buffer's left edge: the depth blur's from C (`D_002A5320[17]` / `[19]`: 0x7000 .. 0x7000 +
`PLAT_VIEW_W16` / 2) and the menu capture's through fullscreen.c's `KH1_FS_XS` stretch, the same convention GS
memory's model uses (vita-port-plan 5.1at / 5.1au: "x 0 .. 338.8 holds canvas -82.8 .. 594.8"). But target.c also
gave the slot the margin `ox` = -vx0 / 32 = 41.4, so the squeezed view landed at pixels 41.4 .. 380.2 of the 339-wide
target: its right edge clipped, columns 0 .. 41 never written (whatever the slot's texture held: black, or the
garbage at the left). The nine copies (`D_002A5AC0`) sample the slot its whole width (cmdbuf.c `tsw` / `wtex`) over
the whole view, so the blur came back shifted right by 41.4 x 960 / 338.8 = 117 pixels. Behind the characters
(mode 0 replaces what lies behind a Z value) that shifted picture is the ghost.

**The fix** (host/port/target.c, target.h, cmdbuf.c): a slot capture at XYOFFSET 0x7000 has no margin on its X
(`ox` 0); its scissor's view edges from canvas.h's rule are taken from the view's left edge ((sx - vx0) / 2), and a
scissor over the PS2's whole half from column 0 opens to the capture's width. `KH1RenderPass.vm` now says "texel 0
is the view's left edge" (wide 1 with a margin, or such a capture); cmdbuf.c sets `tsw` from it instead of from
`ox != 0`. Under `wide=0` / `wide=2` (no margin) nothing changes; the shadow's window copy (XYOFFSET 0x7800) still
has none. The same fix applies to the field menu's capture (capture.c `func_0010a3e8`, read back by the GS store),
which had the same offset. tests/host/target_test.c checks the capture's left and right edges, its scissors and
the shadow window.

**To check on hardware**: an event with the blur (Traverse Town, Leon and Yuffie's scenes) shows the blurred
background aligned with the sharp characters, no black band or garbage at the left; the field menu's blurred
background lines up with the scene behind it.

## What loading xl_limit.dat costs (2026-12-27, #245)

#245 said that loading `xl_limit.dat` (2,560,780 bytes unpacked) stalls the game for ~1.4 s. **It does not.** The load
costs one step of about 70 ms. The slow windows it was seen in are the first pictures after a room change or an event.
No code path changed; the log's slowest step now names its frame.

### Where the 1.4 s came from

The issue was written from the owner's 0.8.241 run (its log is still here: `runtime/hw-boss/kh1.log.3`). The lines after
`watchdog ... frame F` describe the window that **ends** at F. The issue took the pictures/s of the load's window and the
`split:`, `gametime` and `large uploads:` lines printed just above it, which are the window before:

| window (frames) | what is in it | pictures/s | vblank wait | game waiting for the GS worker | textures made |
| --- | --- | --- | --- | --- | --- |
| 23,034-23,146 | 14 reads for an event, no `xl_limit.dat` | 26.9 | **1,412 ms** | 216 ms | 2 (12 KiB) |
| 23,146-23,240 | event ends 23,164, `xl_limit.dat` read at 23,169 | **9.5** | 0 | 923 ms | 82 (3.8 MiB) |
| 54,267-54,379 | 13 reads for an event, no `xl_limit.dat` | 25.4 | **1,411 ms** | 22 ms | 3 (168 KiB) |
| 54,379-54,460 | event ends 54,389, `xl_limit.dat` read at 54,396 | **8.0** | 0 | 1,542 ms | 59 (3.0 MiB) |
| 17,702-17,768 | no read at all | 6.5 | 3 ms | 1,477 ms | 75 (3.5 MiB) |

The last row is the issue's "similar dip with no named load": the same stall without the file.

### What the game waits for, and the PS2

From the code (`decomp/src/game/trinity.nostrict.c`, `io/discfile.c`, `util/thread.c`):

- `func_00158ec8` asks for the file once the player has control again (`func_00158c78`), so nearly always in the window
  of an event's end or a room's arrival. Its callback only sets up pointers, then asks for `xl_limit.x`; a 60 KiB sound
  bank follows. None of it draws or uploads.
- **Nothing waits for it.** The states go on from a task once a step. Until the last one (5) the Trinity marks are not
  offered (`func_00158960`). A search of the C finds no reader of the "loading" bit it sets (`D_002C5958` bit 25).
- The read and the unpacking (`func_00120040`) run on the game's worker thread, priority 40 under the main thread's 30:
  on the PS2 only in the time the main thread waits for the vblank. So a PS2 does not stop for this load either. The
  file is 1.64 MB on the disc, at least 0.3 s at the drive's nominal speed (inferred, not measured) against 0.13 s here.

### The slow windows, split

373 windows of 148 console logs hold the read (every log under `runtime/hw-*` and `runtime/owner-*` that has the GS
worker's lines, copies counted once). They are of many builds: the run folders go up to 0.8.317, and a log's own `build`
line often has another number than its folder (`hw-0.8.310` prints 0.4.0). How slow a window is follows the wait for the
GS worker, not the load; the logs that print 0.8.x and the others show the same when taken apart:

| game waiting for the GS worker | windows | pictures/s, median | slowest step, median |
| --- | --- | --- | --- |
| under 100 ms | 165 | 29.4 | 69 ms |
| 100-300 ms | 66 | 30.9 | 81 ms |
| 300-700 ms | 102 | 25.9 | 323 ms |
| 700 ms and more | 40 | 17.4 | 339 ms |

Of the 30 windows under 20 pictures/s, 29 have 500 ms or more of that wait. The other is a scene with 1,568 ms of DMA
walks. The windows #245's comment lists:

| window | pictures/s | GS worker wait | slowest step | textures made | what it is |
| --- | --- | --- | --- | --- | --- |
| tt, 0.8.310 (`tt-a1`), 5,071-5,149 | 18.9 | 898 ms | 469 ms | 42 (1.5 MiB) | room change 5,027, event ends 5,109, read 5,111 |
| tt2, 0.8.287, 2,986-3,033 | 12.0 | 1,322 ms, one wait | 771 ms | 49 (2.0 MiB) | room change 2,889, event ends 3,001, read 3,003 |
| the owner's play, 0.8.303, 3,604-3,688 | 11.0 | 1,328 ms | 323 ms | 65 (3.4 MiB) | read 3,621 |
| dj, PR 353's build, 3,203-3,250 | 13.0 | 4,460 ms | 4,415 ms | 0 | a stop at frame 3,203, before the read at 3,204 |

- In the first three the GS worker looks up and converts the new scene's textures and waits for the GPU thread, which
  uploads them. The load's share is its one step, 1-2 pictures of the 22-38 missing (inferred: the logs do not time it).
- The dj stop began before the load. Its cause is not known. No other dj run has a step over 500 ms in the window of
  this read.

### What the port adds

1. **The read: nothing.** Known from the log: both reads are on the read thread (`cdasync=1`), 113-175 ms (median 134),
   and the `.x` read follows 10-12 frames after the `.dat` read in most runs, so frames went on meanwhile.
2. **The unpacking: one long step.** The port's worker is a coroutine on the game thread (host/null/threads.c), so it
   runs to its end instead of giving way at the vblank. In windows with little GS worker wait and no other read, the
   slowest step is 72 ms (median of 153) when the unpacking falls in them and 27 ms (8 windows) when the file has been
   asked for but not unpacked. That it is the unpacking is inferred, and fits the one direct timing: 0.7.41's `loadprof`
   lines give 48-59 ms for `dh00_03.bin`, a file of the same size (18-22 ns a byte at 444 MHz).
3. **Large uploads compared whole: ~50 ms, spread out.** `ldtrust` trusts no sample for 60 frames after a disc read:
   63 ms a window against 10, about 1 ms a picture.

**Not changed.** With no other cause in the window the game holds 29.9 pictures/s through the load, so there is no stall
to remove here. The unpacking is worth its own change only for all packed files at once: a room change unpacks several
MB. It would go to a low-priority thread, or give way at the vblank as on the PS2.

### In the log

The `cpu:` line's slowest step now says where it ended: `slowest frame 72.8 ms (at frame 6160)`. At the frame of the
`xl_limit.x` read or the one before it, it is the unpacking; anywhere else it is not this load.
