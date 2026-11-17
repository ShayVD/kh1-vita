# natvb: a margin ahead of the ring's head (issue #154, 2026-11-17)

In the owner's 0.0.169 run (main 8131f447), Second District fights showed natvb's "found no room" at up to 4,060 a
2 s window. Those runs went back to VU1's program path. The natvb line read "10,239 KiB of 16,384 in use", so the
GPU side looked only two-thirds full.

## 1. What the 0.0.169 log says

- **The ring is full, not two-thirds full.** natvb's GPU ring is the arena less natmap's room (`natmapres`, 4 MiB with
  natmap=2) and natobj's (2 MiB with natobj=2): 16 − 4 − 2 = **10 MiB**. "10,239 KiB in use" is that ring, full. The
  natvb line's "of 16384" is the arena, which misled the issue. A new `natvbahead` line now names the ring's own size.
- **Every failure has the head in flight.** In every failing window, "lacking GPU" and "oldest in flight" equal the
  failures. CPU room and entries never bind (CPU ~2 MiB of 4, ~4,400–6,800 entries of 12,288).

The ring frees strictly in allocation order, and only once the GPU is done with an entry (its `seq` ≤
`kh1_natvb_done`). When the head is a run drawn every frame, `vb_free_oldest` takes it out of the lookup and the
allocation fails. The head stops getting hits and is freed a frame or two later, but the next head is just as hot. The
ring moves about one entry a frame, and every run new to the view goes to VU1 in the meantime. This is the stall natjc
had in #145 (`docs/natjc-pool0-ahead.md`).

## 2. The change

**`natvbahead=N`** (config; host `KH1_HOST_NATVBAHEAD`), default 4, 1–8:

- When an allocation does not fit and the head is in flight, the entries next in line leave the lookup together: a
  margin of N/16 of the ring's GPU bytes from the head (4: 2.5 MiB of 10).
- Their `seq` stops growing, so the GPU is done with all of them a frame or two later. They are freed at the next
  allocation, with no wait.
- A hot one among them is made again at the tail by its run: seen twice, so two frames on VU1.
- Nothing is freed earlier than before. An entry is still freed only once `seq` ≤ `kh1_natvb_done`.
- It acts only on an allocation that does not fit with a hot head. A ring with room, or one whose head is cold,
  behaves as before.
- `natvbahead=0` is the off switch: only the head leaves the lookup (as before).

**`natvbhot=P`** (config; host `KH1_HOST_NATVBHOT`), default 50, is the guard: no margin is taken while the ring's
findable entries in flight are more than P % of its bytes. The answer is taken again each time the GPU's done count
moves. `natvbhot=100` turns the guard off.

Why the guard: when the runs drawn every frame fill the ring, a margin puts hot runs out, their rebuilds push out more
hot runs, and the ring thrashes. Plain head-at-a-time freeing then does better, because it keeps the hot set in the
lookup (§3).

**`natvbdiag=1`** (config; host `KH1_HOST_NATVBDIAG`) is opt-in. It adds a `natvbdiag` line each window covering the
failed allocations. Each failure records the bytes asked and the ring's largest free run. One failure in 8 also walks
the ring for the bytes in flight, how many of those are already out of the lookup, and the in-flight run from the head
(what blocks the ring).

The natvb section of the log adds one line each window:

    kh1-vita: natvbahead=4: T taken out of the lookup ahead, F freed ahead; natvbhot=50: H allocations held (the ring
    too much in flight); the ring 10240 KiB (the arena 16384 KiB less natmap's and natobj's reserves)

## 3. Checks

### Unit test (`tests/host/vbahead_test.c`, in `tests/port_selftest.sh`)

The test includes `natdraw.c` and drives `vb_alloc` with a 64-entry ring (256 KiB) and a GPU two frames behind.

| case | natvbahead=0 | natvbahead=4 | 4, natvbhot=100 |
| --- | ---: | ---: | ---: |
| 50 hot runs, then 10 stay + 30 new: "no room" | 500 | 84 | |
| 80 hot runs in 64 entries: runs found | 23,837 | 23,837 | 19,352 |

The test also checks that no entry is freed while its `seq` is past the done count. It checks that the margin's
counts stay in step with the ring, and that the FIFO's own case (departing runs are the oldest) takes no margin and
fails nowhere. The selftest passes in the kh1fast VM. `ps2mc_test` fails in that container; it is unrelated to natvb.

### Vita3K (`tt2_vita.txt`, `goto=3,1,0`, `frames=7000`)

Vita3K's timing is not the Vita's, so these runs check behaviour, not speed.

- **Default ring (10 MiB):** a 7,000-frame fight fills ~1.9 MiB, so nothing fails with any setting. The owner's ring
  filled over a long play session, which this route does not reach.
- **3 MiB and 4 MiB rings (`natvbmb=3` / `4`, reserves 0):** 0 "found no room" with both settings, and the same counts
  within run-to-run noise.
- **2 MiB ring (`natvbmb=2`):** the fight's hot set fills the ring. Results by build:

| build, setting | runs | "found no room", frames 2,800–7,000 | runs found |
| --- | ---: | --- | --- |
| 0.1.1540, natvbahead=0 | 2 | 310, 304 | |
| 0.1.1540, natvbahead=2 (no guard) | 1 | 95 | |
| 0.1.1540, natvbahead=4 (no guard) | 2 | 833 (97 in the fight), **309,654** | ~300 a window once thrashing |
| 0.1.1540, natvbahead=1 (no guard) | 1 | **427,001** | |
| 0.1.1541, natvbahead=0 | 2 | 751,536, 748,958 | 500,342, 500,196 |
| 0.1.1541, natvbahead=4, natvbhot=50 | 3 | 735,922 – 741,907 | 506,523 – 511,964 |

The two builds' natvbahead=0 rows differ by three orders of magnitude, from run-to-run variance in the fight. The
0.1.1541 runs had ~1.8 of 2 MiB in flight the whole fight. In the 0.1.1540 runs without the guard, the margin thrashed
in two of four. Its diagnostic showed ~1.4–1.9 MiB of the 2 MiB ring in flight when it started, with cached runs falling
from 19,500 to ~300 a window. With the guard (0.1.1541), every allocation in that state waits on the head alone (0 taken
out ahead). It does as well as natvbahead=0 or slightly better (hits +1–2 %, misses −22 %). No ring size helps there:
the hot set does not fit.

### The Vita (VPK 0.1.1541, 2026-11-17)

`tt2_vita.txt`, `goto=3,1,0`, `frames=10000`, `natvbdiag=1`, one run each:

| setting | windows past frame 2,800 | "found no room" | natvb misses | entries made | ring's most in use | pictures/s, fight 4,200-6,600 |
| --- | ---: | ---: | ---: | ---: | --- | ---: |
| natvbahead=0 | 63 | 0 | 514 | 249 | 732 KiB of 10,240 | 29.9 |
| natvbahead=4 | 63 | 0 | 514 | 249 | 732 KiB of 10,240 | 29.9 |

The scripted fight starts from the card's save and jumps straight to the Second District, so the ring never gets past
~0.7 of its 10 MiB. Neither the margin nor the guard is reached (0 taken out ahead, 0 held), and the two runs match
(run clocks 939 / 939 / 1,343 against 939 / 938 / 1,345 ms). So the change costs nothing on the console. The owner's
failures came from a ring filled over a long play session (the 0.0.169 run had visited several rooms before its
Second District fights), and no scripted route here reaches that.

**Still owed:** the owner's own play on 0.1.1541 or later, with `natvbdiag=1` in config.txt. Then compare
the Second District windows' natvb, natvbahead and natvbdiag lines with 0.0.169's:
- **The margin acts** (entries taken out ahead > 0, few allocations held): "found no room" should be near 0 and natvb
  misses at the First District's level.
- **The guard holds** (natvbdiag: in flight more than half the ring): the hot set does not fit the ring. The next step
  is more room, either a larger `natvbmb` from CDRAM (13+ MiB free in those windows) or smaller reserves.
