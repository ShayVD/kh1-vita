# Destiny Islands room 3: the day's-end cutscene played whole (#217)

2026-11-19, branch `auto/217-1`. The owner's Vita runs of build 0.8.226 (`runtime/hw-manual-20261119-di/kh1.log` and
`.../hw-manual-20261119-di2/kh1.log` in the main checkout) play the first day's end event in world 1 room 3
(entrance 10, the islet at sunset; `di04_n041` / `n043` / `n042.evm`, voices `di_009`-`di_012`, then Disney Castle) at
a median of 46.5 pictures a 2 s window (23/s). The limit is the game thread on core 0: 1.87-1.93 s of CPU in every
2 s window. In the window at frame 5,466 of the first log the game thread's time is 1,245 ms of "the rest (the game's
code)" and 758 ms of DMA walks, 401 ms of them renderer B's mesh (`walk by kind: B mesh 401 / 261`). The frame's
commands (801 ms) are on the GPU thread (core 2) and the GS worker on core 1; neither is waited for.

This is not #180's skip run (`docs/di-room3-game-stall.md`): here the event plays, nobody presses START, and its
effects step normally (`ppp.steps` ~1 a frame).

## Stage 1: the route and the benchmark scene

`tests/host/pads/di3_scene_vita.txt` is `di3_skip_vita.txt` without its START: the card's newest save loaded,
`goto=1,3,10` asks for the room as its door does, the event starts at once and, with no input, plays to Disney
Castle. `skipscenes=1` stays in the config as on the other goto routes; only START skips, and the script never
presses it (the owner's runs had `skipscenes=1` too).

`autopilot/config.json`:

- route `di3scene`: the pad above, `goto=1,3,10`, `mc=ux0:data/kh1/mc-autopilot`, `skipscenes=1`, `cdasync=0`,
  `snd=0`, `frames=7500`, timeout 900 s;
- benchmark scene `di3-day-end-cutscene`: frames 3,300-7,200 (13 perfcount windows, all inside the event).

Vita3K run (VPK `autopilot-95189ff7`, `$RUNS/auto-217-1/di3scene/kh1.log`, exit 0, 140 s): room 3 at 2,838, `kh1-skip:
frame 2850: event starts`, `di04_n041.evm` and `di04_n043.evm` loaded, voices `di_009` to `di_011`, stop at 7,500 still
in the event (the host reaches Disney Castle at ~10,900, past the route's end). Per frame over 3,300-7,200
(`perf_report.py`): 116 draws, 34,692 vertices, 548 VU1 runs (513 native), 15.6 VU1 kicks, 1.2 PPP steps, 95 PPP
particles. The counters swing by window as the event's shots change (28,114-54,847 draws a window).

## Stage 2: the game thread ranked (host, qemu-arm)

**Which profile.** The host's (`KH1_HOST_PCPROF`, `host/null/pcprof.c`), not the Vita's `fnprof`: a `KH1_FNPROF=1`
build is a VPK build, which this batch's workers do not make. ARM Linux build of `auto/217-1`'s base (91ebff70;
`python3 -I tools/vita/build.py --linux-arm`, kh1-armx, qemu-arm-static), the route above to frame 7,500:

```
KH1_HOST_ISO=out/en.iso KH1_HOST_MC=<copy of mc-autopilot> KH1_HOST_GOTO=1,3,10 KH1_HOST_SKIPSCENES=1
KH1_HOST_SCENELOG=1 KH1_HOST_VITALIKE=1 KH1_HOST_PAD=tests/host/pads/di3_scene_vita.txt KH1_HOST_FRAMES=7500
KH1_HOST_PCPROF=3300:3900:pcprof.txt
```

The host plays the same event at the same frames as Vita3K (room 3 at 2,838, the event at 2,850). 38,160 samples
(ms of the game thread's CPU under qemu) over frames 3,300-7,200, ranked with `tools/host/pcprof_ra.py` (a sample on a
call's return address counted as the callee's: qemu delivers the signal at the end of a translation block, so a NEON
callee's time lands on its caller's next instruction):

| % | samples | function | what |
| --- | --- | --- | --- |
| 15.3 | 5,837 | `kh1_vu0rn_func_001b3870` | the model builder's native form (the host runs `b3870gpu=0`; the Vita's 1 hands 824 of 1,014 calls a window to the GPU, so this row is smaller there) |
| 14.5 | 5,520 | `func_00162c5c` | a 4x4 product (NEON override); **5,008 samples (13.1 %) from `func_001636d0`**, 204 from `func_001655e0`, 188 from `func_00162d00` |
| 7.9 | 3,000 | `func_00162cd0` | P21, a bone's angles to its matrix (NEON override, cos / sin memo) |
| 6.9 | 2,648 | `clip8` | the map grid cell's eight-corner clip (`func_00107ab8`'s NEON form) |
| 5.6 | 2,139 | `sceVu0MulMatrix` | 952 from `func_00183be0`, 437 `pppKeZCrctShpFrame`, 341 `pppKeDMatFrame` (the effects: #215's) |
| 3.4 | 1,307 | `func_00162848` | a point through a matrix (NEON override); 1,171 from `func_001636d0` |
| 3.3 | 1,261 | `func_001a9c30` | |
| 2.8 | 1,068 | `mdldraw_neon` | a model's bone matrices through the camera (override) |
| 2.7 | 1,044 | `func_00164768` | a motion key curve (623 from `func_001655e0`) |
| 2.7 | 1,021 | `kh1_vu0rn_func_001b8198` | the sprite / trail builder's native form (the effects' trails) |
| 2.6 | 984 | `func_00182ec0` | an effect's step (PPP: #215's) |
| 1.9 | 730 | `sceVu0ScaleVectorXYZ` | 499 from `func_001636d0` |
| 1.5 | 593 | libc / libm | |
| 1.5 | 568 | `sceVu0ApplyMatrix` | mostly the effects |
| 1.5 | 555 | `func_0015fd20` | mdlgs: a model's bone matrices into its packets |
| 1.3 | 480 | `func_001655e0` | the motion's pose builder |
| 1.3 | 479 | `kh1_ovr_cap_on` | the host's override capture test (not in the Vita build) |
| 1.2 | 477 | `func_001636d0` (self) | the skeleton's pass |
| 1.0 | 389 / 349 / 207 | `sceVu0RotMatrixZ` / `X` / `Y` | |
| 0.7 | 270 | `func_001627d0` | |

**By subsystem.** The skeleton (`func_001636d0` with what it calls: `func_00162c5c` 5,008 + 92, `func_00162cd0`
3,038, `func_00162848` 1,171 + 118, `sceVu0ScaleVectorXYZ` 715, its own 477; and the motion `func_001655e0` 480 with
`func_00164768` 1,044) is **~12,100 samples, ~32 %**: the largest row, as it was on the Vita's 0.8.171 `fnprof` at the
island (docs/game-thread-tables.md: ~14-18 % of the game thread's running samples there, the largest row of the game's
own code). Then the model builder `b3870` (15 % here, overstated: see the table), the map's `clip8` (7 %) and the
effects (PPP and its `sceVu0MulMatrix` / `ApplyMatrix` calls, ~10 %, left to #215).

#226 later added `KH1_HOST_B3870GPU` (on by default with `KH1_HOST_VITALIKE=1`): the GPU calls' projection is left
out of the host's profile, as on the Vita, and b3870 ranks at 12.0 % instead of 16.3 %, still second
(docs/native-b3870.md, "Host profiles").

qemu emulates each NEON / VFP instruction with a helper, so float-heavy NEON code weighs more here than on the A9:
the shares rank where the work is, they are not the Vita's milliseconds. The Vita's own split (owner's logs, the
median of 75 cutscene windows): "the rest" 1,243-1,280 ms, DMA walks 687-689, renderer B's mesh 323-326 of them
(208-212 VU1), `nd_13` 201-212, natone's runs 130-141 and its staleness tests 38-40, grid P3 121-154.

The one call site that stands out is `func_001636d0`'s plain bone: the inner switch's case 0 of its default path (the
bone's angles to its local matrix, the product with its parent's, the three scaled rows and the position), which
alone takes the 5,008 samples of `func_00162c5c` at one return address (0xf35f8 in this build) and the 1,049 of
`func_00162848` at another.

## Stage 3: the skeleton's plain bones in one piece (`neon=` bit 10, "ik")

`host/ovr/ik.c` overrides `func_001636d0` (`host/ovr/overrides.tsv`, bit 10 of the `neon=` mask, on by default; the
game's code runs with `neon=0x3ff` on the Vita, `KH1_HOST_NEON=0x3ff` on the host). The function is the draft the
build already links (`nonmatchings/session23-match/s23m3__001636d0_394w_b2.c`, shift/drafts.tsv) with one change: a
**plain bone** (the outer switch's default, the inner switch's case 0, flags `0x01E00003` and the bone-number field
clear; most of a character's bones) is done in one inline piece instead of eight calls:

- its scale, the parent's times its own (`func_001627d0`, xyz);
- its position, the parent's world matrix applied to its translation (`func_00162848`);
- its local matrix from its angles (`func_00162cd0`, unless flag `0x02000000` keeps last frame's);
- the local matrix by its parent's (`func_00162c5c`), rows 0-2 only: the product's row 3 is written over by the
  draft's `vf0` store after the switch and never read, so it is not computed;
- the world matrix's rows 0-2, those rows scaled by the scale (three `sceVu0ScaleVectorXYZ`), and its row 3 the
  position (`sceVu0CopyVector`).

Every step is the form the call reaches today (forms.h's `ovr_apply1` / `ovr_p21` / `ovr_mtxmul` operations when their
`neon=` bits are set, the matching C when they are not), in the draft's order, so the results are the same bits; the
three scalings are NEON multiplies (a denormal operand or result becomes a zero of its sign: forms.h's tolerance).
Every other bone (the IK pairs, the aim bones, the ones with a parent pose or a ground ray) runs the draft's code
unchanged.

**Coverage.** The host prints `kh1-host: ik (neon bit 10): P of B bones done as plain bones` at the end of a run; on
the Vita, `neonprof=1`'s `neon=` watchdog line has the pass's calls (`ik N calls`) and `ik plain P of B bones` a
window.

**Check mode** (host, `KH1_HOST_IKCHECK=1`): each pass runs the game's code first, keeps everything the pass writes
(the bones' scales, world and local matrices, `D_00351E10`'s rows, the animation flags and the object's `xC`), puts
the inputs back, runs the override and compares the bytes. Since #236 it also keeps the joints' matrices the pass reads
(`D_00573F10`: 64 rows, or as many as the joints when there are more) and `D_00574F10` / `F20`, as the motion pass's
check does, keeps models of up to 1,024 bones and 256 joints (it was 256 bones), and counts the passes too large to keep
in its end line (`P passes compared, D differ, S skipped`); the first differences name the part (`x154`, `flags`, ...).

### Measured on the host

ARM Linux build of this branch (kh1-armx, qemu-arm-static), the `di3scene` route to frame 7,500 (logs under the
worktree's `build/r217/`, not kept in Git):

| check | result |
| --- | --- |
| `KH1_HOST_IKCHECK=1` | **42,724 passes compared, 0 differ** (the final build too); coverage `4595399 of 6068920 bones done as plain bones` (76 %). That check passed over models of more than 256 bones without a word: #236's rerun below compares all 52,028 passes (~117 bones a pass) |
| `KH1_HOST_IKCHECK=1`, #236's check (1,024 bones, 256 joints, `D_00573F10` / `D_00574F10` / `F20` kept; `build/r236/check.log`) | **52,028 passes compared, 0 differ, 0 skipped**; the same coverage line, so the same work as #217's run: its check had skipped 9,304 passes (18 %); room 3 at 2,838, the event at 2,850 as before |
| the submission hash (`KH1_HOST_TRACE=2 KH1_HOST_QUIET=1 KH1_HOST_GSQ=1 KH1_HOST_GSQ_CHECK=250 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1 KH1_HOST_NATIVE=1 KH1_HOST_WIDE=1 KH1_HOST_CLOCK=1 KH1_HOST_SUBHASH=1`, with `KH1_HOST_VITALIKE=1`) | base binary (91ebff70), this branch, and this branch with `KH1_HOST_NEON=0x3ff`: all three **7,500 frames (5,043 drawn), 516,971 draws, 2,684,189 KiB of vertices, hash `b92228ef`**, and the same 30 GS digests (state, memory, registers every 250 frames) |
| room changes and `kh1-skip` lines | the same in every run (room 3 at 2,838, the event at 2,850) |

**The game thread's time** (`KH1_HOST_PCPROF=3300:3900`, samples = ms of the game thread's CPU under qemu over frames
3,300-7,200; the two `on` and two `off` runs side by side in one VM, so all four are slower than stage 2's lone run):

| run | samples | the skeleton's pass (with its calls) |
| --- | --- | --- |
| ik on, run 1 / run 2 | 55,388 / 56,007 | ~12,900 / ~13,300 |
| ik off (`KH1_HOST_NEON=0x3ff`), run 1 / run 2 | 60,218 / 60,345 | ~16,800 / ~16,800 |
| **change** | **-7.6 %** (60,282 to 55,698 on average) | **-22 %** |

In a 2 s window (120 frames) that is ~1,855 qemu-ms of game-thread CPU off and ~1,714 on (arith.).

**On the Vita: not measured.** qemu runs each NEON and VFP instruction through a helper, so the calls and moves this
removes are a smaller share of the A9's time than of qemu's; the skeleton was ~14-18 % of the Vita's game-thread
samples at the island on 0.8.171 (docs/game-thread-tables.md). The owner's run should show the game thread's "the
rest" lower in the `di3scene` stretch with the default build than with `neon=0x3ff`, the pictures the same.

## Stage 4: defaults

The override is on by default (`neon=` defaults to every bit), as AGENTS.md asks of new speed-ups once their check
shows no difference: check mode 0 of 42,724 passes, the submission hash and the GS digests the same with it on and
off. `neon=0x3ff` (host `KH1_HOST_NEON=0x3ff`) is its off switch; `neon=0` still turns every override off.

## Stage 5: renderer B's P13 hand-over (#227)

2026-11-19, branch `auto/227-1`. Drawing P13 natively in `natobj=2` is #127's and is not touched here. This stage
makes the existing hand-over cheaper.

**What `nd_13` is on the Vita.** The log's `P13 split: ... ms nd_13` line is `kh1_vu1_p13_parse_us`. In this
cutscene that is almost all natone's P13 chains (`host/port/vu1.c` `bd_draw`), timed whole: the first owner log's
window at frame 5,466 has 251 ms `nd_13` and `natone's time: 48 ms the staleness tests, 182 ms the runs, 25 ms the
hand-off`. It covers 1,772 chains as one, 22,257 packets and 21,044 P13 hits. So a hit costs ~8.6 us in the runs and
~11 us in all. A P13 hit in natone's loop has these parts:

- **lookup**: each packet's entry tested against its key (`kh1_natvb_still_key`), and the chain's words hashed on the
  frames natonepin does not leave it out (`vb_hash`);
- **owe**: the packet's held unpack moved to natcall's owed list (`nc_owe`). The unpack is not written into VU memory
  until something reads it, and then it is written at the send's end. Before this change, an owed unpack was dropped
  only when a later one had the same start and at least its length. Every kept entry was copied (a 68-byte struct)
  each time a packet arrived. When the list passed 8 entries it was written out in the middle of the chain;
- **header and stubs**: the payload's header and stub records copied from the entry, and each stub's sequence number
  set;
- **matrices**: the packet's matrices copied from the chain's words (or a slot);
- **registers**: the three slot matrices the run leaves (64 bytes each), vi06 / vi08 / vi09, I and the counters;
- **hand-over**: the pool room, and per packet the reference plus `nat_sum`'s summary (dmawalk.c `bd_hand`). For P18,
  natonetpl's templates keep that summary; P13's chains have no template, so it was made again every time;
- **owed writes**: the owed unpacks written into VU memory at the send's end (`nc_flush`). This is counted in the
  walk, not in `nd_13`, but it is the same thread's time.

**The split, host.** Profile: ARM Linux build, qemu-arm, the `di3scene` route to frame 7,500, with the native
renderer and the Vita's P13 cache (the hash runs' set plus `KH1_HOST_NATVB13=2`, the Vita's default; the host's is 0)
and `KH1_HOST_PCPROF=3300:3900`. The game thread's samples in natone's hit path are grouped by function and source
line (`build/r227/p13split2.py` in the worktree, not kept in Git). The base binary (`auto/217-1`), frames
3,300-7,200, 71,718 samples:

| part | samples | share of the hit path |
| --- | --- | --- |
| owed and held unpacks written (`nc_flush`, `unpack`; natchain's held ones too) | 594 | (outside `nd_13`) |
| hand-over (`bd_hand`, `nat_sum`) | 480 | 16 % |
| lookup (key tests, hash) | 448 | 15 % |
| owe (`nc_owe` and its struct copies) | 440 | 15 % |
| header and stubs | 430 | 14 % |
| the packet loop's own lines | 355 | 12 % |
| matrices | 338 | 11 % |
| registers | 220 | 7 % |
| chain gate and keys | 207 | 7 % |
| hit path, all but the writes | 2,997 | 4.2 % of the game thread |

Under qemu each part is close to the others. The owe step and its writes together are the largest piece (~1,030),
so they were cut first, then the summaries and the slot copies. On the Vita, `rbtime=2` now splits natone's P13
packets the same way (below); the owner's run gives the A9's own shares.

**The cuts** (`natp13hit=`, host `KH1_HOST_NATP13HIT`, three bits, default 7; 0 is the old code):

- **bit 1, the owed list cut** (`nc_owe_cut`): a new owed unpack that covers part of an older one cuts the older one
  to what it leaves. If the older one starts inside the new one, its head goes. If the new one starts inside it and
  runs past its end, its tail goes. If it lies wholly inside, it is dropped, as before for the same start. Only V4-32
  unpacks with CL == WL are cut, because there a qword is four words. The list is compacted in place, with no copy
  of an entry that stays where it is. A new entry takes only the fields `nc_write` reads. A chain's list now stays at
  about one unpack per TOPS buffer, so the in-chain "full" write-outs mostly go, and fewer qwords are written at the
  send's end. In the run: 125,240 K qwords never written before, 174,470 K after, out of 955,385 owed unpacks;
- **bit 2, the slots as pointers**: natone's P13 loop keeps each slot as a pointer, either to the register or to the
  last load's qword in the chain's words. It writes the slots into VF once, at the chain's end, as natonetpl's loop
  does for P18;
- **bit 4, the P13 chain's summaries kept** (`bd_s13`): a kept P13 chain keeps room in natonetpl's arena for its
  entries' allocation numbers and its payloads' `nat_sum` summaries. `nat_sum` reads only the header and the stubs,
  never the matrices or the sequence numbers, and an entry's header and stubs do not change while it is the same
  live allocation (natonetpl's pinned test). So when every packet's entry is the allocation it was, `bd_hand` takes
  the kept summaries. Otherwise it makes them again and keeps them.

**Checks** (host, logs under the worktree's `build/r227/`):

| check | result |
| --- | --- |
| the owed list, old against new (`KH1_HOST_NATP13HIT=23`, host diagnostics: bit 8 keeps the old list beside the new one and writes both out when the old one would have been full; bit 16, which implies 8, builds each write-out of owed unpacks from both lists and compares VU memory) | **83,730 write-outs compared, 0 differ** (`di3scene` to 7,500, `NATVB13=2`; the same with the build before bit 4) |
| natone against the packet-by-packet path (`KH1_HOST_NATONE=2`, bits 1 and 2: payloads and the VIF1 / VU1 state, VF included, after every chain) | **111,281 chains compared, 0 differ** |
| the kept summaries (`KH1_HOST_NATONETPL=2` with `NATP13HIT=23`: every summary made again and compared) | **0 differ**; 76,410 chains from kept summaries, 44 made |
| a fuzz of the owed list (random V4-32 / V3-32 unpacks, CL != WL now and then, both buffers and random addresses; 20,000 sends, old list against new, VU memory after the write-out) | 0 differ |
| `vu1one_test` (natone against packet by packet, P18 / P11 / P10) | ok |
| the submission hash (#217's set, `KH1_HOST_NATVB13` at the host's 0) | final binary with `NATP13HIT=0` and the base binary: `b92228ef`, as in stage 3. With 7, two runs gave `3491766e` and `cef56286`. At `NATVB13=0` the cuts never run (0 P13 hits, 0 owed unpacks, 0 summaries), so this is run-to-run variation (below) |
| GS digests, every run of this stage (18 runs: on, off, base, `NATVB13` 0 and 2, check modes) | GS memory and registers **identical at all 30 points in every run** |

**The subhash was not stable from run to run in this VM.** While this stage ran, the VM carried 4-6 runs at once.
The same binary with the same switches then gave different subhashes and GS `state` digests. The `state` digest also
hashes gsmem's counters (`target_draws` and the like), so it moves when draws are batched differently; GS memory and
the register file never differed. The variation shows with the cuts off as often as on:

- `NATVB13=2`, full runs: `bfd54dbb` for the base binary, `natp13hit=0` (runs 1 and 3), on (run 3) and the rbtime
  run; `75dba920` for `natp13hit=0` (runs 2, 4, 5), on (runs 1, 2, 4, 5) and both check runs;
- frame 3,300 runs of one binary: `78c3b938` for `natp13hit=0` and for 1; `b79d799e` for another run of 1.

The batching follows timing on the GS side (natvbjoin's "no room" and "a home before the draw's matrices' end" depend
on what the ring still has in flight, and the per-window primitive counts differ between runs from frame 600, before
any P13), not the P13 hand-over. So the check modes above are the exact comparison for this change.

**Measured on the host** (the same binary, `KH1_HOST_NATP13HIT=7` against 0, `NATVB13=2`, pcprof as above; the
pairs run side by side in a VM shared with other sessions, so only the on/off differences within a pair count):

| | pair 4 off / on | pair 5 off / on |
| --- | --- | --- |
| game thread, frames 3,300-7,200 | 54,294 / 53,894 | 55,833 / 55,609 |
| owe | 374 / 243 | 379 / 223 |
| hand-over | 369 / 146 | 374 / 183 |
| header and stubs | 351 / 253 | 301 / 274 |
| matrices | 245 / 267 | 258 / 253 |
| registers | 192 / 214 | 188 / 211 |
| lookup | 398 / 375 | 410 / 444 |
| packet loop, chain gate, other | 464 / 514 | 508 / 523 |
| **hit path** | **2,393 / 2,012 (-16 %)** | **2,418 / 2,111 (-13 %)** |
| owed and held unpacks written | 436 / 360 (-17 %) | 476 / 350 (-26 %) |
| **hit path and writes** | **2,829 / 2,372 (-16 %)** | **2,894 / 2,461 (-15 %)** |

The P13 hits are the same in both runs of a pair (955,385 in each whole run), so the cost per hit falls by the same
share: **~15 % of the hit path with its owed writes**. The owe step falls ~40 % and the
hand-over ~55 %. On qemu the slot pointers show no gain (registers within the noise): they save three 64-byte copies
a packet, which costs qemu little. Two earlier pairs with bits 1 and 2 only gave -4.5 % and -6.5 % for the hit path;
the summaries are most of the rest. The whole game thread falls 0.4-0.7 %, because the hit path is ~4-5 % of it
under qemu, against ~10 % on the Vita (`nd_13` ~200-250 ms of ~1,900 ms a window).

`rbtime=2` on the host (`KH1_HOST_RBTIME=2`, final binary): 954,777 P13 packets timed, owe 3.50 s, header and stubs
2.98 s, matrices 4.06 s, registers 2.30 s of qemu time. Five clock reads a packet weigh heavily there, so read these
only against each other.

**On the Vita: not measured.** qemu weighs each part differently from the A9. The owe step is mostly loads, stores
and 68-byte copies, the summaries are a walk over every record, and the owed writes are VU memory copies, so all
three should cost the A9 at least what they cost qemu. `rbtime=2` (opt-in) now prints `rbtime P13 packets: N, owe,
header and stubs, matrices, registers` per window (only with bit 2), plus the summaries kept and made. The owner's
`di3scene` run (or the event played) with `rbtime=2`, and the default build against `natp13hit=0`, should show
`nd_13` and the `B mesh` walk lower, with the pictures the same.

## Stage 6: a template for renderer B's kept P13 chains (#230)

2026-11-19, branch `auto/230-1` (on #227's `auto/227-1`). After stage 5's cuts the lookup (key tests and hash, 448
samples) was the largest part left of renderer B's P13 hit path.

**What the lookup did.** For each packet of a kept P13 chain, natone tested its entry against the key the hit would
look it up by (`kh1_natvb_still_key`: the cache not reset, the entry live and findable, the words' address, the
count, the program, the colour, F and flags): a call and the entry's key lines a packet. Then, on the frames
natonepin does not leave it out, the chain's words were hashed. P18 / P11 / P10 chains have had natonetpl's template
since 2026-11-13; P13's kept the key test.

**The change** (`natp13tpl=`, host `KH1_HOST_NATP13TPL`, default 1; 0 is the old path, 2 the check mode). A kept P13
chain keeps a template in natonetpl's arena (`host/port/vu1.c` `bd_tpl13_make`): a head a packet (its tag's address and
three words, its entry's allocation number, the image's qwords, the matrix count, the GPU-skin form, and the six
values `kh1_natvb_x13` gives: the three slots' qwords in the packet, vi06's, vi08's and vi09), then each packet's
matrix plan and its payload's image (header and stubs but for the sequence number), and room for the walk's summaries
of its payloads. It is made after a chain passes the old tests. The next time the chain comes, it stands while the
chain's key is the same, the cache was not reset (`kh1_natvb_valid`, once a chain), and each packet's tag address and
words are as they were and its entry is the same live, findable allocation (`kh1_natvb0_pinned`). An entry's fields
never change while it is the same allocation, so that is all the key test said. Then each packet is: its STCYCL and
held UNPACK, the TOPS swap, `nc_owe` as before, the image copied and its sequence number set, the matrices copied by
the plan (from the packet's words, or a slot), the slots kept as pointers to their last load and vi06 / vi08 / vi09
set from the template. The summaries come from the template (as natonetpl's for P18), not from `bd_s13`. The words'
hash (natonepin) is unchanged, and the matrices are prefetched by the template's plan only on the frames the hash is
left out (as the old path's `kh1_natvb_pld_pay2`).

**No entry read while none left the lookup.** natdraw.c now counts the entries that leave the lookup
(`kh1_natvb_unpins`: each `vb_unmap` and each reset). An entry is freed, or its slot reused with a new allocation
number, only after it has left the lookup, so while the count stands, every entry that was live and findable still
is. A template keeps the count from when its entries were last found pinned; when it is the same, the pinned test
(and the entries' cache lines) are skipped and only the tags are compared, words the run reads anyway. When it has
moved, each entry is tested as above and the count kept again. In the run below every P13 chain from a template took
the short test (76,410 of 76,410). A template that fails is dropped and the chain takes the old path, which makes it
again. A chain kept again with other entries drops its template (for P18 too: such a template already failed its
pinned test).

**Check mode** (`KH1_HOST_NATP13TPL=2`): a standing template also runs the old key test, and its image, plan,
allocation number, GPU-skin form and the six `x13` values are made again from the entries and compared. A difference
is counted (`natp13tpl=` line, "check mode: N differed") and drops the template.

**Checks** (host, ARM build under qemu, `di3scene` to frame 7,500, #217's set plus `KH1_HOST_NATVB13=2`; logs under
the worktree's `build/r230/`, not kept in Git):

| check | result |
| --- | --- |
| `KH1_HOST_NATP13TPL=2` (the check mode, every chain from a template tested the old way and its parts made again) | **76,410 chains (954,180 packets) compared, 0 differ**; 44 templates made, 0 dropped |
| `KH1_HOST_NATP13TPL=2` with `KH1_HOST_NATONE=2` (natone against the packet-by-packet path after every chain: payloads and the VIF1 / VU1 state, VF included; its dry passes take the template) | **111,281 chains compared, 0 differ**; the template check 0 differ |
| GS digests (memory and registers at 30 points), 9 runs: on, off, both check runs, both binaries | **identical in every run** |
| the submission hash | not used (#231: not reproducible on the loaded VM). For the record, pair 2's off and on both gave `75dba920`, as did pair 3's off |
| `make test` | passes on macOS and in the `kh1-host-test:1` container (`vu1one_test`, natone against packet by packet for P18 / P11 / P10, ok; `dmawalk_test` PASS) |

**Measured on the host** (one binary, `KH1_HOST_NATP13TPL=1` against 0, `KH1_HOST_PCPROF=3300:3900`, game thread
samples over frames 3,300-7,200, by part as in stage 5; the matrix lines of `kh1_natvb_payload` counted as matrices.
Each pair ran side by side with its check run in a VM shared with another session, so only the differences within a
pair count. "lookup" is now split: "key tests" is the per-packet key test, or the template's tag compare and pinned
test; "hash" is natonepin's words hash; "prefetch" the lookup's prefetches, the entries' and the matrices'):

| | pair 2 off / on | pair 3 off / on |
| --- | --- | --- |
| game thread | 71,555 / 71,527 | 64,812 / 64,884 |
| **key tests** | **226 / 106 (-53 %)** | **207 / 107 (-48 %)** |
| hash | 234 / 274 | 209 / 253 |
| **lookup (key tests and hash)** | **460 / 380 (-17 %)** | **416 / 360 (-13 %)** |
| prefetch | 335 / 387 | 285 / 328 |
| header and stubs | 455 / 398 | 448 / 363 |
| matrices | 360 / 446 | 349 / 402 |
| registers | 274 / 84 | 214 / 93 |
| owe | 295 / 320 | 277 / 301 |
| hand-over | 285 / 268 | 260 / 214 |
| packet loop, chain gate, other | 767 / 755 | 694 / 662 |
| **hit path** | **3,231 / 3,038 (-6.0 %)** | **2,943 / 2,723 (-7.5 %)** |
| owed and held unpacks written | 531 / 510 | 480 / 504 |

The P13 hits are the same in every run (954,180 packets from templates, 76,410 chains). The key tests fall by half:
the call and the entry's lines a packet go, the tag words are compared. The registers fall to a third (the six `x13`
values from the template, not a call a packet). Header and stubs fall ~15 % (one image copy from the arena). The hash
is the same work in both (it moves with qemu's attribution). The matrices and the prefetch rise under qemu: the same
copies and the same prefetch loop as the old path's, now on bd_draw's lines (the old path's were in
`kh1_natvb_payload` and `kh1_natvb_pld_pay2`); they are not more work. The hit path falls 6-7.5 %, ~0.3 % of the
game thread, which is within the run-to-run noise of the whole thread under qemu.

A first binary without the unpins count (each entry's pinned test a packet, and the plan prefetch on every frame)
gave no gain on qemu: the pinned test is a call a packet as the key test was, and the prefetch loop cost more than it
saved there. Both were changed before the pairs above.

**On the Vita: not measured.** On the A9 the key test's cost is mostly the entry's cache lines (the key, live, the
counts: each its own line), which the short test no longer reads; qemu prices those reads at almost nothing, so the
Vita should gain at least the share seen here. `rbtime=2` counts the template's P13 packets in the same `rbtime P13
packets` line (owe, header and stubs, matrices, registers), and the per-window `natp13tpl=` line gives the chains from
templates and those with no entry read. The owner's `di3scene` run (or the event played) with the default build
against `natp13tpl=0` should show `nd_13` lower with the pictures the same.

## Stage 7: the template payload written in one pass, P13 before the shape test, P18's pinned test (#232)

2026-11-20, branch `auto/232-1` (on #230's `auto/230-1`). After stage 6, the largest parts of renderer B's P13 hit
path under qemu were the matrices, the header and stubs, and the packet loop. A per-line profile of #230's binary
(frames 3,300-7,200) put them on three lines of the template loop: the image `memcpy` (a libc call a packet, ~250
samples), the sequence numbers set in a second pass over the stubs (~80), and the matrix copies (~450). gcc made each
64-byte matrix copy a loop of single-word loads and stores, because the `u32` arrays only promise 4-byte alignment.
Three changes, each with an off switch and a check mode:

**1. `natp13pay=` (host `KH1_HOST_NATP13PAY`, default 1; 0 is #230's loop, 2 the check mode).** A packet from a
template (P13's, and natonetpl's P18 / P11 / P10, whose image has the same form) is written in one pass of 16-byte
copies: on ARM, NEON loads and stores through the may-alias, 4-byte-aligned vector type `vu1.c` already uses for the
VU registers. Each stub's second qword is written with its sequence number in its last lane, so the second pass goes.
Each matrix is four qword copies. With a pool room, the entries' sequence numbers are noted once per chain
(`kh1_natvb_tpl_seqs`, in packet order) rather than by one call into `natdraw.c` per packet. Nothing reads an entry's
number between the packets of one chain: only the allocator reads it, and no allocation happens during the loop.
Without a room (`nd_hand` per packet), the per-packet call stays. On the frames the hash is skipped, the next P13
packet's matrices are prefetched by its plan inside the loop, in place of a pass over every packet before the first.
The payload words are the same. Check mode writes each payload the old way beside it and compares (`memcmp`), and
compares each entry's noted number with the one the per-packet notes would leave.

*Not a kept payload.* The issue asked for the template's constant image to be written once into a payload kept with
the chain, with only the sequence numbers and matrices patched. That cannot be done in `host/port/`. The payload goes
into a room in the GS queue's pool (`dmawalk.c` `bd_room` / `bd_hand`, `gsqueue.c`'s `kh1_pool_*`). The GS worker
and then the GPU thread read it there by reference and free it in order, so each hand-over must write fresh pool
memory. A payload kept across frames would need `bd_hand` to take it by reference with an end mark that frees
nothing, plus a fence (two or three copies per chain, reused only after the pool's tail has passed the last hand-over
that used each copy). That is `host/null/dmawalk.c` and `gsqueue.c`, and the GPU thread's read is in `pipes.c` (#214's
area). It is listed below. The one-pass writer takes most of what the copy cost on qemu.

**2. `natp13pre=` (host `KH1_HOST_NATP13PRE`, default 1; 0 as before, 2 the check mode).** On the frames natonepin
skips the hash, a P13 chain with a standing template (`natp13tpl=1`) is now handed over before the walk's shape test
(`kh1_vu1_bdraw_trusted`), as P18 / P11 / P10 chains have been since natonetpl. Its tags' words, its entries and its
key are the template's. As for P18, the packets' last words (NOPs and one MSCNT) are trusted the way the words the
hash covers are. If the template fails there, it is dropped and `bd_draw` returns 0; the walk then tests the shape and
the chain takes the old path, which makes the template again. Check mode hands nothing over early. It notes each chain
that would have gone (`bd_would`, the same tests, changing nothing). If the walk then refuses the chain's shape, so
the chain never reaches `kh1_vu1_bdraw` after the shape test, it is counted as a difference.

**3. `natp18pin=` (host `KH1_HOST_NATP18PIN`, default 1; 0 as before, 2 the check mode).** natonetpl's P18 / P11 / P10
templates now keep `kh1_natvb_unpins` from when their entries were last found pinned, as #230's P13 templates do.
While the count stands, the per-packet `kh1_natvb0_pinned` call and the entries' cache lines are skipped, and only
the tags are compared. `bd_tpl_make` keeps the count when it makes a template. Check mode runs the pinned test anyway
and counts a template whose count said "pinned" but whose entry is not.

Each window, the Vita's log prints `natp13pay= natp13pre= natp18pin=` with the packets written in one pass, the P13
chains handed over before the shape test, the P18 template chains with no entry read, and the three check counts. The
host's run summary prints the same.

**Checks** (host, ARM build under qemu, `di3scene` to frame 7,500, #217's set plus `KH1_HOST_NATVB13=2`; logs under
the worktree's `build/r232/`, not kept in Git):

| check | result |
| --- | --- |
| `NATP13PAY=2 NATP13PRE=2 NATP18PIN=2`, first binary (one-pass writer for P13 only) | **954,180 payloads compared, 0 differ**; 56,936 P13 chains would have gone before the shape test, **0 differ**; P18 pinned skip **0 differ** (34,760 chains) |
| the same, final binary (P18 / P11 / P10 templates too) | **1,170,207 payloads compared, 0 differ**; 56,936 P13 chains, **0 differ**; P18 pin **0 differ** |
| `NATP13PAY=2 NATP18PIN=2 NATONE=2` (natone against the packet-by-packet path after every chain: payloads and the VIF1 / VU1 state, VF included) | **111,281 chains compared, 0 differ**; the payload and pin checks 0 differ |
| GS digests (memory and registers at 30 points), 9 runs: off, on and check in each of three batches, two binaries | **identical in every run, and equal to #230's** (only the `state` digest moves, as in stages 5 and 6) |
| the submission hash | not used (#231) |
| `vu1one_test` (natone against packet by packet for P18 / P11 / P10, which now take the one-pass writer and the pin skip by default) | ok |

In every run the hand-over counts match: 76,410 P13 chains (954,180 packets) from templates, 34,760 P18 / P11 / P10
template chains, 111,281 chains handed over as one.

**Measured on the host** (one binary per pair, all three switches 1 against all three 0, `KH1_HOST_PCPROF=3300:3900`,
game-thread samples over frames 3,300-7,200, split as in stage 6 (`build/r232/split.sh`). Each pair ran side by side
with its check run on a VM shared with other sessions, so only the differences within a pair count. "Hit path" is
`bd_draw` with its helpers and callees, as in stages 5 and 6, so it includes natonetpl's P18 loop. In the "on" runs,
the P18 loop's copies move from "packet loop" to the one-pass helpers' lines (header and stubs, matrices). The walk's
shape test (`bc_shape` / `bc_head` lines of `dma_walk`) is counted separately.)

| | pair 1 off / on (first binary) | pair 2 off / on | pair 3 off / on |
| --- | --- | --- | --- |
| game thread | 57,573 / 56,861 | 56,199 / 55,607 | 53,138 / 52,882 |
| matrices | 421 / 169 | 323 / 231 | 259 / 150 |
| header and stubs | 263 / 286 | 286 / 324 | 237 / 230 |
| prefetch | 170 / 57 | 166 / 60 | 171 / 70 |
| packet loop | 393 / 430 | 385 / 322 | 361 / 276 |
| lookup (key tests) | 66 / 46 | 55 / 45 | 68 / 34 |
| hand-over | 228 / 195 | 227 / 251 | 241 / 220 |
| owe, hash, registers, chain gate, other | 732 / 690 | 658 / 672 | 636 / 579 |
| **hit path** | **2,273 / 1,873 (-17.6 %)** | **2,100 / 1,905 (-9.3 %)** | **1,973 / 1,559 (-21.0 %)** |
| **shape test (walk)** | **91 / 33** | **82 / 29** | **110 / 27** |
| owed and held unpacks written | 383 / 362 | 407 / 379 | 409 / 351 |
| **hit path and shape test** | **2,364 / 1,906 (-19.4 %)** | **2,182 / 1,934 (-11.4 %)** | **2,083 / 1,586 (-23.9 %)** |

The P13 hits are the same in every run. The matrices fall by about half (four NEON qword copies in place of a 16-word
loop). The image copy and the stubs' pass become one loop. Header and stubs stay level, because that loop now also
carries the P18 images and the stubs' numbers. The prefetch pass goes (the P13 prefetch is now inside the loop and
lands on "prefetch" only for its own line). The shape test falls by two thirds: 56,936 of the 76,410 P13 chains now
skip it, and the rest come on frames where the hash runs. Across the three pairs, the hit path with the shape test
falls 11-24 %, about 0.4-0.9 % of the game thread under qemu.

**On the Vita: not measured.** All three changes should gain at least as much on the A9: the libc `memcpy` call and
the word-by-word matrix loops become NEON qword copies, a call into `natdraw.c` per packet goes, and the shape test
and the P18 pinned test read cache lines the hand-over no longer needs. The owner's `di3scene` run (or the event
played), with the default build against `natp13pay=0`, `natp13pre=0` and `natp18pin=0`, should show `nd_13` and the
`B mesh` walk lower with the same pictures. The per-window `natp13pay=` line shows how many chains took each path.

## The motion pass (`neon=` bit 11, "motion", #225)

2026-11-20, branch `auto/225-1` (on `auto/217-1`). `host/ovr/motion.c` overrides `func_001655e0`, the motion's pose
builder (`host/ovr/overrides.tsv`, bit 11 of the `neon=` mask, on by default; `neon=0x7ff`, host `KH1_HOST_NEON=0x7ff`,
runs the game's code).

**The ranking, confirmed.** The `off` runs below (this branch's ARM Linux build with `KH1_HOST_NEON=0x7ff`, the same route
and window as stage 2, ranked by return address with `racallers.py`), of ~32,100 game-thread samples:

| samples (run 1 / run 2) | what |
| --- | --- |
| 955 / 946 | `func_00164768`, the key curve (586 / 587 at its call in `func_001655e0`, the rest its own time there) |
| 397 / 431 | `func_001655e0` itself (`kh1c_func_001655e0`) |
| 200 / 232 | `func_00162c5c`, the joints' product |
| ~120 | `func_001626f0` with its `sceVu0RotMatrixX / Y / Z` |

The pass and its curves are ~1,640 samples, **5.1 %** of the thread, as #217 had it (4-5 %). Two numbers set the cut:
each pass evaluates **~100 key curves** (5,238,338 in 52,028 passes over the route) but builds only **~26 joints a
frame** (196,270 over 7,500 frames). So the curves are the pass; the joints' matrices are not.

**What was done.** The game's code with its key curves evaluated by a copy of `func_00164768` inlined into its two loops:
the same operations in the same order, no call per curve (the pass does nothing else differently).

**What was not, and why.**

1. *The search from the last key.* `func_00164768` does not search linearly: it is a binary search over the curve's keys
   (log2 of a dozen keys is ~3-4 probes), and its Hermite step is most of its time. A span remembered from the last call
   gives the same value only if the curve's keys are in time order (then a `t` strictly inside the span cannot end the
   search anywhere else). That cannot be proved cheaply: a per-curve "keys in order" flag, made when the curve was first
   seen, goes stale when another motion is loaded at the same address. A fuzz on the Mac (the game's function against the
   remembered-span form, random curves with out-of-order keys and the table kept across them) left 246 of 6.3 million
   values different; without out-of-order keys it found none in 6.3 million. The first host build had the span without
   the flag and its hash changed (516,913 draws in place of 516,971), so it was dropped.
2. *The joints' matrix and product in one piece.* Built in NEON registers (libvu0.c's rotations, every lane, the row 3
   rotation left out as its w is always 1 for finite angles, then `ovr_mtxmul`), a fuzz against libvu0's code on the Mac
   (1 million joints) and check mode on the host (52,028 passes) both found **0 differences**, yet every host run with it
   on drew a different cutscene from frame ~3,000 (GS digests from the frame-3,000 one on), and not the same one each time
   (hashes `cef56286` 5 times, `2562adeb`, `0d1f28c6` in 7 runs), while every run without it, and every run in check mode
   (which runs the game's calls first), matched the base. So some state outside the pass depends on the game's calls being
   made; libvu0.c's own cos / sin memo (`vu0_cs`, filled by `sceVu0RotMatrix*`, which the fused form no longer calls) is
   the likely one, and a run-to-run difference points at a thread race on it or near it. At ~26 joints a frame (~120
   samples) it is not worth more here; see "What is left". **#235 (part 2 below) found the cause elsewhere: no state depends
   on those calls, the memo is not shared, and the variation is the host pipeline's timing; the form is now on.**
3. On the first full check run (before the fixes) the check mode hung: the form's results were what the check left in
   place, and the divergence above fed an angle the game's own `inl_wrap` loop never brings back into range (an
   infinite loop in `kh1c_func_001655e0` at frame 2,598). The check now puts the game's results back after each compare,
   prints its first differences to stderr, and keeps all of a model's rows and joints (up to 1,024 bones and 256 joints;
   past 64 joints the game's own writes go on over `D_00574F10` / `F20`, and the snapshot covers them).

**Check mode** (`KH1_HOST_MOTIONCHECK=1`): every call runs the game's code first, keeps what it writes (the model's
object, its bones' `x150` / `x154` / `x158` rows, `D_00351E10`, `D_00573F10`, `D_00574F10` / `F20`, the joints, the
flags), puts the inputs back, runs the override, compares the bytes and puts the game's results back.

**Coverage.** The host prints `kh1-host: motion (neon bit 11): P passes, C key curves evaluated inline` at the end; the
Vita's `neonprof=1` line has `motion N calls` with the pass's estimated ms and `motion P passes C curves` a window.

### Measured on the host

The final ARM Linux build of this branch (kh1-armx, qemu-arm-static), the `di3scene` route to frame 7,500 (logs under the
worktree's `build/r225/`, not kept in Git):

| check | result |
| --- | --- |
| `KH1_HOST_MOTIONCHECK=1` | **52,028 passes compared, 0 differ**, none too large to keep; room 3 at 2,838, the event at 2,850 as before |
| the submission hash (stage 3's flags, with `KH1_HOST_VITALIKE=1`) | on (two runs) and off (`KH1_HOST_NEON=0x7ff`): all three **516,971 draws, 2,684,189 KiB of vertices, hash `b92228ef`**, the same 30 GS digests; #217's own binary gives the same in this worktree's setup |

**The game thread's time** (`KH1_HOST_PCPROF=3300:3900`, the four runs side by side in one VM):

| run | samples | the pass with its curves |
| --- | --- | --- |
| motion on, run 1 / run 2 | 31,956 / 32,064 | 1,529 / 1,513 |
| motion off (`KH1_HOST_NEON=0x7ff`), run 1 / run 2 | 32,106 / 32,086 | 1,607 / 1,671 |
| **change** | **-0.27 %** (32,096 to 32,010 on average) | **-7.2 %** (1,639 to 1,521) |

A small cut: the call per curve was the part of the pass that could go without changing a value; the curves' arithmetic
stays. On the Vita a call and its return are cheaper relative to the A9's float work than under qemu, so expect less
there, not more. **Not measured on the Vita.**

## The motion pass, part 2: the joints in one piece, and why the hashes varied (`neon=` bit 12, "mofuse", #235)

2026-11-20, branch `auto/235-1` (on `auto/225-1`). The question from the motion pass: why do runs that skip the game's
`sceVu0RotMatrix*` calls for the ~26 joints a frame give a different submission hash and GS digests, and a different
one from run to run, when every pass's results are the same? The suspect was `host/port/libvu0.c`'s cos / sin memo
(`vu0_cs`), with `host/ovr/forms.h`'s (`kh1_ovr_cs`): either a race between threads, or later code reading what the
calls leave behind.

**The answer: neither.** The game never diverges. What varies is which of two equivalent paths the host's native map
renderer takes for a few frames at the cutscene's room reset, and that choice depends on thread timing. It does so with
or without the fused form.

### What was looked at

1. **The memos' threads.** `vu0_cs` is reached only through `vu0_cossin`, called only by `sceVu0RotMatrixX / Y / Z`
   (and `sceVu0RotMatrix`). Those are called only by the game's code: `func_001626f0` and the other model code, the
   overlays, `host/ovl/xs_dh_break`. `kh1_ovr_cs` is reached only through `ovr_cossin`, which only `ovr_p21` (P21's
   override in `skel.c`, the skeleton pass in `ik.c`) and the fused joints call. The game's code runs on the game thread.
   Its tasks (`host/port/tasks.c`) switch on that thread on the host, and hand over by kernel sync on the Vita. The
   port's other threads never call libvu0 or `host/ovr`. These are the DMA walker (`dmaasync`), the GS worker, the GPU
   frame and recording threads, the CD read, sound, log, watchdog and GPU-time threads. Both memos are in the game
   thread alone.
2. **The memos as state.** A slot answers only for its angle's exact bits (`key == bits`, `ok` set), with what `cosf` /
   `sinf` gave for those bits. A filled or empty slot changes the time a call takes, never its result. Nothing else
   reads either table. The host's libvu0 keeps no VU0 register state either: the emulated register file `PlatVu0` is
   only for `vu2c` translations, and neither `sceVu0Rot*` nor the fused form touches it.
3. **The fused form itself.** #225's binary (`kh1-arm-mo4`, `KH1_HOST_MOTIONFUSE`) was disassembled. The form does
   what the motion pass describes: the memo lookup, `sincosf` on a miss, the three rotations as NEON rows, row 3 `(t, 1)`, the
   product with the parent's matrix. A joint with an angle that is not finite takes the game's calls. It has no
   out-of-bounds lane and no uninitialised read.

### What the runs show

The route, flags and checks are the motion pass's (the `di3scene` route to frame 7,500, `KH1_HOST_VITALIKE=1`, stage 3's hash
flags, so the GPU frame's work is on its own thread: `KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1`). The ARM Linux builds ran under
qemu-arm-static in kh1-armx. Logs are in the worktree's `build/r235/`, not kept in Git.

- **#225's binary reproduces it.** Fused ×3 and off ×1, side by side: hashes `55231689`, `cef56286`, `b92228ef`
  (fused), `b92228ef` (off).
- **The pictures are the same in every run.** The GS digest lines have three parts. `memory` (all 4 MiB of GS memory)
  and `registers` match in every run. Only `state` differs from frame 3,000 on, and it also hashes gsmem's counters
  (uploads, CLUT loads). Room 3 at 2,838 and the event at 2,850 are the same in every run.
- **The hash follows natmap's `pending` count, one to one.** `pending` is in the end-of-run `natmap=3` line. Across all
  24 runs (#225's 17 and this stage's first 7):

  | `pending` | hash | runs |
  | --- | --- | --- |
  | 1 | `b92228ef` (the base) | all off runs but one, and some fused ones |
  | 0 (chains 2,417) | `cef56286` | fused, and one off run below |
  | 101 | `55231689` | fused |
  | 12 / 9 | `2562adeb` / `0d1f28c6` | fused |
  | 4 | `5cf2f42c` | #225's own `hash-off` run, **with the form off** |

  `host/port/natmap.c` counts `pending` when the room key or generation changes and `kh1_natvb_done` (the sequence
  number the GPU frame's thread has read up to) is still behind the room's last one. The chain or cell is walked instead
  of drawn from the room, by design (`docs/native-map-renderer.md`, step 2). The cutscene's start resets the room. Whether
  the GPU thread has caught up by then is a race. The walked path draws the same pixels (GS memory is unchanged) through
  other commands, so the draw and vertex counts, CLUT loads and hash move. The fused form makes the game thread a little
  faster here, which moves the odds, not the game.
- **Every motion pass is the same, with the form on and off.** An instrumented build wrote one line per pass:
  `KH1_HOST_MOTRACE`, not kept. Each line has the frame, `f`, the joint count, and hashes of the position matrix, the
  joints and poses after the curves, and every joint matrix after the joints. Four threaded runs, fused ×3 and off ×1,
  gave **identical 52,028-line traces**. Their hashes were `cef56286` for **the off run** and two fused ones, and
  `b92228ef` for the third fused one. So the game is identical however the hash comes out.
- **Without the GPU thread there is one answer.** `KH1_HOST_GPUQ=2` does the frame's GPU work in order with no thread.
  With it, #225's binary gave fused ×2 and off ×1: all `30fa973e`, `pending 1`, and the same 30 GS digests as the
  threaded base.

So the motion pass's "different cutscene" was the `state` digest and the hash, and the variation is the threaded host
pipeline's. #231's "submission hash unreliable under load" is most likely the same race: `5cf2f42c` above is an off
run. The motion pass's check-mode hang (item 3) most likely came from that check's own snapshot, which then restored only 64
joint rows. The pass then ran on `D_00574F10` / `F20` overwritten by joint 64. The fixed check finds 0 differences
with this form.

### What was changed

- **No lock or per-thread table.** Neither memo is shared, and making them so would only add cost. The single-thread
  rule is now written at both tables and **checked on the host**. Each memo's first caller's thread owns it, and calls
  from any other thread are counted: libvu0.c per call, and for forms.h's memo at each override that reaches it (P21,
  the skeleton pass, the motion pass with bit 12). At the end the host prints `kh1-host: cos / sin memos: libvu0's N
  calls, F from another thread; the overrides' M calls, G from another thread`; F and G must be 0. The check is not in
  the Vita build.
- **The joints in one piece**, `host/ovr/motion.c` `mo_joint_fused`: the motion pass's form rebuilt in C. It is bit 12 of the
  `neon=` mask, **on by default**. It runs inside the motion override (bit 11) and with the product's override on
  (bit 1), whose NEON arithmetic it repeats. `neon=0xfff` (host `KH1_HOST_NEON=0xfff`) turns it off. Check mode is the
  existing `KH1_HOST_MOTIONCHECK=1`, which compares the whole pass. The host's end line adds `J joints in one piece
  (neon bit 12)`. The Vita's `neonprof=1` line lists `mofuse` with the other bits, at 0 calls, since it has no dispatch
  of its own.

### Measured on the host (this branch's final build)

| run | result |
| --- | --- |
| `KH1_HOST_MOTIONCHECK=1` (threaded, bit 12 on) | **52,028 passes compared, 0 differ**, 196,270 joints in one piece; room 3 at 2,838, the event at 2,850 |
| `KH1_HOST_GPUQ=2`, bit 12 on, two runs, and off (`KH1_HOST_NEON=0xfff`), one run | all three **hash `190aedab`, the same 30 GS digests**, `pending 101`; the same room and event frames |
| the memos' thread check, every run above | `libvu0's 637,611-938,115 calls, 0 from another thread; the overrides' 84,165-218,060 calls, 0 from another thread` |

This build's `GPUQ=2` hash is not #225 binary's `30fa973e`. That binary is an earlier build of #225, and here natmap's
`pending` settles at 101, not 1. Within each binary every run agrees, with the form on or off. **Not measured on the
Vita.** The cut is the ~120 qemu samples of the motion pass's `func_001626f0` with its rotations, out of ~32,000, plus the
product's call: about 26 joints a frame.

**For hash comparisons on the host**, run with `KH1_HOST_GPUQ=2`, or compare the GS `memory` / `registers` digests and
natmap's `pending`, not the submission hash alone.

## The joints' matrices and their neighbours (#239)

2026-11-21, branch `auto/239-1`. The question: the host link's symbol table shows `D_00573F10` (the joints' matrices,
4 KiB) followed by `D_00574F10` / `D_00574F20` and then unrelated data (`D_0055C680`). Could a model with more joints
than the array holds write over that data on the port, where the PS2 wrote over something else?

**The answer: no. No motion in the game has more than 44 joints, so the array's 64 rows are never passed.**

### The layouts

| address | PS2 (`out/gen/symbols.ld`, `data.tsv`) | host (`nm -n kh1-host`) and Vita (`nm -n kh1.elf`) |
| --- | --- | --- |
| +0x0000 | `D_00573F10`, 0x1000 (no C definition; sized to the next name) | `D_00573F10`, 0x1000, in `defs_host.c`'s block `kh1_hostblk_00573f10` (0x1020) |
| +0x1000 | `D_00574F10`, 0x10 (the root's position) | `D_00574F10`, the same block |
| +0x1010 | `D_00574F20`, 0x10 (the root's scale) | `D_00574F20`, the same block |
| +0x1020 | `D_00574F30`, `s16[0x40]` (motion.nostrict.c, `func_00165cf8`'s list of blended bones) | the block ends; the next object is the linker's choice (`D_0055C680` on both builds) |

`tools/host/census.py --link` defines the bss names only `symbols.ld` knows, sized to the next known address, and
keeps a run of such names in one block. `D_00573F10`, `D_00574F10` and `D_00574F20` have no C definition, so they stay
together at their PS2 distances on the host and the Vita. `D_00574F30` has its own definition (motion.nostrict.c), so
the block ends at +0x1020 there and the linker places it elsewhere.

So joint rows 0-63 are the array, rows 64 and 65 would land on `D_00574F10` / `F20` **on all three builds alike**, and
only a row from 66 on would land on different data: `D_00574F30` on the PS2, unrelated data on the port. (On the PS2,
rows 64 and 65 would also corrupt the pass's own root position and scale, which it reads after the joints' loop; the
game was built not to have them.)

### Who indexes it, and with what

- **Writes:** only the motion pass (`func_001655e0`, `host/ovr/motion.c`): rows `1 .. n2C - 1`, `n2C` being the
  motion's joint count (`+0x2C` of a motion record), and row 0 (also `func_00166570`).
- **Reads:** the motion pass's `D_00573F10[n2C - 1]`; the skeleton pass (`func_001636d0`'s draft, `host/ovr/ik.c`)
  `D_00573F10[s0 - 1]` and `[s1 - 1]`, joint numbers from the bones' flags (`((f >> 19) & 0x200) | ((f >> 11) & 0x1FF)`
  and `((f >> 18) & 0x200) | ((f >> 2) & 0x1FF)`), 10 bits each, so up to 1,023 by their width.

### The census

Every file in KINGDOM.IMG (3,326, decompressed as the game reads them; `decomp/tools/shift/extract_kingdom.py`'s
reader) was searched for chunk-chain tags (`MMTN`, `MOBJ`, `MENV`). A motion chunk's `+0x30` is the same list of
motion records `func_00161a08` relocates (rel offsets ending at -1; each record's `+0x14` flags, `+0x1C` / `+0x24`
channels, `+0x28` keys, `+0x30` joints). Each record's `n10` (bones), `n2C` (joints) and the largest joint number its
bones' flags name were counted. Only counts were printed; the script is not kept in the repo (it reads the user's disc).

| | result |
| --- | --- |
| files / motion chunks / motion records | 3,326 / 3,524 `MMTN` / 18,802 (no record rejected by the bounds checks) |
| **largest joint count (`n2C`)** | **44** (10 records, in two files); next 35, 31, 28 |
| **largest joint number in the bones' flags** | **43** (row 42), the same records |
| records with more than 64 joints | **0** |

The most common counts are 10-13 joints (the `di3scene` route's ~26 joints a frame is a few models together). Rows
past 43 are never written or read, so the PS2's neighbours (`D_00574F10` / `F20` / `F30`) and the port's
(`D_0055C680`) are never reached. No link or size change is needed, and the decomp is unchanged.

The checks keep their wider snapshots (#225's motion check and #236's skeleton check keep up to 256 joints and save
`D_00574F10` / `F20` past 64); they cost nothing on the game's data, and a modded motion past 64 joints would still
be compared correctly there. A motion of more than 66 joints would write over different data on the port than on the
PS2; if one is ever needed, `D_00574F30` would have to join the block (a decomp change: drop its C definition or give
`D_00573F10` a definition of its real size together with its neighbours).

## What is left

Not done here, each worth its own issue:

1. **Renderer B's P13 hand-over on the Vita.** Stage 5 cut the owe step, the summaries and the slot copies. Stage 6
   replaced the key test with the template's tag and pinned tests. Stage 7 writes the payload in one pass and hands P13
   chains over before the shape test. What is left per hit is the copy into the pool room itself, the owe step and the
   words' hash on the frames natonepin does not skip it. A payload kept with the chain across frames (written once,
   only the numbers and matrices patched) needs the hand-over to take it by reference with a fence on the pool's tail:
   `host/null/dmawalk.c` `bd_hand`, `gsqueue.c`, and the GPU thread's read in `pipes.c` (stage 7, "Not a kept
   payload"). Drawing P13 natively is #127's.
2. **The motion pass**: done in "The motion pass" and its part 2 (the curves inline, the joints in one piece). The host's hash variation
   that stopped the first form is natmap's GPU-progress race (part 2). Making that deterministic on the host is its own issue:
   for example, a host switch that waits for `kh1_natvb_done` in place of walking.
3. **A Vita measurement of stage 3**: `di3scene` (or the owner's own play of the event) with the default build and
   with `neon=0x3ff`, `neonprof=1` for the coverage line; and a `KH1_FNPROF=1` VPK's `fnprof` of frames 3,300-7,200
   for the Vita's own ranking of this cutscene.
4. **The host profile's model builder**: the host runs `b3870gpu=0`, the Vita 1, so `kh1_vu0rn_func_001b3870`'s 15 %
   here overstates it; a host switch for `b3870gpu` would make the host's ranking match.
5. The effects (`func_00183be0`, `func_00182ec0`, the `ppp*Frame` functions and their `sceVu0MulMatrix` /
   `ApplyMatrix` calls, ~10 % here) are #215's.
