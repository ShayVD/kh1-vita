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

## 4. Results

### Host (ARM build under qemu, GXM recorder, fresh start in the First District)

`natjc_tt_en.txt`, `goto=3,0,0`, 8,000 frames: 17 Traverse Town windows of 300 frames. The failures are at frames
4,500-5,400.

| `natjcahead` | 0 (off) | 2 | 4 (default) | 8 |
| --- | ---: | ---: | ---: | ---: |
| no room | 22,982 | 3,682 | **1,872** | 3,267 |
| worst window | 9,871 | 2,056 | 779 | 1,405 |
| kept (map ops drawn from kept lists) | 88.1 % | 92.9 % | 93.0 % | 92.3 % |
| worst window kept | 55 % | 79 % | 79 % | 78 % |
| lists made | 2,465 | 5,527 | 5,993 | 5,920 |
| KiB in use at the end | 4,931 | 4,868 | 4,684 | 3,172 |
| taken out ahead / freed ahead | - | 4,878 / 4,720 | 5,395 / 5,280 | 5,624 / 5,541 |

The default 4 cuts "no room" by 92 %. It rebuilds ~3,500 more lists, each one a single op's work, against ~21,000
fallback draws saved.

**Pictures.** The GXM stand-in's picture hashes (`KH1_HOST_GXM_HASH=1`, frames 4,501-5,600, through the failing
windows) are identical with 0 and 4: 12 of 12 frames. A failed op draws the same picture through the fallback, and
so does a rebuilt list.

### Vita3K (0.8.230, `goto=3,0,0@5800 frames=11000 skipscenes=1`, the #141 pad)

Both runs reach frame 11,000 with no crash, and the natjc / natjcb check counters show nothing differing. The pad
replay drifts with Vita3K's timing: run 4 went back to room 29 before the goto, and after frame 9,400 it stands where
no map is drawn. So only frames 7,000-9,300 compare, and even there the views differ (run 4 drew 74 % more map ops):

| frames 7,000-9,300 | `natjcahead=0` | `natjcahead=4` |
| --- | ---: | ---: |
| map ops | 50,878 | 88,298 |
| no room | 5,739 | 1,299 |
| no room per 1,000 map ops | 113 | 15 |
| kept | 90.4 % | 92.4 % |
| lists made | 2,897 | 6,086 |

Vita3K's picture rate is not the console's, and with different views it is not compared here.

### Console (PS Vita, 0.8.230, same pad and route as #141, frames 7,000-11,000, 34 windows of 2 s each run)

Both runs follow the same route (goto at frame 6,038/6,039, map ops within 1.5 %), stop at frame 11,000, and show
nothing differing in check counters.

| | `natjcahead=0` | `natjcahead=4` | |
| --- | ---: | ---: | ---: |
| map ops | 200,093 | 203,108 | +1.5 % |
| no room | 87,940 | **5,895** | -93 % |
| worst window | 9,811 | 1,165 | |
| kept | 78.5 % | 88.8 % | |
| lists made | 8,624 | 20,498 | |
| recording, ms a window | 729 | 694 | -35 |
| the joins, ms a window | 178 | 134 | -44 |
| the batcher, ms a window | 151 | 149 | |
| vertex copy, KiB a window | 5,824 | 3,682 | -37 % |
| GPU thread busy, ms a window | 1,801 | 1,787 | |
| pictures/s (mean) | 28.74 | **29.12** | +0.38 |
| worst window, pictures/s | 23.9 | 25.4 | |

Most of the joins' and the vertex copy's fallback work is gone. The 12,000 extra lists cost less than the fallback
draws they replace: recording is 35 ms a window lower. Pictures/s rise by 0.4, in line with section 1's estimate
(-0.51 a second per 1,000 "no room" a window: 2,586 → 173 predicts about +1.2 at most, part of which the rebuilds take
back). The First District stays GPU-thread bound, so the remaining frame time is elsewhere.
