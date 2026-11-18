# "Traverse Town room 10": the Gummi flight's DMA walks (#183)

2026-11-18. Evidence: the owner's play of build 0.0.170 on the Vita (`runtime/hw-pull-20261118T1415/kh1.log`, not in
git; config `renderer=native skipscenes=1`). Existing log lines only. All figures are ms of a 2 s watchdog window
unless a line says otherwise. Most of the timers sample 1 send or run in 8 and multiply by 8, so a window's parts
can add up to more than 2,003 ms. Treat each share as an estimate.

## The room and the view: not the shop, but the Gummi flight

The log has two `room change` lines for world 3 room 10. Room 10 is the Accessory Shop (map `tw00_07`,
`docs/shop-black-157.md`):

| frames | what the log shows | pictures a window |
| --- | --- | --- |
| 3,556-4,229 | the shop (first visit, before #182's copy failure at frame ~12,155) | 58-60 (the cap) |
| 13,730-14,270 | the shop again (second visit) | 25-55 |
| 14,270 | `wm.x loaded` and `wm.x entry (2, ...)`: the shop's save point's Gummi Ship option, which opens the world map | |
| 14,428-14,905 | the world map (Select World): C0 runs only, no C3 | 54-60 (the cap) |
| 15,020 | a load | |
| 15,129-18,240 | **the Gummi flight**: C3 (P103, the flight's unclipped program) from ~9,000 to ~26,000 runs a window | 17-49 |

The world map and the flight do not set a new room, so the room stays at "world 3 room 10" until the log ends.
The issue's stretch (frames ~15,600-18,240, 8.5-16 pictures/s) is therefore the Gummi Ship's flight from Traverse
Town. It is not the Accessory Shop. The shop itself ran at the cap on both visits (first visit: walks 466 ms, 6,900
3D draws, ~115 a picture).

## What #182 already explains, and what it does not

From frame ~12,155 the GS worker runs the GPU frame itself (`pipes: the frame's copy failed`, docs/gs-frame-op.md).
In the flight that frame op (`8132ab4d`) still takes 763 ms of the GS worker (median over 24 windows). The game,
though, never waits for the worker here:

| median of the flight's 24 windows (frames 15,600-18,240) | ms |
| --- | --- |
| game thread busy | **1,955** (98 % of its core: the limit) |
| `split:` the DMA walks | 1,930 (2,014-2,305 in 12 of the windows: the 1-in-8 sample's overshoot) |
| `split:` waiting for the GS worker | **0** |
| GS worker busy | 1,282 (763 of it the GPU frame, #182's fallback) |
| GPU thread busy | 847 (recording 600) |
| `gametime`: vblanks given to the game | 119 of ~120 (5 a hook; the game keeps its speed and the pictures drop) |

So #182's fix (`snapchunk=1`) does not raise this stretch's rate. It frees ~700 ms of the GS worker and puts the
recorder's hook back on the GPU thread, which will then be busy for about 847 + ~700 ≈ 1,550 ms (an estimate, not
measured). The walks are the flight's own cost. The game thread is almost entirely walks: `the rest (the game's
code)` reads 0 because the sampled walk time fills the window. The game's real share is the window less the walk's
real time, which these lines cannot price.

## The walk, split by what it walks

Lines used: `walk by kind`, `walk senders`, `walk split`, `walk phases`, `VIF1 data by code`, `VIF1 feeds by kind`,
`vu1:` / `vu1 programs:`, `renderer B's VIF1 sends`, `grid chains`, `natgummi*`. Figures are medians over the flight,
with the issue's window (frame 16,424, 21 pictures) beside them. The world map at the cap is in the same "room":
four windows at frames 14,540-14,910, 59 pictures each.

| | flight median (25 pictures) | frame 16,424 (21) | world map at the cap (59) |
| --- | --- | --- | --- |
| walks (`split:`) | 1,930 | 2,305 | 564 |
| VIF1 walks, all "other VIF1" (sender `810866d9`; renderer B 0, map grid 0) | 1,907 (2,031 sends) | 2,288 (2,124) | 361 (233) |
| GIF walks | ~20 | 16 | 132 (3,723 sends: the world map's 2D) |
| Gummi batch runs (natgummi C0 / C1 + natgummi3 C3) | 10,475 + 20,627 = **31,100** | 7,349 + 26,014 = 33,363 | 5,394 + 0 |
| of them from natgummivb's GPU entries (hits) | 27,266 (88 %) | 30,534 | 0 (all have a UV scroll slot) |
| parsed: UV scroll slot / more than 30 multipliers | 2,346 / 1,028 | 1,932 / 896 | 5,393 / 0 |
| VU memory filled (`feeding N K words`) | 16.7 M words, 700 ms | 15.9 M, 742 | 2.8 M, 140 |
| of it code 0x78 (masked V3-32: positions, normals, ST) | 5.4 M words at once, **402 ms** | 5.9 M, 416 | 1.3 M, 110 |
| code 0x6c / 0x6e (V4-32 / V4-8: headers, leading qwords, command lists) | 119 / 71 | 118 / 82 | 12 / 9 |
| held unpacks written late (nc_flush before each Gummi run) | **276** | 300 | 55 |
| `vu1:` (P100 + P101 + P103; includes the late writes above) | 880 | 877 | 180 |
| tags and set-up | 38 | 42 | 35 |
| the walks' data phase in all | 1,860 | 2,244 | 508 |

Putting the flight's median together, as shares of the game thread's ~1,955 ms (estimates, each timer sampled on
its own):

| part | ms | a batch run (31,100) |
| --- | --- | --- |
| VU memory filled: the unpacks (597), the held ones written late (276), MPG (27) | **~900** | ~29 µs |
| the Gummi programs' native side: natgummivb's hash, lookup and hit, or the parse, and the hand-over (vu1 880 less the late writes) | **~600** | ~19 µs |
| the rest of the data phase (VIF code dispatch, STROW / STMASK / MSCAL, the batch's key) and the tags, by subtraction | ~400 (or less: the overshoot is in here) | ~13 µs |

At the cap the world map's batch runs cost about as much each: VIF1 361 ms for 5,394 runs, ~67 µs a run, against
~61 µs in the flight. **The flight is slow because it walks ~1,240 Gummi batch runs a picture, not because a run
got dearer.** At ~62 µs a run that comes to ~77 ms of the game thread a picture, or about 13 pictures/s, which is
what the log shows. In the cap view's 91 runs a picture the same cost is ~6 ms.

A natgummivb hit draws from GPU memory, so the parse's lighting is gone. Yet the walk still unpacks the whole batch
into VU memory and writes the held unpacks before the run. The hit then reads VU memory only to hash it
(`ndg_hash`: the header, the masked unpack and the command list) and to read the light and colour rows. That
VU-memory traffic (~900 ms) is the largest single part.

## The ~880 draws a picture

The issue's window (frame 16,424, 21 pictures): 18,530 3D draws in 21 scenes. Flight median: 18,305 draws, 25
scenes (~730 a picture).

- **Native Gummi draws: 17,456 (94 %)**, all by `vglDrawElementsPackedKH1` (`vgldirect`). They come from 33,345
  native runs drawn by the GPU's transform. That is 49,723 native draws before natvbjoin, which joined 31,807 of
  them into the draw before. Not joined: 3,916 after another command, 5,474 for another state, 8,104 for "a home
  before the draw's matrices' end".
- **GS path draws: ~1,070 (~50 a picture)**: the HUD, the 2D overlays and the flight's background.
- **Walked vs native:** every Gummi batch is drawn natively (`natgummi*`: 0 given back) and every one is also walked.
  The walk unpacks it into VU memory and the program's entry runs `nd_gum`. 88 % of the runs are drawn from a cached
  GPU entry. The remaining 12 % are parsed on the CPU (a UV scroll slot 2,346, more than 30 multipliers 1,028), at
  ~35 µs each (native-plan "The Gummi flight on the Vita"), which is ~110 ms.
- **Which models:** the log names programs, not models. natgummivb made only 33 entries over the whole flight and 0
  went stale, so the ~27,000 hits a window are a few dozen distinct batches (the Gummi ship's and the flight's
  repeated scenery and enemy parts) drawn over and over: C3 (unclipped, ~830 a picture) and C0 / C1 (clipped and
  material-coloured, ~420 a picture). No map, no renderer B, no P0 / P2 / P3 grid chains (all 0).

## The change in this PR: `gumparts=1` (profiling, off by default)

The ~600 ms "native side" cannot be split from the existing lines, and the best follow-up below depends on how much
of a hit is the hash. `host/port/vu1_draw.h` `nd_gum` now times its parts on 1 batch run in 8 (x8; every run with
`natchain=0`). The counts are exact:

    kh1-vita: gumparts=1: Gummi batch runs (1 in 8 timed): A ms the command list's check, B the hash and lookup (N
    lookups, Q K qwords hashed), C the hits' hand-over (H hits), D the parses (P), E given back (G)

- Config `gumparts=1` (Vita config.txt; host `KH1_HOST_GUMPARTS=1`, which prints one line at the end of the run).
  It is off by default, as profiling should be. Off, it costs a flag test a run, and nothing is drawn differently
  either way.
- Its time is part of the `vu1:` line's, and leaves out the held unpacks written before the run (those stay in
  `VIF1 feeds by kind`). With it on, a timed run reads the clock up to four times more (~0.7 µs each, ~4,000 timed
  runs a window, ~10 ms).

There is no performance change in this PR. The best change (F1 below) is a dmawalk.c and vu1.c piece of work, the
"skip the unpacks at the `CALL`" that native-plan "The step after" described. It needs its own check mode and a
Vita3K route through the flight, so it is filed rather than squeezed in here.

## Follow-ups (for the coordinator to file)

1. **F1: a natgummivb hit without the walk's VU memory fills.** Key the batch on its prebuilt `CALL`ed chain in EE
   memory (natcall's pattern for renderer B) and test the hit on the EE words. Skip the batch's unpacks and its held
   writes, and set what C0 / C1 / C3 leave (the idle PC; nothing reads the positions they write in place, per
   vu1_draw.h). A miss, a scroll slot or a light check that fails walks the batch as now.
   - Prize (not measured): up to the fills' ~900 ms, at 88 % hits ~800 ms, plus part of the hash. That is ~40 % of
     the game thread.
   - Then the GPU thread (~1.55 s once #182's fix is in) becomes the limit, at ~16 pictures/s against ~12.5 now.
   - Switch: on by default with `0` off and `2` a check mode that walks the batch as well and compares the payloads,
     as `natgummivb=2` does on the host.
   - Pictures: Vita3K window captures on `gummi_en`-style routes (`shot=` is black on Vita3K).
2. **F2: a cheaper hit, if `gumparts=1` shows the hash is most of it.** Hash 1 frame in N per entry (natgridhash's
   pattern, every frame for 60 frames after a load), or hash the EE words once per frame per chain.
   - Prize (not measured): at most the ~600 ms native side less the hand-over (~80 ms `handing them to the GS worker`).
3. **F3: fewer Gummi draws on the GPU thread** (after F1, when it is the limit): natvbjoin's refusals are 7,475 "a
   home before the draw's matrices' end" and 5,512 "another state" a window, against 16,830 draws made.
4. **F4 (small): the parsed 12 %**: batches with a UV scroll slot (2,346 a window) as entries with a scroll row, as
   natvb3 does for P2 / P3, and the 1,028 batches with more than 30 multipliers. Worth ~110 ms at most.

## The console run that should confirm it

Use a build with this change (any later VPK has it) and config.txt `renderer=native skipscenes=1 gumparts=1`,
`snapchunk` left at its default. Load the save into Traverse Town's Accessory Shop (world 3 room 10, as on
2026-11-18). Take the save point's Gummi Ship option, choose the world map's destination and fly. Hold the flight for
~60 s.

In the log, from the `wm.x entry` line on, use the windows where `natgummi3=1:` reads more than 10,000 C3 runs:

1. `split:` waiting for the GS worker stays ~0 and `threads: game` ~1,950: the walks are still the limit. With #182's
   fix in, `pipes: the frame's copy failed` should not appear, and `8132ab4d`'s ~760 ms should be gone from `gs
   worker ops:`.
2. `gumparts=1:` B (hash and lookup) against C (hits' hand-over) and D (parses) settles F2. B ÷ lookups and Q ÷
   lookups give the µs and qwords a hit hashes.
3. `VIF1 data by code` 0x78 and `VIF1 feeds by kind`'s late writes give F1's prize at the time of the run.
4. Pictures: `[O5] ... N pictures this window`, 17-49 a window (median 25) in 0.0.170's flight.

For an A/B of F1 when it lands: the same route, its switch `0` against the default, with `gumparts=1` in both.
