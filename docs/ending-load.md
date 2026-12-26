# The ending's 40 seconds at 3-5 pictures a second (#333)

In the ending, after a skipped event, the 0.8.282 console run showed 3 to 5 pictures a second for about 36 seconds.
The log put the time in "the rest (the game's code)". This page says what the time is, whether the port still has it,
and what can be done.

**The time is the game's sepia filter.** `func_001e15a0` (`decomp/src/screen/screen.c`) copies the whole picture into
main memory once a picture, makes it grey on the CPU and sends it back. On the console the copy alone holds the
game thread for 115 to 132 ms a picture. The thread is mostly waiting, not busy.

## What the game does

While a tint is on, `func_001e15a0` runs once a picture:

1. `func_001e1480` stores the displayed picture, 512 x 384 in 24-bit colour, from GS block 0x1A00 into `D_00F20000`
   (`PlatGsExecStoreImage`).
2. A loop over the 196,608 pixels copies green into red and blue.
3. `func_001e14e0` loads the result back in two halves (GS blocks 0xE00 and 0x1400).
4. `func_001e05a8` draws it over the picture in the tint's colour.

A PS2 does this cheaply. On the Vita the picture is in a GPU target, so step 1 has to finish all the GPU's work and
read the target back (`docs/gs-store-readback.md`).

Events turn the tint on with three script calls: library 215 sets the colour (`func_001e16b0`), 216 fades it in
(`func_001e1748`), 217 fades it out (`func_001e17e0`). A scan of the disc's 239 `.ard` files finds it in three:

| file | colour | fade in | where |
| --- | --- | --- | --- |
| `ew32.ard` | 120, 100, 72 | at once | End of the World, what room 31 loads: this slow part |
| `ew33.ard` | 80, 80, 80 | 40 frames | End of the World, room 32 |
| `pc13.ard` (twice) | 128, 128, 128 | 1 frame | not looked at |

So room 31's own event starts the slow part. The skipped event before it only comes first.

## The numbers (console, 0.8.282)

From the watchdog lines of `endgame-20261124/kh1.log`, per picture shown. The windows are about 2 s each.

| | frames 80,771-80,936 (loading) | frames 80,936-81,486 (the event) |
| --- | --- | --- |
| pictures | 33 in 6.0 s | 109 in 30.1 s |
| a picture | 182 ms | 276 ms |
| the game thread waiting in the store | 115 ms | 132 ms |
| the game thread waiting for the GS worker | 2 ms | 42 ms |
| the game thread's own CPU time | 65 ms | 81 ms |
| the rest (other threads on its core) | 1 ms | 21 ms |

How it was tied to the filter:

- `GS store 512 x 384 at (0, 0) of bp 1a00` lines start right after `the event's skip run is over`, one a picture, each
  about 118 ms, of which about 112 ms is the read. The log prints only a session's first 32 stores, so the lines stop
  after some 20 pictures while the stores go on.
- `gpu thread: ... the GS worker waited N ms for it (k waits)`: k matches the pictures shown (within 1 or 2) in every slow window, and
  no other window of that log has as many waits. The line's name is wrong here: the one waiting is the game thread, inside the store.
- `walk senders` lists `func_001e05a8` once a picture in the slow windows, and `large uploads` grows by 576 KiB a
  picture, the size of the picture loaded back.

The game's 5 vblanks a picture and the many script steps are the port's catching up (`gametime=`), a result of the slow
pictures and not their cause.

## Why the store is slow

1. **The DMA copy has never run on the console.** `gsstoredma=1` (#140) should move the target's rows with the DMA
   controller. `gsst_dmac` (`host/vita/vitagl.c`) refuses a destination at or above 0x81000000, and the buffer comes
   from the heap, which is always above it. Every 512 x 384 store line in the console logs we have says
   `4 blocks, 4 by the CPU`.
2. **The averaging uses scalar compares.** GCC builds `vcgtq_f32` as four scalar compares, each with a move of the flags
   (unless `-funsafe-math-optimizations` is on). `kh1_gsst_row` has two of them a pixel. How much of the 112 ms is
   averaging and how much is copying has not been measured: no console log has `gsstoresplit=1`.
3. **The same pixels are first read from the GS memory model.** `PlatGsExecStoreImage` (`host/null/gsimage.c`) calls
   `kh1_gsmem_read_pixel` 196,608 times on the game thread, and then the GPU target's pixels overwrite every byte. From
   the disassembly this is an estimated 40 to 50 ms of the thread's 65 ms.

## Does develop still have it?

Yes. The code is the same, and develop 31422e07 shows it in Vita3K. No save near the end is needed:

    goto=16,31,61 skipscenes=1 scenelog=1

with a pad script that loads any save and then does nothing. Room 31 starts its event by itself, the stores run once a
picture until the change to room 32, and the same event files load as on the console. Vita3K's times say nothing about the console's.
