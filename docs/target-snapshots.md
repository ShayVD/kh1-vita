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
