# kh1-vita

A native PS Vita port of **Kingdom Hearts Final Mix** (PS2), built from the
[kh1-decomp](https://github.com/ShayVD/kh1-decomp) matching decompilation. Work in progress.

The game's own code is the decompiled C, compiled for the Vita's ARM CPU with
[vitasdk](https://vitasdk.org). This repository holds what the PS2's hardware did: the renderer, DMA,
sound, input, memory card and platform layers. Two pieces are not plain C yet: the VU1 microcode is
translated to C at build time from your own ELF, and the disc's sound driver runs on a MIPS interpreter.

## No game data in this repository

This repository contains code only. You need your own legally dumped copy of the game. A VPK built here
holds bytes of your ELF, so **never share one**.

## Building

```bash
git clone --recurse-submodules https://github.com/ShayVD/kh1-vita
cd kh1-vita
cp /path/to/your/SLPS_251.98 /path/to/your/LIBSSL.IRX decomp/
make -C decomp toolchain
make -C decomp
make vita
```

The PS2 build needs Linux (or a Linux container) and writes tables the port reads; it only needs rerunning when
the game's data changes. `make vita` then writes `out/vita/kh1-decomp.vpk`. `make help` lists the other targets, and
[docs/vita-build.md](docs/vita-build.md) covers running it on a Vita.

## Layout

`decomp/` is kh1-decomp, pinned to a commit. `src`, `ovl`, `nonmatchings`, `shift`, `include`, `out`, the
`.tsv` tables and a few `tools/` entries at this level are links into it, so the port's tools see one tree.
To change the game's C or a `Plat*` wrapper header, open a PR in kh1-decomp and then update the pin here:

```bash
git -C decomp pull origin main
git add decomp
```

```
host/null/   the null platform: GS memory model, register file, DMA chain walk
host/port/   code shared by the ports: renderer, VU0 / VU1, sound, memory card
host/vita/   the Vita platform; host/include/ the port-only headers
tools/       host/ (build and checks), vita/ (VPK, device runs), vu/ (VU1 tools and translator)
tests/       port_selftest.sh and tests/host/
third_party/ vita-port-kit (vendored)
```

## Licence

See [LICENSE](LICENSE). third_party/ keeps its own licence.
