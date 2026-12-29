# Target snapshots by size (config `snapsize=`)

2026-12-06. World 5, Sonic Blade (and other abilities with an effect drawn on Sora): the game fell from ~30 to
~8-11 fps while the effect showed.

## What the 0.0.257 log showed

The slow windows (room 5:2, 16-27 pictures a window) had the game thread and the GS worker nearly idle and the
GPU thread busy ~1.8 s a window in the texture op of natobj's forms:

```
[RB] natobj's texture sets: 1 ms (548) a cache slot's, 0 ms (2) loose, 1774 ms (104) a target's
gpu ops: ... texture 1779 ms (1517) ... target snapshots 0 copied (0 ms), 0 kept (snapreuse=1), 48 by a scene break
gpu waits: 0 ms at the frame's start (0), 385 for uploads into targets (32), ...
```

The effect's parts sample the target they are drawn into (`SET_TEXTURE` with `src` = the current target), so
`vitagl.c` ends the scene and has the GPU copy the target into the snapshot (`snapgpu=2`, `snapshot_gpu`). That copy
alone is cheap: other windows of the same log took 92-119 such copies and ran at 46-59 pictures.

The difference is the `gpu waits ... for uploads into targets` figure: 23-32 a window in every slow window, 0-6 in the
fast ones. That counter is `finish_at(1)`, which `target_make` calls before it makes a target again at a new size.
There was **one** snapshot target, and `target_make` keeps it only when the size is the same. The effect samples
targets of two different sizes while they are drawn (inferred from the counts: ~2 remakes and ~3 copies a picture;
the log does not name the sizes, most likely the 3D target and the off-screen one), so each turn remade the
snapshot:

- `glFinish` (a wait for every scene in flight: the 385 ms above, ~12 ms each);
- a texture, a framebuffer and its depth buffer deleted and made again, and a new GXM render target
  (`sceGxmCreateRenderTarget`: driver memory);
- the new texture's ~1 MiB cleared by the CPU in uncached GPU memory.

About 2 remakes a picture at ~55 ms each is the ~1.8 s.

## The change

`snapsize=1` (the default): `snap_pick` keeps up to 4 snapshots, one per source size (the least recently used is made
again when a fifth size comes). Each keeps its own `snapreuse` state (source, memory, write version, draws, size).
`snapshot_of` (`snapgpu=0`, and the DATE path) and `snapshot_gpu` (`snapgpu=2`) pick theirs before copying, so after
the first picture no snapshot is made again and no `glFinish` is taken.

The pixels sampled are the same either way: each copy is still the whole source target copied right before the
draws that read it; only which buffer holds it changes. So there is no check mode; `snapsize=0` is the comparison
(the one snapshot, as before).

Cost: up to 3 more targets' worth of GPU memory (~1 MiB each at the 3D target's size), counted in the
`port's GPU memory` line's targets figure.

## Reading the log

The `gpu ops` line ends with `N made again at another size (snapsize=1)`. With the fix that figure should stay at 0
during Sonic Blade, and `gpu waits ... for uploads into targets` should drop to ~0 in those windows.

# DATE in the draw's own shader (config `datefetch=`, #563)

2026-12-29. The Gummi ship's talk scenes (the characters talk in two windows over the flight, each with a head in a round
window) ran at 8.5-9 pictures a second and the game at ~75 % speed; the flight before one and the landing after it held 30.

## What the v0.4.6 log showed

A 2 s window of the talk: 17 pictures, and of the GPU thread's ~1,690 ms:

```
target snapshots 71 copied, 1,386 ms (0 in the flight's windows)     draw op 1,281 ms     scene begins 153 ms (68)
```

`wm.x`'s `func_00f7c2e8` draws a window in five steps. The fourth is the head: a sprite of the character's own 128 x 128
target under TEST 0x5C04D (GREATER 4, KEEP, **DATE, DATM 1**, ZTST GEQUAL) and ALPHA 0x88 (Cs x As), so that it shows only where
the third step, a round mask, has set the frame's alpha. A GPU cannot test the frame's alpha, so such a draw had three GPU
draws (atest.h): the stencil cleared under it, a set-up that samples **a copy of the frame** and marks its pixels, and the draw,
which tests the stencil. The copy is `snapshot_of`: the scene ended, the CPU waiting for the GPU to finish it, and the
3D target's ~1 MiB copied by the CPU, ~20 ms. Two heads a picture, and a copy for each of a head's primitives: 4 a picture.

Two draws of the whole game test DATE (every GIF tag and register write of the main program and the overlays was read): these
heads, and brightfade's shaped wipe (`func_00106460`), which had the same cost once a picture while it ran.

## The change

`datefetch=1` (the default; host `KH1_HOST_DATEFETCH`): the draw's own fragment shader tests the frame's alpha. The Vita's GPU
gives a shader the pixel under it (`__nativecolor`, `FRAGCOLOR`), which the port already used for the blends and masks its fixed
blend unit has no form for (`KH1ShaderKey.fetch`). So `kh1_drawstate_of` makes a DATE draw a frame read: `fetch` 1 (the blend in
the shader, blend.h's formula) or 2 (no blend, FBMSK merged), and `datm` `KH1_DATE_ZERO` / `KH1_DATE_ONE`, for which the shader
discards where "the stored alpha is 1.0" is not DATM. One draw: no copy, no scene ended, no stencil. Each pixel is read as it is when
it is written, primitives of one draw included, which is the GS's rule; so DATE draws of one state are one batch again.

The set-up stays for what the shader does not do (`date_in_draw`, drawstate.c): a frame that is not CT32, an FBMSK byte with no
float form, a state of two draws (AFAIL with a test that can pass), and for `datefetch=0`, the comparison.

**In Vita3K** the old way shows no heads at all: the copy is the CPU's, and with `disable-surface-sync: true` the emulator does
not give the CPU what its GPU drew. The new way needs no such copy, so the heads show there.

# The talking heads' own depth buffer (config `headz=`, #563)

With the heads on the screen in Vita3K they were still wrong: Goofy's glasses and eyes lay over the front of his hat, the inside
of Donald's bill over the bill. `wm.x`'s `func_00f21260` draws each head's model into a target of its own (FBP 0x170 / 0x178, FBW 2,
128 x 128) with **ZBUF 0x1000180**: a Z24 buffer at ZBP 0x180, which a first sprite fills with Z 0 under ZTST ALWAYS. The port kept
two depth buffers, the 3D target's (ZBP 0x70) and the shadow windows' (ZBP 0x1C0), and dropped any other ZBUF, so a head had
none and its triangles covered each other in the order they were drawn. No other target of the main program or the overlays has
a ZBUF of its own (every write of registers 0x4E / 0x4F was read).

`headz=1` (the default; host `KH1_HOST_HEADZ`): `KH1_DS_HEAD` (target.h) is bound with those two targets. Each head clears the
whole of it before it tests it, so its pass neither loads nor stores depth and runs on the disposable depth surface that such
passes share: no memory of its own, and nothing for the GPU to read back or write out. The recorder still follows it like the
others, so a head whose pass were ever split would keep its depth between the halves (in the shadow's group: vitaGL has three).

Tests: `target_test` (the head's registers bind it) and `cmdbuf_test`'s `heads` (a near sprite drawn before a far one stays in
front; without the buffer 1,100 pixels of the far one cover it).

# A target's alpha as a texel's (config `tgtalpha=`, #564)

The same report: the heads "a bit bright and off". The port keeps the GS's alpha 0x80 as 255 in its targets (blend.h: it is then
the blend unit's 1.0). blend.h and renderer-spec.md 4.13 say what a draw that samples a target must do, "At = A x 0x80, not
A x 0xFF"; the shader took the byte. So a target's opaque texel had At 0xFF, twice the GS's 0x80, and `Cs x As` gave up to twice the
colour, clamped to white.

`tgtalpha=1` (the default; host `KH1_HOST_TGTALPHA`): the recorder that writes the GXM calls (gxmrec.c) knows what a draw
samples, and gives a draw of a target the shader that reads the alpha back (`KH1ShaderKey.tcc` = `KH1_TCC_TGT`): At =
floor(a8 x 128 / 255 + 0.5), which is `kh1_blend_load_alpha` for every byte. A draw whose texel alpha goes nowhere (no alpha test,
no blend by As, no alpha written, no frame read) keeps its shader, and the port's own copies (`KH1_TFX_COPY`) keep the byte.

**Every character's shadow changes with it.** `gfx/shadow.nostrict.c`'s `func_00127c20` draws the shadow's model with the colour
(0, 0, 0, A) into the buffer at FBP 0x1D0; a sprite without a blend copies it to FBP 0x1B0; the ground's triangles take that as
their texture (MODULATE, vertex colour 0x80) under ALPHA_2 0x44, (Cs - Cd) x As + Cd. A = 64 x (1 - height / 300) x the object's
own alpha x the strength the map gives the ground there: the fourth number of the ground triangle's colour, 128 for full
(`func_00142388`, `func_00105c98`: sixteen colours a map, e[4] of its .bin). So on the PS2 the ground under a character who stands
on it keeps at least half of its colour (1 - 64 / 128), and more on a patch with a lower strength. The port read the alpha twice
from a target, at the copy and on the ground: 64 became 128 and then 255, so every shadow was black, whatever the map said, and
stayed black until its character was well off the ground.

Checked against the game's data in Deep Jungle's Bamboo Thicket (the `dj` route, Vita3K, frame 3,500). That map's sixteen strengths
run from 60 to 128. Measured across 618 edges of the shadows (4 pixels each side), the ground keeps 0.704 of its colour (median). A
strength of 77, which three of the sixteen have, makes A = 38 and leaves 1 - 38 / 128 = 0.703; the nearest others give 0.727 (70) and
0.625 (96). The build before it left 0.00. With `tgtalpha=0` the pictures are the old build's byte for byte.

It is the cause behind the Stealth Sneak's cloak too (docs/gs-clut-readback.md "The cloak's look"): `cloakalpha=1` halved the
vertices' alpha for that one effect. With `tgtalpha=1` the cloak's colour is the program's again; `tgtalpha=0` puts both back as
they were.

