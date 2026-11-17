# natjc: emptying the arenas at a world change (ticket 3, 2026-11-16)

The 0.8.0 run (`docs/vita-run-2026-11-16.md` on `feat/run-triage`) played End of the World, then Traverse Town. In
Traverse Town natjc's memory reached 8,186 of 8,192 KiB, "no room" reached 856-5,669 a window, and the kept-list
share fell to 36-100 % (often 40-65 %). The ticket's question: does natjc keep an old world's lists, and is that what
starves Traverse Town?

## What the code does

- natjc (`host/port/cmdbuf.c`) keeps joined index lists in `kh1_natjc_mem`: 8 MiB on the Vita (`natjcmb=`), split by
  `natjcsplit=1` into two FIFO pools. Pool 0 (4 MiB, 4,096 entries) holds the map ops' lists (kind 0) and renderer
  B's joined draws (natjcb, kind 1). Pool 1 holds natbjk's chain lists (kind 2).
- `jc_alloc` frees only the ring's head, and only once no frame in flight can read it (`JC_KEEP` = 5 frames since its
  last read). A head read within those 5 frames leaves the lookup and the allocation fails ("no room").
- The only full reset was `jc_reset()` on a change of memory pointer or size. **Nothing emptied the arenas at a world or
  room change**, so an old world's lists stay until the FIFO head comes round to them. In pool 1, which turns over
  slowly, that can take the whole session.

## The change

`natjcworld=` (config) / `KH1_HOST_NATJCWORLD` (host):

| value | effect |
| --- | --- |
| 1 (default) | at a world change, both pools are emptied |
| 2 | the same at every room change |
| 0 | never (as before) |

How it works:
- `jc_place_poll()` runs at each frame's end (`kh1_cmd_reset_frame`) and reads `host/null/room.c`'s
  `kh1_room_changes` / `kh1_room_last`. Only kind 3 counts (the change itself); a goto's ask (kind 2) is ignored.
- At a change, every entry leaves the lookup and natbjk's (ent, gen) handles stop being live, so no draw names an old
  list.
- `jc_reset()` waits until `JC_KEEP` frames have passed since the newest read of any entry, because a frame in flight
  may still read the GPU memory.
- While it waits (at most 5 frames), map ops, natjcb and natbjk draw as with natjc off. The natjc line counts these as
  "ops waited".
- natjcb and natbjk stay consistent:
  - natjcb's open list is dropped (`jb_open` returns).
  - `kh1_cmd_jc_put` refuses new chain lists.
  - `kh1_cmd_jc_live` answers 0.

The Vita's natjc line ends with `natjcworld=N: R resets, W ops waited for one`.

Host-only additions:
- `KH1_HOST_NATJCMB` (the host's size, default 4).
- `KH1_HOST_NATJCLINE=N`: a natjc line every N frames, with natjc's frame count and world.
- `KH1_HOST_JCDIAG=1`: the Vita's `jcdiag=`, which reports which kind fails and what blocks it.
- `KH1_HOST_GOTO=W,R,E@F` and `goto=W,R,E@F`: wait for frame F, for routes that play one world first.

`tests/host/jcworld_test.c` covers:
- the deferral;
- natbjk's liveness;
- modes 0, 1 and 2;
- the first world seen;
- a goto's ask.

## Host measurements

All runs use the ARM build with the GPU stand-in (`kh1-arm-gxm`) under qemu-arm, in the Vita's order:

    KH1_HOST_VITALIKE=1 KH1_HOST_TRACE=2 KH1_HOST_GSQ=1 KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_VU1=1 KH1_HOST_NATIVE=1
    KH1_HOST_WIDE=1 KH1_HOST_NATVB13=2 KH1_HOST_NATP0NEAR=0 KH1_HOST_GSQ_CHECK=250 KH1_HOST_CLOCK=1 KH1_HOST_NATJCMB=8
    KH1_HOST_NATJCLINE=300 KH1_HOST_JCDIAG=1

Without `KH1_HOST_GSQ_CHECK`, the frame never ends on this path. natjc's frame count then stays at 1, nothing is ever
freed, and every op reads "no room" after the first ~4 MiB. That is a host artefact, not the Vita's behaviour.

Routes:
- **Two worlds:** `natjc_al_tt_en.txt` with `KH1_HOST_GOTO=3,0,0@6200` to frame 11,000. Agrabah (save 06) to frame
  ~6,400, then Traverse Town's First District, where the camera turns and Sora walks.
- **Fresh start:** `natjc_tt_en.txt` with `KH1_HOST_GOTO=3,0,0` to frame 8,000. The same First District part, straight
  after the load.

Traverse Town part only (from the arrival on):

| run | windows | map ops | kept | worst window | lists made | no room | worst window | natjc KiB at the end |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| two worlds, `natjcworld=0` | 15 | 89,287 | 96.3 % | 76 % | 2,498 | 1,532 | 1,524 | 7,165 |
| two worlds, `natjcworld=1` | 15 | 89,251 | 96.3 % | 76 % | 2,498 | 1,524 | 1,524 | 5,330 |
| fresh start, `natjcworld=1` | 10 | 95,587 | 88.3 % | 57 % | 2,471 | 22,434 | 9,461 | 4,891 |
| fresh, pool 0 doubled (`NATJCMB=16`) | 10 | 95,587 | 89.3 % | 61 % | 3,604 | 17,472 | 8,245 | 8,175 |
| fresh, one 8 MiB pool (`NATJCSPLIT=0`) | 10 | 95,587 | 84.0 % | 36 % | 2,310 | 34,898 | 17,073 | 8,192 |

What the reset does:
- It fires once, at frame 6,440 (world 8 → 3), and 3 ops wait for it.
- natjc's memory drops from 5,930 KiB to 348 KiB.
- The two-world run ends at 5,330 KiB instead of 7,165 KiB. The difference is pool 1's old chain lists: 2.8 MiB of
  Agrabah's against 0.9 MiB.

**Check mode:** `KH1_HOST_NATJC=2 KH1_HOST_NATJCB=2` on the two-world route with the reset reads 0 differing for both.

**Pictures:** `KH1_HOST_GXM=301 KH1_HOST_GXM_HASH=1 KH1_HOST_GXM_START=6451`, `natjcworld=0` against `1`: all 16 hashes
are identical. That is 8 frames, 4 of them real First District pictures (200-242 draws each). The odd frames are the
30 fps rooms' empty repeats.

## What starves Traverse Town: pool 0's churn, not the old world

The reset does not change the Traverse Town numbers. "No room" and the kept share are the same with and without it
(1,524 against 1,532).

A fresh start has far *more* "no room" than arriving from Agrabah. The route's timing differs (the fresh run turns the
camera ~1,200 frames after the load, the two-world run ~560 frames after), but no old world's lists are involved
there at all.

jcdiag shows where the failures come from:
- Every failure is in pool 0 (kinds 0 and 1), at ~3.7-4.0 MiB of its 4 MiB.
- What blocks it is a kind-0 head read 0-4 frames before.
- Pool 1 (natbjk) never fails, on the host or in the 0.8.0 Vita log (`natbjk ... 0 no room` in every window).

What the capacity tests show:
- A larger pool 0 helps only a little (22,434 → 17,472).
- One shared pool is worse.

So the First District's map lists turn over faster than a FIFO of this size can keep the ones in use. The FIFO
unmaps a head that the next frames still read, and the lists that follow fail.

In the 0.8.0 run, the 8,186 KiB "in use" was pool 0 full plus pool 1 holding both worlds' chain lists. The reset
removes the second part. A long session no longer accumulates chain lists from every world it visits (pool 1 would
otherwise fill, and then natbjk would start to fail). The "no room" there is the first part, and the same churn shows on
hardware from a fresh start: `build/hw/pr99-ttg3-on/kh1.log`, 0-5,499 a window with kept dips to ~42 %.

**Conclusion.** `natjcworld=1` stays the default:
- It bounds natjc's memory across worlds.
- It costs at most 5 frames of natjc-off drawing at a world change.
- It leaves pictures and check mode unchanged.

It is not the fix for the First District's "no room". That needs a different eviction than "free the head", or a
pool sized to the district's working set (a follow-up). The hardware run below decides whether the reset is
measurable on the Vita.

## Vita3K

VPK 0.8.130 on the same two-world route:
- the host's card copied to `ux0:data/kh1/mc-natjc`;
- `pad=ux0:data/kh1/natjc_al_tt_en.txt`, `goto=3,0,0@6200`, `frames=11000`, `jcdiag=1`.

The goto is asked for at frame 6,438, and the First District is entered at 6,440 in both runs.

| run | TT windows | map ops | kept | worst window | lists made | no room | worst window | natjc KiB in TT | resets |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `natjcworld=0` | 38 | 83,802 | 96.0 % | 68 % | 2,543 | 1,527 | 1,258 | 7,333-8,191 | 0 |
| `natjcworld=1` | 37 | 88,451 | 96.4 % | 62 % | 2,410 | 1,541 | 1,541 | 0-5,314 | 1 (3 ops waited) |

Without the reset, the arena reaches 8,191 of 8,192 KiB in Traverse Town, as in the 0.8.0 hardware run. With it,
memory drops to 0 at the change and stays at most 5,314 KiB. As on the host, "no room" and the kept share don't move.

## Hardware runs (2026-11-17)

VPK `build/VPK/KH-Vita-0.8.132.vpk` (main checkout; this branch merged with main at 35cb2bb9). Two runs, each from a cold start, installed and run by
`tools/vita/hw_run.sh` (`HW_KEEP_APP=1`; the owner's eboot.bin and config.txt went back after each run, read back
identical). Logs: `build/hw/natjc-a` and `natjc-b` in this worktree; `build/hw/natjc_sum.py` sums them.

The route is `tests/host/pads/natjc_di_tt_vita.txt`, copied to `ux0:data/kh1/`:
1. `tt_vita.txt`'s load of the card's newest save (the Destiny Islands) and its island walk, to frame 5,600.
2. `goto=3,0,0@5800` takes Sora to the First District.
3. START at 6,500 skips the arrival event (`skipscenes=1`, see `docs/tt-route-skipscenes.md`).
4. From 7,000 to 11,000, the camera turns with a walk forward and back every 600 frames.

The route was checked with `natjcworld=1` on the host and in Vita3K (VPK 0.8.131, the host's card):
- The goto is asked for at frame ~6,040 (it waits for a field after 5,800).
- One reset fires at the First District's entry.
- On that card the arrival event ends on its own at ~6,210, so START at 6,500 opens the field menu and DOWN, CROSS
  close it.
- natjc then keeps lists in Traverse Town with the same pool-0 "no room" bursts as above (jcdiag: kinds 0/1 fail,
  blocked by a kind-0 head 4 frames old; pool 1 never fails).

Run A, `config.txt`:

    pad=ux0:data/kh1/natjc_di_tt_vita.txt
    goto=3,0,0@5800
    frames=11000
    skipscenes=1
    fps=1
    jcdiag=1
    natjcworld=0

Run B: the same lines with `natjcworld=1` (the default).

Report, from the arrival on:
- the `natjc=1` lines: no room, kept share, KiB in use, and `natjcworld=N: R resets`;
- the `jcdiag` lines;
- the First District's pictures a second.

Expected, from the host and Vita3K:
- the same no room and fps in both runs;
- natjc KiB near 8,192 in A, well below it in B.

A measurable difference in fps would be news.

### Results

Both runs reached `frames=11000`. The route played as intended:
- the goto is asked for at frame 6,039 and the First District entered at 6,041;
- the arrival event starts at 6,071, START skips it at 6,500, and it ends at 6,698;
- in run B, one reset at the change, 2 ops waited.

First District, frames 7,000-11,000 (34 windows of 2 s each):

| run | map ops | kept | worst window | lists made | no room | worst window | jcdiag fails kind 0 / 1 / 2 | natjc KiB | pictures/s mean / median / min |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- | --- |
| A, `natjcworld=0` | 200,928 | 79.6 % | 38 % | 8,305 | 85,903 | 10,200 | 32,762 / 53,141 / 0 | 4,967-5,284 | 28.85 / 29.93 / 23.94 |
| B, `natjcworld=1` | 200,785 | 80.3 % | 29 % | 8,367 | 81,480 | 10,464 | 31,121 / 50,359 / 0 | 4,717-5,070 | 28.85 / 29.93 / 23.95 |

From the arrival on (frames 6,040-11,000), A had 89,153 no room and B 84,750, with the same 27.34 pictures/s mean.

What the runs show:
- **Memory.** At the change, B's natjc memory drops from 4,411 KiB to 0 and refills to ~4.6 MiB by frame 6,740. A keeps
  the island's ~4.3 MiB and stays 200-300 KiB higher in Traverse Town. Neither run nears 8,192 KiB. The Destiny
  Islands leave far fewer chain lists than Agrabah (host) or the End of the World (0.8.0) do, so the "near 8,192 in A"
  expectation came from a heavier first world. The reset's effect is measured, but small on this route.
- **No room.** It is much higher on the Vita than in Vita3K or on the host (85,903 in 34 windows, up to 10,464 a
  window, kept share ~80 %), and the same in both runs (within 5 %). Every failure is pool 0's (kinds 0 and 1);
  pool 1 never fails.
- **Pictures/s.** The same in both runs: 28.85 mean, a 29.93 median, ~24 at worst.

So the hardware confirms the host and Vita3K:
- the world reset is safe and empties natjc at a change;
- it does not touch the First District's "no room", which is pool 0's churn and the follow-up's to fix;
- it neither costs nor gains pictures/s.
