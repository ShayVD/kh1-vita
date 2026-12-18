# The GS-ops cuts' wait: `srchash` handed block decodes to the GPU thread (2026-11-16, `feat/gs-ops-srcsig`, VPK 0.8.210, config.txt `srcsig=`, host `KH1_HOST_SRCSIG`)

Since #291 (batch 60, after 0.8.261) the default is `srcsig=2`, which makes the same stores at the frame copy
instead of at the signature: section 5.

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

`srcsig=1` (the default from 0.8.210 to 0.8.261, in `gsmem.c` beside `srchash`; since #291 the default is
`srcsig=2`, section 5): when a texture's signature finds a block still waiting in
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
all five off. Measured in section 4: the decodes go, the pictures do not move.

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

## 4. The Vita batch's results (0.8.210, 2026-11-16, Traverse Town)

The twelve runs of section 3 ran on the Vita (`build/hw/0.8.210-*`, eboot SHA-1 54f4579b, all twelve to
`frames=7000`). Traverse Town from frame 2,839 (world 3 room 0). The same twelve on Vita3K
(counters only) agree on every counter below.

Frames 3,000-4,950, 19 windows each, ms per 2 s window:

| | def 1 / 2 / 3 | `srcsig=0` 1 / 2 | five off 1 / 2 | `srchash=0` | `cluthash=0` | `clutlazy=0` | `cpblk=0` | `kbpages=0` |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| pictures/s | 25.4 / 25.4 / 25.4 | 25.4 / 25.4 | 25.2 / 25.2 | 25.4 | 25.3 | 25.4 | 25.4 | 25.4 |
| GPU thread run clock | 1,602 / 1,604 / 1,603 | 1,599 / 1,599 | 1,601 / 1,602 | 1,601 | 1,602 | 1,603 | 1,601 | 1,599 |
| GS worker run clock | 864 / 870 / 868 | 858 / 858 | 1,005 / 1,010 | 911 | 934 | 894 | 865 | 868 |
| the worker's wait for the GPU thread | 443 / 442 / 441 | 447 / 444 | 366 / 367 | 417 | 404 | 425 | 441 | 442 |
| notes decoded by readers | 0.2 | 0.4 | 0.2 | 0.2 | 0.2 | 0.2 | 0.2 | 0.2 |
| waiting blocks stored for a signature | 932 (srcsig) | 0 | 945 (srchash=0) | 946 (srchash=0) | 932 | 932 | 932 | 932 |
| worker CLUT loads, ms | 96 / 98 / 96 | 96 / 96 | 151 / 154 | 98 | 146 | 96 | 100 | 98 |

What it says:

- **In Traverse Town none of the five cuts, and not `srcsig`, moves the pictures.** The GPU thread limits
  (~1,600 ms of a window) and its parts read the same in every setting. The copy's notes are almost never read
  there: `srcsig=0` decodes 0.4 notes a window. So the island's 0.6.0 cost (2,413 notes decoded a window) has
  no counterpart in Traverse Town, and `srcsig` has nothing to save there.
- **`srcsig`'s cost is small.** It stores ~932 blocks a window on the GS worker, +6 ms of its run clock
  (864 against 858). The worker waits ~440 ms a window for the GPU thread, so the stores fit in that wait.
- **All five off costs 0.2 pictures/s** (25.2 in both runs against 25.4 in all five default-like runs), with
  +140 ms on the worker: `cluthash=0` alone adds 70 ms (CLUT loads by their bytes, 146 ms against 96),
  `srchash=0` 47 ms, `clutlazy=0` 30 ms. That is the cuts' own saving, on a thread that is not the limit here.
- Frames 4,950-7,000 (the route's second half, ~10 pictures/s) read alike in every setting; the windows vary
  by up to 1.2 pictures/s between runs of the same setting, so that stretch decides nothing.

### The island (0.8.210, 2026-11-17)

Four more runs on the Vita without `goto` (plain `tt_vita.txt`, `frames=6000`): the island of 0.6.0's table, world
1 room 0 from frame 4,281. Frames 4,450-5,700, 10 windows each, set beside 0.6.0's runs:

| | 0.8.210 def 1 / 2 | 0.8.210 `srcsig=0` 1 / 2 | 0.6.0 defaults | 0.6.0 five off |
| --- | --- | --- | --- | --- |
| pictures/s | 29.4 / 29.3 | 29.4 / 29.4 | 25.1 | 25.4 |
| GPU thread run clock | 1,742 / 1,706 | 1,722 / 1,731 | 1,432 | 1,431 |
| GS worker run clock | 1,039 / 1,032 | 1,020 / 1,021 | 872 | 1,177 |
| the worker's wait for the GPU thread | 36 / 56 | 44 / 49 | 1,048 | 695 |
| notes decoded by readers | 0 / 0 | 528 / 527 | 2,418 | 0 |
| waiting blocks stored for a signature | 2,822 / 2,808 (srcsig) | 0 | 0 | 2,444 (srchash=0) |
| uploads into targets | 146 / 144 | 154 / 151 | 215 | 191 |
| off-screen pass | 141 / 141 | 148 / 146 | 134 | 111 |
| copy read, ns a block | 1,055 / 1,092 | 1,569 / 1,399 | 1,559 | 1,061 |

- **`srcsig` does what it was made for:** with it on, the GPU thread decodes no notes; with it off, ~528 a
  window. The target uploads and the off-screen pass are ~7 and ~6 ms a window cheaper with it on, and the
  copy's read of a block ~400 ns cheaper. The worker pays ~15 ms (1,035 against 1,020).
- **But the cost it removes has shrunk since 0.6.0**, from 2,418 decodes a window to ~528, and the ~13 ms a
  window it saves on the GPU thread is under the noise of pictures/s: 29.4 / 29.3 against 29.4 / 29.4. The
  chain has changed too: the worker now waits ~45 ms a window for the GPU thread (0.6.0: 1,048), so the
  game's wait for the worker is no longer that chain.

**Decision:** the five cuts and `srcsig=1` stay on by default. In Traverse Town nothing waits on any of them.
On the island, `srcsig` takes the remaining decodes off the GPU thread, the limiting thread, for ~15 ms of
worker time, with no measurable change in pictures/s either way. Kept on by judgement, as section 3's reading
foresaw. `srcsig=0` stays for comparisons. Step 11 is closed: the 0.3 pictures/s of 0.6.0 is not there to win
on 0.8.210.

## 5. `srcsig=2`: the stores wait for the frame copy (#291, the default since batch 60)

**Why.** `srcsig=1` stores a waiting block the moment a texture's signature takes its hash from the memo. Where
the game streams textures through a few pages, most of those stores are undone before anything reads them. The
final-boss arena (world 16 room 30, 0.8.261 on the Vita) uploads ~110 textures a frame over the same blocks, and
each draw's signature stored the blocks it had just bound: ~263,000 stores a 2 s window, ~900 ms of GS-worker
time (the op `w_native_dir` -> `nat_direct` -> `tex_lookup` -> `kh1_texcache_get` -> `kh1_gsmem_tex_sig`). The
frame copy kept at most ~20 pages a take; the rest of the stored blocks had been bound over by the next upload
before any frame copy read them.

**What it does** (`host/null/gsmem.c`, `SIG_SRC_PUT`, `sig_note`, `sig_flush`). With `srcsig=2` the signature
does not store the block. It notes the block with its binding's version (`sbd[].bver`), once per binding: a block
noted again in the same binding is not counted again, and one noted again in a later binding takes the new
version. The frame copy (`kh1_gsmem_snap_take_into`) calls `sig_flush` first, which stores each noted block that
is still waiting in the binding it was noted in, the same store `srcsig=1` made (`lz_block`). A block bound over
since its note belongs to that later binding and is left as `srcsig=1` would have left it. So the copy holds the
same bytes and the same notes as with `srcsig=1`, and the GPU thread still has nothing to decode; only the stores
that the next upload would have undone are gone.

**The switches.** config.txt `srcsig=`, host `KH1_HOST_SRCSIG`:

| value | behaviour |
| --- | --- |
| `2` | the default since #291: noted at the signature, stored at the frame copy if still waiting in that binding |
| `1` | stored at the signature, on the GS worker (0.8.210-0.8.261); the A/B switch against `2` |
| `0` | not stored: left waiting, a note in the frame copy that its reader decodes (0.5.32-0.8.0) |

The Vita's startup log prints `kh1-vita: srcsig=N (...)` with these three meanings.

**The counters.** `kh1_gsmem_srcsig_n` counts the stores actually made: at the signature with `srcsig=1`, in
`sig_flush` with `srcsig=2`. It is the watchdog's `srcsig=N: M waiting blocks stored for a signature` at the end
of the `srchash=` line (`host/vita/keys/keys_gs.c`) and the same text the host prints at the end of a run, so a
`srcsig=1` / `srcsig=2` pair compares the stores directly. `kh1_gsmem_srcsig_noted` counts the blocks a signature
noted with `srcsig=2`, once per binding: the stores `srcsig=1` would have made. It lives in `gsmem.c` only and is
not printed yet; `srcsig_noted - srcsig_n` would be the stores saved.
With `frameparts=1` the watchdog's "the copy check's parts" line opens with `N ms the signatures' stores (M
blocks)`: the time `sig_flush` takes in the frame copy's flush (`take_flush`, `kh1_gsmem_tf_us[0]`) and the noted
blocks it looked at (`kh1_gsmem_tf_n[0]`), which is where `srcsig=2`'s work now shows instead of in the draws'
texture lookups.

**Checked.** `tests/host/gsfast_test.c sig` (in `make test`) runs `srcsig` 0 and 1 only; `srcsig=2` runs under
every other host test as the default. No console pair of `srcsig=1` against `2` in the arena has run yet.
