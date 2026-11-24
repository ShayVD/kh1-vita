# The sound recording's replay and the mix's timing (#220)

## What went wrong

The Vita3K `tt` route's sound recording (`snd=1 sndrec=1`, made for #216) did not replay to its end in
`tests/host/snd_test.c`. At tick 24,810 the replay asked for a `sceSifGetOtherData` of 3,451 bytes (EE `0x84260000`
to IOP `0x52d90`) and `snd_test` printed "a sceSifGetOtherData of 3451 bytes the recording does not hold". After
that the replay's 'O' cursor stayed stuck, so later transfers (1,456 and 244 bytes, ...) failed the same way and the
samples stopped matching the game.

No transfer was missing from the recording. The recording holds 608 'O' records. The replay made only 541 calls.
Two sound streams play from EE memory in 2 KiB chunks (to IOP `0x53d90` and `0x52d90`). The game starts them with
RPC function `0x1e`, command `0x12`, at ticks 22,721 and 23,505. In the replay both streams stopped early:

| stream | recorded chunks after tick 23,500 | replay's |
| --- | --- | --- |
| `0x8528a820`, 86,688 bytes, to `0x53d90` | up to `0x852a1020` (tick 23,586) | up to `0x8529f820` (tick 23,518) |
| `0x8529fac0`, 136,912 bytes, to `0x52d90` | up to `0x852c22c0` (tick ~24,800) | up to `0x852a2ac0` (tick 23,561) |

Without those ~65 chunk fetches, the next transfer the replay asked for (the 3,451 bytes) did not match the
size of the next 'O' record left in the file.

## Why

The stream driver decides when to fetch the next chunk by polling the stream voice's current address:
`sceSdGetAddr` NAX, called from the driver's function at offset `0x0c904` (call sites return to `0x0ce88` and
`0x0cee8`). In the replay this read happened 5,134 times. In the deferred mode (`host/port/spu2.c`, the Vita's two
sound threads), the mix runs on its own thread several ticks behind the driver's ticks. So on the Vita, NAX answers
from a mix that lags the driver. The recording held the ENVX answers ('E'), which depend on the same timing, but it
did not hold the NAX answers. The replay mixes right after each tick, so its NAX values moved ahead of the Vita's:
the stream chunks came about 9 ticks earlier than in the recording, and both streams ended early.

To check this, the replay was run with the mix held back by K ticks. With K = 6, 8, 9 or 10 it replays the whole
recording with no message. With K = 0, 1, 2, 4 or 12 it loses the sync at tick 24,810. A fixed lag is not exact,
because the Vita's lag varies with thread timing. So the fix records the answers instead.

## The fix

`host/port/iop.c`'s `iop_sd_call` wraps every libsd call, both the interpreter's import answers and the translated
driver's direct calls (`#define kh1_sd_call iop_sd_call` around the `iop_rec.c` includes). It records the reads that
answer from the mix's state, `sceSdGetAddr`, `sceSdGetSwitch` and `sceSdGetParam` other than ENVX, as 'A' records
(fn, param, answer). The replay's hook `kh1_iop_replay_sd` gives the recorded answer back. `snd_test` uses the 'A'
records when the recording has any. Older recordings have none, so the driver answers those reads itself, as before.
Those older recordings can still lose the sync. Make a new recording to test a route.

The extra records cost 24 bytes each. The `tt` route makes about 43 a second.

## Checking

- A fresh `tt` recording made in Vita3K from the build with this change (0.0.68 at `c476f662`, the route's pad and
  config with `snd=1 sndrec=1`; `runs/auto-220-1/tt-rec`) has 28,853 ticks, 608 'O' records and 5,687 'A' records.
  `snd_test REC 0:0 127:0 127:1 511:0 511:1` replays every tick with no "does not hold" message. All five settings
  give the same samples and the same IOP instruction count (459,027,077), and the run exits 0.
- The old recordings replay as before. `auto-216-1/dj-rec` matches across `0:0 127:1 511:1`. `auto-216-1/tt-rec`
  still loses the sync at tick 24,810, because it has no 'A' records.
