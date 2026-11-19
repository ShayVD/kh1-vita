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
