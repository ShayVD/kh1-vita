# Destiny Islands' slow stretch (frames 4,500-5,000 of `distart=1`)

2026-11-15, branch `feat/di-slow-stretch`, VPK 0.7.41. The question: why the `distart=1 frames=12000` route reads
22-24 pictures/s on the Vita around frames 4,500-5,000 while the rest of the run holds the 30 cap.

## The answer

**It is the room's load, not a steady cost.** The 22-24 is the mean of a 500-frame range that holds three bad
2 s windows; outside them the route is at the cap on both sides. The three windows are there in all 14 Vita logs
that reach them (0.5.0 to 0.6.83), start at the frame the jump asks for the island's room (frame 4,894), and end
when the first pictures of the island have been drawn:

| window (2 s each) | frames (0.6.0 base-1) | pictures/s | what it is |
| --- | --- | --- | --- |
| before | 4,731-4,851 | 29.9 | the Dive's last room, at the cap (1.2 s of the 2 s is vblank wait) |
| A | 4,851-4,903 | 12-14 | the room change: 4 files read (2,916 KiB), the room's data set up |
| B | 4,903-4,966 | 15 | 10 more files read (2,684 KiB): the event, the three characters' models and motions, the weapon |
| C | 4,966-5,063 | 19-25 | the island's first ~95 frames: textures made, caches filled |
| after | 5,063-5,185 | 30-31 | the cap, from here to frame 12,000 |

So about 6 s in which 96-105 pictures are shown where the cap would show 180 (by run, A to C). Nothing in it repeats: the windows
after it draw the same view at 30 with 0.6 s of every 2 s spent waiting for the vblank.

A fourth bad window exists only in a build's first run (below, "Not part of it").

## The breakdown

Means over the 12 runs whose windows line up with the load (`0.6.0-di-base-1..3`, `0.6.0-di-pendlazy0-1..2`,
`0.6.0-di-pendskip0-1..2`, `0.6.61-di-def-1`, `0.6.83-di-off-1`, `main-0.5.0-di`, `pr93-di-on`, `pr93-di-off`; logs in
the main checkout's `build/hw/<run>/kh1.log`), ms of a 2 s window. The thread times are the `threads:` line's run
clocks; the game thread's rows are the `split:` line's; "blocked, not named" is the window less the game thread's
run clock, its vblank wait and its wait for the GS worker, which is 70-110 ms in a window with no load (other
threads on its core).

| ms of a 2 s window | before | A | B | C | after |
| --- | --- | --- | --- | --- | --- |
| pictures/s | 29.4 | 13.4 | 15.0 | 22.3 | 30.6 |
| game frames advanced (120 = full speed) | 118 | 55 | 71 | 96 | 121 |
| disc reads (sectors) | 0 | 4 (1,458) | 10 (1,342) | 0 | 0 |
| **game thread**, run clock | 711 | 943 | 780 | 1,177 | 1,317 |
| game: vblank wait | 1,175 | 294 | 433 | 27 | 379 |
| game: waiting for the GS worker | 51 | 182 | 325 | 869 | 195 |
| game: DMA walks | 282 | 155 | 340 | 509 | 617 |
| game: "the rest" (its own code, and the disc reads) | 494 | **1,369** | **902** | 596 | 811 |
| game: blocked, not named (the disc reads, estimated) | 68 | **584** | **465** | ~0 | 113 |
| game: large uploads (in "the rest") | 13 | 176 | 276 | 49 | 11 |
| **GS worker**, run clock | 671 | 389 | 938 | 858 | 632 |
| **GPU thread**, run clock | 1,124 | 736 | 264 | 1,279 | 1,225 |
| GPU thread: the submit | 564 | 394 | 276 | 1,338 | 1,153 |
| of it, waiting for the GPU | 42 | 158 | 153 | 476 | 465 |
| of it, texture uploads (`tex upload`) | 0 | 0 | 0 | 205 | 2 |
| of it, CLUT readbacks (`pal readback`) | 46 | 28 | 153 | 47 | 31 |
| slowest frame (vblank to vblank, the wait left out) | 53 | 428 | 306 | 387 | 32 |

(The submit and its wait for the GPU fall from 0.6.0 to 0.6.76 in the windows at the cap; the means mix both.)

Reading it:

- **A and B are the game thread's.** The GPU thread and the GS worker are mostly idle (264-938 ms of 2,000). The
  game thread spends 1,369 and 902 ms in "the rest", against 494 before. Of that, an estimated **~515 + ~400 ms is
  the thread blocked in the disc reads** (the "not named" row less its 68 ms floor), and the remaining
  ~850 + ~500 ms is code running: the port's large uploads (176 + 276 ms, the `large uploads:` line; 13 ms in a window with no
  load: the new room's textures stored into GS memory, and kept ones compared whole), the loader's decompression (`func_00120040`, src/io/discfile.nostrict.c,
  a byte-at-a-time copy; most of the 14 files are compressed), and the game's own room change. The last two are
  not split here (see "Still unmeasured").
- **One frame in A takes 421-429 ms** in nine of the twelve runs (443 and 451 in two, 421 in the twelfth: 420.7 to
  451.2 in all). A holds the read of `dh00_03.bin` (816 sectors, 1,632 KiB, decompressed to 2,565 KiB) and of
  `dh00_03.img` (415 sectors); which frame it is the logs do not say.
- **C is the GPU thread's**, with the game waiting 869 ms for the GS worker behind it: the island's first pictures
  upload 59 textures (205 ms; 2.5 MiB converted in `0.6.83-di-def-1`), wait 476 ms for the GPU, and fill natvb /
  natgrid / natjc's entries. From the next window the same view is at the cap.
- The `gametime` count (docs/game-time.md) drops the vblanks over its cap of 5 in these windows: 33-42 in A and
  24-30 in B in the four default runs of 0.6.61 and later (frames of 100-430 ms; 90 in `0.6.61-di-def-1` with the
  window before). Of game-time.md's "239 vblanks dropped in a run" (`0.6.61-di-gt2-1`, the count on from the
  start) 101 are this load, 75 the route's first load (frames 3,040-3,290, the Dive's start: 33 reads, 3,906
  sectors) and 63 at four other places.

### The disc reads: one sector a call

`PlatCdRead` (host/null/plat_null.c) reads on the calling thread through vita-port-kit's `vpk_disc_read`, and the
port opens the image with no windows, so every sector is its own `sceIoLseek` and its own 2,048-byte `sceIoRead`.
The load's 14 reads are 2,800 sectors: **5,600 file-system calls** for 5.5 MiB, about 0.3 ms a sector if the estimate
above is right (6 MiB/s; the memory card reads several times faster in large requests). The Dive's start is 3,906
sectors, the boot 657.

This is what the PR changes (below). The old logs have no line for the time; 0.7.41's `disc:` line measured it
("On the Vita" below).

### Not part of it: a build's first run

`0.6.83-di-def-1` has a fourth bad window just before A (frames 4,812-4,869, 13.0 pictures/s): the GPU thread's
`programs` op takes **1,275 ms** (12 ms in the window before) and the log has five `Shader Compiler` lines there.
That is SceShaccCg compiling fragment programs the build's shader cache does not hold yet: the first run after
installing a build compiles (14 compiler lines in `0.6.83-di-def-1` and `0.6.83-tt-def-1`, 0 in `0.6.83-tt-def-2`,
`pr93-di-on` and every 0.6.0 run), and a run with a switch off compiles the one variant the default run never used
(`0.6.83-di-off-1`: 319 ms; `pr93-di-off`: 241 + 81 ms). About 250 ms a program, on the GPU thread, with the game
waiting for the GS worker behind it (1,476 ms of that window). Not fixed here; a build could compile its known
variants at the start.

## What changed (0.7.41)

- **`cdbulk=1`** (the default; `cdbulk=0` is the code before; host: `KH1_HOST_CDBULK`): `kh1_cd_image_read`
  (host/port/cd_image.c) reads a whole request with one seek and one read when the image holds 2,048-byte sectors,
  and a raw image (2,352 / 2,448) through a buffer of 64 sectors. A request that reaches past the image's end, or
  one the file system refuses, goes the kit's way as before. The load's 5,600 calls become 28. The vendored kit is
  not edited (docs/vita-port-kit.md); the movie player's second reader keeps its windows.
- **`cdbulk=2`**: the check mode. Every whole read is read again by sector and compared; the `disc:` line counts the
  compared and the differing.
- **The `disc:` line** (always on; two clock reads a request): in every log window that had disc reads, the reads,
  sectors, milliseconds inside the file system's calls, the calls, and KiB/s.
- **`loadprof=LO-HI`** (opt-in): a line for every game frame in the range with the microseconds since the frame
  before and, of them, the vblank wait, the GS worker wait, the DMA walks and the disc reads, and the GPU thread's
  submit over the same time. It reads counters the window lines already keep. For the load:
  `loadprof=4840-5110` (271 lines).
- `tests/host/cdbulk_test.c` (in `tests/port_selftest.sh`): 156 checks, an .iso and a raw mode 1 image with a
  pregap: the same bytes and answers as the kit's read for 15 requests each (single sectors, chunk boundaries, the
  image's last sectors, past its end), the calls made, the check mode.

It does not touch the code in A and B, or window C.

## Checks

- **Unit** (`cdbulk_test`, natively and as the selftest builds it, `gcc -m32` in the host container): 156 checks, 0
  failed. A copy of cd_image.c with the offsets broken fails 30 of them.
- **The real disc image, 32-bit host** (a scratch program over cd_image.c, `cdbulk=2`): the load's 14 requests and
  four past 2 GiB (to the image's last sectors): 18 whole reads compared, 0 differed; the request past the end
  answers 0 as before.
- **Vita3K, 0.7.41** (`renderer=native fps=1 wide=1 skipscenes=0 distart=1 frames=9000`; logs in this worktree's
  `build/dss/v3k/0.7.41-cdbulk{1,2,0}`): all three reach frame 9,000 with 0 bad DMA sends and the same 26 reads of
  2,260 sectors. `cdbulk=1`: 29 file-system reads; `cdbulk=0`: 4,174; `cdbulk=2`: 27 compared, 0 differed, 0
  refused. Vita3K's own times mean nothing for the console (24 ms against 77 ms for all of them).
- **Vita3K does not run the jump**: it has no `di_start.sav` (the console keeps it in `ux0:data/kh1`; no VPK packs
  it), so `distart=1` plays the long route from the title there, and those 9,000 frames are the title and the
  Dive's first rooms. The island's load was not reproduced off the console, and not on the host either: a host
  run of the jump takes hours under qemu in the shared VM and would give the same reads, not the Vita's times.
- `loadprof` printed its lines in Vita3K (0.7.40, `loadprof=4840-5110`: 270 lines).

## On the Vita (0.7.41, 2026-11-15)

One run each way, `renderer=native fps=1 wide=1 skipscenes=0 distart=1 frames=5400 loadprof=4840-5110`, the second
with `cdbulk=0`: `0.7.41-di-load-on-2` and `0.7.41-di-load-off-2` in the main checkout's `build/hw/`. Both reach
frame 5,400 with 0 bad DMA sends, the same 63 reads of 7,682 sectors, 0 whole reads refused.

| | by sector (`cdbulk=0`) | whole reads (`cdbulk=1`) |
| --- | --- | --- |
| disc time, the island's 14 reads (2,800 sectors) | **1,345 ms** | **489 ms** |
| disc time, the whole run (63 reads) | 4,819 ms | 1,932 ms |
| frames 4,841-5,110, wall time (270 game frames; 4,500 ms at full speed) | **6,468 ms** | **5,830 ms** |
| of it, from the first read to the last (frames 4,880-4,982 / 4,877-4,974) | 3,177 ms | 2,502 ms |
| pictures shown in frames 4,841-5,110 | 111 | 112 |
| log windows under 28 pictures/s | 13.0, 15.0, 20.5 | 26.9, 16.0, 15.0 |
| the read of `dh00_03.bin` (816 sectors), its frame | 357 ms of a 435 ms frame | 115 ms of 181 |

- **The fix is worth 0.86 s of disc time and 0.64 s of the load** (one run each; the old runs repeat to a window).
  The by-sector time is more than the 0.9 s estimated above: 0.48 ms a sector here, 0.17 whole (4 MiB/s against 11).
- **The load is still ~1.3 s longer than its frames**: 5.8 s for 270 frames. What is left, from `loadprof`
  (whole reads; ms over frames 4,841-5,110): vblank wait 1,251, waiting for the GS worker 1,364, DMA walks 823,
  disc 489, the game's code 1,903.
- **The 422 ms frame is not a read.** It is the frame of the jump itself (4,889 in one run, 4,894 in the other, the
  `Destiny Islands start` line 1-3 frames later): 441 / 423 ms with no disc time and no wait in it, so code on
  the game thread. Whether it is the debug jump's own work (it puts a save image back) or the game's room change
  is not known; a door walked through in play may not have it.
- **The other long frames are waits for the GS worker**: 267-312 ms at frames ~4,910, ~4,995 and ~5,000 in both
  runs (two of them just before the island's first picture), with nothing else in them.
- The same switch at the boot and in the title's loop, from two earlier runs that never left the title (the config
  went to the runner as one shell word, my mistake; `0.7.41-di-load-on` / `-off`): boot 543 against 1,266 ms, a
  625-sector group 111-115 against 293-298 ms three times each.
- The console afterwards: the owner's files back, `config.txt` 147 bytes; it holds app 0.7.41.

## The Vita batch as first prepared (only the pair above was run)

VPKs in this worktree's `build/VPK/`: `KH-Vita-0.7.41.vpk` (this branch) and `KH-Vita-0.7.42.vpk` (the same tree
built with `KH1_FNPROF=1`, for run 6 only). Each run is `renderer=native fps=1 wide=1 skipscenes=0 distart=1` plus:

| run | VPK | config | what it answers |
| --- | --- | --- | --- |
| 1, 2 | 0.7.41 | `frames=12000 loadprof=4840-5110` | the load with whole reads: the `disc:` lines' ms, windows A-C, the frame times |
| 3, 4 | 0.7.41 | `frames=12000 loadprof=4840-5110 cdbulk=0` | the same with a call a sector: the measured disc time behind the estimate above |
| 5 | 0.7.41 | `frames=5400 cdbulk=2` | the check mode on the console's file system: compared / differed / refused |
| 6 | 0.7.42 | `frames=5400 fnprof=1 fnprofstart=4860 fnprofend=4970` | the game thread's code in A and B, ranked (`tools/vita/fnprof.py`); its times are not comparable (instrumented) |

Six runs, about 7 minutes each (the runner's first poll is at 360 s): 45 minutes with the two uploads. Run 6 first,
so the console ends on 0.7.41. Pass: every run reaches its `frames=`, 0 bad DMA sends, run 5 says 0 differed and 0
refused. Read: A-to-C pictures shown (96-105 before), the `disc:` lines' ms and KiB/s on against off, the longest
`loadprof` frames and their disc share, the dropped vblanks in the `gametime` line.

## Still unmeasured

- **The game thread's code in the load** (1.9 s over the 270 frames, the 420-440 ms frame in it): not ranked. The
  `KH1_FNPROF=1` build (0.7.42) is made and was not run.
- **The waits for the GS worker** (1.36 s, three frames of ~300 ms): what the worker does in them is not named.
- **The check mode on the console** (`cdbulk=2`) was not run; Vita3K and the host compare equal.
- **What the player sees.** Whether the screen is black through the reads was not checked.
- One run each way: the 0.64 s is not a mean.

## Reads on a thread of their own (`cdasync=`, 2026-11-16, VPK 0.0.159)

Item 1 below, built. The 0.0.158 run shows why it matters outside the debug jump too. Through the Destiny Islands room
change (frames ~1,000-1,860 from the title) the game reached only 72-110 of a window's 120 frames. Those windows read
0.15-0.54 s from the disc, and their slowest frames were 160-493 ms.

- **host/null/plat_null.c** (Vita only; the host reads at once, so its runs stay the same frame for frame):
  - `PlatCdRead` hands the read to a thread `kh1_cd_read` (core 3, which it shares with the sound and the log; it
    sleeps in the file system) and answers 1. It answers 0 while a read is still going, as libcdvd refuses a read
    while busy; the loader then waits and asks again.
  - `PlatCdSync(1)` answers busy until the read is done, and `PlatCdSync(0)` waits for it.
  - `PlatCdDiskReady` answers SCECdNotReady while a read is going.
  - `PlatCdGetError` answers 1 when a read went past the image's end.
  - The game's loaders already poll (`while (PlatCdSync(1)) wait;` in src/io/discfile.c and src/io/cdqueue.c), so the
    game threads go on while the sectors arrive, as on the PS2, where the drive read by DMA.
- **host/port/cd_image.c**: one lock (a kernel mutex) around the image's reads and searches. A search on the game thread
  can now meet a read on the read thread. The movie player keeps its own handle and takes no lock.
- **Log**: after the `disc:` line, `cdasync=1: N reads on the read thread (the game thread went on), N polls while one
  was going, N reads asked while busy`. The `disc:` line's ms are now the read thread's, not the game thread's.
- **Config** `cdasync=0` reads on the calling thread, as before.

**0.0.159 on the Vita: the read thread was never made.** Every `cdasync=1` line read `0 reads on the read thread`.
The thread's priority was given as `0x10000100 + 0x40`, but the 0x10000100 base is the default user priority (160) and
the number added is relative to it (the sound's is -4: priority 0x9c). So it asked for 224, outside the user range of
64-191, and the reads stayed on the game thread as before: the fallback, no harm. 0.0.160 asks for -8 (152), falls
back to any core if core 3 is refused, and the line now ends `read thread ok` or `read thread NOT made (code)`.

Expected: pictures keep coming through a read. The load is not shorter: each read ends at the loader's next turn, a
frame later at the most. On the Vita, read the room change's windows (frames reached of 120, pictures shown, slowest
frame) with `cdasync=1` against `cdasync=0`, and watch for anything drawn from a file before it arrived (none
expected: the buffer is the game's only once `PlatCdSync` says done, as on the PS2).

## A room change's wait, in three parts (2026-12-29, #533, #547)

The windows above are 0.7.41's and older. The reads, the kept copies and the textures have changed since, and a room
change is now felt as the game standing still for the GS worker, usually one to three times, mostly for 0.6 s or less
each. The numbers are from 88 logs of the console, 0.8.322 to v0.4.6: `runtime/hw-0.8.322-free`, `-0.8.324`, `-0.8.325`,
`-0.8.326` and `-0.4.6`. The `old-*` and `rel-*` runs in the first of them are older builds, the `v3k` folders are Vita3K's:
all left out. A window is 2 s, and its lines follow the `watchdog` line that ends it. In the 42 logs without screenshots,
121 windows within 480 frames of a room change (72 of them) have a frame of 300 ms or more: 112 of those frames took
600 ms or less, the longest 970 ms.

| Traverse Town, 0.8.324 | A: the load | B: the first picture | C: the next picture |
| --- | --- | --- | --- |
| window to frame | 3,822 | 3,900 | 4,013 |
| the game waited for the GS worker | 558 ms | 466 ms | 495 ms |
| slowest frame | **545 ms** | **428 ms** | **340 ms** |
| the GS worker's large loads (`w_load_big`) | 325 ms (62) | 7 ms (38) | 18 ms (57) |
| textures it decoded | 0 | 57 (2,537 K texels) | 5 (120 K texels) |
| it waited for the GPU thread | 1 ms | 0 ms | 543 ms |
| the GPU thread's texture uploads | none | 201 ms (32) | 77 ms (31) |
| its tile textures | none | 102 ms | 104 ms |

- **A: the new room's textures are sent, and nothing is drawn from them yet.** Each large upload gets a table of its
  pixels' addresses, with a division a pixel (two for one bound to its source) on a CPU that has no divide instruction:
  18 uploads and 2.2 M pixels in the 2 s window of the room change, counted on Vita3K
  ([gs-worker-ops.md](gs-worker-ops.md), "A new table, a block at a time"). In 103 windows of 75 of the logs
  (`w_load_big` 150 ms or more, no texture decoded, a frame of 300 ms or more, after frame 2,000) the game waited 516 ms
  and the slowest frame was 405 ms (medians); the longest of those frames was 606 ms. Destiny Islands (world 1 room 3) on
  0.8.324 waited 603 ms, its slowest frame was 580 ms. #547 takes the divisions out (`atrows=1`); what that is worth on
  the console is not measured yet.
- **B: the first picture makes all of the room's textures at once.** Decoding takes 130 ns a texel (summed over the 1,819
  windows that decoded any), so about 330 ms for these 57. (One window's own sample says little: 74 ms in this one, 73 to
  677 ms in five other runs of this step.) Their alpha sets took 57 ms, renderer B's textures 28 ms. The texture cache
  had dropped none of the 57 before, so a larger one would not help.
- **C: the GS worker waits for the GPU thread**, and the game for the GS worker, while the GPU thread stores B's textures
  and makes tile textures. 94 ms of that window went into putting texels into the swizzled order (`texswz=1`; part of a
  texture's store, not a row of its own).
- B and C often fall into one window. The 257 windows with 1,000 K texels or more decoded and 300 ms or more waited have
  these medians: waited 615 ms, slowest frame 406 ms, 31 textures, uploads 153 ms, tile textures 83 ms, swizzling 87 ms.
- **v0.4.6 in play** (two console logs, one of them not among the 88; neither goes to Destiny Islands): loading a save in
  Wonderland (world 4 room 3) waited 734 and 742 ms, slowest frame 582 and 573 ms. After each of the six room changes that
  followed (Wonderland, Deep Jungle), the first window with a frame of 300 ms or more waited 467 to 657 ms, slowest frame
  351 to 592 ms.

B and C stay with #533. The worker times one op in 8, so a single window's op times are rough.

## What could follow (not done)

1. **Reads on a thread of their own** (0.49 s of the game thread is still blocked in them): the game's loader
   already polls (`while (PlatCdSync(1)) func_0010c150();`, src/io/discfile.c), so `PlatCdRead` can start the read
   and return, with `PlatCdSync(1)` busy until it is done. The pictures keep coming during a read; the load is not
   shorter for it (each read ends at the loader's next turn, a frame later at the most).
2. **The decompression as a native override**, if a function profile ranks `func_00120040` high: it copies a byte at a time
   backwards; runs of literals and of matches further than their length away can go by blocks.
3. **Window C** (split further in the section above; now #533): uploading a room's textures as its files arrive (in B,
   where the GPU thread is idle 1.7 s of 2) instead of at their first draw, and the same for natvb's entries. Larger;
   needs C measured on its own first.
4. **The first run's shader compiles** (above): compile a build's known fragment programs at the start.
