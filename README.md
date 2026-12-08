# kh1-vita

English · [Português (Brasil)](README.pt-BR.md)

[Development documentation](docs/README.md): build/test workflow, Wi-Fi debugging,
3.60 CPU/GPU profiling, native PPP and hardware-log reviews.

A native PS Vita port of **Kingdom Hearts Final Mix** (PS2), built from the
[kh1-decomp](https://github.com/ShayVD/kh1-decomp) matching decompilation. Work in progress.

The game's own code is the decompiled C, compiled for the Vita's ARM CPU with
[vitasdk](https://vitasdk.org). This repository holds what the PS2's hardware did: the renderer, DMA,
sound, input, memory card and platform layers. Two pieces are not plain C yet: the VU1 microcode is
translated to C at build time from your own ELF, and the disc's sound driver runs on a MIPS interpreter.

## No game data in this repository

This repository contains code only. You need your own legally dumped copy of the game. A VPK built here
holds bytes of your ELF, so **never share one**.

## Installing on the Vita

1. **Prepare the Vita.** Use a Vita with homebrew enabled (HENkaku / Ensō) and VitaShell installed. Put
   `libshacccg.suprx` at `ur0:data/libshacccg.suprx`; the game compiles its shaders with it.
2. **Build the VPK** from your own disc (see [Building](#building)). Release names are
   `make vpk RELEASE=0.3.0 NAME=KH_VITA_REMIX_0.3_EN` and `... NAME=KH_VITA_REMIX_0.3_PT-BR LANG=ptbr`.
3. **Install it.** Copy the VPK to the Vita and install it with VitaShell. The bubble is "Kingdom Hearts - VITA
   REMIX" (title ID `KHDC00001`).
4. **Add your disc image.** Copy your own ISO to `ux0:data/kh1/kh1.iso`. The EN VPK reads the English-patched
   ISO (or the Japanese one); the PT-BR VPK reads the PT-BR ISO it was built from.
5. **Configure it (optional).** No config file is needed: the defaults are the tuned settings, and the native
   renderer paths are on. To change a setting, write `key=value` lines in `ux0:data/kh1/config.txt`. For example,
   `wide=0` gives 4:3 and `swapox=1` swaps Circle and Cross. Most settings are also in the in-game port menu.
6. **Play.** Saves go to `ux0:data/kh1/mc0/`; keep that folder when you update the VPK. The first runs pause
   briefly while shaders compile and are cached.

## Renderer: vitaGL

The renderer runs on [vitaGL](https://github.com/Rinnegatamante/vitaGL), through the fork
[ggdrn/vitaGL-KH1](https://github.com/ggdrn/vitaGL-KH1) with the KH1 extensions (scene fences, a shared
depth buffer, borrowed palettes). It is the `third_party/vitaGL` submodule, pinned to a commit. `make deps`
builds `libvitaGL.a` inside the submodule (nothing is installed into the SDK) and records the commit, the
flags and the library's hash in `build/deps/vitagl.json`; the VPK build refuses a library that changed since.

`make deps` runs `scripts/prepare_vitagl.py`, which builds vitaGL with these flags (all objects must agree on
them): `HAVE_SHADER_CACHE=1 STORE_DEPTH_STENCIL=1 NO_SPLASHSCREEN=1 SAFE_UNIFORMS=1 SAFE_DRAW=1 LOG_ERRORS=1
HAVE_CUSTOM_HEAP=1 HAVE_UNFLIPPED_FBOS=0 DEPTH_STENCIL_HACK=0 HAVE_ACCURATE_MSAA=0 DEBUG_THREAD_SAFENESS=0`.
`VITAGL=/path/to/vitaGL` builds and links another checkout instead; the script warns when the submodule is
not at its pinned commit, has uncommitted changes, or its origin is not the fork. See
[docs/VITAGL-MIGRATION.md](docs/VITAGL-MIGRATION.md) (Portuguese) for the migration from the GXM renderer.

The Vita needs `ur0:data/libshacccg.suprx`: shaders are compiled on the device and cached by vitaGL in
`ux0:data/kh1/shaders-vitagl/`.

## Building

```bash
git clone --recurse-submodules https://github.com/ShayVD/kh1-vita
cd kh1-vita
cp /path/to/your/SLPS_251.98 /path/to/your/LIBSSL.IRX decomp/
make -C decomp toolchain
make -C decomp
make deps
make vita
```

`SLPS_251.98` must be the retail Japanese ELF pinned in `decomp/kh1.toml` (`[target] sha256`); the build checks
it. The PS2 build needs Linux (or a Linux container) and writes tables the port reads; it only needs rerunning
when the game's data changes. `make vita` (English, the default) writes `out/vita/kh1-decomp.vpk` and keeps a
versioned copy in `build/VPK/` (`make vpk RELEASE=x.y.z` picks the version; an existing package is never
overwritten). No disc image is needed to build. Building needs Python 3.11 or later and `$VITASDK`.

`make vita LANG=ptbr` is the Brazilian Portuguese build: see [Build PT-BR](#build-pt-br). `make help` lists the
other targets, and [docs/vita-build.md](docs/vita-build.md) covers running it on a Vita.

## Playing in English

Make the English ISO yourself, from your own disc, with the community English patch:
<https://gamebanana.com/mods/365725>. Put that ISO on the Vita in place of the Japanese one. The port detects
the patched disc at runtime (it hashes the disc's `SLPS_251.98` against `[english]` in `decomp/kh1.toml`) and
switches to the patch's English text and western font; any other disc runs in Japanese. The same VPK runs both:
nothing language-specific is built in. See [decomp/docs/english-patch.md](decomp/docs/english-patch.md).

## Build PT-BR

`make vita LANG=ptbr` (or `make vpk LANG=ptbr RELEASE=x.y.z`) builds the Brazilian Portuguese translation into
the VPK:

- Put the PT-BR ISO, made from your own disc, at `runtime/ux0/data/kh1/kh1.iso` (outside Git). The build takes
  `SLPS_251.98` and `LIBSSL.IRX` from it and requires the pinned PT-BR ELF
  (`b447ee707f1f3ad36d70b4b3c2909632e69b242f6d6fcaabaa0d5a48f1c82485`). **The extracted ELF is written to
  `decomp/SLPS_251.98`, replacing a retail one there**: keep a copy of the retail ELF to go back to `make vita`.
- `scripts/audit_ptbr.py` checks the translation's western-text references, the data pieces are cut from the
  PT-BR ELF (`scripts/cut_ptbr_pieces.py`) and the overlays are extracted from the ISO, so the PT-BR data is
  embedded in the VPK.
- The port is compiled with `KH1_LANG_PTBR`: `host/port/lang.c` turns on the western-font path only for that
  exact ELF. The SFO title is `Kingdom Hearts - VITA REMIX`.
- Packages go to `build/VPK/KH-Vita-x.y.z.vpk`, logs to `build/logs/`, a report (hashes, vitaGL commit,
  translation) to `build/reports/`. The Vita's `APP_VER` is a separate package counter, recorded in the report.

The PT-BR build is in development; `wm.x` from the translation still needs its own validation. Install notes in
Portuguese: [docs/INSTALACAO.md](docs/INSTALACAO.md), [docs/DEBUG.md](docs/DEBUG.md).

## Movies

The game's movies (the opening, the endings, the title's attract demo and the FFX-2 trailer) play straight from
your disc image: nothing to convert or copy. They are six files inside the disc's `KINGDOM.IMG`, in the PS2
player's own format (the IPU's MPEG-2 intra pictures and packed PCM), and the port decodes them on the Vita as
the PS2 did (`host/port/moviedec.c`, on two CPU cores with a NEON transform), with the sound as the clock: if the
decoder ever falls behind, it drops a picture, never the sound or the sync.

`movies=1` in `config.txt` (the default) plays them, `movies=0` makes each movie end at once (the old behaviour).
The pad scripts in `tests/host/pads/` count frames as if each movie ended at once, so a run with `pad=` leaves the
movies off unless `config.txt` also says `movies=1`.

## Logs, saves and shaders

- **Log:** `ux0:data/kh1/kh1.log`, rewritten on every run.
- **Saves:** `ux0:data/kh1/mc0/BISLPS-25198-NN/`, the PS2 memory card's own files.
- **Shaders:** compiled on the device and cached in `ux0:data/kh1/shaders-vitagl/`. The VPK does not
  precompile them; new variants compile as they appear, so short pauses are possible until the cache fills.
  `shaderlog=1` in `config.txt` logs each shader's preparation time. `shadertest`, `shacc_ext` and
  `shacc_restart` belong to the old GXM renderer and are ignored (and logged as such) under vitaGL.

## Layout

`decomp/` is kh1-decomp, pinned to a commit. `src`, `ovl`, `nonmatchings`, `shift`, `include`, `out`, the
`.tsv` tables and a few `tools/` entries at this level are links into it, so the port's tools see one tree.
`out` and `decomp/out` point to `build/work/`, keeping build output out of the sources. To change the game's C
or a `Plat*` wrapper header, open a PR in kh1-decomp and then update the pin here:

```bash
git -C decomp pull origin main
git add decomp
```

```
host/null/   the null platform: GS memory model, register file, DMA chain walk
host/port/   code shared by the ports: renderer, VU0 / VU1, sound, memory card
host/vita/   the Vita platform (vitagl.c: the renderer); host/include/ the port-only headers
tools/       host/ (build and checks), vita/ (VPK, device runs), vu/ (VU1 tools and translator)
scripts/     the versioned VPK build (build_vpk.py), make deps (prepare_vitagl.py), the PT-BR checks
config/      config.txt profiles
tests/       port_selftest.sh and tests/host/
third_party/ vitaGL (submodule), vita-port-kit and vita2d-font (vendored)
```

## Licence

See [LICENSE](LICENSE). third_party/ keeps its own licences.
