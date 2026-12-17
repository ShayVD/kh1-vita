# Tenkaichi3Decomp-Vita against this port (2026-12-14)

What the Vita port of Dragon Ball Z: Budokai Tenkaichi 3 (`arielxflores/Tenkaichi3Decomp-Vita`, read at `ecb43ca`,
a local clone outside this repository) does with each PS2 part, set against this port, and what is worth taking.
Nothing of its code is copied here; where an idea is taken, it is written again for this port. Its licence files
(`LICENSE`, `LICENSE-MIT`, `THIRD_PARTY.md`) must be read before any code is reused as it is.

## The same shape, further on here

Both ports compile the decompiled game for the Vita and draw with vitaGL. Both kept the GS front end: the game
builds the PS2's DMA / VIF / GIF list each frame, a reader on its own core reads it, and a drawing thread turns it into
vitaGL draws (`port/src/gs/gs_core.c`, `port/vita/vita_vgl.c`; here the GS worker and the GPU thread).

| PS2 part | Tenkaichi 3 | This port |
| --- | --- | --- |
| VU1 programs | 0, 4, 6 as vertex shaders; the models' vertices kept on the GPU ("kept parts") | P0-P20 and the Gummi's as native draws; natobj, natmap, natfar |
| How the renderer finds the geometry | the engine seam (`native=1`): the game marks its stage meshes and model parts with a VIF MARK at the VU1 call; the list reader still reads the list, but finds a call in a table by its address and generation | renderer B and the map drawn from the game's own data at the call (natobj draws the part from its packed mesh and the chain is never sent) |
| GS (2D, effects) | GIF read by the front end, textures hashed, named by the game (`nativetex`, `texbind`) | the same, plus the GS worker's recording, palcache, the slot captures and shcopy |
| vitaGL | patched at a fixed commit: `vglFastDraw`, GXM state calls left out when unchanged (`gxmcache`), tiled render targets (`tiledrt`, off, not measured), scene split | the fork: `vglDrawElementsPackedKH1`, `drawrep` (draws that keep the state before: only the stream and the draw), the shared depth, the allocator fixes |
| Shaders | a fixed bank of 94 compiled shaders shipped (`shbank.bin`); no `libshacccg.suprx` needed | generated from the state (shadergen.c); the player's cache shipped as a seed (`shaderseed=`, docs/shader-cache-plan.md) |
| VU0 / float | the PS2's truncating float model kept bit for bit (round toward zero, flush to zero), the busiest vector routines replaced by exact faster ones (`port_vufast.c`) | VU0 macro code as NEON (vu0r), no bit-exact float model |
| Sound | the IOP driver **replaced**: SOUNDS.IRX is a one-note sampler in C (`snd_se.c`: every one of the game's 18,924 effects is one note of one sample), ADX music decoded in C (`snd_adx.c`), a small mixer on `sceAudioOut` (`vita_audio.c`) | LIBSSL.IRX translated to C and run as the IOP did, the SPU2 modelled (spu2.c), NGS as a backend (sndngs=) |

The GS / VU1 side of this port is ahead of Tenkaichi 3's: its next steps (calls sent straight to the drawing thread,
fewer texture lookups) are what natobj and natmap already do here. Its `gxmcache` is a subset of `drawrep`. Its
shader bank is this port's shader seed. None of those is a thing to take.

## What is worth taking, with its evidence

### 1. The fourth core (CapUnlocker): a setup step, no code

Tenkaichi 3 is tuned and measured with CapUnlocker on (`CLAUDE.md` section 4 step 5; `docs/vita/status.md`: every
console run "PCH-1004, 3.65, CapUnlocker on"; its 29.3-29.6 fps on every stage are with it). Its texture hashing runs
on the fourth core (`fehelper`).

This port already puts its threads on the fourth core when it may (the log writer, the sound, `dmacore=`,
`reccore=`). The tester's console does not have the plugin: 0.4.8's log says `sound: core 3 refused (0x80028025), the
sound on cores 0-2` and, in its `threads:` line, `sound mix ... (core 0`, the game thread's core. The sound threads
take 300-420 ms of CPU a 2 s window (docs/spu2-ngs.md); on the fourth core they leave cores 0-2 to the game, the GS
worker and the GPU thread. Install CapUnlocker (https://github.com/GrapheneCt/CapUnlocker) in `ur0:tai/config.txt`
and compare the same spot with and without it: nothing in the port changes.

### 2. A crash report written by the game (kubridge)

`port/vita/vita_crash.c`: kubridge's exception handlers (`KuKernelRegisterExceptionHandler`, `libkubridge_stub_weak`:
without the plugin nothing is registered) write `crash.txt` on a data abort, prefetch abort or undefined instruction:
the thread's name, the registers, PC and LR as offsets into the program, the fault address and the stack's words that
point into the program; then the process ends. Read with the unstripped ELF, it names the function at once, where a
psp2core needs vita-parse-core. VitaSDK here has `libkubridge_stub_weak.a` and `kubridge.h`. 0.4.8's crash would have
named vitaGL's scene begin on a target with no render target in the first log.

### 3. memcmp 16 bytes a pass (`--wrap=memcmp`)

`port/vita/vita_clib.c`: newlib's memcmp goes a word at a time with a loop's bookkeeping per word; it was 6% of
Tenkaichi 3's drawing thread in a profile (its state, matrix and constant compares). Theirs compares 16 bytes a pass
with one test and gives newlib's result to the bit. This port calls memcmp in 140 places of host/ (the palette cache's
`same`, state and key compares): measure its share first (fnprof / pmuprof on the GPU thread and the GS worker), then
take it if it shows.

### 4. newlib's per-thread lookups the short way (`--wrap=__getreent`, `pte_osTlsGetValue`)

`port/vita/vita_tls.c` (after Grarak's mh3-wii port): `__getreent` reads TLS slot 0x89 directly instead of
`__getreent_for_thread` (eight registers and 136 bytes of stack a call). It matters where newlib's reentrant state is
used often: errno from libm, malloc, stdio, pthread keys. The layouts are VitaSDK's private ones (checked against its
libc.a and libpthread.a there); they must be checked again against this SDK. Measure the calls first.

### 5. Profile-guided builds (BT3_PGO=gen / use)

`port/vita/vita_pgo.c`, `pgo_merge.sh`, `build.py`: VitaSDK's libgcov cannot write files, so gcc puts each object's
record in the section `gcov_info` (`-fprofile-info-section`) and the game writes them out with
`__gcov_info_to_gcda` into one file a run; `gcov-tool merge` adds runs; the use build takes them with
`-fprofile-use -fprofile-partial-training -fprofile-correction`. The infrastructure works with VitaSDK (327 objects
counted), but Tenkaichi 3 publishes no measured gain. Here the game thread is the limit (1.0-1.25 s a 2 s window in
the 0.4.3 logs), which is where PGO usually helps (branch layout, inlining of hot paths). An experiment worth one
round: a gen VPK, a play through Destiny Islands and Agrabah, a use VPK, the same spots compared.

### 6. Smaller ones

- `vita_cold.h` + `-freorder-blocks-and-partition`: the log calls marked cold, so their code leaves the hot routines'
  instruction cache lines. No measured gain published.
- `fxlow`: the screen-filling additive effects drawn at half resolution each way and added back (from
  TwinsanityEvolved). Measured there: the render thread 778 -> 665 ms a window on one stage, fps the same (within
  noise). Only worth it here if a room is shown to be bound by such effects' fill.

## What not to take

- The sound driver replaced by a sampler: it fit Tenkaichi 3 because every effect is one note of one sample. KH1's
  LIBSSL.IRX plays sequenced music with envelopes and reverb; replacing it is a driver of its own, not their 500 lines.
- The PS2's float model bit for bit: a cost this port does not pay and has not needed.
- `tiledrt`: off there and never measured.
- The engine seam's MARK tags: this port's natobj / natmap draw from the game's data already.

## Taken for 0.4.9

- **Item 2, `crashrep=`** (host/vita/crashrep.c, written for this port): kubridge's three exception handlers write
  `ux0:data/kh1/crash.txt` (the kind, the thread, PC / LR / the fault address as ELF addresses for
  `arm-vita-eabi-addr2line -fe out/vita/kh1.elf`, the registers, the code addresses on the stack). 1, the default:
  then the handlers are released and the fault happens again, so the system still writes its psp2core; 2: the game
  ends after writing it; 0: none. The next start copies crash.txt into kh1.log (`kh1-crash:` lines) and keeps it as
  crash.txt.1. Linked with `libkubridge_stub_weak` (no plugin: the log says so, nothing else changes). Not run on a
  console yet; whether kubridge resumes the faulting instruction after the handler returns (so the psp2core still
  comes) is the thing to see on the first crash.
- **Item 3, `fastcmp=`** (host/vita/fastcmp.c): memcmp 16 bytes a pass, in front of every memcmp of the program
  (vitaGL's included) by `--wrap=memcmp`; 0 newlib's. tests/host/fastcmp_test.c: 212,544 compares against the host's
  memcmp (every length 0-80, every pair of offsets 0-7, a difference at every place), 0 wrong. Its gain on the Vita
  is not measured: compare a window's GPU thread and GS worker time with fastcmp=0 and 1 at one spot.
