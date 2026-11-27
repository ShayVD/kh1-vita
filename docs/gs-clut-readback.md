# The CLUT readback wait (Second District, 2026-11-23)

## What the logs show

In 0.0.211's Traverse Town Second District (w3r2), the GS worker waits ~849 ms a window for the GPU thread, which is
busy the whole window. Its submit is 1,461 ms. Of that, **622 ms is `gpu waits ... for CLUT readbacks` (48, one a
picture)**, and `gpu ops: pal readback 625 ms`.

Every room has about one CLUT readback a picture that `rbcache` cannot keep, because the target was drawn since.
Each waits for the scene that last drew its target (`vitagl.c` `KH1_GXM_PAL_READBACK`, `wait_scene` at 2). When the
GPU runs a picture behind, that wait is the rest of the picture before.

Per-window averages:

| room | readback wait |
|---|---|
| island (w1r5) | 24 ms |
| Darkside (w1r8) | 193 ms |
| Second District (w3r2) | 262 ms average, 622 in a heavy window |

[disney-castle-gpu.md](disney-castle-gpu.md) found the same readbacks in Disney Castle: two CLUTs (alpha ramps) at
CBP `0x0000` / `0x0002` in the display target, read every picture with the same entries.

## rbstale (config `rbstale=`, default 1)

A CLUT read back with the same 256 entries 4 times in a row (keyed by target, CBP, key and size) is taken from the
palette buffer that holds them, with no wait. The streak breaks in two ways:
- **Later check, no wait.** Once the GPU is past the scene that take would have waited for, the four blocks are read
  and hashed. A different hash makes the next readback wait and read. That covers a real change, and a later scene
  drawing over those pixels since.
- **Forced read.** Every 8th take waits and reads as before.

A read whose entries differ ends the streak. On a change, the CLUT can be one picture late. With the forced reads,
it is at most 7 pictures late if the later checks never ran.

The log line is `rbstale=1: N CLUT readbacks taken ... with no wait, N checked after (N differed), N forced reads`.
Compare `gpu waits ... for CLUT readbacks` against 0.0.211.

The host has no vitaGL backend, so the Vita is the check: the picture (fades, the HUD's ramps) and the waits.

## 0.0.212 on the Vita (2026-11-23, Second District with the Guard Armor fight)

w3r2, 119 windows, against 0.0.211:

| | 0.0.211 | 0.0.212 |
|---|---|---|
| fps | 25.3 | 26.5 |
| readback waits a window | 262 ms (28) | 155 ms (19) |
| GPU thread submit | 1,248 ms | 1,095 ms |
| game waits for the GS worker | 625 ms | 471 ms |

No check differed, and no picture fault was reported.

Window by window the split is clear:
- **Quiet stretches:** ~14-16 reads and ~100 taken a window, with waits near 0.
- **The Guard Armor fight:** 60-120 *reads* a window and 0 taken. The CLUTs change every picture, so no streak forms.
  The waits come back, up to 440 ms.

Those CLUTs are animated, and `rbstale` cannot take them. To know whether the GPU draws them or the CPU uploads them
into the target (which the CPU could read without the GPU), the next run uses `fdump=15000,900,30` in config.txt.
That writes each readback's CBP, target and blocks, every 15 s from frame 15,000 (backup `config.txt.bak-prefdump`).

## The fight's CLUTs (fdump, 0.0.218, 2026-11-24)

`fdump=11000,600,10` on the Vita caught ten pictures of the fight. Every readback in them is one of two CLUTs, both in
the display target (FBP 0, FBW 8):
- **CBP `0x0000` (slot 200):** blocks at (0,0) (8,0) (0,8) (8,8).
- **CBP `0x0002` (slot 202):** blocks at (0,8) (8,8) (16,0) (24,0).

They are the same two CLUTs as in Disney Castle ([disney-castle-gpu.md](disney-castle-gpu.md)). There they held alpha
ramps; in the fight their entries are the picture's top-left pixels (alpha 0x80, dark RGB), so they change every
picture. Each picture reads them once, during the 3D target's scene, and `rbcache` keeps them for the ~8 more readbacks
of that picture. Each read waits for the scene that last drew the display target, the picture before, so the CPU
stops overlapping the GPU. In 0.0.218 the fight's windows ran 45-50 pictures (of 60) with 300-990 ms of these waits.

**rbdisp** (config `rbdisp=`, default 0): a readback from the display target reads its blocks as the memory holds them
then, with no wait for the scene that last drew it; only the wait for the ring's next palette buffer stays. The entries
can be the picture before's, or part of it. In Disney Castle a wrong slot 114 never changed the picture (#257), so these
CLUTs' entries may not reach the screen. The `rbstale=` log line counts `rbdisp`'s reads. Check the fight's waits and
pictures, and its look, against 0.0.218.

## 0.0.219 on the Vita (rbdisp=1, 2026-11-24)

The fight's last 70 windows against 0.0.218:

| | 0.0.218 | 0.0.219 |
|---|---|---|
| pictures a window (of 60) | 51.2 | 52.2 |
| CLUT readback waits | 304 ms | 0 (98 reads with no wait a window) |
| waits at the frame's start | 22 ms | 201 ms |
| waits for uploads into targets | 98 ms | 248 ms |
| GPU thread submit / of it waiting | 1,258 / 424 ms | 1,275 / 449 ms |

The readback wait is gone, but the same time is now spent waiting at the frame's start and for the CPU's uploads into
the off-screen target. The total wait barely moved, so the GPU itself is the limit in the fight: whatever sync point
comes first waits for it. Next run: `gputime=1`, to see which scenes take the GPU's time (the off-screen passes, 264
scenes and ~900 draws a window, each scene loading its colour and depth, are the first suspect).

## gputime=1 in the fight (0.0.219, 2026-11-24)

The GPU is busy ~2,000 ms of each 2 s window in the fight, so it is the limit. The 3D target takes 1,100-1,200 ms of
that, ~23 ms a picture (10-20 ms before the fight).

The fight's pictures each open the 3D target ~5 times (200-300 3D scenes a window against 60 before it). A dump of one
picture (0.0.218's fdump) shows why. Each shadow, of Sora and each piece of the Guard Armor, is:
1. an off-screen scene (3a00, 256 x 256, colour and depth loaded),
2. a slot capture scene (3600, 256 x 192, loaded),
3. a 3D target scene of **one draw** that loads the 678 x 384 colour and depth and stores them again.

Only the first 3D scene (~150 draws) and the last (~50) are real. The four one-draw scenes between them each cost a
full load and store of the 3D target. The next step to look at: keep the 3D target's scene open across the shadows,
which needs each shadow's off-screen and slot buffers kept apart (they are reused within the picture) so their scenes
can run before the 3D scene.

The user saw slight texture faults in this run (rbdisp=1). rbdisp reads the display's pixels with no wait, so it is the
likely cause; it gained ~1 picture a window, the GPU being the limit. Back to rbdisp=0 on the Vita.

The reorder already exists: `shcopy=` ([shadow-copies.md](shadow-copies.md), 2026-11-16). It copies each capture but
the last into a target of its own, so `hoist` can put every shadow's passes ahead of the 3D scene. It has been off
since the 0.0.158 pair, where the GPU thread's CPU work was the limit and the GPU had room. The fight is the case that
doc left it for: the GPU busy the whole window. Next run: 0.0.219 with `shcopy=1` (rbdisp=0, gputime=0). Compare the
fight's pictures a window, its 3D scenes a picture (~5 before), and the `shcopy=1` watchdog line's checks (more than 5
captures in a frame is check 2).
