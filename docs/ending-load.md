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
picture until the change to room 32, and `ew32_t011`, `ew33_a023` and `ew33_a022` load in the console's order. Vita3K's
times say nothing about the console's.

## What can be done

### First step: a cheaper store

A patch is proposed with #333 (keys in `docs/gs-store-readback.md` once it is applied):

- ask the GPU target first, and read the GS memory model only when the target has no answer (`gsstorefirst=1`);
- average with integer compares (`gsstorevec=1`), the same bytes;
- let the DMA write the heap's buffer, as an opt-in (`gsstoredma=2`), because the console must first show that the
  CPU's caches stay in step with it;
- count every store in the watchdog, so that a slow stretch like this one names itself.

In Vita3K on the route above, 876 stores were checked against the old loop and none differed. The first 30 or so stores
read in 22 ms on average with the patch and 80 ms without it, one run each on a busy Mac.

What to expect on the console is an estimate from instruction counts, not a measurement: the read from 112 ms to
somewhere between 50 and 75, and 40 to 50 ms less on the game thread. That would make a picture 70 to 105 ms instead of 182
in the loading part, and 165 to 200 ms instead of 276 in the event: about 5 or 6 pictures a second there, not 15.

### Second step: the filter on the GPU

The filter only needs the picture's green channel, drawn over the picture in one colour. The GPU can do that from the
3D target with no store, no loop and no load back. That removes the 132 ms wait and most of the thread's extra work,
which leaves about 100 ms of the 276 (an estimate). It was written with #526 and is on by default.

## The filter on the GPU (#526)

`tintgpu=1`, the default, draws the filter with one full-screen draw on the 3D target. `tintgpu=0` is the game's store,
loop and load as before. The code is `host/ovr/screentint.c` (overrides of `func_001e15a0` and `func_00109cd0`),
`tint_prim` in `host/port/cmdbuf.c`, and `tint_cg`, `grey_cg` and `tint_warm` in `host/vita/vitagl.c`.

1. The override steps the filter's alpha and colour (`D_003DACC0`, `D_003DB028`) exactly as the game does, so the
   fade in, the fade out and the end come at the same pictures.
2. It sends the game's own sprite packet without the texture. ALPHA_1's FIX field, which that blend does not read,
   carries a mark (0x53).
3. The recorder turns the marked sprite into a rectangle over the whole pass. Its shader reads the target's own pixel
   and does the GS's integer steps: green to all three channels, times the colour, then the blend by the alpha.

The two programs are built at the start, before the first picture. If one fails to build, or a marked sprite arrives
at another target, the filter goes back to the game's way. The host builds always take the game's way.

### Who reads `D_00F20000`

The new path does not write the grey picture into `D_00F20000`. These are the readers found in the decomp and the
overrides:

| reader | when | what happens now |
| --- | --- | --- |
| `func_00109e20`, the script's fade, through `func_00109cd0` | `ew32.ard` five times, `ew33.ard`, `pc13.ard` | during the filter the GPU makes the grey picture in the Z area, where the game loads it, and the load is left out |
| the same fade, its first picture | the capture `func_00109d98` runs just before it in the same picture | the load stays: it takes what the capture stored |
| the same fade after the filter, with no capture of its own | `ew33.ard`, 60 frames | it reads the filter's last picture: that one always takes the old path, and an end at once makes one store |
| `func_001e0ab0`, the cross-fade (library 204) | not with the filter in the three files | the old path in a picture where it is queued |
| `func_001e0898`, `func_001e08d8`, the frame drawn (libraries 246, 282) | the same | the same |
| `func_001e1838` (ripple), `func_001e1c20` (edge filter) | no caller was found for what starts them | they store the picture themselves |
| `func_001e0d98`, `func_001e10f8` (libraries 296, 297) | | they read `D_003DABD0[1]`, another buffer |
| the menu background | | its own heap blocks (`D_002B677C`, `D_002B6778`) and its own stores |
| the sound code, the overlays, libraries 1280 and 4807 | | they load their own data there before they use it |

`func_00109d98` and library 244 only write the area. `func_001032b0`, `func_00103c48`, `func_0010a120`, `func_0010a248`
and `func_0010a378` write the Z area between the filter and the fade: a picture where one is queued with a fade takes
the old path.

One case is left: a room change that drops the filter's task without its last picture leaves `D_00F20000` older than on
the PS2. No reader was found that would show it.

So stores remain at each fade's own capture and at the filter's last picture. None is made once a picture.

### What Vita3K shows

On `goto=16,31,61` the whole run makes 8 stores of 512 x 384 instead of one for each of the filter's 867 pictures: one
before the event, five for the fades' captures, one for the last picture, and one that only the test build makes. Over
300 frames of the event the counters fall by 300 GS loads and about 85 to 100 MiB loaded. The number of draws stays the
same within 28.

The two paths cannot be compared directly there. In Vita3K the CPU does not see what the GPU drew
(`docs/native-rb.md`), so the old path's picture is black. The new picture was compared instead with the unfiltered
picture of the same frame, taken in a second run, with the GS's formula applied to it. A test build left the filter out
of that one picture. It also set the game's own motion blur (`func_00102da8`, drawn after the filter) to weight 0 in both
runs.

| picture | mean difference (of 255) | largest |
| --- | --- | --- |
| room 31, the filter alone (3300, 4500) | 0.27, 0.28 | 3 |
| room 31, its five fades (3954, 4044, 4238, 4318, 4398) | 0.76 to 0.80 | 50 to 140; 0.2 to 0.35 % of the values 8 or more |
| room 32's 40-frame fade in (alpha 42, 87, 128) | 0.14, 0.13, 0.07 | 3 |

- The fades' figures allow for about 150 of 936 columns that show the pixel to their left. That was the port's fault,
  not the filter's: see "The fade's shifted columns" below.
- In the filter's fade out (4586, alpha 92) the game draws a light haze over the picture. A fit gives the weights of
  alpha 92 within 0.003.
- Room 32's filter was not reached on either route tried, so the test build made the script's three calls itself, with the
  script's values. The alpha was the same as the game's own code gave.
- The 60-frame fade after it was compared at two frames with `tintgpu=1` and `tintgpu=0`: no pixel differs. The stored
  picture it reads is black in Vita3K in both, so this shows that both load the same data, not what the console shows.
- The shader's steps equal the port's GS model in all 67,633,152 cases of colour, alpha and pixel that were tried. The
  old path's blend is 0 or 1 above the GS in 98.6 % of cases and 1 below or 2 above in the rest, and its grey picture
  has 512 x 384 pixels where the new one has the target's own size. On the console the two paths may differ by that much.

## The fade's shifted columns (#534)

In the script's fade (`func_00109e20`) about one column in six showed the pixel to its left. `tgtedge=1`, the default,
corrects it; `tgtedge=0` is the picture as before. The code is `edge_shift` in `host/port/cmdbuf.c`.

**The cause is where the port samples, not the packet.** The fade's packet (`D_002B6490`) draws two sprites over the
whole picture, first the 3D target and then the stored picture, both with the nearest filter:

| | x | u | y | v |
| --- | --- | --- | --- | --- |
| in the packet | 1792 .. 2304 | 0 .. 512 | 1855.5 .. 2239.5 | 0 .. 384 |
| in the 678 x 384 target | 0.5 .. 678.125 | 0 .. 677.625 | 0 .. 384 | 0 .. 384 |

- The GS takes a pixel's texel at the pixel's left edge, in whole sixteenths. Column k has u = k, so it shows column k.
- A GPU samples in the middle of a pixel, so the port moves every vertex half a pixel right and down. The middle of
  column k then has u = k again. That is the edge between the texels k - 1 and k, and the rounding of the GPU's
  interpolation picks one of them.
- In y the packet is half a pixel up, so the middle of a row falls in the middle of a texel. No row is shifted.

**What was measured** (room 31's five fades, `goto=16,31,61`, Vita3K; 654 of the target's 678 columns can be compared):

| s of the fade's sprites | columns that show their left neighbour | mean difference from the formula (of 255) | largest | values off by 8 or more |
| --- | --- | --- | --- | --- |
| as before (`tgtedge=0`) | 104 or 105 | 0.97 to 1.35 | 136 to 194 | 1.4 to 3.4 % |
| 1/64 texel to the left (a test build) | 654 | 3.4 to 5.9 | 136 to 200 | 9 to 23 % |
| 1/64 texel to the right (a test build) | 0 | 0.48 to 0.54 | 3 or 4 | none |
| half a texel to the right (`tgtedge=1`) | 0 | 0.48 to 0.54 | 3 or 4 | none |

- A 64th of a texel decides every column, so every column was sampled on the edge.
- No column ever showed its right neighbour. 104 columns were shifted in all five fades. The display spreads the 678
  columns over 960, so they are the "about 150 of 936 columns" that #526 counted.
- Which columns shift depends on how a GPU rounds, and that was not reproduced. In exact arithmetic every column lies on
  the edge. Of the orders of 32-bit float steps tried, the best agrees with the picture in 580 of 654 columns, and
  no shift at all would agree in 550. It gives 54 shifted ones, 42 of them among those found. The Vita's GPU may pick
  other columns than Vita3K's.
- The same packet through the port's GS model (`host/null/gsmem.c`) at the PS2's size shows column k at column k, in all
  508 columns compared and at every weight tried. So the PS2 shows no shifted columns.

**The rule.** The recorder moves the sprite's s half a texel on, to the middle of the texel the GS takes. It does so only
for a sprite that

- samples a render target with UV, the nearest filter and no region on u,
- copies it a pixel a pixel (u - x is the same at both ends, within 1/32), and
- has its samples on the edge between two texels (within 1/32).

A sprite off the edge, a scaled one, a filtered one and every other texture keep their s.

**Other routes** (Vita3K, `tgtedge=0` against `tgtedge=1`, one build):

| | pictures | pixels that differ |
| --- | --- | --- |
| tt, di3scene, dcscene, outside their fades | 8 each | none |
| dj | 7 (an eighth, at 2900, is black on both sides) | none |
| the menus | 3 | none |
| tt's own script fade (3430 to 3470) | 5 | in 277 to 299 of 960 columns, by 7 to 70 at most |
| room 31's fades at 3954 and 4238 in the 4:3 view (`wide=0`) | 2 | in 207 of 960 columns |

- Of the sprites on these routes that sample a target, the rule moved the script's fade alone. The menus, dj and di3scene
  had none to move. The frame copy, the menu's picture, the blur and the shadows are filtered.
- In tt's and dcscene's fades the stored picture is a CPU upload and no target, so only the first sprite moves.
- In the 4:3 view the shifted pixels were a wedge at the lower left: 0.7 % of the values were off by 8 or more. With the
  rule none are, and the largest difference is 3 or 4, as in the wide view.
- The pictures of the measured table leave the motion blur out, because it hides the formula. With the blur (the shipped
  settings) the five fades differ in 489 to 538 of 960 columns between `tgtedge=0` and `1`. The blur draws the picture
  before into the next one, which would spread a change to more columns; that was not measured on its own.
- Two runs of one build and one setting can differ at 4044 and 4318 by 1 or 2. One run of four with `tgtedge=1` had dark
  patches in the shape of polygons at 4044. The other three had none (one of them with `natvbjoin=0`), nor had the
  three with `tgtedge=0`. The draw counts of the run with patches are those of the two clean runs with its settings, and
  the rule moves only the s of a full-screen sprite. The patches look like Vita3K's vertex fault (#453), but that was not
  proved here. Repeat a run before you judge this frame.

## The console run that is owed

With the patch of the first step, the route above and the same pad script. All four need `tintgpu=0` since #526, because
the filter makes no store a picture without it:

1. `gsstoresplit=1 gsstorechk=1`: the `GS store` lines give copying and averaging apart, and `differ` must stay 0.
2. No extra keys: pictures a second and the `gs stores from targets` line through room 31.
3. `gsstorefirst=0 gsstorevec=0`: the same without the changes.
4. `gsstoredma=2 gsstorechk=1`: `by the CPU` should fall to 0 or 1 a store, and `differ` must stay 0. If it does not, the
   caches are not kept in step and 2 must not become the default.

For the filter on the GPU, the same route and pad script, one run each:

1. No extra keys: pictures a second through room 31, and the watchdog's `tintgpu=` line.
2. `tintgpu=0`: the same with the game's way. The estimate is 276 ms a picture here and about 100 ms without it.

The fade's columns (#534) were run on the console on 2026-12-28 with 0.8.324, room 16:31, two pictures inside the fades
each: with the rule on (19 and 38 sprites moved in two windows) no column repeats its left neighbour; with `tgtedge=0` 3
and 0 do. The ~100 shifted columns of Vita3K did not show on the Vita's GPU. The two runs caught other moments of the
fades, so their pictures cannot be compared pixel by pixel.
