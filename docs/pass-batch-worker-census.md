# The 3D pass's splits, the batches' breaks and the GS worker's copy readers (2026-12-15)

A census before changing anything for three asks: fewer 3D-pass interruptions by uploads and CLUTs, fewer small
draws, less GS worker. Host routes (VITALIKE, natives on, `KH1_HOST_SPLITS=F0,F1`): the island's beach
(`beach_still_vita`, frames 4150-4400), Agrabah 8:19 (`al_load13`, goto 62@3400, 3500-3690), Traverse Town's First
District (`tt_vita`, goto 3,0,0, 3100-3390). The host's recorder is called twice a presented frame (one call empty),
so per presented frame is twice the per-call figures the census prints.

## The host's rbjoin now follows the Vita

The Vita sets `kh1_cmd_rbjoin = 1` (host/vita/main.c, 0.0.23); the host left it 0, so a CLUT read from a target
always split the open scene there. With `KH1_HOST_VITALIKE=1` the host now takes the Vita's 1 (`KH1_HOST_RBJOIN`
overrides). The first census (rbjoin 0) showed ~8 3D-scene splits a frame by CLUTs from a target in all three
rooms; with 1 none is left.

## 1. What still splits or reopens the 3D pass (rbjoin 1)

| Route | 3D-target scenes a presented frame | Splits by a transfer | Hoist refusals |
|---|---|---|---|
| Beach | 1.2 | copies into the 3D target, 0.3 a frame | none |
| Agrabah 8:19 | 1.0 | none | ~0 |
| Traverse Town | 2.0 | none | 1 a frame: the pass between samples the 3D target |

Traverse Town's second 3D scene is a pass of one blended draw (2 sprites) over the 3D target at the frame's start,
stored because the display pass after it samples the 3D target (hoist_ok's refusal 4). It must stay before that
read. No upload or CLUT in these rooms ends the 3D scene, and texture and palette uploads into other memory never
did (cmdbuf.c kh1_cmd_upload, clut_cmd; `xfer_joins` ~70 a frame). Nothing to move.

## 2. Why the object batches still break

natvbjoin's census over each whole route (host):

| Route | Joined | After another command | Another state | Matrices' home | No room |
|---|---|---|---|---|---|
| Beach | 8425 | 7280 | 54 | 95 | 1939 |
| Agrabah 8:19 | 2781 | 1833 | 9 | 138 | 0 |
| Traverse Town | 1397 | 1659 | 1 | 46 | 111 |

"After another command" is almost all a CLUT command (`natvb boundary: CLUT`): a palette slot change between two
cached runs. The Vita's own census agrees (0.4.20 horizon: 1330 CLUT boundaries a window, every one a changed
slot) and its paljoin census found 0 draws kept apart by the palette alone: the texture changes with it. A GXM draw
binds one texture and one palette, so these are real state changes. What is left joinable is "no room" (the ring or
the index cap) and the matrices' home, a few per frame at most.

## 3. The GS worker's copy readers

`hudnat=1` (default since 2026-12-14) writes the HP / MP arcs native (0.4.16: 351 arcs a window native, 0 left as
GIF). gsprov on the Vita (0.4.16, 0.4.20): loose textures 0 blocks read from the copy; uploads into targets 0-16
blocks a window, all from one writer (op 81137d69, sender 810e4df5, store 18). clutread / rawsrc read from the
sources.

## Outcome

No game change: each ask's mechanism is already on by default (rbjoin, hoist, xfer joins, natvbjoin / natbjoin /
natjc, hudnat, ldsrc / clutcont / clutread / rawsrc), and what each leaves is either an ordering the picture needs
or a few events a frame. The census code stays host-only (cmdbuf.c spl_note, `KH1_HOST_SPLITS`; nothing on the
Vita's path changes).

## The Vita's A/B line (0.4.21)

Each 2 s window the log now has `kh1-vita: frames: N presented, interval p50 / p95 / p99 ms, longest; a recorded
frame (F): S scenes, P passes, M of the 3D target, D draws`. The interval is timed where vitaGL's display queue sets
each picture (vgl_ui.c sample_display, 0.1 ms buckets); scenes are dls's GPU scenes, passes / 3D passes / draw
commands the recorder's (cmdbuf.c kh1_cmd_sum_*). With it, each step's switch can be A/B'd on the console with the
same save, room and camera: step 1 `rbjoin=0` / `hoist=0` against the defaults, step 2 `natvbjoin=0`, step 3
`hudnat=0`, `rawsrc=0`, `clutread=0`.
