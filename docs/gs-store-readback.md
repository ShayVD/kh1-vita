# The GS store's readback (triage ticket 5, 2026-11-16)

The owner's 0.8.0 run (`docs/vita-run-2026-11-16.md` on `feat/run-triage`, "Other findings" 4) logged ten
`GS store 512 x 384 at (0, 0) of bp 1a00 psm 1 read from GPU target 0: 316221..360571 us` lines, one at each room
change and each menu opened over the scene. Smaller stores took 46 and 126 ms. The game stood still for a third of
a second each time.

## Who reads the store, and why it waits

A GS store (`sceGsExecStoreImage`, `PlatGsExecStoreImage`) copies GS memory into main memory. It is synchronous on
the PS2: the bytes are in main memory when the call returns. On the Vita the GS's pictures exist only in the GPU's
render targets, so `host/vita/main.c gs_store` (0.0.72) ends the frame's recording, waits for the GS worker, the
recorder and the GPU thread, and reads the target's pixels back (`host/vita/vitagl.c kh1_vita_gxm_store`) after a
`glFinish`.

The stores and their readers (`decomp/src/screen/capture.c`, `menubg.c`):

| store | GS | stored by | read by |
| --- | --- | --- | --- |
| 512 x 384 CT24 | 0x1A00, the displayed frame | `func_0010a058` (task from `func_0010a0d8`, `game/gamestate.c`: the room change) and `func_00109d98` (`vm_lib.c`'s capture) | `func_00109f88` / `func_00109cd0`: loaded back into GS 0x0E00 / 0x1400 every frame of the fade (`func_0010a120` / `func_00109e20`), drawn as the held frame |
| 256 x 192 CT24 | 0x3600, the menu's shrunk field | `func_0010a3e8` (`game/pause.c`: a menu opened over the scene) | `func_0010a470` (`gfx/sceneeff.c`): loaded back every menu frame as the menu's background |
| 16 x 1 CT32 | 0x0000, two rows | `menubg.c func_0020a8f0` | the game's CPU: the menu gradient's two colours |

The two large stores go straight back to the GS as textures; the game's CPU never looks at their bytes. The small
one is read by the CPU. So every store needs the target's pixels as they are after the frame's draws, before the
game goes on.

## Where the 316 ms went

Not in the wait. The old loop read each texel straight from the target with one 32-bit load. vitaGL's textures and
targets are in CDRAM (`SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW`), which the CPU sees uncached: every load is a bus
round trip. The wide screen made it worse: a store of the whole GS width gets the whole view squeezed into its
columns (`store_box`, 2026-11-11), so each of the 196,608 pixels read two or three texels (544 / 384 scale, view
677.6 GS pixels wide: 1.875 texels a column), worked out its box weights in float again, divided four channels, and
called `kh1_blend_load_alpha`'s integer divide (`__aeabi_uidiv`, no divide instruction on the A9). The 0.8.0 line
did not separate the wait from the read; the item-name-null session's Vita3K runs of 0.8.0 show the same shape
(512 x 384: 331 ms and 502 ms; 256 x 192: 211 ms and 372 ms; the 16 x 1 store after it 0.1-6 ms).

## The change (config `gsstore=`, default 1)

`host/vita/gsstore.h`, called from `kh1_vita_gxm_store`:

- **A plan made once a store**: each column's first texel, its texels' weights (the same float expressions in the
  same order as `store_box`), their sum and the sum's reciprocal; or, for an unsqueezed store, each column's texel.
  The alpha's 256 values as a table.
- **Each target row the store needs is copied once** to a cached buffer with 64-byte NEON loads, only the span of
  columns the plan reads (384 of the target's 544 rows for the 512 x 384 store). The columns are averaged from the
  copy.
- **The same bytes**: the sum is the same float sum (each product rounded, then added, as `-ffp-contract=off` builds
  `store_box`: VMUL then VADD, never a fused multiply-add; NEON's flush-to-zero cannot matter, the values are 0 or
  >= 2^-24 · 1). The divide by the weights' sum becomes a multiply by its reciprocal only when that cannot change the
  byte: for acc / wsum <= 255.x, acc · (1 / wsum) is within ~3e-5 of it, so when the fraction of q + 0.5 is more than
  1e-3 from 0 and 1 the truncation is the same integer. A pixel with any channel nearer the edge is divided exactly as
  before.
- A store the plan cannot take (a column of more than 8 texels, a store wider than 2048) uses the old loop.

`gsstore=0` keeps the old loop. `gsstorechk=1` (off by default) runs the old loop as well into a second buffer and
counts the stores whose bytes differ.

The `GS store` log line now splits its time: `(GPU finish F, read R, gsstore=G, N fast; checked C, D differ, U us)`.
F is `finish_at(2)`'s wait for the GPU inside the store; the rest of the whole is the GS worker, recorder and GPU
thread's queues before it.

## Evidence

- `tests/host/gsstore_test.c` (in `tests/port_selftest.sh`, x86 SSE floats and ARM Cortex-A9 NEON under
  `qemu-arm`): the old loop, copied, against the new form on made-up targets: the Vita's 960 x 544 targets at 544 / 384
  with the wide view's squeeze, the 512 x 384 and 256 x 192 stores, 1:1 and 2x scales, colours made to land on the
  rounding's halfway points, and 400 random shapes. 496 stores, 31.8 million pixels, **0 bytes differ** (scalar, x86
  SSE; NEON, macOS arm64 and qemu-arm Cortex-A9). With the exact fallback turned off the test reports 3 stores that
  differ, so it does reach the halfway cases.
- Vita3K (below): `gsstorechk=1`, 6 stores, 0 differ; the 512 x 384 store's read 113 -> 45 ms, its whole 151 -> 80 ms.
- The Vita: owed (below).

## Vita3K runs

0.8.150 in Vita3K, `frames=4500 renderer=native fps=1`, a pad script that loads the card's slot 07 (Traverse Town's
accessory shop: the room change's 512 x 384 store) and opens the field menu at frame 3,600 (the menu's 256 x 192 store
and menubg's two 16 x 1 stores). Each store's whole / GPU finish / read, in ms:

| store | `gsstore=0` (the old loop) | `gsstore=1` (default) | `gsstore=1 gsstorechk=1` |
| --- | --- | --- | --- |
| 512 x 384, room change | 150.9 / 31.0 / 113.4 | 79.8 / 31.7 / 45.3 | read 49.8, **0 differ** |
| 256 x 192, menu | 49.8 / 1.5 / 32.8 | 25.7 / 1.5 / 11.4 | read 10.0, **0 differ** |
| 16 x 1, menu colours (first) | 49.2 / 30.4 / 0.6 | 51.1 / 29.2 / 2.5 | 0 differ |
| 16 x 1, the others | 0.2-5.7 | 0.2-1.2 | 0 differ |

All six stores of the check run gave the old loop's bytes on the game's own pixels. Vita3K does not model CDRAM's
uncached reads (its old-loop read is 113 ms where the 0.8.0 console's whole was 316-361 ms) and runs NEON through its
JIT, so the console's split will differ: the old loop's cost there is mostly the uncached loads, which the change
cuts from ~500,000 single loads to ~24,000 64-byte row loads. The GPU finish (~31 ms at the room change, the frame
before still drawing) is unchanged; a store that answers without it would need the store to be lazy (the bytes
filled when first read), which the menu colours' CPU read makes unsafe. That is left for after the console's
numbers.

## The console run (2026-11-16)

0.8.150 (eboot SHA-1 `ebbca10c`) on the Vita, `tools/vita/hw_run.sh` with `tests/host/pads/tt_vita.txt`,
`frames=7000 renderer=native fps=1 goto=3,0,0 gsstorechk=1`. The goto's room changes gave four 512 x 384 stores; the
route's START fell in the arrival event (skipped), so no menu store was taken.

| store | whole | GPU finish | read (`gsstore=1`) | the old loop on the same pixels (gsstorechk) | differ |
| --- | --- | --- | --- | --- | --- |
| 512 x 384 (4 stores) | 436-465 ms | 7-20 ms | **114.5-115.3 ms** | 310.6-316.6 ms | **0** |
| 16 x 1 (2 stores) | 0.05-4 ms | 0-2.8 ms | 0.01-0.02 ms | 0.01 ms | 0 |

The wholes include the check's old loop. Without it a 512 x 384 store would take about 130 ms (GPU finish, read, the
queues), against 316-361 ms on 0.8.0. That is 2.7 times faster, with identical bytes on the console's own pixels, but
still about four frames. The ticket's goal of under one frame is **not met**.

The 115 ms is now the row copy out of CDRAM, the averaging, or both; this run does not separate them. Next steps,
measured first:

1. Time the copy and the averaging apart (an opt-in log split).
2. If the copy dominates (uncached CDRAM reads, even 16 bytes at a time), let the GPU or the DMA controller move the
   rows into cached main memory (`sceDmacMemcpy`, or a GPU blit into a RAM-resident texture) and average from there.
3. If the averaging dominates, split the rows between the GPU thread and the waiting game thread.

## Further console runs

VPK `build/VPK/KH-Vita-0.8.150.vpk`. In Traverse Town (`goto=3,0,0`), open the pause menu and walk through a door,
once with the default and once with `gsstore=0`. Report the `GS store` lines (their GPU finish and read parts) and
the watchdog's pictures a second around them. `gsstorechk=1` on one run checks every store against the old loop on
the console's own pixels (it adds the old loop's time to that store).

## The copy and the averaging apart; the rows moved by the DMA controller (#140, 2026-11-18)

The console's 115 ms read is the row copy out of CDRAM, the averaging, or both. This change measures the two apart
and takes the copy off the CPU.

### The split (config `gsstoresplit=`, default 0)

`gsstoresplit=1` reads the timer around each row copy and each row's averaging (`gsstore.h KH1GsstSplit`; about 800
timer reads a 512 x 384 store, so it is opt-in) and ends the `GS store` line with `; copy C, average A` (us). C + A is
the read R less the plan and the loop. Without it the store reads no timer inside the read.

Every `GS store` line now also says `gsstoredma=D, B blocks, K by the CPU`: the copies made for the store and how many
of them the CPU made (all of them with `gsstoredma=0`; with `gsstoredma=1`, the blocks the DMA declined).

### The DMA copy (config `gsstoredma=`, default 1)

`gsstoredma=1` (`gsstore.h kh1_gsst_store_blocks`, `vitagl.c gsst_dmac`) moves the target's rows into a 256 KB cached
buffer with the DMA controller (`sceDmacMemcpy`, `SceKernelDmacMgr_stub`, already linked for vitaGL's `vgl_memcpy`),
a block of rows at a time: rows `[r0, r0 + k)` from the plan's first texel to the last row's last texel, one
contiguous span of the target, so one call for ~64 rows of a 1024-texel stride (about 9 calls for the 512 x 384
store, against 384 row copies of ~60 64-byte CPU loads each). The rows a scaled store skips inside a block are moved
too; the DMA's bytes are cheap, the CPU's uncached loads were not. The columns are then averaged from the cached copy
by the same `kh1_gsst_row` as before, so the bytes are those of `gsstoredma=0` and of the old loop.

The DMA is used as vitaGL uses it (`source/utils/mem_utils.h vgl_memcpy`): blocks of 8 KB and more, both addresses
below 0x81000000. A block outside that (a store of a few rows, a short last block) or a call that fails is copied by
the CPU's NEON loads as before and counted in `K by the CPU`. `sceDmacMemcpy` is relied on to keep the CPU's caches
of both ranges in step (the buffer is read by the CPU right after the DMA wrote it); `gsstorechk=1` is the check: a
cache problem shows as `differ` above 0 with `gsstoredma=1` and 0 with `gsstoredma=0`.

`gsstoredma=0` keeps the 2026-11-16 path (each row copied by the CPU just before its columns are averaged).
`gsstore=0` still keeps the old texel-by-texel loop, and `gsstorechk=1` still runs that old loop after the fast
store into a second buffer and counts the stores whose bytes differ, whichever copy the fast store used.

### Evidence so far

- `tests/host/gsstore_test.c` (already in `tests/port_selftest.sh`, x86 SSE and qemu-arm NEON) now makes each of its
  496 stores through `kh1_gsst_store_blocks` too, with `memcpy` standing in for the DMA: blocks of one row, ~3,000
  texels, 64 KB and the whole target, one run with the split's timer on and one where the copy declines every third
  block (the CPU's copy then). 2,934 block stores, **0 bytes differ** (macOS arm64 NEON and scalar). A block bug (a
  row past the block taken from it) makes 1,652 differ, so the test reaches the block edges.
- Vita3K and the console: owed. Vita3K's DMA and CDRAM timing say nothing about the console's; the console run below
  decides.

### The console run to make

VPK built from this branch (the coordinator's batch VPK). Traverse Town, the four 512 x 384 stores of the goto's room
changes, as the 2026-11-16 run, plus the menu's 256 x 192 store:

1. `goto=3,0,0 gsstorechk=1 gsstoresplit=1` with the default `gsstoredma=1`, the pad script `tt_vita.txt`, then open
   the pause menu once in the field. Expect `differ` 0, `K by the CPU` 0 or 1 a store, and `copy` a few ms.
2. The same with `gsstoredma=0`: the CPU copy's `copy` and `average` apart (the issue's step 1 on the old copy).
3. Without `gsstorechk` (default `gsstoredma=1`, `gsstoresplit=0`): the store's real whole and read.

Report each `GS store` line (its GPU finish, read, `copy` and `average`). Reading them:

- `differ` above 0 only with `gsstoredma=1`: the DMA's cache handling; set `gsstoredma=0` and report.
- `copy` small with `gsstoredma=1` and `average` still above ~15 ms: the averaging dominates. Next is the issue's
  step 3 (the rows split between the GPU thread and the waiting game thread) or a cheaper averaging (four columns a
  NEON pass, no per-pixel NEON-to-ARM lane moves); neither is in this change.
- `copy` still large with `gsstoredma=1`: the DMA did not take the blocks (`K by the CPU`) or CDRAM is slow for it too;
  next is a GPU blit of the store's rows into a RAM-resident texture.

### Switches

| key | default | meaning |
| --- | --- | --- |
| `gsstore=` | 1 | 0: the old texel-by-texel loop |
| `gsstoredma=` | 1 | 0: the rows copied by the CPU's NEON loads (2026-11-16) |
| `gsstoresplit=` | 0 | 1: `; copy C, average A` on the `GS store` line |
| `gsstorechk=` | 0 | 1: each store checked against the old loop (`differ`) |
