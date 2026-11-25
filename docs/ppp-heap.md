# The effects' heap ran out (0.0.212, Second District, 2026-11-23)

## The crash

`psp2core-1795482911-0x0000343941-eboot.bin` shows a data abort in the game thread (`KHDC00001`) at frame ~11,100. It
came at the Heartless wave before the Guard Armor. 0.0.212's code offset is 0x54000, the `w_block` anchor:
- `pc` `0x810fba90` is `func_00182588`, `src/ppp/pppsys.nostrict.c:478`: `str r3, [r0, #12]` with `r0` = 0.
- `lr` is in the same function, right after its call to `func_0017f958`.
- The caller is `func_0018dd08` (`src/ppp/kebornrnd.nostrict.c:412`, a Heartless birth effect).

`func_0017f958` is `func_00183a48`, the effects' heap allocator. It returns 0 when no free block is large enough, and
`func_00182588` writes through the result unchecked. That is the game's own code; on the PS2 the heap presumably never
fills. The heap is 512 KiB at `D_00595E40`, with its manager at `D_00615E40` (`func_00183a00` init, `func_00183b20`
free). The manager's +0xC counts the bytes in use.

Nothing in the port's own changes of that day touches the effects. `rbstale` is GPU-side. The merge's PPP changes are
logging (`pppstep.c`) and a host-only stack poison (`ppp.c`), and the decomp submodule's game code is the same. The
same fight ran without a crash earlier the same day.

## What 0.0.213 measures

A `ppp heap:` line per window gives:
- the KiB in use and the most so far;
- the blocks used and free;
- the largest free block and its lowest so far.

A steady climb means a leak: effects or instances that the port's paths (`pppffwd` fast-forward, skip runs) leave
allocated. A spike only in the fight means a peak beyond 512 KiB, or fragmentation (a small largest free block).

## 0.0.213 on the Vita: fragmentation, not a leak (2026-11-23)

There was no crash in 134 windows (Traverse Town, the Second District with the Heartless and the Guard Armor). Use
stays flat: 80-150 KiB of 512 in the Second District, 220 at the most, with no climb over the run. The largest free
block shrinks, though: 511 KiB at the start, ~350 in the first Second District windows, then 80-300, and **30 KiB at
the least**, with 36-103 free blocks. With the heap cut up like this, a request larger than the largest free piece
fails although over 300 KiB are free. That is 0.0.212's crash.

## pppheap (config `pppheap=`, host `KH1_HOST_PPPHEAP`, KiB; 1024 the default)

`func_00182058` sets the heap up in a 1 MiB buffer of the image (`kh1_ppp_heap_big`, bss), not the game's 512 KiB
at `D_00595E40`. It is in the image because DMA chains may point into the heap, and the walk takes only the image's
addresses. `pppheap=512` puts back the game's buffer. The `ppp heap:` line prints the heap's size.

Host island route: 1024 against 512, **0 of 140 digests differ**; 512 against the build before, 0 differ; no bad DMA
send. Selftest PASS.

## 0.0.214 on the Vita (2026-11-24): no crash

Traverse Town through the Heartless wave and the Guard Armor, 102 windows. With the 1 MiB heap, use peaks at 239 KiB,
and the largest free block never falls below **134 KiB** (it was 30 of 512). There was no crash and no new psp2core.
