# The GS-ops cuts' wait: `srchash` handed block decodes to the GPU thread (2026-11-16, `feat/gs-ops-srcsig`, VPK 0.8.210, config.txt `srcsig=`, host `KH1_HOST_SRCSIG`)

Road-to-30 step 11 (`docs/road-to-30.md`), ticket 11 of `docs/vita-run-2026-11-16.md`. On 0.6.0, #77's five GS-ops
cuts (`cluthash clutlazy cpblk srchash kbpages`) turned off together gave **+0.3 pictures/s in the "First District"
stretch and +0.35 in the busier view**, both runs, while the GS worker's run clock rose 308 ms a window
(native-plan.md "0.6.0 on the Vita", NP:5208, NP:5234-5239). The question was which of the five costs the
pictures. This section answers it from the 0.6.0 logs already on disk, fixes it in gsmem.c, and leaves the Vita
pairs that confirm it to the owner's batch at the end.

A note on the place: the 0.6.0 runs used plain `tests/host/pads/tt_vita.txt`, which on the owner's card loads the
newest save. In those logs the room changes are world 1 room 1 at frame 2,533 and world 1 room 0 at 4,283, so the
"First District" (4,450-5,700) and "busier view" (6,560-6,950) stretches of that table were Destiny Islands' island.
The measurements hold for that place. The batch below adds `goto=3,0,0`, so its stretches are Traverse Town's.

## 1. What the 0.6.0 logs show

`tools/vita/gsops_ab.py` (new) puts logs side by side over a frame range. The same VPK, defaults
(`0.6.0-tt-base-1..3`) against the five off (`0.6.0-tt-gsopsoff-1,2`), in `build/hw/` of the main checkout. Below
are the means of the runs, in ms per 2 s window unless stated:

| | defaults, 4,450-5,700 | five off | defaults, 6,560-6,950 | five off |
| --- | --- | --- | --- | --- |
| pictures/s | 25.1 | 25.45 | 18.7 | 19.05 |
| GPU thread run clock | 1,429 | 1,431 | 1,648 | 1,642 |
| its wait for the GPU at the frame's start | 408 | 427 | 141 | 158 |
| GS worker run clock | 871 | 1,179 | 923 | 1,170 |
| the worker's wait for the GPU thread | 1,052 | 695 | 968 | 625 |
| the game's wait for the worker | 192 | 110 | 79 | 49 |
| **frame-copy notes decoded by readers** | **2,413** | **0** | **1,783** | **0** |
| waiting blocks stored for a texture's signature | 0 | 2,443 | 0 | 1,824 |
| GPU thread: uploads into targets | 215 | 191 | 195 | 180 |
| GPU thread: the off-screen pass | 136 | 112 | 157 | 142 |
| GPU thread: the copy's read, ns a block (1 in 32 sampled) | 1,472 | 1,044 | 1,416 | 970 |

What the table says:

- **The GPU thread limits both stretches.** Its recording plus submit fill the window in both settings, so a
  picture costs what the GPU thread does for it. The worker waits ~1,000 ms a window for the GPU thread, and the
  game's wait for the worker is that same chain seen from the game: the worker is not the limit. A faster worker
  only waits longer.
- **The five cuts move work onto the GPU thread.** With the cuts on, ~2,400 blocks a window (busier view ~1,800)
  reach the frame copy as *notes*: the copy records where their bytes are in their source instead of holding them.
  The GPU thread then decodes each one when it reads the block (`snp_put`, `gsmem.c`), and its target uploads and
  off-screen pass, the readers of those blocks, cost 24 and 24 ms a window more (15 and 15 in the busier view).
  Their sampled read of a block is ~430 ns dearer. With the cuts off there are no such decodes. Instead, the GS
  worker stores the same ~2,400 blocks for a texture's signature, on the thread that has room.
- **The cut is `srchash`.** It is the only one of the five that leaves a source-bound block waiting where it was
  stored before. Its memo gives a block bound again under the same source key its content hash at once
  (`blk_hok`). A texture's signature (`kh1_gsmem_tex_sig`) stores only blocks whose hash is not known, so it stops
  storing them, and the take (`kh1_gsmem_snap_take_into`, `snapsrc=1`) leaves them waiting as notes. The other four
  touch no binding: `cluthash` and `clutlazy` work on the CLUT buffer and its kept palettes, `kbpages` on kept
  blocks (`lz_s`, copied in on the worker at the take), and `cpblk` on local copies, whose blocks cpfast stores
  first. The counters match one for one: 2,443 blocks stored for a signature with `srchash` off, 2,413 notes
  decoded with it on (busier view 1,824 and 1,783).
- The arithmetic agrees. 48 ms a window of GPU-thread work over the ~25 pictures of a window is ~1.9 ms a
  picture, about 2.4 % of the ~80 ms the GPU thread spends a picture (2,000 / 25.1): +0.6 pictures/s at most
  (arith.). The measured +0.35 is under that because part of the saving goes into the wait for the GPU, which
  rises by 19 ms.

The same notes are still there in 0.7.80 (`0.7.80-day2-1`, frames 4,450-5,700: 2,584 notes, 2,357 decoded by
readers, uploads into targets 215 ms), so the cost is in the shipped 0.8.0 too.

The host could not be used for this question. The x86 and qemu-arm stand-ins have no Vita GPU thread to
contend for, and a Vita3K run shows the counters but not the Vita's timing.

## 2. The fix: `srcsig`

`srcsig=1` (the default, in `gsmem.c` beside `srchash`): when a texture's signature finds a block still waiting in
its source and takes its hash from the memo, it stores the block anyway, on the GS worker, as `srchash=0` did
(`SIG_SRC_PUT`, through `lz_block` -> `sb_put`; the store recomputes the same hash). The frame copy then holds the
block's bytes and the GPU thread has nothing to decode. The memo keeps the rest of what it saves: CLUT loads by
their blocks' hashes, and uploads from kept blocks, which compare hashes and leave the kept block waiting
(`kh1_gsmem_srchash_skip`, ~13,300 blocks a window in the First District), are as before.

`srcsig=0` is 0.5.32-0.8.0's behaviour, kept for the A/B. The watchdog's `srchash=` line ends with
`srcsig=N: M waiting blocks stored for a signature`, and the host prints the same at the end of a run.

What it costs: the worker's ~2,400 stores a window, which `srchash=0` also paid (its "2,443 waiting blocks stored
for a texture's signature"). The worker waits ~1,000 ms a window for the GPU thread, so the stores fit in that
wait. Expected on the Vita: the copy's notes decoded by readers fall to about the 0.6.0 "five off" level (0). The
GPU thread's target uploads and off-screen pass fall by ~24 ms each in the First District. The pictures should
gain about what all five off gained (+0.3 / +0.35), and the worker should stay well under the 1,177 ms it ran with
all five off. Not measured yet; the batch below measures it.

**Checked on the host:** `tests/host/gsfast_test.c sig` (new, in `make test`) binds a T8 texture to its source,
signs it (the memo learns its hashes), binds another source over it and the first again. A second signature
takes its hashes from the memo, then a frame copy. With `srcsig=1`, the signature stores the waiting blocks and
the copy has no notes. With `srcsig=0`, nothing is stored, and the copy holds notes that its reader decodes. Both
give the same signature and the same copied bytes, equal to memory's. The existing `gsfast_test` runs (`up`,
`lz`, `id`, the `src_test` texsrc 0/1/2 equivalence) pass with the default on.

**Checked on Vita3K (counters only; Vita3K's timing is not the Vita's).** The same 0.8.210 VPK, route
`tt_vita.txt` with `goto=3,0,0` (Traverse Town from frame 2,838), `frames=5600`, defaults against `srcsig=0`,
frames 2,900-5,600, 23 / 21 windows:

| | defaults | `srcsig=0` |
| --- | --- | --- |
| frame-copy notes | 127 | 197 |
| notes decoded by readers | 0.2 | 0.2 |
| waiting blocks stored for a signature (srcsig) | 880 | 0 |

In Traverse Town on Vita3K the copy's notes are almost never read by the GPU thread, even with `srcsig=0`, so
`srcsig=1` stores ~880 blocks a window on the worker there without taking any decode off the GPU thread. An
earlier Vita3K run without `goto` (Destiny Islands' island at 4,450-5,600, `fps` left at its default) showed
377 notes decoded by readers with `srcsig=0`. The decodes depend on the place and on the timing between the
threads. The Vita's 0.6.0 measurement (2,413 a window) was on the island. Whether Traverse Town on the Vita has
them is for the batch to show; the reading below covers both outcomes.

## 3. The Vita batch (owner's turn)

One VPK, `build/VPK/KH-Vita-0.8.210.vpk`, with only config.txt changing between runs. Each run uses the route
`PAD=tests/host/pads/tt_vita.txt` and these lines:

```
renderer=native
fps=1
wide=1
frames=7000
goto=3,0,0
```

plus the run's own lines, below. Twelve runs, ~8.5 min each, in this order (pairs alternated so drift shows):

| # | name | extra config.txt lines | what it answers |
| --- | --- | --- | --- |
| 1 | `0.8.210-def-1` | (none) | defaults: `srcsig=1` |
| 2 | `0.8.210-srcsig0-1` | `srcsig=0` | 0.8.0's behaviour: the cost |
| 3 | `0.8.210-def-2` | (none) | |
| 4 | `0.8.210-srcsig0-2` | `srcsig=0` | |
| 5 | `0.8.210-off5-1` | `cluthash=0` `clutlazy=0` `cpblk=0` `srchash=0` `kbpages=0` | 0.6.0's "five off", against the fix |
| 6 | `0.8.210-off5-2` | same as 5 | |
| 7 | `0.8.210-srchash0-1` | `srchash=0` | the remaining cut alone, now without the notes |
| 8 | `0.8.210-cluthash0-1` | `cluthash=0` | each other cut alone (one run each: the host and the logs give them no GPU-thread effect) |
| 9 | `0.8.210-clutlazy0-1` | `clutlazy=0` | |
| 10 | `0.8.210-cpblk0-1` | `cpblk=0` | |
| 11 | `0.8.210-kbpages0-1` | `kbpages=0` | |
| 12 | `0.8.210-def-3` | (none) | drift check against 1 and 3 |

The `goto=3,0,0` runs before 0.8.210 put the First District at frames ~2,839 onwards (`pr99-ttg-on`). Read each
run with:

```
tools/vita/gsops_ab.py --frames 4450-5700 build/hw/0.8.210-def-1 build/hw/0.8.210-srcsig0-1 ...
tools/vita/gsops_ab.py --frames 6560-6950 build/hw/0.8.210-def-1 build/hw/0.8.210-srcsig0-1 ...
```

Check the room-change lines first: if the busier view is not at 6,560-6,950 on this route, take the stretch
from the log.

**How to read it.**

- **The fix works** if, in both pairs, `srcsig=0` shows ~2,400 "notes decoded by readers" and the defaults show
  ~0, with "sig stores (srcsig)" ~2,400. The defaults' "uploads into targets" and "off-screen pass" should be
  ~20 ms lower than `srcsig=0`'s, and pictures/s higher by >= 0.3 in both runs of the pair (the road's rule:
  0.3 in both runs is real). The worker's run clock should stay below 1,177.
- **Nothing else is hiding** if the five-off runs (5, 6) read within 0.1 pictures/s of the defaults. If they
  still read >= 0.3 higher, one of the other four costs pictures by another route: runs 7-11 name it (the one
  whose column moves pictures/s and the GPU thread's lines).
- If `srcsig=0` reads the same pictures/s as the defaults while the notes move as expected, the decodes were not
  what cost the 0.3. `srcsig` then stays on by judgement (it moves work off the limiting thread), and runs 7-11
  are the lead.
- **If `srcsig=0` shows ~0 "notes decoded by readers" in Traverse Town** (as on Vita3K), `srcsig` has nothing
  to save there and only adds worker stores. Keep it on if the defaults read within 0.1 pictures/s of
  `srcsig=0` (the island's gain stands from the 0.6.0 logs). If the defaults read >= 0.3 lower in both runs,
  turn the default to `srcsig=0`. Either way, runs 5-11 still name whatever else the five-off runs gain in
  Traverse Town.
