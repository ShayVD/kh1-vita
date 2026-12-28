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

## newlib's heap (#499, 2026-12-24)

newlib's heap is 160 MiB (`VPK_PROCESS_PARAMS`, host/vita/main.c) and is apart from vitaGL's pools above. On tt, tt2 and
di3scene it used to run to under 1 MiB free. In di3scene's loads the GPU frame's copy of the texels then failed (`pipes: the
frame's copy failed`), here and in two console logs.

### Who holds it at the peak

`heapown=1` (Vita3K, develop 42f54628 plus the measuring commit), the window with the least room, KiB:

| owner | tt | tt2 | di3scene | what it is |
|---|---:|---:|---:|---|
| texture cache, texels | 44,703 | 45,060 | 44,672 | a cache: fills to `texcachemb=48` |
| texture cache, raw words | 7,376 | 7,312 | 6,860 | the same entries' GS words, **not in that budget** |
| natvb's index copy (`natvbixm`) | 24,576 | 24,576 | 24,576 | one block as large as natvb's arena |
| recorder's vertex and uniform rings | 18,432 | 18,432 | 18,432 | need, once |
| frame's texel chunks (`snapchunk`) | 11,264 | 12,288 | 13,120 | a room load's burst, then kept idle for 600 copies |
| GS queue's ring, recording queue, by-reference pool | 14,336 | 14,336 | 14,336 | need, once |
| GS memory copies (frame copy, read_rect) | 8,192 | 8,192 | 8,192 | need, once |
| free | 642 | 191 | 528 | |

The rest, about 34 MiB, is tables made once (natmap's room and stub tables, the caches' scratch, the recorder's
records) and small blocks. The jump from 81.5 to about 150 MiB in one window is the first room: the index copy
(24 MiB), natmap's and the recorder's tables, 25 MiB of textures and the chunks. The fall later on tt is the cache
dropping old entries for want of a slot.

So most of the peak is a cache, but not one that stops at the limit by design: its budget is a number of texels that
does not know the raw words, the chunks or the heap. Every entry it dropped at the peak was one nothing drew.

**The index copy is mostly empty.** It mirrors the arena at the same offsets but only index bytes are written. On the
tt route at most 2,059 of its 24,576 KiB held a byte that is not 0 (2,824 KiB counted by 4 KiB pieces). A copy of the
indices alone would give back about 20 MiB, more than any change to the caches. Done in #505, below.

### What fails, and what it does then

Counted by the address that asked, in the `heap:` line, always on (main.c's malloc; the address is looked up with
`arm-vita-eabi-addr2line -e build/work/vita/kh1.elf`). Seen failing on these routes:

| allocation | when it fails |
|---|---|
| texture cache entry (texcache.c `tc_alloc`) | the oldest entry goes and it asks again (`texoom=1`); raw words: the entry has none, so a stamp miss is hashed |
| texel chunk (pipes.c `ck_get`) | was: 1 MiB, then the entry's size, then **the copies given up for 60 frames**, the GPU frame on the GS worker. Now it first drops cache entries this frame does not draw |
| raw-word mask (gsmem.c `kh1_gsmem_tex_rawmask`) | no mask: the texture is read and hashed, asked again next time |
| tile copy's scratch (vitagl.c `tile_texture`) | that draw takes the no-room path, tried again at its next bind |

By reading, not seen failing: a kept load (gsimage.c `load_kept`) goes through the ring and is stored, so its texture
has no source key.

### The reserve: `heapres=6` (MiB, the default; 0: as before)

- Before a texture or a chunk is allocated, and every 16 frames, the cache drops its least recently drawn entries until
  6 MiB are free. Only entries **no frame drew for 120 frames** go: a texture in use is never given up for the
  reserve, so where a view really needs the whole heap the reserve is not kept (`N times too few were old`).
- With less than the reserve free, idle chunks are freed after 16 copies instead of 600, all but the last.
- A chunk that still finds no room drops cache entries (above), with `heapres=0` too; `texoom=0` turns that off.

Vita3K, whole runs (the least room is looked at every 2 s and beside each texture's and chunk's allocation):

| route | least free before (every 2 s only) | least free with `heapres=6` | failed allocations before / after | old entries given up |
|---|---:|---:|---|---:|
| tt | 0.01 to 0.6 MiB | 5.8 MiB | 4 / 0 | 26 |
| tt2 | 0.1 to 0.2 MiB | 5.7 MiB | 1 / 0 | 21 |
| di3scene | 0.5 MiB | 5.4 MiB | 60 / 0 | 70 |
| di3scene, `rbgjoin=0 texcachemb=56` | 0.6 MiB | 5.4 MiB | 74 / 0 | 70 |
| po7 | 2.1 MiB | 5.6 MiB | not counted / 0 | 15 |
| dcscene | 5.6 MiB (0.3 never asked for) | 5.9 MiB | 105 textures dropped / 4 | 116 |

- No more work: textures decoded and decoded again are the same or fewer over each whole run (tt 329 against 330, di3scene
  1,054 with 123 again in both), and texture uploads are the same in every benchmark window.
- `heapres=0` on the same build with the di3scene line's switches: two cache entries dropped for a chunk, and the copy was
  not given up.
- dcscene's 4 failures are pieces: 6 MiB were free, no piece of 512 KiB. The cache dropped an entry and asked again.

The heap itself stays 160 MiB. The `heap:` line now also prints what the app's memory has left outside every block
(`sceKernelGetFreeMemorySize`). Vita3K's answer there means nothing; a console log's will say whether a larger heap is
possible at all.

### natvb's index copy, compact (#505, 2026-12-25; `natvbixc=1`, the default; 0: the full copy)

The GPU thread's joins (cmdbuf.c `vb_index32`) and the Gummi copies (natdraw.c `gum_copy_pg`) read a run's 16-bit
indices from cached memory, because the CPU reads natvb's arena uncached. That copy was one block as large as the arena.
How much of it was ever written, by 1 KiB pieces (`heapown=1`, develop 5ef4ac10, the most over each whole route):

| tt | tt2 | di3scene | po7 | dcscene | gummi |
|---:|---:|---:|---:|---:|---:|
| 2,061 KiB | 1,766 | 1,996 | 1,604 | 2,581 | 4,074 |

**Layout.** The arena in 512-byte pages, a table of 4 bytes a page (a 16-bit mask, a 16-bit slot), and a pool of
512-byte slots (`natvbixckb=`, 4,096 KiB). A mask bit says the pool holds the indices of those 32 bytes. Everything that
allocates in the arena does so at multiples of 32, so no two allocations share a bit. Reads and writes are still
addressed by the arena's offset, a page's piece at a time (natdraw.h `kh1_natvb_ixc_at`).

**Room given back.** A page takes a slot with its first bit and gives it back with its last. The bits go where the arena's
memory is freed, which is only once the GPU is past the last draw that named it: natvb's ring (`vb_free_oldest`,
`kh1_natvb_reset`), natmap's room (`gpu_reset`), natobj's and b3870's rooms (`no_ev_free`, `no_res_reset`). So a list named
by a record in flight keeps its bits and slots, and the GPU thread needs no lock.

**Full.** A page that finds no slot has no bits, and its part of the list is read from the arena, which always holds it (the
way of `natvbixm=0`, in bulk). It is slower and the indices are the same. Later lists do not make an earlier one's bits
appear, so a list is never read from bytes that are not its own; it gets room when its entry is made again.

**Off and checks.** `natvbixc=0` is the full copy, `natvbixm=0` still none. `natvbixc=2` keeps both and compares every
joined list. The `natvbixc=` line has the KiB held, the most so far, the pieces with no room, the lists read from GPU memory
and the differences. With the walker thread (`dmaasync`, off by default) the full copy is made: the pool has one writer.
Host: `KH1_HOST_NATVBIXC`, `_NATVBIXCKB`, and `_NATVBIXCMUT` for the check's two mutants (a wrong index, a slot given back
while a list still uses it).

Vita3K, one VPK, KiB (`natvbixc=0` against the default; the most held is the pool's):

| route | most held | least free, off | least free, on | old textures given up for the reserve, off / on |
|---|---:|---:|---:|---:|
| tt | 1,424 | 5,926 | 19,711 | 21,880 KiB / 0 |
| di3scene | 1,249 | 5,543 | 19,657 | 43,512 KiB / 0 |
| gummi | 2,137 | 28,569 | 48,838 | 0 / 0 |

The copy gives back 20.2 MiB (gummi's whole difference, and tt's at the route's end). At the least point tt and di3scene
rise by about 14 MiB: with the full copy `heapres=6` held the 6 MiB by giving up old textures, and now it gives up none.
Without the reserve those two routes ran down to 0.01 to 0.6 MiB (above).
