# Console session 0.8.300 (2026-12-14)

The owner asked for this session: "vita is on, you install and test everything".

**Build**
- Commit: develop `1e666b2e`, which is phase 7/8 batches 85-87 with main merged in (v0.4.0's single VPK, #391, #392, #395).
- VPK: `KH-Vita-0.8.300.vpk`, SHA-1 `43c04515`.
- Unstripped ELF: `build/symbols/0.8.300/kh1.elf`.

**How it ran**
- Each run installed the VPK's eboot and put the Vita's own eboot back afterwards (`HW_KEEP_APP=1`). Every run read back identical.
- Runs were in real time, from the owner's `config.txt` with the keys below.
- Script: `runtime/hw-1e666b2e/run.sh`; logs are in `runtime/hw-1e666b2e/<run>/kh1.log`.

All 10 runs reached their `frames=` (exit 0), and none crashed.

## The v0.3 crash's skip route (#391)

`dc_hangar_skip_vita.txt` with `goto=2,1,1 skipscenes=1 scenelog=2 frames=6900`.

The route skipped all three scenes, as written: rooms 2,1 → 2,4 → 2,5 → 2,8. The effects' heap peaked at **88 KiB of 1024**, the same as in Vita3K. Its largest free block never fell below 899 KiB.

v0.3, which predates `pppffwdchk`, ran out of this heap in the same skip run and crashed (`docs/ppp-heap.md`).

## A/Bs (the 0.8.299 plan's queued candidates)

Side A is the defaults; side B turns the change off. The numbers are pictures/s from frame 900 to the end, with loads left out.

| candidate | route | A | B | result |
|---|---|---|---|---|
| #317 natfarkey | tt | 37.29 | 37.38 (`natfarkey=0`) | no gain |
| #318 natmapcall=3 | tt | 37.29 | 37.30 (`natmapcall=2`) | no gain |
| #318 natmapcall=3 | di3 | 36.88 | 36.92 (`natmapcall=2`) | no gain |
| #321 gspktrec | tt | 37.29 | 37.36 (`gspktrec=0`) | no gain |
| #321 gspktrec | dj | 43.83 | 43.69 (`gspktrec=0`) | no gain |
| #345 snapsize | tt | 37.29 | 36.45 (`snapsize=0`) | **gain** |

**#345 in Traverse Town's arrival event** (frames about 4,490-4,950):

| | pictures/s | worst window | game thread |
|---|---|---|---|
| `snapsize=1` | 29.3 | 25.4 | 1,327 ms a window |
| `snapsize=0` | 22.8 | 7.5 | 1,076 ms a window |

The event's hitch (the 7.5 window) is gone with `snapsize=1`. The issue expected no window under about 45 pictures/s, but the event stays near 30.

**Caveat.** `hw_log.py` puts each pair's A and B in different timings: in these real-time pad routes, scene changes land a few frames apart. The whole-run differences under 0.2 pictures/s are within that noise, so they show no gain, not a measured zero. Every default stays as it is.
