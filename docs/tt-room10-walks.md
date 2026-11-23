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

## F1 made: `gumskip` (#196)

2026-11-19. A natgummivb hit no longer writes its batch into VU memory. config.txt `gumskip=` (host
`KH1_HOST_GUMSKIP`): **1 the default**, `0` writes every batch as before (the A/B switch), `2` the check mode below.
Files: host/port/vu1.c (`kh1_vu1_gumskip`, the held unpacks, the check mode `gs_*`), host/port/vu1_draw.h (`ndg_skip`,
`ndg_vq`, `ndg_cover`, `ndg_rawhash`), host/vita/main.c (the switch, the watchdog's `gumskip=` line), host/null/main.c
(the switch, the end-of-run lines, `KH1_HOST_FORK_GUMSKIP`, `KH1_HOST_HANDDIG`, `KH1_HOST_CLOCK=2`).

### How it works

dmawalk.c is not touched: the walk still reads the batch's tags and VIF codes and hands vu1.c their words. What
changes is vu1.c's side, where the fills are (the unpacks and the held unpacks written late, ~900 ms of the ~1,955).

- **Held, not written.** While a Gummi program (C0 / C1 / C3: P100 / P101 / P103) is in micro memory and natgummivb
  is on, every TOPS-relative unpack of the batch whose words came in one piece is held in natchain's queue (`nc_q`):
  the header and leading qwords (V4-32), the masked V3-32 positions / normals / ST (0x78, with the MASK, ROW and COL
  of its code), the command list (V4-8). Before, only the unmasked ones were held, and the 0x78 one wrote them all.
  The Gummi programs are natchain readers now (`nc_reader`), so the held unpacks reach the batch's run unwritten.
- **The hit from the held words alone** (`ndg_skip`). `ndg_vq` decodes a qword of VU memory as the held unpacks will
  leave it (unpack()'s rules: the unmasked formats as `unpack_fast`, the masked 32-bit ones as `unpack_mfast`; a
  short way when the held unpacks write whole qwords and none overlaps another). Through it the run reads the header
  and walks the command list exactly as `nd_gum` does (routines, fan sizes, room, the UV scroll slot). The held
  unpacks must cover the header and leading qwords, the masked unpack and the command list, whole (`ndg_cover`:
  CL == WL, no masked field left as it was), so that this part of VU memory follows from them alone. The key is
  natgummivb's (the 0x78 unpack's EE words: the model's prebuilt chain), with 4 or'd into the program; the hash is
  of the held unpacks themselves (`ndg_rawhash`: each one's code, length, address from the batch's base, CL / WL,
  sign, MASK / ROW / COL, words). These entries are learned under that key on a miss, as before (seen twice).
- **A hit** reads the multipliers through `ndg_vq` and the matrices, lights and colour rows from the registers as
  before (`ndg_mats`), hands over the entry's payloads (`ndg_hit`, unchanged) and drops the held unpacks. VU memory
  keeps what it had in that buffer. **Anything else** (a miss, a scroll slot, a light check that fails, a batch
  not covered, more than `NC_MAX` unpacks, words gathered in pieces) writes the held unpacks in order first and goes
  on as before.
- The hash: `gumparts=1` on the host puts the old hash and lookup at ~7 % of the hits' native side (3.7 s of hash
  and lookup against 33 s of hand-over in the run below), so F2 (a sampled hash) was not done. `ndg_rawhash` hashes
  the held words (3 a qword for 0x78, 1 for V4-8) instead of VU memory's 4: 87.8 M qwords against 127.4 M for the
  same lookups.

### The check mode, `gumskip=2` (host; on the Vita it works but is far too slow to play)

A hit is found as with `1`, but its held unpacks are written anyway, and:

1. **The decode.** Every qword of the batch that `ndg_vq` decoded is compared with VU memory after the write (the
   watchdog's "hits' decoded qwords differ").
2. **The draw.** The batch is then parsed from VU memory as written and each payload compared with the entry the hit
   would have drawn (natgummivb=2's `kh1_natvbgum_check`: the same records, triangles, positions, S / T / Q, colours
   within one level).
3. **What later runs read.** Each word the skipped write would have left different is followed (`gs_st`, with the
   value the skip leaves). Every later run while any word differs is made twice dry from the same state (the
   interpreter, with its runaway bound; its kicks hashed): once with VU memory and the registers as written, once as
   the skip leaves them. The words and registers it writes differently are followed on; **its kicks or its end PC
   differing count as a difference**. The hits themselves are not made both ways (they read the held words only);
   a hit that reads a followed word through `ndg_vq` (the routine table, C1's material colour) or a followed vf01-12
   counts as "hits read a word the skip left".

### Host evidence

ARM build (`tools/vita/build.py --linux-arm`) under qemu-arm, `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1
KH1_HOST_TRACE=2 KH1_HOST_VU1=1`, tests/host/pads/gummi_en.txt (save 04 in Agrabah, the world map, Warp Hole, the
flight from ~8,400). The host does not reach the Traverse Town flight of the Vita log, but this flight is the same
engine and programs (C0 / C1 / C3), and wm.x's Select World runs its C0 batches the same way.

**Coverage** (one fork child, frames 8,600-10,000 of the flight, 758,563 Gummi batch runs): 669,150 found their
unpacks held, **572,794 drawn without their fills (76 % of the runs)**, 0 not covered. Of the 185,869 hits in the last
300 frames, 160,981 skipped their fills; the rest are hits whose 0x78 words were not held (not this batch's own
key), which take the old path.

**Walk time**, `KH1_HOST_FORK=8600` with four children of one run, gumskip 0 / 1 / 1 / 0 in that order (one after
another; other sessions shared the VM), each to frame 10,000 (758,563 batch runs); ms after the fork:

| child | gumskip | VIF1 walks | feeds | held unpacks written late | process CPU time |
| --- | --- | --- | --- | --- | --- |
| a0 | 0 | 36,081 | 7,544 | 2,685 | 52,956 |
| a1 | 1 | 35,063 | 5,124 | 1,308 | 51,594 |
| b1 | 1 | 43,953 | 6,777 | 1,878 | 63,396 |
| b0 | 0 | 48,448 | 8,798 | 3,182 | 65,603 |

Both pairs: the walk's time a batch run drops (a: 47.6 to 46.2 µs, -3 %; b: 63.9 to 57.9 µs, -9 %), the fills
(feeds and late writes) by 30-37 %, the process's CPU time by 3 %. qemu's costs are not the Vita's: on the host the
fills were ~14 µs of a ~48 µs run, on the Vita ~29 of ~62, and the clock reads that time them are system calls
under qemu. The Vita's gain is for its own run to show (below).

**Correctness**, the check mode in the flight: one run with `KH1_HOST_GUMSKIP=0` to frame 8,500 (VU memory as the
fills leave it), forked there into a `gumskip=2` child to frame 9,000 (`KH1_HOST_FORK_GUMSKIP=2`):

| | |
| --- | --- |
| batch runs that found their unpacks held / hits found from them alone | 188,136 / 158,251 (0 not covered) |
| hits' decoded qwords against VU memory after the write | **0 differ** |
| hits' draws against the parse of the written batch (natgummivb=2's compare) | 172,392 payloads, **0 differ** (106 colour channels one level off: natgummivb's known rounding) |
| hits that read a word or a vf01-12 the skip left | **0** |
| later runs made both ways (VU memory and registers as written / as skipped) | 78,244, **2 differ** |

The two: P100 (C0) runs from its idle entry 0c6, made on the interpreter, whose PC and kicks differ, and in both the
only thing that differs before them is **vf30**. A first diagnostic run found where it comes from: the Gummi programs'
set-up run (from 000) loads vf30 from qword 00c of its TOPS buffer, which its own data does not write, so it reads what
the last batch in that buffer left there (with `gumskip=0` a leftover too, of another batch). On the console those
C0 runs are not made: nd_gum draws them (0 given back in this run), and nd_gum reads vf01-12 only (the matrix, the
light rows, the colour matrix). vf30 would matter only to a C0 batch given back to its program (a routine or fan size
nd_gum does not take: 0 in the flight), and there it is leftover data either way. So, where later batches read it,
VU memory is the same: 0 differing reads that reach a draw.

Pictures: the host's GPU stand-in (gxmcheck) draws none of natgummivb's lit entries ("no pipeline", native-renderer.md),
so host picture hashes cannot show the ship either way. The draws were compared instead (the table's second and third
rows): a skipped hit hands over the entry the fully written batch parses to. Vita3K or the console should still be
looked at.

### The console run that should confirm it

The route of "The console run that should confirm it" above, `renderer=native skipscenes=1 gumparts=1`, once with
`gumskip=0` and once with the default. In the flight's windows (`natgummi3=1:` above 10,000 C3 runs):

- the new `gumskip=1:` line: batch runs that found their unpacks held, those drawn without their fills (expect ~75-85
  % of the Gummi runs), "not covered" ~0;
- `VIF1 data by code` 0x78 (402 ms in 0.0.170) and `VIF1 feeds by kind`'s late writes (276 ms) should fall by about
  the share skipped; `split:` the DMA walks and `threads: game` with them; pictures a window (`[O5]`) up while the
  game thread is the limit, until the GPU thread is (~16 pictures/s, F1's estimate);
- `gumparts=1:` the command list's check now includes the walk through the held words (`ndg_vq`): it grew on the host
  (from ~1 to ~4 s over the 758,563 runs under qemu); if it is large on the Vita too, the next step is to decode the
  command list once into a scratch copy instead of a qword at a time.

Pictures: a hit draws from the same entry as before (natgummivb's), so the pictures are natgummivb's; the check mode
compares the draws with the parse of the fully written batch.

### New work found

- About 13 % of the hits still take the old path because their masked unpack was not held (its words gathered in
  pieces, or more than `NC_MAX` unpacks before the run). A count of why, then holding those, would cover them. Done
  in #206 (below): it was the queue's size every time.
- The Gummi programs' set-up run (from 000) loads vf30 from qword 00c of its TOPS buffer, a qword its own data does not
  write: it reads whatever batch was last there. Harmless for nd_gum's draws (vf01-12 only); worth knowing for any
  later native form of C0's clipper.

### #206: the hits whose masked unpack was not held

2026-11-19. Files: host/port/vu1.c (the counts `kh1_vu1_gs_why`, `NC_MAX` / `NC_MAX0`), host/port/vu1_draw.h
(`ndg_why`, the line). No new switch: `gumskip=0` is still the A/B switch and `gumskip=2` the check mode.

**The count.** Each batch's masked unpack (0x78) now records why it did not reach its run held (`gs_w78`, set where it
is held, where it is written at once, and by the cause of the flush that writes it early). A natgummivb hit that takes
the old path counts that reason. With `gumparts=1` (host `KH1_HOST_GUMPARTS=1`) vu1_draw.h prints the totals so far
every 16,384 such hits and every 262,144 Gummi batch runs:

    kh1-vu1: gumskip: H hits without their fills, N with them: masked unpack held but not taken A; not held: in pieces B,
    queue full C, other D; written before the run: a later unpack and the queue full E, a later unpack not held F, the
    send's end G, natcall's owed I, other J; P masked unpacks in pieces; at most M unpacks held

It is printed from vu1.c's side on purpose. host/vita/main.c's watchdog and host/null/main.c's end-of-run lines are not
in this change's files, so the line is opt-in profiling with `gumparts=1` on both platforms.

On the host (ARM build under qemu-arm, gummi_en.txt to frame 10,000, the setup of "Host evidence" above, plus
`KH1_HOST_GUMPARTS=1`), before the change, the last line: **every one of the 131,072 hits counted had its 0x78 held and
then written early because a later unpack of the same batch found the queue full** (8 entries). No batch had its words
in pieces (0 masked unpacks gathered), none was cut by the send's end, natcall's owed unpacks or another run, and no
held 0x78 was refused at the run. The run's totals: 1,117,110 natgummivb hits, 970,813 without their fills, so
146,297 (13.1 %) by the old path.

**The change.** The queue holds up to 32 unpacks (`NC_MAX`) while a Gummi program is in micro memory (`gs_live`). The
other natchain readers (P18, P11, P10, P0 / P4, P13...) keep the old 8 (`NC_MAX0`), and so does natcall's owed list
(`nc_owe`), so their batches are handled exactly as before. The largest Gummi batch in the flight held 15 unpacks.

| gummi_en.txt to frame 10,000, gumskip=1 | before (8) | after (32) |
| --- | --- | --- |
| Gummi batch runs that found their unpacks held | 1,159,199 | **1,305,906 (all)** |
| natgummivb hits / drawn without their fills | 1,117,110 / 970,813 (86.9 %) | 1,117,110 / **1,117,110 (100 %)** |
| hits by the old path (fills written) | 146,297, all "a later unpack and the queue full" | **0** |
| qwords never written | 121,410 K | 141,765 K |
| VIF1 walks / feeds / held unpacks written late (ms) | 54,806 / 10,683 / 2,551 | 44,004 / 7,724 / 1,393 |
| process CPU time (ms) | 179,446 | 142,350 |

The draws are the same (the same 1,117,110 hits, 1,337 entries made, 186,076 not cacheable). The times are from
two separate runs on a shared VM under qemu. They show the direction (the late writes fall by 45 %), not the Vita's
gain.

**Check mode** (`KH1_HOST_GUMSKIP=2`, the same build, gummi_en.txt to frame 9,000 from the start, so every hit writes
its unpacks too and VU memory is always as written):

| gummi_en.txt to frame 9,000, gumskip=2 | before (8) | after (32) |
| --- | --- | --- |
| batch runs that found their unpacks held / hits found from them alone | 673,785 / 556,798 | 753,034 / **635,807** |
| hits by the old path (fills written, natgummivb's own lookup) | 79,009 | **0** |
| hits' decoded qwords against VU memory after the write | 0 differ | **0 differ** |
| hits' draws against the parse of the written batch (natgummivb=2's compare) | 612,741 payloads, 0 differ | 744,757 payloads, **0 differ** (106 colour channels one level off in both) |
| hits that read a word or a vf01-12 the skip left | 0 | **0** |
| later runs made both ways / differ | 360,283 / 18 | 282,535 / 18 |

There are 18 differing later runs in both builds. Each one printed (the first 8 of each run) is F1's known case:
P100 (C0) from its idle entry 0c6, its kicks or end PC differing with only **vf30** differing before it (the set-up
run's read of qword 00c, "The two" above). On the console nd_gum draws those runs. The first run's window was
8,500-9,000, so it saw 2 of them; this run checks from the start of the run.

The console or Vita3K run of "The console run that should confirm it" now expects the `gumskip=1:` line's "drawn
without their fills" at about all of the hits (not ~87 %), and `VIF1 data by code` 0x78 and the late writes lower again.

## F3 made: `gumhome` (#197)

2026-11-19. natvbjoin can now join Gummi runs whose matrices differ. config.txt `gumhome=` (host `KH1_HOST_GUMHOME`):
**8 is the default** (the number of homes an entry can have, 2-32), and `0` (or 1) draws every hit at home 0 as before (the A/B
switch). Files: host/port/natdraw.c (`kh1_natvbgum_at`, `gum_copy`), host/port/vu1_draw.h (`ndg_hit`), host/null/pipes.c
(the Gummi op passes its stub's home), host/port/cmdbuf.c (the split counts and the natvbcheck additions), host/vita/main.c
and host/null/main.c (the switch and the lines).

### Why they were refused

Every natgummivb entry was made with home 0. Its vertices read the matrix from `u_m[0]` and the light rows from `u_m[1]`,
and colour block b from `u_m[2 + b]`. So two Gummi runs could share one draw only when all of their 2 + ncb matrices were
the same bytes (vb_join's overlap path). A run with another object's matrix, or other lights or colour blocks, was
refused as "a home before the draw's matrices' end". On the `gummi` route's baseline (Vita3K, attempt 1), every one of
these refusals was "overlaps differed".

### How it works

- A hit picks a home h = k × nmat (k < `gumhome`, h + nmat ≤ `natmats`) at or after the end of the hit before it. If its
  matrices are the same as that hit's, it takes the same home instead. Then a hit's own payloads, and the ops that
  pipes.c merges because their matrices are equal (`nat_copen`), share one home, which keeps vb_join's `in_same` path
  valid. When h + nmat would pass `natmats`, k goes back to 0, so a new draw starts.
- The entry at home h is a copy of the hit's entry. Every vertex's matrix index (`pad[0]`, bit 7 kept) and colour block
  index (`pad[1]`) has h added, and the stubs carry h in their count word's bits 24-31 (`KH1_NAT_VB_HOME`). The copy is
  made on first use in natvb's ring. Its vertices are read back once from the entry and its indices come from the cached
  copy (`natvbixm`). It is found under the key `GUM_PROG | kind | h << 12` and goes stale with its entry (the same
  `gh`). While the ring makes room for a copy, the entry it copies from is held in flight, so it is not freed under it.
  If a copy cannot be made, the hit is drawn at home 0 ("not made", counted).
- pipes.c hands `KH1_NAT_VB_HOME(w6)` to `kh1_cmd_native_vbs` for a Gummi op, where it had always passed 0. The rest was
  already there for natvb12's lit homes: the fold of the op's first matrix, `native()`'s `mlo = home`, vb_join's gap path
  (the slots between runs zeroed and never read), and vitagl's `mlo`.

### "Another state": not the cull mode

Attempt 1 guessed that the Gummi op's two passes (culled, then double-sided with no culling) caused the "another state"
refusals. vb_join's state test is now counted by the first part that differs: cull mode, vertex form, texture or palette
slot, and batch key, with the Gummi runs counted apart. For the Gummi's key refusals, the part of the key that differs
is counted too. On the host flight below, the Gummi runs' "another state" refusals were:

| test | refusals |
| --- | --- |
| cull mode | **0** |
| vertex form | 0 |
| texture or palette slot | 57,252 |
| batch key | 103,357 (each with the pipelines, sampler and TEX0 all different: another texture; uniforms 0, target 0) |

So these refusals are texture changes between Gummi parts in the game's own draw order. Joining them would need draws
reordered or the textures joined (an atlas), and this change does neither. The double-sided-list idea (`gumcull`) was
built and measured: it changed no count, and was taken out again.

### Host evidence

ARM build under qemu-arm, tests/host/pads/gummi_en.txt to frame 9,000 (the world map from ~6,330, the Warp Hole flight
from ~8,400). Environment: `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1 KH1_HOST_TRACE=2 KH1_HOST_VU1=1 KH1_HOST_GSQ=1
KH1_HOST_GSQ_CHECK=1000 KH1_HOST_CLOCK=1 KH1_HOST_NATVBCHECK=1`. Without `KH1_HOST_GSQ=1`, every Gummi run is refused
at the first gate ("after another command"), so the joins show only with the GS worker, as on the Vita. The build needs
wm.x / gb.x in out/overlays for the Gummi programs' translations. Without them, C0-C4 run on the interpreter and
natgummivb draws nothing. Two runs with `KH1_HOST_GUMHOME=0` and `8`. The whole run's natvbjoin counts:

| | gumhome=0 | gumhome=8 |
| --- | --- | --- |
| cached runs joined | 562,126 | **726,918** (+29 %) |
| not joined: a home before the draw's matrices' end | 222,622 | **46,636** (-79 %) |
| not joined: another state | 160,611 | 160,611 |
| not joined: after another command | 91,840 | 91,840 |
| not joined: no room | 8,073 | 19,267 |
| all refusals | 483,146 | **318,354** (-34 %) |
| Gummi hits at home 0 / at a home past 0 / copies made | 635,807 / 0 / 0 | 137,993 / 497,814 / 1,774 |
| commands in frame 9,000 (`gsq digest`) | 1,094 | 867 |

"No room" grew: a copy lies elsewhere in the ring than the run before it, and a run whose vertices come before the
draw's first entry, or more than `VB_JOIN_SPAN` after it, does not join (`natvbrel`). It is still far fewer than the
refusals the change removes.

**Correctness.** `natvbcheck=1` (host `KH1_HOST_NATVBCHECK=1`) now also checks the lit form's vertices, so that each
matrix and colour block index is inside its run's home .. home + nmat. After each lit run's draw, it also checks that
the run's matrices are where the draw keeps them (`mlo`, `moff`). In both runs: **58,324,728 indices, 0 outside;
1,015,874 runs' matrices, 0 differ**. The GS-side digests (`state`, `memory`, `registers`) match at every 1,000th
frame. Only the command count differs.

**Pictures.** The GPU stand-in (`--gxm`, `KH1_HOST_GXM=51 KH1_HOST_GXM_START=8701`, the same two settings): the 16
pictures of frames 8,720 / 8,771 / 8,822 / 8,873 (the display, the 3D target and the GS model's) are byte for byte the
same. The stand-in has no pipeline for the lit variants, so it does not draw the Gummi entries themselves. The pictures
show the rest is untouched. They do not show the ship. The draw is the same by construction: the same matrices in other
`u_m` slots, read through indices shifted by the same h, in the same order. Look at it in Vita3K window captures or on
the console.

### What the coordinator's batch (Vita3K, `gummi` route) should show

The watchdog has two new lines in the flight's windows:

    kh1-vita: natvbjoin the Gummi's key refusals by part: pipelines P, uniforms U, sampler S, TEX0 T, target or scissor R
    kh1-vita: natvbjoin another state by test: cull C, vertex form F, texture or palette slot SL, key K; of the Gummi's
    runs: J joined, not joined ... , H a home before the draw's matrices' end, N no room; gumhome=8: hits at home 0 A,
    at a home past 0 B, copies made M, not made (no room) X

Against the attempt-1 baseline (frames 7,200-8,100, per window: home 9,593-18,592, another state 10,205-12,518,
joined 21,609-56,859), expect "a home before the draw's matrices' end" down by about three quarters, joins up, and
"another state" unchanged with `cull` ≈ 0. Pictures: window captures of the flight with `gumhome=0` against the
default.

### New work found

- The Gummi's "another state" refusals are texture changes (TEX0, sampler and pipelines all differ) in the game's order.
  Fewer of them would need draws reordered within a pass where that is exact (opaque parts with depth test and write),
  or the Gummi textures in one atlas or array.
- "No room" for copies (`natvbrel`'s span and order rule): a copy could be placed next to its entry's other copies, or a
  join could let a run come before the draw's first entry (signed offsets).
- Host runs: `KH1_HOST_NATVBCHECK` was documented in cmdbuf.c but not read by host/null/main.c. It is now.

## F3b: the Gummi's texture changes, measured (#208)

2026-11-19. Follow-up to F3's "another state" refusals. The issue asked for a measurement first. It asked for one of
two changes, reordering the opaque parts or an atlas, only if one pays. **Neither does, for the reasons below.** The
only code change is the measurement: config.txt `gumtex=1` (host `KH1_HOST_GUMTEX=1`). It is profiling, so it is
off by default. Off, it costs one flag test per Gummi op. Files: host/null/pipes.c (`gt_op`, `gt_op_end`, `gt_frame`,
the host's end-of-run lines) and host/vita/main.c (the switch and the watchdog's `gumtex=1:` line).

### What it counts

On the GPU thread, before each Gummi native op (`r_native_op_in`, program `KH1_NAT_GUM_PROG`), it reads the op's draw
state: `last_d`, plus the texture and palette slot for a textured op (cmdbuf.c compares slots only for those). Inside
one op, every stub shares that state. So texture changes happen only between ops, and each one is what natvbjoin
refuses as "another state". A frame's counts:

- ops and runs;
- state changes between consecutive Gummi ops, and the changes with another draw or a new pass between;
- distinct states and distinct TEX0s in the frame;
- the ops that could be drawn in any order, and what the best order would leave. An op qualifies when it makes one
  GPU draw with no blend, tests and writes depth, and uses no stencil or frame read. A segment is a run of such ops
  with no other draw or pass between them. Sorted, a segment needs only its distinct states less one changes. The
  same is counted with the blend and alpha test left out. That is an upper bound, not an exact reorder (below).

On the host, the end of the run prints the totals and each state with its op count, TEX0 (TBP, PSM, size, TCC / TFX),
slots, CLAMP modes and pipeline.

### Host evidence

The same setup as F3: ARM build under qemu-arm, tests/host/pads/gummi_en.txt to frame 9,000 (Select World from
~6,330, the Warp Hole flight from ~8,400), `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1 KH1_HOST_TRACE=2 KH1_HOST_VU1=1
KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=1000 KH1_HOST_CLOCK=1`, plus `KH1_HOST_GUMTEX=1`. The card must hold only saves
04-06, as runtime/vita-mc0 does not: its extra saves move the pad's slot, and the run loads world 16 instead of
Agrabah. natvbjoin's counts are the same as F3's `gumhome=8` run (160,609 Gummi "another state": slot 57,252, key
103,357), so the measurement does not change what is drawn.

| over the 866 frames with a Gummi op | |
| --- | --- |
| Gummi ops / runs | 536,067 / 1,015,874 (619 ops and 1,173 runs a frame) |
| state changes between consecutive Gummi ops | **225,385 (260 a frame, at most 362)**; 428 of them with the same TEX0, 1,102 with another draw or pass between |
| distinct states a frame | 32.2 (at most 39); 47 over the run |
| distinct TEX0s a frame | 16.4 (at most 19), "no texture" included |
| the textures | all **128 x 128, PSM 0x13 (P8) or 0x14 (P4)**, TCC 1, MODULATE, each with its own palette slot. CLAMP REPEAT on some states, CLAMP on others |
| the untextured state (one, flat colour) | **314,234 ops (59 %)** |
| ops with a blend | **all 536,067** (`add/1/1-sa`: Cs·As + Cd·(1 − As)) |
| ops with an alpha test (discard where A ≤ AREF) | all 536,067 |
| ops that may be reordered (no blend, depth tested and written) | **0** |
| the same with the blend and alpha test left out | 2,863 segments; changes in them 224,283, after the best order **32,463 (−86 %)** |

So the order is untextured part, textured part, untextured part, and so on: nearly every Gummi op changes state. The
key refusals (pipelines, sampler and TEX0 all different) are the untextured ↔ textured steps, because the flat and the
P4 / P8 shaders are different pipelines. The slot refusals are steps from one textured part to another. In Vita3K
(batch 14's `gummi` run, windows at frames 7,211-8,053, ~60 pictures each), "another state" was 10,155-12,286 a
window, ~190 a picture, split as on the host: slot ~35 %, key ~65 %. That was 3D draws 18,350-26,964 a window, about
380 a picture.

### What a cut would be worth

The only console timing is 0.0.170's log at frame 16,424. It is from before F1 and F3, but its per-draw costs still
apply:

- **Submit:** `gpu ops: draw` 390 ms for 18,546 draws, 21 µs each; `programs` 49 ms for 8,576 binds, 5.7 µs each;
  `texture` 15 ms for 4,017 binds, 3.7 µs each.
- **Recording:** "the batcher and new commands" 152 ms, against "the joins" 148 ms for 31,807 joins (4.7 µs each).

A refused join therefore costs the GPU thread about 30 µs more than a join. At ~190 refusals a picture, that is
**~5.7 ms a picture**. Removing the reorder bound's 86 % would save ~4.9 ms. In 0.0.170's flight the GPU thread spent
~42 ms a picture (843 ms over 20 pictures), so this is at most ~12 % of it. It pays only while the GPU thread is the
flight's limit. In 0.0.170 the limit was the game thread's walks (1,957 ms against the GPU thread's 843), and no
console run since F1 / F3 has shown which thread limits now.

### Why not reorder

- **It would not be exact.** Every Gummi op blends and alpha-tests, so drawing order matters unless every fragment
  that passes the test has As = 128 exactly. Only then is (Cs − Cd)·As/128 + Cd equal to Cs. The lit vertex's alpha
  is its colour block's ambient A.w, one value per block (shadergen.c, the lit variant's row 3). The texel's alpha
  comes from the P4 / P8 palette (TCC 1). Neither is checked anywhere today. Depth is GEQUAL, so between coplanar faces
  (the ship's adjoining blocks) the later draw wins. Changing the order changes that winner even with As = 128.
- **It would cost.** The Gummi ops would have to be held on the GPU thread, with copies of their header, matrices and
  records, because the recorder queue's memory is reused. They would be replayed by state at every other draw, pass,
  transfer or frame end. The texture and palette slots each one binds would have to stay valid until then. That is a
  new path through `r_native_op_in`, `kh1_cmd_native_vbs` and vb_join, on the thread it is meant to relieve.
- **Pictures could not show it.** The host's GPU stand-in draws no lit natgummivb entry ("no pipeline", as in F1 and
  F3), so a reorder could be checked only in Vita3K window captures or on the console.

### Why not an atlas

- A shared texture would not join the 65 % "key" refusals. Those are untextured ↔ textured steps, so they differ in
  pipeline. Joining them would also need the flat parts drawn through the atlas with a 128-grey texel. MODULATE then
  gives Cf·128 >> 7 = Cf exactly, but that is a second change to the flat shader path.
- The ~15 textures a frame are each 128 x 128 P4 / P8 with its own palette. As one RGBA8 atlas they would fill a 512
  x 512 page: a new decode path in texcache, kept in step with palette changes. Several states use CLAMP REPEAT, so
  wrapping inside a tile needs a region per run in the vertex data (KH1GpuVertLit has no free field), or one per draw
  in the shader. The shader's REGION_REPEAT is per draw, and a joined draw spans many tiles.
- The UVs (STQ) of each natgummivb entry would have to be remapped per tile in the vertex shader, from a per-run row
  in the matrix homes.

That is three subsystems (texcache, shader generator, natgummivb's entries) for at most the ~12 % above.

### The console run that would decide it

`renderer=native skipscenes=1 gumtex=1` on the Gummi flight of "The console run that should confirm it" above:

- `threads:` gpu against game. If the game thread is still the limit after F1, these refusals are not worth working
  on.
- `gumtex=1:` changes a frame and "blend and alpha test left out" after the best order. This gives the console's
  bound.
- `gpu ops: draw` and `programs` per draw, which price a refusal again.

### New work found

- **An alpha check before any reorder.** For each Gummi op, count whether its colour block's A.w is 128 and whether
  every palette entry its texture uses is 0 (discarded by the test) or 128. If nearly every op passes, the blend is
  exact as "off": the ops could be drawn without blending (a GPU saving of its own), and the reorder above becomes
  exact except for depth ties.
- **A Vita3K `gumtex=1` run** on the `gummi` route once a batch VPK has this change, for the Vita3K counts beside the
  host's.

## F3c: the Gummi's alpha, checked for an exact blend-off (#209)

2026-11-19. Follow-up to F3b's first "new work found". The question: does every fragment a Gummi op keeps have
As = 128? Where it does, the op's `add/1/1-sa` blend gives Cs exactly. The op could then draw opaque (no read of the
target), and F3b's reorder would be exact except for GEQUAL depth ties. **It does not hold for nearly every op: 66 %
pass, and no frame passes whole. So no blend-off issue is proposed.** The only code change is the measurement:
config.txt `gumtex=2` (host `KH1_HOST_GUMTEX=2`). It is profiling and off by default. It also turns on everything
`gumtex=1` counts. Files: host/null/pipes.c (`ga_op`, `ga_frame`, the host's end-of-run lines) and host/vita/main.c
(the switch, now `atoi(v) & 3`, and the watchdog's `gumtex=2:` line).

### What it checks

For each Gummi native op, at the same point as F3b's `gt_op`, on the GPU thread:

- **Colour blocks.** Every block the op hands over (`mats[2 + b]`, natgummivb's order) must give the vertex alpha
  128. The shader's alpha is floor(clamp(A.w, 0, 255)) from row 3 (shadergen.c), so A.w must be in [128, 129). The
  count also notes blocks that pass without being exactly 128.0.
- **Palette.** For a TCC 1 texture, the palette entries the texture uses must have alpha 0 or 128. "Uses" means the
  indices the texture cache holds for the bound slot, scanned once per slot content. The alphas come from the bound
  palette slot (raw GS alpha, 0x80 = 1.0). With MODULATE and Af = 128, As = At.
- **Alpha test.** It must keep As = 128. When an entry of alpha 0 is in use, it must also discard As = 0
  (`kh1_atest` with the state's ATST / AREF).
- **Filter.** A texture with an alpha 0 entry in use must not be filtered bilinear. A filtered edge mixes 0 and 128
  into alphas between them, and the test (GREATER 0) keeps those.
- **Anything else** that could make As otherwise: a blend that is not ALPHA 0x44, TFX other than MODULATE / DECAL,
  TEXA, an uncached record, or a slot that cannot be read.

An op that passes all of these is "exactly opaque". A third segment kind counts F3b's reorder with only such ops
(`kh1_pipes_gt[22..24]`). The slots are read on the GPU thread while the GS worker may refill one. A slot used by a
draw of the current frame is not refilled, so at most a stale frame's op could be miscounted.

### Host evidence

F3b's setup (ARM build under qemu-arm, gummi_en.txt to frame 9,000, the same environment, a card holding saves
04-06 only) with `KH1_HOST_GUMTEX=2`. The `gumtex=1` line and natvbjoin's counts match F3b's exactly (536,067 ops,
225,385 state changes; 160,611 "another state"), so the check changes nothing drawn. Log:
runtime/autopilot/runs/auto-209-1/gumtex2.log.

| over the 866 frames with a Gummi op | |
| --- | --- |
| ops checked | 536,067 |
| **exactly opaque** | **355,504 (66.3 %)**; every passing block's A.w was exactly 128.0 |
| frames where every op passes | **0**; at most 327 failing ops in one frame |
| failing: a colour block's A.w not 128 | 31,571 ops; 50,084 of 1,618,967 blocks |
| failing: a palette alpha in use other than 0 / 128 | 106,020 ops |
| failing: bilinear on a texture with an alpha 0 entry | 150,736 ops |
| failing: the alpha test, or anything else | 0, 0 |
| textured ops | 221,833; **all 150,736 that use an alpha 0 entry are filtered bilinear** |
| F3b's reorder with only the exact ops | 63,098 segments, 13,361 changes in them, **7,631 after the best order** |

An op can fail for more than one reason, so the failure rows overlap.

**Why ops fail:**

- **Translucent blocks.** The failing blocks' floor(A.w) is 96 (35,205 blocks), 64 (7,459), 32 (6,993), and 24, 48
  and 72 (~150 each). These are parts drawn at 75 %, 50 % or 25 % alpha by the game's own colours
  (which parts was not traced). Their blend is real, and they must stay ordered after what is behind them.
- **Graded palettes.** Of the textured ops, 210,619 use an entry of alpha 128 and 150,736 use alpha 0. Nearly every
  value from 1 to 127 is also in use, in 754 to 40,400 ops each. The P4 / P8 textures have soft (anti-aliased or
  glowing) edges in their palettes.
- **Filtered cut-outs.** Every textured op that uses an alpha 0 entry samples bilinear. Even a pure 0 / 128 palette
  would give in-between alphas at its edges, which the GREATER 0 test keeps and the blend mixes.

So the ops that pass are mostly the untextured flat parts (314,234 ops, 59 %, one state) less the translucent ones,
plus at least 41,000 textured ops whose textures use only alpha 128.

### What it means for F3b's two ideas

- **An exact blend-off for every Gummi op: no.** A third of the ops need the blend. A per-op blend-off is still
  exact for the 66 % that pass. It would need the colour block test on the game thread when the entry is handed over
  (the A.w values are in `ndg_mats`) and a second pipeline per state. That second pipeline adds the very "another
  state" breaks F3b counts whenever a translucent and an opaque block meet. Its GPU saving (no target read for
  two-thirds of the Gummi's fragments) can only be priced on the console. It is not proposed as an issue here; see
  "New work found".
- **An exact reorder: worth almost nothing.** Restricted to the exact ops, the reorder's segments hold 13,361 state
  changes. The best order would leave 7,631, saving 5,730 changes of the run's 225,385 (2.5 %, ~6.6 a frame). The
  exact ops are mostly the flat state, already in long runs. The changes F3b counted come from textured ↔ flat steps,
  and the textured side is where the failures are.

### Vita3K

The counts need a VPK with this change, which is the coordinator's batch. For context, batch 15's `gummi` run with
`gumtex=1` (runtime/autopilot/runs/batch-15/gummi-gumtex/kh1.log, 15 windows) shows the same shape as the host: all
ops blended and alpha-tested, 0 reorderable, and "blend and alpha test left out" bounds of about 10,400-18,200
changes a window falling to 1,350-2,800. A `gumtex=2` run on the `gummi` route should show the same ~66 % pass rate
and the same three failure kinds, if the game draws the same parts.

### New work found

- **A Vita3K `gumtex=2` run** on the `gummi` route once a batch VPK has this change, for the console-side counts
  beside the host's.
- **Optional, only if a console run shows the GPU fill limits the flight:** a per-op blend-off for the exactly-opaque
  Gummi ops (the 66 %). Decide it on the game thread from the hit's colour blocks and the texture's palette alphas.
  Price it first with a console `gumtex=2` run and the GPU time F3b's console run gives. Without a fill-bound
  console run, it is not worth filing.

## #211: the VU1 runs of the flight, and `gumknown`

2026-11-20. The owner's hand-played flight on 0.8.226 (`runtime/hw-manual-20261119/kh1.log`, default config) shows about
12 pictures/s. The game thread is busy for the whole window, and its DMA walks are almost all VIF1. Of that, the
`vu1:` line gives 1,076-1,122 ms to "VU1 programs" in about 37,000-39,000 runs a window, even though ~27,000 of the
batches are natgummivb hits. Two parts: a per-program and per-path split of that time (opt-in, with `gumparts=1`),
and a change that cuts the largest part (`gumknown`, on by default). Files: host/port/vu1_draw.h (`vpc_note`,
`kh1_vu1_gumvpc_line`, `ndg_sub`, `ndg_verdict`, `gk_*`, `ndg_skip`), host/port/vu1.c (two lines in `start_run`),
host/vita/main.c and host/null/main.c (the switch and the lines).

### What the "VU1 programs" time is

A "VU1 run" in the `vu1:` / `vu1 programs:` lines is one start of a Gummi program (C0 / C1 / C3: P100 / P101 / P103),
and its time is everything `start_run` does for it. With natgummi on, a batch run never runs the program: `nd_gum`
takes it. A natgummivb hit *is* such a run: the time is nd_gum's native side (the held unpacks checked, hashed and
looked up, the matrices read, the entry's payloads handed over). Only the programs' set-up runs (from 000, one per
buffer or program change, no batch) run the translated C. So the 37,000 runs do not "still run" next to the GPU
entries; they are the GPU entries' hand-overs, and what costs is the work around each hit.

The console already says how those runs split, in `gumparts=1` (#183), which the PR #210 deterministic runs had on.
`runtime/hw-pr210/dg-on/kh1.log` (0.8.226's VPK, the `gummi` route on the Vita, `cdasync=0 snd=0 gumparts=1`), medians
of the 16 windows in the benchmark's frames 7,200-8,100 (27 pictures a window):

| a 2 s window | ms |
| --- | --- |
| game thread busy / VIF1 walks | 1,953 / 1,580 |
| `vu1:` (P103 564 in 19,930 runs, P101 201 in 10,695, P100 186 in 3,122) | 962 (33,613 runs) |
| `gumparts=1:` the command list's check | **266** (22,458 batch runs found their unpacks held) |
| the hash and lookup | 235 (23,028 lookups) |
| the hits' hand-over (the matrices, the home, the payloads) | 249 (21,740 hits) |
| the parses | 145 (3,692: scroll slots 2,376, blocks 1,373) |
| the rest of `vu1:` (the set-up runs, start_run's own work) | ~70 |

The owner's window at frame 4,658 has the same programs in the same shares (P103 607 ms in 21,717 runs, P100 311 in
8,542, P101 159 in 9,154; 34,302 of the 39,414 runs are batches, the other ~5,100 set-up runs).

**The largest part is the check, and it is #196's.** With `gumskip=0` the same check reads VU memory and takes 17-28
ms for 13,000-20,000 lookups (`runtime/hw-pr210/gummi-off`, frames 7,221-7,463). With `gumskip=1` it walks the header
and the command list through `ndg_vq`, which decodes each qword from the held unpacks (a search of up to 15 held
unpacks and an element decode a read), then tests the cover: ~12 µs a batch run against ~1.4 µs. The hash and lookup
also grew (the cover test is timed in it). #196 still paid: its fills cost more than this. But the check is now the
largest single part of the hits, and it is the same work every frame for the same batch.

### The split, opt-in: `gumparts=1`'s second line

With `gumparts=1` (host `KH1_HOST_GUMPARTS=1`) the watchdog now also prints, and the host at its end:

    kh1-vita: gumparts=1 by entry: VU1 runs by program and entry (1 in 8 timed): P103 from 0a0 T ms (N), ...,
    the rest T ms (N); the Gummi programs' runs by path: hits without their fills, hits with their fills, parses,
    given back, no batch (T ms (N) each); the hits' parts (ms): set-up, walk, cover, hash, lookup, gumknown,
    matrices, home, payloads

- **By program and entry:** every translated run's whole time in `start_run` (what `vu1 programs:` gives a program),
  keyed by its program and the PC it starts from, the 12 dearest of the window and the rest summed.
- **By path:** the Gummi programs' runs by what nd_gum did: a natgummivb hit without its fills (`ndg_skip`), a hit with
  them written first (the old path), a parse, a run given back to the program, or no batch (the set-up run from 000,
  another entry).
- **The hits' parts** (1 run in 8 timed, x8): the time up to gumknown's lookup with the held test (`gumknown`), the
  raw hash, the decode's set-up and header (`set-up`), the command list's walk, the cover test, natgummivb's lookup,
  the matrices (`ndg_mats`), the home (`kh1_natvbgum_at`), the payloads handed over. With `gumknown=0` the first part
  falls into `set-up`.

Off (the default) it costs a flag test a run. On, a timed hit reads the clock up to nine more times (on the Vita a
system call, ~0.7 µs each, so profile with it and measure without it).

On the host flight (gummi_en.txt, the fork children below, frames 8,600-10,000, gumknown=0):

| program from entry | runs | what it is |
| --- | --- | --- |
| P103 from 0a0 | 420,867 | C3 batches (natgummi3's hits) |
| P103 from 02c, P101 from 02c, P100 from 02c | 82,951 / 99,900 / 6,012 | batches started at the programs' other batch entry |
| P100 from 0c6, P101 from 0c1 | 79,983 / 68,850 | C0 / C1 batches |
| P101 / P103 / P100 from 000 | 99,900 / 82,951 / 6,012 | the set-up runs: one before each batch run from 02c, run as C |

| path | runs | ms (k0a / k0b) |
| --- | --- | --- |
| hits without their fills | 660,632 | 54,825 / 45,276 |
| hits with their fills | 0 | 0 |
| parses (scroll slots, blocks) | 97,931 | 13,328 / 11,099 |
| given back | 0 | 0 |
| no batch (set-up runs) | 188,863 | 2,626 / 2,376 |

So on the host every VU1 run of the flight is a Gummi program, and every one that reaches nd_gum with a batch is drawn
natively; the translated C runs only in the set-up runs, ~5 % of the time. The console's ~5,100 runs a window that
are not batches are these set-up runs. The hits' parts under qemu (k0a / k0b, ms): set-up 7,065 / 5,364, walk 5,607 /
4,775, cover 2,064 / 2,413, hash 2,673 / 2,092, lookup 2,195 / 1,920, matrices 7,318 / 6,081, home 2,654 / 2,293,
payloads 33,915 / 29,166. qemu's payload hand-over (the pool's room and the op on the GS queue, a system call or two
under qemu) is far dearer than the Vita's, where gumparts gives the hand-over about the same as the check; the parts
that do not touch the queue (set-up, walk, cover: 14.7 / 12.6 s) are the ones `gumknown` removes.

### The change: `gumknown` (on by default)

config.txt `gumknown=` (host `KH1_HOST_GUMKNOWN`; `KH1_HOST_FORK_GUMKNOWN=A,B,...` for fork children): **1 the
default**, `0` walks every batch as before (the A/B switch), `2` the check mode. Only with `gumskip=1`.

- The walk of the header and command list through `ndg_vq` and the cover test depend only on the held unpacks (codes,
  addresses from the batch's base, CL / WL, sign, MASK / ROW / COL, words: what `ndg_rawhash` already hashes for
  natgummivb's key) and on the routine table's qwords at 1021 + mm, which may be VU memory's.
- So the held unpacks are now hashed first (natgummivb's lookup needs that hash anyway). The verdict of a walk that
  passes is kept in a two-way set (512 sets) under the key and the hash: the masked unpack's EE words and length, the
  kind, the number held, the raw hash. It keeps the decode's short way, the batch's extent (for the check mode of
  #196) and the routine table's addresses (at most 8; more is not kept, counted).
- A batch run that finds its verdict reads only those routine slots again, through `ndg_vq` as the walk did, and
  goes straight to natgummivb's lookup. A batch with a UV scroll slot that passes the rest keeps its verdict too: it
  is never a hit (natgummivb does not cache it), so nd_gum goes its own way at once instead of walking it twice.
- Anything else (a new batch, other words, a routine slot that changed, a slot taken by another batch) walks as
  before and keeps its verdict.

The line, on the Vita a window and on the host at the end:

    kh1-vita: gumknown=1: K Gummi batch runs took a kept verdict (no walk; S of them a scroll slot's), W walked (V
    verdicts kept, X not: more routine slots); check mode: C compared, D differ

**The check mode** (`gumknown=2`): a kept verdict is found as with 1, and the batch is walked anyway; the two verdicts
(scroll slot, short way, extent, routine slots) are compared, and the walk's is used. A kept verdict for a batch the
walk fails counts as a difference too.

### Host evidence

ARM build of this branch (`tools/vita/build.py --linux-arm --gxm`, kh1-armx, qemu-arm-static), tests/host/pads/
gummi_en.txt with `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1 KH1_HOST_TRACE=2 KH1_HOST_VU1=1` and the card with saves 04-06
(the setup of "F1 made"). Logs in the worktree's `build/s1/build/r211/`, not kept in Git.

**Check mode**, `KH1_HOST_GUMKNOWN=2 KH1_HOST_GUMPARTS=1`, frames 0-10,000:

| | |
| --- | --- |
| Gummi batch runs that found their unpacks held | 1,305,906 |
| of them found a kept verdict / walked (and kept one) | 1,212,002 (92.8 %) / 93,904 |
| kept verdicts compared with the walk | 1,212,002, **0 differ** |
| natgummivb's hits, entries made, not cacheable | 1,116,023, 1,164, 186,076: the same as `gumknown=0` |
| #196's counts (hits without fills, 0 not covered, 141,681 K qwords not written) | unchanged |

**Draws.** `KH1_HOST_HANDDIG=1` digests everything VU1's side hands to the GS side a frame (the kicks and the native
payloads). With `KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=500`, two runs to frame 9,000 (`gumknown=0` and `1`): the 9,000
frames' hand-over digests are the same, and so are the 18 GS digests (state, memory, registers; frames 500-9,000,
the flight from ~8,400). natvbjoin's counts are the same too (726,918 runs joined).

**Pictures.** The `--gxm` stand-in with the recorder (`KH1_HOST_GSQ_CHECK=1000 KH1_HOST_GXM=51 KH1_HOST_GXM_START=8701
KH1_HOST_GXM_HASH=1`), to frame 8,880, `gumknown=0` and `1`: the 12 picture hashes of frames 8,720 / 8,771 / 8,822 /
8,873 (the display, the 3D target and the slot target) are the same, and so are the GS digests. As for #196 and #197,
the stand-in has no pipeline for natgummivb's lit entries, so the pictures show the rest untouched, not the ship; the
hand-over digests above are what show the ship's draws are the same. Vita3K window captures or the console should still
look at the flight.

**Time.** `KH1_HOST_FORK=8600` with four children, gumknown 0 / 1 / 1 / 0 in that order, each to frame 10,000
(`KH1_HOST_CLOCK=2`: each thread's CPU time; 758,563 Gummi batch runs, of which 698,377 found a kept verdict, 49,389
of those a scroll slot's). ms after the fork; the hand-over digests of all four are the same in all 1,401 frames:

| child | gumknown | VIF1 walks | VU1 programs | hits (path) | set-up + walk + cover | gumknown's part | process CPU |
| --- | --- | --- | --- | --- | --- | --- | --- |
| k0a | 0 | 88,727 | 70,780 | 54,825 | 14,736 | | 125,052 |
| k1a | 1 | 61,750 | 48,880 | 36,090 | 2,099 | 3,143 | 91,100 |
| k1b | 1 | 57,619 | 45,582 | 32,639 | 1,155 | 2,849 | 85,761 |
| k0b | 0 | 78,624 | 58,752 | 45,276 | 12,552 | | 108,243 |

The walk, cover and set-up fall from 12.6-14.7 s to 1.2-2.1 s, and the new part (the held test, the set's lookup and
the routine slots read again) is 2.8-3.1 s: about 9-10 s less of the hits' 45-55 s. The whole VIF1 walk fell more than
that in these runs (-24 s on average), so part of the rest is the shared VM's noise: the hits' other parts (the
payloads, the matrices) also read lower in both gumknown=1 children. Treat -10 s (about -12 % of the walk under qemu)
as the change's own share.

### What the console should show

On the Vita the check is ~12 µs a batch run (`gumparts=1`, above), against ~1.4 µs with VU memory written. With about
93 % of the runs taking a kept verdict, the check's 266 ms a window and the cover test inside the hash and lookup's
235 ms should mostly go, less the new part (a set lookup and one or two routine slots decoded). Expected, not
measured: **VU1 and the VIF1 walks 150-250 ms lower a window** in the flight (of 962 and 1,580), the game thread
still the limit, and the pictures a window up by about the same share while it is.

- **Vita3K** (the coordinator's batch, the `gummi` route, `gummi-warp-hole-flight` at 7,200-8,100): `walk split`'s
  VIF1 ms and `vu1:` lower than batch 26's; the new `gumknown=1:` line with "took a kept verdict" at about 90 % of the
  `gumskip=1:` line's "found their unpacks held", and "0 differ". An A/B: the same route with `gumknown=0`. Adding
  `gumparts=1` gives the `by entry` line and the parts; take the timing from a run without it.
- **The console:** the same, and `[O5]` pictures a window. A run with `gumparts=1` shows whether the hand-over (249 ms)
  is then the largest part.

### New work found

- **The hand-over is next.** After gumknown a hit is the matrices (`ndg_mats`: fin() of the light and colour rows and
  the multipliers decoded through `ndg_vq`), the home (`kh1_natvbgum_at`: a memcmp of the matrices and a bucket
  search for the copy) and one pool room plus one GS queue op per payload item (`nd_out` / `nd_give`, `nat_sum`). On
  the console that was 249 ms a window for 21,740 hits (~11 µs). Handing a hit's items over as one op, or keeping the
  last hit's matrices when the registers did not change, are the candidates; a console `gumparts=1` run should price
  them first.
- **The old path's hits on the console.** `dg-on` shows 2,880 natgummivb hits a window taking the old path (fills
  written, `natgummivb=1:` 21,740 hits against `gumskip=1:` 18,861 without fills), where the host has none. #206's
  reason count (`kh1-vu1: gumskip:`, printed with `gumparts=1`) did not reach the Vita log; a Vita3K run with
  `gumparts=1` would say which reason it is.
- `vu1 programs:` shows "4194083 K pairs, 0 ns a pair" for a program in some windows: its pair count goes backwards
  (a run whose `st.insns` is lower after than before, likely the interpreter's `why == 2` path or a run nd_gum
  takes). Cosmetic, but it hides the ns a pair.
- Host: the `--gxm` binary with `KH1_HOST_GXM` and the recorder on (`KH1_HOST_GSQ_CHECK`; with `KH1_HOST_GSQ=1` the
  same, those runs were stopped) prints nothing from gummi_en.txt's frame 4,810 for ~25 minutes on the loaded VM (one thread busy, before any Gummi batch;
  #232's `kh1-arm-gxm` does the same, so it is not this change), then goes on: a picture run to 8,880 took ~2 hours.
  Worth a look if host picture runs are to stay practical (what the stand-in does every frame there with no picture
  asked for until `KH1_HOST_GXM_START`).

## #248: a hit's hand-over counted, and a hit clocked once

2026-11-20. Measurement only, for #240's follow-up (handing a hit's items over as one op): nothing drawn changes, and
`gumparts=1` stays opt-in (off by default). Files: host/port/vu1_draw.h (`ndg_hit`, `nd_hand` / `nd_give`,
`ndg_part` / `ndg_sub`, `kh1_vu1_gumvpc_line`).

### What changed

- **The counts.** `gumparts=1 by entry:` (`kh1_vu1_gumvpc_line`, the console's watchdog and the host's end) ends with

      the hits' hand-over: N hits, a hit I items, K kicks, Q GS queue ops; R clock reads a timed hit (T)

  counted in `ndg_hit` for every natgummivb hit (both paths): items are the entry's payloads (`nd_out`,
  `kh1_natvbgum_payload`, `nd_give`), kicks its texture changes between them (`kh1_vu1_kick`, on the console
  `path1_kick` -> `kh1_gsq_put(w_kick)`), and queue ops the change of gsqueue.c's `kh1_gsq_puts` over the hit (0 with
  the GS queue off: a host run without `KH1_HOST_GSQ=1`, or a fork child). `R` is the clock reads `gumparts` made in a
  timed hit, from the run's first read to its hand-over part (`ndg_part`, `ndg_sub`), over `T` timed hits. Each
  read's own cost lands in some part's time, so `R` times one read's cost (~0.7 µs on the Vita, a system call) is
  what `gumparts=1` adds to a timed hit.
- **A hit clocked once.** `nd_give` (and `nd_hand`) time themselves 1 hand-off in 8 with their own sampler. Inside a
  hit, with `gumparts=1` on, they no longer do: the items' hand-over is timed only by `gumparts`' payloads part (one
  read before the items, one after). With `gumparts=1`, `kh1_vu1_nd_hand_us` (the `vu1 programs:` line's hand-off
  time) so leaves out the Gummi hits' hand-over; it is in the hits' `payloads` part instead. With `gumparts=0` nothing
  changes.

### Host evidence

`gummi_en.txt` on the ARM host (`kh1-arm` under qemu-arm, `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1 KH1_HOST_TRACE=2
KH1_HOST_VU1=1 KH1_HOST_CLOCK=1 KH1_HOST_GUMPARTS=1`, frames to 8,100):

| run | hits | items a hit | kicks a hit | GS queue ops a hit | clock reads a timed hit | the hits' payloads part |
| --- | --- | --- | --- | --- | --- | --- |
| fork at 7,200 (`KH1_HOST_FORK`, no GS queue), frames 7,200-8,100 | 339,816 | 1.2 | 0.4 | 0.0 | 10.3 | 18,604 ms |
| whole run with `KH1_HOST_GSQ=1` (the console's path: pool rooms, reference ops) | 355,525 | 1.2 | 0.4 | 1.6 | 10.3 | 3,270 ms |

Almost all the run's hits are in frames 7,200-8,100 (339,816 of 355,525). A hit puts one queue op per item and one per
kick (1.2 + 0.4 = 1.6), nothing more. So handing a hit's items over as one op would cut about 0.6 ops a hit on this
route (1.6 to 1.0, or to 1 op holding the kicks too). That is less than the "one op per payload" picture in #211's new
work suggested: most hits already have a single item. The ten clock reads a timed hit are what `gumparts=1` adds to
the console's figures: ~7 µs on a timed hit, and since the parts scale timed hits x8, ~7 µs on the average hit spread
over all its parts. Four of the reads fall inside the hand-over part (`matrices`, `home`, `payloads` and the part's
end), about 3 µs of the ~11 µs a hit #211's table read for it (249 ms for 21,740 hits). Take the hits' time from a
run without `gumparts=1`, and the split from a run with it.

### The console run that prices #240's follow-up

`gumparts=1` on the `gummi` route (`cdasync=0 snd=0 gumparts=1`, as `runtime/hw-pr210/dg-on`), the medians of the
windows in frames 7,200-8,100. From the `gumparts=1 by entry:` line: the hits, items, kicks and GS queue ops a hit
(expected about 1.2 / 0.4 / 1.6 if the console's batches are the host's), the clock reads a timed hit, and the hits'
`payloads` part. With the same route's `vu1:` and `walk split` lines from a run without `gumparts=1`, that says what
one op a hit would save: (queue ops a hit - 1) times the cost of a queue op (`kh1_gsq_put`'s copy and ring step) times
the hits a window.

### New work found

- Host fork children never have the GS queue (`KH1_HOST_FORK` forks no threads), so their hand-over goes the direct
  way (`nd_hand` -> the GS decode on the game thread: 18.6 s of payloads against 3.3 s with the queue). Hand-over
  timings from fork children are not the console's; take them from a whole run with `KH1_HOST_GSQ=1`.
- The host has no window for the `gumparts=1` lines short of a fork; a `KH1_HOST_GUMPARTS_FROM=N` (host/null/main.c)
  that resets them at frame N would give the GS-queue run frames 7,200-8,100 alone.

## #198: the parsed 12 % cached (scroll rows, more colour blocks), `gummore`

2026-11-20. F4 above. In the flight, natgummivb did not cache two kinds of Gummi batch, so nd_gum parsed and lit them on
the CPU every frame: batches with a UV scroll slot (C0 / C3 groups whose ST moves every frame) and batches with more than
30 multipliers (colour blocks). The console's `dg-on` run had about 2,376 and 1,373 of them a window (`natgummivb=1:` line,
"scroll" and "blocks"). This change caches both. Files: host/port/vu1_draw.h (`nd_gum`'s learn, `ndg_mats`,
`ndg_verdict`, `ndg_skip`, `ndg_hit`, the `gumparts=1 by entry:` line), host/port/natdraw.c (`kh1_natvbgum_learn`,
`gum_copy`, `kh1_natvbgum_at`, `kh1_natvbgum_check`, the switch), host/port/shadergen.c and host/port/vertex.c (the lit
shader's scroll), host/port/cmdbuf.c (`natvbcheck`'s scroll-row test).

### How it works

- **Scroll rows.** natvb3 already does this for P3. When nd_gum learns an entry, each distinct scroll slot of its
  textured C0 / C3 groups becomes a scroll row (at most 16). A vertex of such a group keeps its ST before the scroll, and
  the u_m row of its scroll goes in the lit vertex's spare byte (`pad[2]`, 0 for none). The rows come after the entry's
  colour blocks, four to a matrix: row j is u_m[4 (2 + ncb) + j]. On a hit, `ndg_mats` reads each slot's scroll
  (qw 991 + slot, x and y, read as nd_gum reads it; through `ndg_vq` on #196's path) into those rows. So an entry has
  2 + ncb + ceil(ns / 4) matrices. gumhome's copies add 4 h to `pad[2]`, as they add h to the matrix and colour-block
  indices.
- **The shader.** The lit form's colour-block input `ci` is now two lanes (`pad[1]`, `pad[2]`; vertex.h's layout is
  unchanged). The textured lit variants add `u_m[ci.y].xy` times `step(1, ci.y)` to ST. That is the CPU's `fin(st) + sx`
  in the same order, and the q of a C3 entry is untouched. Every other lit vertex (natvb12's, natobj's) has `pad[2]` 0
  (put() writes it 0), so the row it reads is weighted by 0 and nothing changes. The shader interpreter
  (`kh1_shader_run`) gives ST plus the row exactly for rows 0 / 13 / 26 / 39 of the textured lit variants. That was a
  scratch check, not added to tests/ (out of this change's files). `shadergen_test` passes unchanged: its lit cases
  have `ci.y` 0.
- **More colour blocks.** An entry's colour blocks and scroll matrices may now use natmats - 2 matrices (62 with the
  default `natmats=64`; at least 30, as before). It was 30 colour blocks, KH1_GUM_BLKS, which dated from the 32-matrix
  u_m. The largest entry in the host flight has 40 matrices.
- **`gumknown`.** A batch with a scroll slot used to keep verdict 2 ("never a hit, nd_gum's own path"). It now keeps
  verdict 1 and goes on to natgummivb's lookup like any other batch. The check mode still compares the scroll flag.

**Switch:** config.txt `gummore=` (host `KH1_HOST_GUMMORE`): bit 0 the scroll rows, bit 1 more than 30 colour
blocks, `3` both; **`0` the default since #254** (the old behaviour; see "#254: the console's A/B" below). `natgummivb=2` (host) also checks the scrolled vertices: ST plus
the row, against the parse. The host prints one line at its end:

    kh1-host: gummore=3: H Gummi hits with scroll rows, B with more than 30 colour blocks; entries made: S with scroll
    rows, L with more than 30 colour blocks, the most matrices an entry has M; check mode: V scrolled vertices compared

On the console the same counts end the `gumparts=1 by entry:` watchdog line (opt-in). The watchdog's natgummivb line
now reads `natgummivb=N gummore=M:`, so a log shows the value (host/vita/main.c parses the key next to `gumhome=`).

### Host evidence

ARM build (`tools/vita/build.py --linux-arm --gxm`, kh1-armx, qemu-arm-static), tests/host/pads/gummi_en.txt to frame
8,100 (the flight's hits are at 7,200-8,100), `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1 KH1_HOST_TRACE=2 KH1_HOST_VU1=1
KH1_HOST_CLOCK=1`, the card with saves 04-06. Logs in the worktree's `build/s1/build/r198/`, not kept in Git.

**Coverage**, whole runs with `KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=500 KH1_HOST_NATVBCHECK=1 KH1_HOST_GUMPARTS=1`:

| frames 0-8,100 | gummore=0 (a0) | gummore=3 (a1) |
| --- | --- | --- |
| natgummivb hits | 355,525 | **422,279** |
| of them in frames 7,200-8,100 | 339,816 | 401,466 |
| not cacheable: scroll / blocks | 43,560 / 23,430 | **0 / 0** |
| parses (`gumparts=1`) | 67,890 | 1,136 (first sightings) |
| hits with scroll rows / with more than 30 colour blocks | 0 / 0 | 43,384 / 61,331 |
| entries made (with scroll rows, with more than 30 blocks) | 450 | 568 (88, 107) |
| hits without their fills (#196) | 355,525 | 422,279 (all) |
| natvbcheck: indices outside their run's matrices (scroll rows included) | 0 of 32.4 M | 0 of 38.2 M |
| natvbcheck: runs' matrices that differ in their draws | 0 of 562,199 | 0 of 630,511 |
| GS digests (state, memory, registers), frames 500-8,000 | | **the same in all 16** |
| GS commands in frame 8,000 | 754 | 858 |

**The two bits apart** (m1, m2: the same setup, frames 0-8,100). Most batches with a scroll slot also have more than 30
colour blocks, so each part alone covers little:

| | gummore=1 (scroll rows only) | gummore=2 (blocks only) | gummore=3 |
| --- | --- | --- | --- |
| natgummivb hits | 357,004 | 378,895 | 422,279 |
| not cacheable: scroll / blocks | 0 / 65,505 | 43,560 / 0 | 0 / 0 |
| hits with scroll rows / with more than 30 blocks | 1,479 / 0 | 0 / 23,370 | 43,384 / 61,331 |
| Gummi "a home before the draw's matrices' end" (all runs) | 23,032 | 48,559 | 90,363 |
| GS commands in frame 8,000 | 752 | 780 | 858 |
| GS digests, frames 500-8,000 | the same as gummore=0 | the same | the same |

**Correctness.**

- **The draws.** `KH1_HOST_NATGUMMIVB=2` (c2) parses every hit as well and compares each payload with the entry's,
  through the shader's arithmetic (colours, and ST plus the scroll row). Result: 482,292 payloads, **0 differ**, 0 colour
  channels one level off; 3,786,240 scrolled vertices compared.
- **#196's path.** `KH1_HOST_GUMSKIP=2` (s2): 0 hits' decoded qwords differ, 0 hits read a word the skip left (the
  scroll rows are read through `ndg_vq` too), and 482,292 payloads 0 differ. Of 141,912 later runs made both ways, 1
  differs: the known P100-from-0c6 vf30 case ("The two" above).

**Time** (qemu, a shared VM; the direction only). Gummi parses fall from 14,426 to 212 ms. The hits' hand-over rises
from 14,339 to 19,837 ms, because there are 67,000 more hits and the scroll and wide entries hand over more matrices
(the `matrices` part: 6,713 to 10,385 ms). `vu1 programs` falls from 47,236 to 34,371 ms and the VIF1 walks from 93,035
to 87,473 ms. On the console a parse was ~35 µs and a hit ~11 µs (#211), so expect about 2,800 parses a window to
become hits, about 60-70 ms less of the game thread a window (not measured).

**Pictures.** The GPU stand-in has no pipeline for the lit form (the gxm mock knows neither `nrm` nor `ci`), so it
draws no natgummivb entry. The batches this change moves from parse to cache leave its pictures, so the stand-in's
picture hashes cannot judge the change. They differ by design wherever such a batch is on screen. The run: `kh1-arm-gxm`,
`KH1_HOST_GXM=51 KH1_HOST_GXM_START=7701 KH1_HOST_GXM_HASH=1 KH1_HOST_GSQ_CHECK=1000` to frame 7,900, with gummore 0 (p0)
and 3 (p3):

| frame | gummore=0: draws, triangles | gummore=3: draws, triangles | target hashes |
| --- | --- | --- | --- |
| 7,751 | 67, 3,200 | 56, 1,214 | display and slot the same, 3D differs |
| 7,802 | 0, 0 | 0, 0 | slot the same, display and 3D differ (they hold 7,751's picture) |
| 7,853 | 54, 2,287 | 45, 480 | slot the same, display and 3D differ |

With gummore=3, the stand-in draws exactly the batches that became lit entries fewer times: 11 and 9 draws, about
2,000 and 1,800 triangles. The rest of its frame is the same: the slot target's hashes, and the GS digests of both
runs, frames 1,000-7,000. The GS digests of the whole runs above (frames 500-8,000) are the same too. What decides the ship's pixels is the c2 compare (0 of 482,292 payloads differ, scrolled ST
included) and a look in Vita3K or on the console.

**A cost to watch: GPU commands.** An entry with more than 32 matrices cannot take gumhome's homes (h + nmat ≤ 64 leaves
only home 0). Two hits of such an entry with other matrices therefore start a new draw. On the host, the Gummi's "a home
before the draw's matrices' end" refusals rise from 23,098 to 90,328, and frame 8,000 has 858 GS commands against 754.
The joins still rise (405,731 to 409,166), because the scroll entries join where their parse did not. The GPU thread
was not the flight's limit in 0.0.170 or 0.8.226 (the game thread was, at ~98 %). But the console run should check the
GPU thread's busy time with `gummore=3` against 0. `gummore=1` alone moves almost nothing (1,479 hits), so it is no
cheaper middle ground.

### Vita3K

The `gummi` route (`tests/host/pads/gummi_vita.txt`, `mc=ux0:data/kh1/mc-autopilot cdasync=0 snd=0 frames=9000`), this
branch's VPK (SHA-1 1e3d08de), into `runtime/autopilot/runs/auto-198-1/gummi-more3` and `gummi-more0`. Both runs reach
the stop line (exit 0; 172 s and 168 s). Every `natgummivb=1 gummore=N:` line shows the value. The windows' sums:

| whole route | gummore=3 | gummore=0 |
| --- | --- | --- |
| natgummivb hits | **776,904** | 627,506 |
| entries made | 1,082 | 753 |
| not cacheable (parsed): scroll / blocks | **0 / 0** | 110,698 / 32,226 |
| `gumskip=1:` batch runs held / drawn without their fills | 779,075 / 776,912 | 771,937 / 627,509 |

Vita3K timing is not evidence. These are counts only.

### What the console should show

The `gummi` route (`gummi-warp-hole-flight`, frames 7,200-8,100), with `gumparts=1` for the counts and without it for
the time:

- `natgummivb=1:` "not cacheable (scroll S, ..., blocks B, ...)": S and B near 0 (2,376 / 1,373 in `dg-on`). Hits up by
  about that much.
- `gumparts=1:` the parses near 0 (3,692 a window in `dg-on`, 145 ms). The `gummore=3:` part of `gumparts=1 by entry:`
  gives the hits with scroll rows and with more colour blocks.
- `vu1:` and `walk split`'s VIF1 lower, by roughly the parses' 145 ms less the new hits' hand-over (~30 ms).
  `threads: gpu` and the draws a window (natvbjoin's refusals) to watch, as above.
- Pictures: Vita3K window captures of the flight, the ship's scrolling parts (engine glow, the world map's planets'
  surfaces), with `gummore=0` against the default.

### #241

#241's ~2,880 hits a window that take the old path (fills written) are **not** these batches. A batch with a scroll slot
or more than 30 colour blocks never had an entry. It was parsed, and counted in `natgummivb=1:`'s "not cacheable", never
in its hits. #241's batches are natgummivb hits (21,740 in `dg-on`) that `ndg_skip` did not take (18,861 without fills).
That happens only when the batch's masked unpack was not held, or its held unpacks failed the walk or the cover. With this
change the scroll and wide batches become hits on #196's path: on the host all 422,279 hits are without their fills.
The numbers are close (2,376 + 1,373 parses against 2,880 old-path hits in the same `dg-on` windows), but they are two
different counts. #241 still needs #206's reason line on the Vita. On Vita3K's `gummi` route there are no such hits in either setting: every hit is drawn without
its fills, as on the host. So #241's hits appear on the console only. (Later: they do not. `dg-on`'s build predates
#206, and the console has none on 0.8.248 either; see "#241" at the end.)

### New work found

- **Homes for wide entries:** let gumhome place an entry with more than 32 matrices at a home of its own size (e.g. h
  = 64 - nmat as well as 0), or split a wide entry's colour blocks by item. Either would win back the joins the 40-matrix
  entries lose.
- natdraw.h's comments on KH1_GUM_BLKS ("colour blocks an entry has at most") and on KH1GumLearn's `ncb` / `blk` (now
  ncb | ns << 8, with the scroll slots after the blocks) and vertex.h's "ci" (now two lanes) are out of date. Those
  headers were outside this change's files.
- A shadergen_test case for the lit scroll (ci.y not 0), alongside the scratch check above.

## #207: gumhome's copies kept in the ring's order (natvbjoin "no room")

2026-11-21. Follow-up to #197. With `gumhome=8`, natvbjoin's "no room" refusals on the host's gummi_en.txt run had
roughly doubled against `gumhome=0`. This change brings them back to the `gumhome=0` count. Files: host/port/natdraw.c
(`kh1_natvbgum_at`, `gum_first`, `gum_copy_pg`, the host lines), host/port/cmdbuf.c (the Gummi's "no room" by cause,
host only).

### Why they were refused

vb_join (natvbrel) joins a cached run only when the run's vertices lie at or after the draw's first run's vertices,
within `VB_JOIN_SPAN` (64,512) vertices of them (~2.8 MiB of lit vertices in the 24 MiB arena). A new host line splits
the Gummi's "no room" refusals by cause. On today's code (`gummore=3`, `gumhome=8`), all 8,680 of them were that rule:
7,914 runs whose entry lay before the draw's first entry and 766 too far after it. Each was a hit at a home past 0,
so its entry was a gumhome copy.

A second host line places every hit that may join (a hit past home 0) against the hit at home 0 that started its
chain. About 90 % of these hits are of **another entry** than the chain's first. A Gummi draw is a run of different
parts, not one part repeated. So placing one entry's copies next to each other, as the issue first suggested, would not
help. A copy is made wherever natvb's ring head is when that entry is first used at that home. The chain's first entry
lies wherever it was learned. 28,294 hits of other entries lay before their chain's first entry, and 4,903 too far after.
`natvbreb` (#214) would join the "before" ones by moving the draw's base back. It is on on the Vita but off on the host,
and it raises every index the draw has so far.

### How it works

With `gumhome` > 0, the game thread keeps the hits that a draw may join in the ring's order:

- A hit may join the draw before it when it is at a home past 0, or at home 0 with the draw's first matrices (vb_join's
  overlap path). Such a hit's entry must lie at or after the previous hit's entry and within the span of the draw's
  first entry. If it does not, its copy is made again at the ring's head, and the old copy leaves the lookup (it is
  freed once the GPU is done with it). A hit at home 0 gets a copy of its entry at home 0 for this (key `GUM_H0`). The
  game draws the Gummi in the same order every frame, so after one frame of moves the copies lie in that order and
  stay there. The entries the Gummi's hits draw from in a frame total 1.25 MiB on average and 2.2 MiB at most on the
  host, which is under the span.
- If the head itself is out of the draw's reach (the draw's first entry is too far behind it), that first entry is
  marked. The next chain it starts draws from a home-0 copy made at the head, and later chains find that copy.
- Each move copies one entry's vertices and indices. Moves add to gumhome's "copies made" count, which the Vita's
  watchdog line already shows.

Two earlier tries failed and are recorded here. Moving only the copies left most hits out of reach: the chain's first
entry was far behind the head, so a copy moved to the head was too far after it. Gummi "no room" went from 8,680 to
12,392. Moving every chain's first entry whenever the head had gone half the span past it fed itself, because each
move moves the head. That made 226,353 copies over the run, 39,000 fewer Gummi hits (entries evicted), and 31,000
fewer joins.

**Switch:** `gumhome=-N` (config.txt and host `KH1_HOST_GUMHOME`, no new key) gives N homes without the moves: #197's
placement, the A/B switch. `gumhome=8` (the default) has the moves. `0` and `1` draw every hit at home 0, as before.
The host has `KH1_HOST_GUMRECENT=N`, which leaves a copy in place if it was made within the last N vertices of the
head. It is a guard against an entry wanted at two places in the order, which would move every frame. The flight
shows no such entry, so the default is 0. With 4,096 it left 1,070 Gummi refusals; with 1,024, 308; with 256, 284.

### Host evidence

ARM build (`tools/vita/build.py --linux-arm`, kh1-armx, qemu-arm-static), tests/host/pads/gummi_en.txt to frame
9,000, `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1 KH1_HOST_TRACE=2 KH1_HOST_VU1=1 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=1000
KH1_HOST_NATVBCHECK=1 KH1_HOST_CLOCK=1`, the card with saves 04-06. Logs in the worktree's `build/s1/build/r207/`,
not kept in Git. The whole run's natvbjoin counts:

| | gumhome=0 | gumhome=-8 (#197, before) | gumhome=8 (this change) |
| --- | --- | --- | --- |
| **gummore=3** (the default): no room, all runs | 8,073 | 16,753 | **8,156** |
| of them the Gummi's | 0 | 8,680 | **83** |
| cached runs joined | 563,859 | 731,532 | **740,129** |
| a home before the draw's matrices' end | 339,830 | 163,477 | 163,477 |
| copies made (moves included) | 0 | 1,818 | 5,140 |
| GS commands in frame 9,000 | 1,205 | 977 | 959 |
| **gummore=0**: no room, all runs | 8,073 | 19,267 | **8,161** |
| of them the Gummi's | 0 | 11,194 | **88** |
| cached runs joined | 562,126 | 726,919 | **738,025** |
| copies made | 0 | 1,774 | 5,426 |
| GS commands in frame 9,000 | 1,094 | 867 | 849 |

The `gumhome=-8` column is the same as before this change in every count: the base build (today's `autopilot` head)
with `gumhome=8` gave 16,753 / 8,680 / 731,532 (gummore=3) and 19,267 / 11,194 / 726,919 (gummore=0). With `gummore=3`,
the moves were 3,189 copies moved and 193 home-0 copies made, and 446 hits were left out of order. The host lines
(at the run's end; the second counts only with the moves on):

    kh1-host: natvbjoin the Gummi's no room by cause: uniform ring's head U, its slot S, indices I; an entry before the
    draw's first (home 0 A, a home past 0 B), too far after it (home 0 C, past 0 D); index ring R
    kh1-host: gumhome=8: hits that may join from their draw's first entry: of the same entry ... ; copies moved into
    reach M, home-0 copies made H, hits left out of order O (... moved recently); entries' bytes drawn from a frame: ...

**The Vita's join rule** (`KH1_HOST_NATVBREB=1`, as host/vita/main.c sets it): with #197's placement the Gummi's "no
room" was 1,952 (14,801 runs joined by moving the base back, 3,205,182 indices raised). With the moves it is
**60** (8,096 runs joined by moving back, 544,476 indices raised), and 837,219 runs were joined.

**Correctness.** natvbcheck finds 0 indices outside their run's matrices (68,367,432 checked with gummore=3, 58,334,520
with gummore=0) and 0 runs' matrices that differ in their draws, in every run. The GS digests (state, memory,
registers) at frames 1,000-9,000 are the same as the base build's in every run. Only the command counts differ. The
moved copies are byte copies of the same entry at the same home, so the draws read the same vertices.

### #253

This change does not give wide entries (more than 32 matrices) homes. They still take home 0 only, and the 163,477
"a home before the draw's matrices' end" refusals with `gummore=3` (against 46,636 with `gummore=0`) are unchanged.
#253 stays open for that.

### What the console should show

On the `gummi` route, the watchdog's Gummi natvbjoin line ("N no room") should fall to near 0 in the flight's windows.
With natvbreb on, the Vita had about a fifth of the host's refusals before, so the gain is smaller there. "copies made"
rises by the moves (a few hundred over the flight, not thousands a window). `gumhome=-8` gives the comparison.

### New work found

- host/vita/main.c's comment on `gumhome=` does not describe the negative values. The Vita has no line for the moves
  (`kh1_natgumhome_mv`) or for the Gummi's "no room" by cause (`kh1_cmd_natvb_groom`). Both are outside this change's
  files.
- The host run's other 8,073 "no room" refusals (not the Gummi's) are runs whose entry lies before the draw's first
  one. With `KH1_HOST_NATVBREB=1` all but 60 of the run's refusals join. On the host they could be kept in order the
  same way, but the Vita joins them already.

## #254: the console's A/B, and `gummore=0` the default

2026-11-21, 0.8.248 (PR #255's head, `c9ea5ca0`) on the Vita, from `runtime/hw-pr255/` (`gummi_vita.txt`, the owner's
config.txt with `gumparts=1` and the `gummore=` line, one run each). Flight frames 6,500-9,000, 31-32 windows of 2 s:

| | `gummore=3` | `gummore=0` |
| --- | --- | --- |
| pictures/s | 19.1 | 19.1 |
| game thread ms a window | 1,608 | 1,571 |
| GS worker ms | 895 | 876 |
| GPU thread ms | 1,276 | 1,205 |

The game thread limits the flight. With `3` it did not get faster: the parse #198 removes is small next to the rest of the
game thread's work in the flight. The extra draws of the entries with more than 32 matrices (above) cost the GPU thread
about 6%. So **`gummore=0` is the default** (host and Vita; `kh1_natvbgum_more` in natdraw.c), and `gummore=3` stays as
the switch. #207's ring-order copies (`gumhome`) work with either value.

## #241: the console's old-path hits, and #206's reason line in the Vita log

2026-11-22. #211 found about 2,880 natgummivb hits a window taking the old path (fills written) on the console
(`runtime/hw-pr210/dg-on`: `natgummivb=1:` 21,740 hits against `gumskip=1:` 18,861 without their fills), none on the
host, and #206's reason line (`kh1-vu1: gumskip:`) missing from that log. Files: host/vita/main.c (the watchdog line),
host/port/vu1.c (a comment).

### The reason: `dg-on`'s build had no #206

`dg-on` ran 0.8.226, `autopilot-17f0f171.vpk` built from `c9229821`. #206 (`fa1aeb82`, the queue of 32 unpacks for
Gummi batches, and the reason count with its line) is not an ancestor of that commit. So that build still held at most
8 unpacks a batch, and its old-path hits were #206's case on the host before the change: "a later unpack and the queue
full" (the largest flight batch holds 15). The reason line was missing for the same reason: the code that prints it was
not in the build. It does reach the Vita log when it exists: printf goes to kh1.log (host/vita/main.c's `vpk_logv`).

Every later run has no old-path hits. Totals over each run (the two lines' per-window counts differ by a few hits from
when each counter is read; over a run they match):

| run | build | natgummivb hits | drawn without their fills | old path |
| --- | --- | --- | --- | --- |
| `hw-pr210/dg-on` (console, gumparts=1) | 0.8.226, before #206 | 21,740 a window | 18,861 a window | ~2,880 a window |
| `hw-pr255/gummi-g0` (console, gumparts=1, gummore=0) | 0.8.248 | 580,920 | 580,922 | **0** (`kh1-vu1: gumskip:` 467,108 / 0) |
| `hw-pr255/gummi-g3` (console, gumparts=1, gummore=3) | 0.8.248 | 735,030 | 735,039 | **0** (589,940 / 0) |
| `$RUNS/batch-41/gummi` (Vita3K) | batch 41 | 595,580 | 595,583 | 0 |
| `$RUNS/auto-241-1/gummi` (Vita3K, gumparts=1) | this branch, 0.0.69 | 633,230 | 633,231 | **0** (every window's `why:` line 0) |

There is nothing left to hold: every natgummivb hit on the `gummi` route is already drawn from its held unpacks, on the
console and in Vita3K. No hold path was added, so there is no new switch and no check-mode run to compare.

### The line: per window, opt-in

#206's own line prints every 16,384 old-path hits and every 262,144 Gummi batch runs, so on the Vita it appears two or
three times a run and says nothing about a window. With `gumparts=1` (and `gumskip` on) the watchdog now prints, in each
window with held Gummi batches, the window's count:

    kh1-vita: gumskip=1 why: N hits with their fills: masked unpack held but not taken A; not held: in pieces B, queue
    full C, other D; written before the run: a later unpack and the queue full E, a later unpack not held F, the send's
    end G, natcall's owed I, other J; P masked unpacks in pieces; at most M unpacks held (the run so far)

The counts are vu1.c's `kh1_vu1_gs_why` (#206, unchanged), differenced per window; M is the run's peak. Off by default:
without `gumparts=1` the block costs a few loads a watchdog tick. Read it next to `natgummivb=1:` and `gumskip=1:`: N
is the window's hits by the old path. On this branch's Vita3K run every flight window reads N 0 with at most 15
unpacks held.

### Checks

- `make test` (macOS, testlock): exit 0, `$RUNS/auto-241-1/make-test.log`.
- Vita3K `gummi` route with `gumparts=1`: exit 0 (`result=stop`, frame 9,000), `$RUNS/auto-241-1/gummi/kh1.log`.

### New work found

- A worktree build without an ISO in reach (`--iso`, `$KH1_ISO`, `runtime/ux0/data/kh1/kh1.iso`, `out/en.iso`)
  silently builds the VPK without wm.x / gb.x, so the Gummi programs run on the interpreter and natgummivb counts
  nothing. Worth a hard error (or a loud line in `make vpk`'s summary) for benchmark builds.

## #249: a hit's matrices kept from the hit before (`gumhand`)

2026-11-22. #211's new work and #248's counts left two candidates for the hits' hand-over: one GS-queue op a hit for
its payloads and kicks, or keeping the last hit's matrices when their inputs did not change. Files: host/port/vu1_draw.h
(`ndg_mats`, `ndg_mats_keep`, `ndg_mats_full`, `ndg_hit`, the `gumparts=1 by entry:` line, `kh1_vu1_gumhand_line`),
host/port/natdraw.c (`kh1_natvbgum_at`, `gum_hcmp`, the switch), host/vita/main.c and host/null/main.c (the switch and
the lines).

### Pricing first

The console's `gumparts=1` run on 0.8.248 (`runtime/hw-pr255/gummi-g0`, `gummore=0`, the default since #254), medians of
the 24 windows with more than 15,000 natgummivb hits:

| a 2 s window | |
| --- | --- |
| hits | 23,153 |
| a hit: items, kicks, GS queue ops | 1.2, 0.4, 1.6 |
| the hits' parts: matrices (`ndg_mats`) | 140.5 ms (6.1 µs a hit) |
| home (`kh1_natvbgum_at`: two memcmps of the matrices, the copy's lookup) | 77 ms (3.3 µs) |
| payloads (pool rooms, the payload copies, `nat_sum`, the queue ops) | 109.5 ms (4.7 µs) |
| clock reads a timed hit (#248: ~0.7 µs each, about one in each part) | 10.2 |

- **One op a hit** saves at most 0.6 of the 1.6 queue ops (1.0 for the items, the kicks folded in). A queue op is
  gsqueue.c's `q_put`: a header and a copy of two qwords, or, when the op before was the same function, only the copy
  (ops already join there; the kicks between items are what start new ones). The payloads part also holds the pool
  rooms, the stubs' and the matrices' copies into each item and `nat_sum`, which one op would keep. Even if the whole
  payloads part were queue ops, 0.6 / 1.6 of it is 41 ms a window; the op's own share of it is a few hundred ns, so
  about 3-10 ms a window (not measured). It also needs a new worker op that unpacks a hit into `nat_one` and `w_kick`
  calls in order, for that.
- **The matrices** are the largest of the three parts, and the home's two memcmps compare the same matrices again. So
  this change does the second candidate and leaves the first (see "New work found").

### How it works

`ndg_mats` builds a hit's matrices: matrix 0 is vf01-04, matrix 1 the light rows from vf05-07, and each colour block
b is the multiplier qword at its address (`ndg_vq` on #196's path) times the colour rows from vf08-12. So matrices 0 and
1 and the colour rows depend on vf01-12 alone, and block b on those and on its multiplier qword alone, wherever it is
read from.

- **vf01-12 kept.** `ndg_mats_keep` keeps the vf01-12 it last built matrices 0 and 1 from. A hit with the same ones
  leaves `ndg_mt[0..1]` as they are and uses the kept colour rows, and skips the light and colour checks (they passed
  for those registers).
- **Blocks kept by position.** Each block position keeps the multiplier qword its block was made from, for the
  vf01-12 generation it was made in. A hit whose multiplier at that position is the kept one leaves the block as it
  is.
- **Blocks kept by value.** A block whose position missed looks its multiplier up in 64 direct-mapped slots of this
  generation's blocks, and copies the 64 bytes when it is there. The multiplier qwords are still read (through
  `ndg_vq`): only the arithmetic and the stores are saved. The scroll rows (`gummore` bit 0) are made every time.
- **gumhome's memcmps.** `ndg_mt` gets a version that changes whenever anything in it is written. A hit whose
  matrices were not written since the hit before (and as many) tells `kh1_natvbgum_at` so (`same`): its matrices are
  then the ones in `gh_m` (when the call before went past the early return), and the comparison with the draw's first
  matrices `bm` is the one the call before made or set. Neither memcmp is made again.

The per-item copy of the matrices into each payload (`kh1_natvbgum_payload`) stays: pipes.c reads every payload's own
matrices, and a payload that pointed at the one before's would be a change on the GPU thread's side, outside this
change's files. With 1.2 items a hit it is about one copy a hit either way.

**Switch:** config.txt `gumhand=` (host `KH1_HOST_GUMHAND`; `KH1_HOST_FORK_GUMHAND=A,B,...` for fork children, its
counts from the fork): **1 the default**, `0` every hit's matrices made whole and both memcmps made (the A/B switch),
`2` the check mode: the matrices are made whole as well and compared with the kept ones, the memcmps are made and
compared with what the hit before said, and the whole matrices and the memcmps' results are used.

The line, on the Vita a window (whenever a hit's matrices were made) and on the host at the end:

    kh1-vita: gumhand=1: N Gummi hits' matrices made: A of them all kept (nothing written), V read vf01-12 anew;
    colour blocks K kept (P of them from another position), M made; gumhome's memcmps of the matrices C made, S
    skipped; check mode: matrices X compared, D differ, memcmps Y compared, E differ

With `gumparts=1` the `by entry:` line's hand-over part also gives, a hit: the colour blocks made and kept, gumhome's
memcmps made and skipped, and how many hits kept all their matrices.

### Host evidence

ARM build (`tools/vita/build.py --linux-arm`, kh1-armx, qemu-arm-static), tests/host/pads/gummi_en.txt to frame 8,100
(the flight's hits are at 7,200-8,100) with the card of saves 04-06 and `KH1_HOST_VITALIKE=1 KH1_HOST_NATIVE=1
KH1_HOST_TRACE=2 KH1_HOST_VU1=1 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=500 KH1_HOST_HANDDIG=1 KH1_HOST_CLOCK=1
KH1_HOST_GUMPARTS=1` (whole runs with the GS queue: fork children have none, #248). Logs in the worktree's
`build/s2/build/r249/` (f0, f1, f2), not kept in Git.

| frames 0-8,100, 355,525 hits | gumhand=0 | gumhand=1 | gumhand=2 |
| --- | --- | --- | --- |
| a hit: matrices 0 and 1 made (vf01-12 read anew) | 1.00 | **0.39** | 0.39 |
| a hit: colour blocks made | 2.39 | **1.71** | 1.71 (+ made whole) |
| a hit: colour blocks kept (by position / by value) | 0 | 0.47 / 0.21 | the same |
| hits with nothing written (all kept) | 0 | 126,121 (35 %) | the same |
| a hit: gumhome's memcmps made / skipped | 0.87 / 0 | **0.42** / 0.45 | 0.87 / 0 |
| check mode: matrices compared, differ | | | 355,525, **0** |
| check mode: memcmps compared, differ | | | 161,338, **0** |
| a hit: items, kicks, GS queue ops | 1.2, 0.4, 1.6 | the same | the same |
| hand-over digests (`KH1_HOST_HANDDIG`, 8,100 frames) | | the same as gumhand=0 | the same |
| GS digests (state, memory, registers; 16, frames 500-8,000) | | the same | the same |

The time does not show it on the host: with f0 and f1 run side by side, the hits' `matrices` part reads 1,303 and
1,316 ms and `home` 653 and 659 ms. Under qemu a hit's matrices are mostly the multiplier reads (`ndg_vq`, kept here)
and the part's own clock read (a system call under qemu, about one a timed hit, x8), not the float arithmetic that is
saved. An earlier pair without the value lookup (the first commit, `build/s1/build/r249/` h0 / h1) had the same
digests.

### Vita3K

The `gummi` route (`gummi_vita.txt`, `mc=ux0:data/kh1/mc-autopilot cdasync=0 snd=0 frames=9000`), this branch's VPK
(0.0.69, SHA-1 75997011), into `runtime/autopilot/runs/auto-249-1/`. Every run reached the stop line (exit 0). The
windows' `gumhand=` lines summed over the route; the counts per hit are what count, since Vita3K's timing is not the
console's:

| whole route | gumhand=0 (`gummi-h0`) | gumhand=1 (`gummi`) | gumhand=2 (`gummi-h2`) |
| --- | --- | --- | --- |
| hits' matrices made | 570,343 | 599,172 | 596,828 |
| a hit: matrices 0 and 1 made | 1.00 | **0.36** | 0.37 |
| a hit: colour blocks made | 2.46 | **1.70** | 1.70 (+ made whole) |
| a hit: colour blocks kept (of them by value) | 0 | 0.76 (0.29) | 0.76 (0.29) |
| hits with nothing written | 0 | 203,050 (34 %) | 202,250 |
| a hit: gumhome's memcmps made / skipped | 0.84 / 0 | **0.40** / 0.43 | 0.84 / 0 |
| check mode: matrices compared, differ | | | 596,827, **0** |
| check mode: memcmps compared, differ | | | 258,639, **0** |

With `gumparts=1` (`gummi-h1p`, `gummi-h0p`) a hit has 1.2 items, 0.4 kicks and 1.6 GS queue ops either way, as on the
console. The `tt` route (`tt`) also reaches its stop line; it has no Gummi hits.

### What the console should show

On the `gummi` route's flight windows (frames 7,200-8,100): the `gumhand=1:` line with about a third of the hits all
kept and about 0.4 memcmps a hit; with `gumparts=1`, the hits' `matrices` part and `home` part lower than
`hw-pr255/gummi-g0`'s 140.5 and 77 ms a window. How much lower is not measured: the multiplier reads stay, and the host
cannot time the arithmetic. If the float work is most of the 6.1 µs a hit, a third to a half of the matrices part
goes (some 40-70 ms a window of the game thread, the flight's limit); if the reads are, much less. `gumhand=0` is the
A/B, one restart each, without `gumparts=1` for the time (`vu1:` and `walk split`'s VIF1).

### New work found

- **One op a hit** (this issue's first candidate), not done: priced above at a few ms a window. If it is still wanted,
  a worker op beside `w_native_dir` that takes a hit's items and kicks in order (the kicks' qwords inline) would do it.
- **The payloads' matrix copies.** Each payload carries its own matrices (`kh1_natvbgum_payload`, up to 2 KiB). A hit
  whose matrices are the hit before's (`same` above: about a third of the hits, by the version) could hand over a
  payload that reuses the last payload's matrices, if pipes.c (the GPU thread's reader of program 100's payloads)
  took such a flag. That is a pipes.c change, outside this issue's files.
- **The multiplier reads.** With the arithmetic kept, the colour blocks' cost left is `ndg_vq`: for C1 batches the
  multipliers sit at 992 + blk; when that is not in the held unpacks (not counted here), each read searches all of them
  twice before it falls back to VU memory. A count of where the reads land, then a "not held" bit for 992-1023 per batch
  run, would say whether those reads can be plain loads.

## #278: a known batch's raw hash kept between full hashes (`gumhash`)

2026-11-23. Candidate 1 of #277's profile (docs/gummi-flight-profile.md). On the console the raw hash in a Gummi hit
(`ndg_rawhash`) is 245 ms of each 2 s window of the Warp Hole flight, 13 % of the game thread and 43 % of a hit. It is
the first and only read of the batch's held DMA source words, about 1 KiB a batch, so it is most likely cache misses.
Files: host/port/vu1_draw.h (`ndg_hashk`, called where `ndg_skip` called `ndg_rawhash`), host/vita/main.c and
host/null/main.c (the switch and the lines).

### How it works

The raw hash covers each held unpack's code, length, address from the batch's base, CL / WL, sign, MASK / ROW / COL
and its words. Everything but the words lives in the held unpacks' own records (`nc_q`), which are hot. `ndg_hashk`
keys a batch run on those records plus each held unpack's EE address, and on gumknown's key (the masked unpack's EE
words, the kind, the number held). A two-way set of 2,048 keys keeps the last full hash, the frame it was taken, how
many frames in a row it came out the same, and a `vol` mark.

The words are hashed in full:

- on a key's first sightings, until 3 frames in a row hashed the same;
- for 60 frames after a room change or a disc read (natgridhash's rule, the same `kh1_room_changes` +
  `kh1_host_cd_reads` stamp as natgrid.c and natonepin);
- every frame from then on for a key whose words were once found changed under it (`vol`);
- one frame in N otherwise, the keys in turn (`(frame + slot) % N`).

The other frames take the kept hash, so no word is read. That hash then keys gumknown's verdict and natgummivb's entry
lookup exactly as a full hash would.

**What it can miss.** Nothing tracks EE writes to a batch's source words. If the game rewrote a known batch's words in
place, at the same address and length, and outside the 60 frames after a load, the kept hash would draw the old entry
for up to N - 1 frames. That rewrite would show on the next full hash, and the key would then be hashed every frame
(`vol`). The old full hash caught it on the same frame. The Gummi batches are the models' prebuilt chains in wm.x's
loaded data, so a rewrite like that should not happen. The check mode is there to show it doesn't: it counts every
frame where a kept hash would have been wrong.

**Switch:** config.txt `gumhash=N` (host `KH1_HOST_GUMHASH`):

- **8 is the default.**
- `0` (or `1`) hashes every frame as before. This is the A/B switch.
- `2` is the check mode. It hashes every frame and uses the full hash, and wherever the rule (with N = 8) would have
  kept the hash, it compares the kept one with the full one. It prints `kh1-vu1: gumhash=2: a kept Gummi batch hash
  differs ...` the first time they differ.

The line, on the Vita every watchdog window that hashed a batch, and on the host at the end (with `KH1_HOST_CLOCK`):

    kh1-vita: gumhash=8: H Gummi batch hashes taken (F first sightings, L after a load, V of batches seen changed),
    K kept; C batches seen changed; check mode: X kept compared, D differ

`gumparts=1`'s `hash` part is the time from gumknown's set-up to the hash's end. It now includes the key, and a kept
hash costs only the key. The `qwords hashed` count in the `gumparts=1:` line still counts the held words of every
lookup, hashed or not.

### Host evidence

ARM build (`tools/vita/build.py --linux-arm`, kh1-armx, qemu-arm-static) of this branch and of its base (`7efd5ea7`),
gummi_vita.txt to frame 9,000 with a copy of `runtime/vita-mc0`, with `KH1_HOST_VITALIKE=1 KH1_HOST_TRACE=2
KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1
KH1_HOST_QUIET=1 KH1_HOST_SCENELOG=1` (docs/gummi-flight-profile.md's set), plus `KH1_HOST_CLOCK=1
KH1_HOST_GSQ_CHECK=500 KH1_HOST_HANDDIG=1` for the digest runs and `KH1_HOST_GUMPARTS=1 KH1_HOST_CLOCK=1` for the
time runs. The logs are in the worktree's `build/r278/`, not kept in Git.

| frames 0-9,000, 753,034 hash calls (635,807 hits) | base | gumhash=0 | gumhash=8 | gumhash=2 |
| --- | --- | --- | --- | --- |
| full hashes | all | all | **91,021** (12 %) | all |
| of them first sightings / after a load / changed keys | | | 34,688 / 18,079 / 0 | the same |
| kept hashes (no word read) | 0 | 0 | **662,013** (88 %) | 0 |
| keys seen changed | | | 0 | 0 |
| check mode: kept hashes compared, differ | | | | 662,013, **0** |
| GS digests (state, memory, registers; 18, frames 500-9,000) | | | the same as base | the same |
| hand-over digest at 9,000 (1,718 hand-overs) | 8d2abc57 | | 8d2abc57 | 8d2abc57 |

The `gumparts=1` time runs (`h0p`, `h8p`, side by side), the whole route:

| ms under qemu | gumhash=0 | gumhash=8 |
| --- | --- | --- |
| the hits' `hash` part | 2,239 | **1,303** |
| hits without their fills | 11,071 | 10,070 |
| `gumparts=1:` the hash and lookup | 5,094 | 4,158 |

Host memory is fast, so qemu shows the hashing arithmetic saved and not the cache misses. What stays in the part is the
key over the held unpacks' records and the part's own clock read (a system call under qemu).

### Vita3K

The `gummi` route (`gummi_vita.txt`, `mc=ux0:data/kh1/mc-autopilot cdasync=0 snd=0 frames=9000`), this branch's VPK
(0.0.68), into `runtime/autopilot/runs/auto-278-1/`. Every run reached the stop line (exit 0). The windows' `gumhash=`
lines, summed over the route:

| whole route | gumhash=8 (`gummi`) | gumhash=2 (`gummi-h2`) | gumhash=0 (`gummi-h0p`) |
| --- | --- | --- | --- |
| full hashes | **106,746** (14 %) | 104,618 + every kept one | all |
| of them first sightings / after a load / changed keys | 38,107 / 22,127 / 0 | 37,202 / 22,127 / 0 | |
| kept hashes | **632,857** | 0 | 0 |
| keys seen changed | 0 | 0 | |
| check mode: kept hashes compared, differ | | 621,095, **0** | |

`gumparts=1` (`gummi-h0p`, `gummi-h8p`), 74 windows, about 585,000 hits each. **This is Vita3K time, not console
time.** Vita3K runs on the Mac's CPU and memory, so it shows neither the A9's cache misses nor the console's
milliseconds:

| ms over the route, Vita3K | gumhash=0 | gumhash=8 |
| --- | --- | --- |
| the hits' `hash` part | 339 | **275** |
| the `hash` part's share of the hits' time | 18.9 % | **13.9 %** |
| hits without their fills (whole) | 1,798 | 1,977 (the other parts read higher in this run: run-to-run noise) |

**Pictures.** Window captures at `hold=7200,7400,7650,7900,8150,8390,8600,8900` (`gummi-cap`, gumhash=8) are
pixel-identical to the same captures with `gumhash=0` (`gummi-cap0`) and with the base build's VPK
(`autopilot-5d391d1d.vpk`, `gummi-capbase`). The ship is drawn at 7200, 7900, 8150 and 8900. 8390 is a full-screen
flash in every build.

### What the console should show

On the `gummi` route's flight windows (frames 7,200-9,000), the `gumhash=8:` line should show about 12-14 % of the
hash calls taken in full and the rest kept, with `gumhash=2`'s check mode at 0 differ. With `gumparts=1`, the hits'
`hash` part should be lower than 0.8.248's ~245 ms a window (`runtime/hw-pr255/gummi-g0`). If the hash's cost there is
the cold words' cache misses, as #277 reads it, up to ~7/8 of it goes, and what is left is the key over the held
unpacks' records (hot) and the full hashes. That has not been measured on the console. `gumhash=0` is the A/B: one
restart each, without `gumparts=1` for the frame rate.

### New work found

- **Vita3K's flight at frames 7,400 and 7,650 is broken in the base build too.** The ship is missing, and large
  stretched triangles and a misplaced HUD half cover the screen (`gummi-capbase/win-7400.png`, `win-7650.png`). #205's
  captures of the same frames on `autopilot-3192103d.vpk` (`runtime/autopilot/runs/auto-205-1/g-cap2/`) showed the
  ship and the Warp Hole normally. So something between those two builds changed these frames, at least in Vita3K.
  This change does not cause it: its captures match the base's pixel for pixel. Not yet checked on the console.
