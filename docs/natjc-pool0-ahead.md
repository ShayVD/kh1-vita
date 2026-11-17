# natjc: pool 0's margin ahead of the head (issue #145, 2026-11-17)

Follow-up to #111 / #141 (`docs/natjc-world-reset.md`). In Traverse Town's First District, natjc's map lists fail with
"no room" in bursts. Every failure is in pool 0 (map ops, kind 0, and natjcb, kind 1), blocked by a kind-0 head read
0-4 frames before. Pool 1 never fails. The world reset of #141 bounds natjc's memory, but does not touch these
failures: they show from a fresh start too.

## 1. What a "no room" costs

A map op whose list cannot be placed returns 0 from `kh1_cmd_native_jc`. The op is then drawn as with natjc off:
- the record loop's joins write the op's indices into the frame's vertex ring (`vb_join`, the "joins" part of the
  `recording's native draws` line);
- the ring's bytes go through vitaGL's vertex copy;
- the op asks for a list again next frame, and fails again while the pool is blocked.

It does not change the picture, only the GPU thread's work. The First District on the Vita is GPU-thread bound:
1,750-1,960 ms busy of each 2,000 ms window.

**Console (PR #141's two runs, 0.8.132, frames 7,000-11,000, 68 windows of 2 s).** Each window's "no room" against
its recording time, by least squares:

| per window | mean | per 1,000 "no room" | r |
| --- | ---: | ---: | ---: |
| recording, ms (`rec/submit`) | 735 | +49 | 0.79 |
| the joins, ms (`recording's native draws`) | 179 | +28 | 0.91 |
| the batcher, ms | 153 | +9 | 0.68 |
| vertex copy, KiB | 5,839 | +884 | 0.92 |
| GPU thread busy, ms | 1,810 | +33 | 0.50 |
| pictures/s | 28.8 | -0.51 | -0.70 |

The 22 windows with fewer than 500 "no room" (120 on average) against the 19 with more than 3,000 (6,173):

| | quiet windows | failing windows |
| --- | ---: | ---: |
| map ops | 5,771 | 6,583 |
| lists made | 157 | 322 |
| recording, ms | 622 | 947 |
| the joins, ms | 99 | 290 |
| vertex copy, KiB | 3,268 | 9,427 |
| GPU thread, ms | 1,746 | 1,960 |
| pictures/s | 29.9 | 26.8 |

The failing windows are also the busier views (14 % more map ops), so not all of the difference is the fallback.
The joins and the vertex copy are the fallback's own work, though, and track "no room" closely (r = 0.91, 0.92):
**~30 us of recording per failed op**, ~190 ms a window in the failing windows, on a thread with no time to spare.
So the failures cost something measurable, and the fix is worth building.

## 2. Why pool 0 stalls

`jc_alloc` frees only the FIFO's head, and only once `JC_KEEP` (5) frames have passed since a draw read it. If the head
is younger, it leaves the lookup and the allocation fails. In the First District, pool 0 holds ~1,100 entries, and
the oldest are lists the view still draws every frame. So:
1. The head is hot. It leaves the lookup; the allocation fails.
2. Next frame, the head's own op misses, asks for a list, and fails too: the head is still there, 1 frame old.
3. After 5 frames the head is freed, and its op is placed again at the tail.
4. The next head is just as hot. Back to 1.

The ring moves about one entry every 5 frames, and every op that is new to the view fails meanwhile. Only GPU bytes
bind (jcdiag's reasons: `gpu-cap` in every console window; CPU words ~36-42 K of 64 K, entries ~1,100 of 4,096). A
larger pool only delays the stall (#141: pool 0 doubled, 22,434 → 17,472).

## 3. The change: `natjcahead=N`

`natjcahead=` (config) / `KH1_HOST_NATJCAHEAD` (host), default 4:

- When an allocation in pool 0 does not fit, the entries next in line leave the lookup together: a margin of
  N / 16 of the pool's GPU bytes (4: 1 MiB of 4 MiB) from the head on.
- They age in parallel. Once `JC_KEEP` frames old, they are freed at the next allocation, with no wait.
- A hot one among them is made again at the tail by its own op: one rebuild (the same work as one frame's fallback).
- Nothing is freed earlier than before: an entry is still freed only when `JC_KEEP` frames old.
- Only pool 0, only on an allocation that does not fit. A pool with room behaves as before, so a scene where the FIFO
  works is unchanged.
- `natjcahead=0` is the off switch: only the head leaves the lookup (as before). Values 1-8 are accepted.

The natjc line ends with `natjcahead=N: T taken out of the lookup ahead, F freed ahead`.

**Why only on demand.** A first version took the margin out whenever less than two margins were free. In a model with
a stable hot set that rebuilt hot lists forever, and even failed where the plain FIFO did not. On demand, the scout runs
only when the FIFO would have blocked.

`tests/host/jcahead_test.c` models it. Pool 0 has 128 slots; 100 ops are hot; then the view turns: 60 new ops join and
only the 60 oldest stay in view.

| `natjcahead` | 0 | 1 | 2 | 3 | 4 | 6 | 8 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| no room | 9,840 | 1,520 | 880 | 720 | 560 | 560 | 13,208 |
| lists made | 187 | 220 | 220 | 220 | 220 | 220 | 3,968 |

Where the departing ops are the oldest (the FIFO's own case), every value gives 0 "no room" and the same lists. Half
the pool (8) thrashes, so the range stops there and the default is 4.
