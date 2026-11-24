# GPU memory stalls on the Vita (0.0.201, 2026-11-22)

## What the logs showed

**0.0.201, a ~57 min session (1,718 windows of 2 s):** 259 windows with 0-1 pictures in 20 runs, the first ~12.6 min
in, the longest 94 windows (~3 min, from window 773). During a run every thread is nearly idle (game ~23 ms, GS worker
~20 ms, GPU thread ~7 ms a window), yet the game waits ~4 s a window for the GS worker, and the GS worker's op list
shows one op of tens of seconds over a single call (`8136e9e5 32162 ms (1)`). So the GS worker was *asleep* inside one
op, not computing.

**Traverse Town, the boss's start (`kh1_traversetown_beguin_boss_crach.log`, 0.0.201):** the same, ending in a freeze the
user took for a crash. Its last line: `gpu_alloc_mapped_aligned_unsafe_for_gpu failed with a requested size of 1081344
bytes` (the 678 x 384 3D target being made again), with the tile copies at 8,192 KiB and vitaGL's main pool at 305 KiB.

## The cause: vitaGL's "unsafe" allocator

When vitaGL cannot allocate GPU memory, `gpu_alloc_mapped_aligned_for_{cpu,gpu}` (the fork's source/utils/gpu_utils.c,
also vglMalloc's last resort) goes to `gpu_alloc_mapped_aligned_unsafe_*`: a `glFinish` / `sceGxmFinish`, then up to
`FRAME_PURGE_FREQ` (4) rounds of "signal the garbage collector, `sceKernelDelayThread(1000000)`, try again". About
**4 s of the calling thread** a failure, the GS worker or the GPU thread, while the other threads wait for it.

- Every failure in the 0.0.201 log ended in `... unsafe_for_gpu failed` (17 of 17 logged); none recovered memory. So the
  4 s bought nothing.
- What failed: loose textures of 1024 x 1024 (PSMZ32 / Z24 / Z16 read as textures, 2-4 MiB; `loose texture's store
  failed`), and in the long runs the **3D target** (678 x 384, kind 3: `target allocation failed`, 47 times), made again
  each frame while it had no memory, each try another 4 s.
- Why the memory was short: vitaGL's free memory fell to 2-4 MiB of CDRAM and 0.3-3 MiB of main, with the tile copies
  (regtile / regmap) at their 8 MiB ceiling, the texture cache's GPU copies ~9-10 MiB and the targets ~4-6 MiB, next to
  the port's fixed reserves (natvb, natobj, natjc, natmap's room). The texture cache's CPU entries (`texoom`, ~46 MB of
  newlib's heap) are not in vitaGL's pools.

## The fix (VPK 0.0.202)

1. **`vglunsafe=0` (opt-in since 2026-11-24; vitaGL fork `vglSetUnsafeAllocator`):** the fork gets a switch that makes the unsafe path
   return NULL at once (no finish, no sleeps). `vgl_ui.c` turns it off before vitaGL starts. A failed allocation then
   costs what the port already did with a NULL: the draw is skipped (`draws skipped for no texture`), or the target is
   tried again next frame. `vglunsafe=1` gives vitaGL's retries back.
2. **`gpushed=1` (default; vitagl.c `gpu_shed`):** on any failed GPU allocation of the port (a texture, a tile copy, a
   target), every tile copy no draw of this frame bound is given back at once (up to 8 MiB; vitaGL frees each when the
   frames that drew it are done), so the next try a few frames on finds room. A copy given back is made again at its
   next bind, with the same texels. The watchdog's `port's GPU memory` line ends with `gpushed=N: N tile copies given back
   after one (N KiB); vglunsafe=N`.

**Building it:** the fork's change needs the library rebuilt first (`make deps`); without it the VPK's link fails on
`vglSetUnsafeAllocator`. The fork's working tree carries the change uncommitted (source/utils/gpu_utils.c,
source/vitaGL.h), to commit on a fork branch.

**Not checked on the host:** the host's GXM stand-in does not run vitagl.c or vitaGL. Compile-checked with the Vita
toolchain. Owed: the Vita run, a long session or the Traverse Town boss: no window at 0-1 pictures from these causes,
`creations failed` may still count (a frame or a few with draws skipped), `gpushed` counting given-back copies.

**Not done:** shrinking the pools' fixed reserves or the tile copies' ceiling (`tilemb=`), or keeping 1024 x 1024 Z
textures out of the loose path. If failures stay frequent after this, those are the next levers.

## Default changed (2026-11-24)

`vglunsafe=1` is the default again. The fork's PR #8 (`third_party/vitaGL` at the fork's `master` merge `0d5dd9ec`)
makes vitaGL's unsafe path wait for the garbage collector's jobs (capped at the old 1 s) instead of sleeping a fixed
second each cycle, so a failed allocation no longer costs ~4 s. The switch is global: with it off, vitaGL's own
`vglMalloc` fallbacks also return NULL, and not every vitaGL caller checks for that (for example a shader's
uniform blocks), so fail-fast trades a short stall for a possible crash. `vglunsafe=0` stays as the switch for
comparisons. `gpushed=1` is unchanged.
