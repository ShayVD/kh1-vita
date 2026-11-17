# Draws skipped for "texture", and where the CDRAM goes (2026-11-16)

Ticket 4 of the 0.8.0 run triage (`docs/vita-run-2026-11-16.md` on `feat/run-triage`). In the 0.8.0 hardware log,
vitaGL's free CDRAM fell from 30,257 KiB to 3,769 KiB, and `vitagl.c` skipped 91 draws with `skip("texture")`: 2 at
the title, 5 in the First District, and 84 in Traverse Town room 11, 44 of them in the synthesis menu. The guess was
that a texture creation failed when CDRAM ran out.

## Finding 1: no texture creation failed

- vitaGL's allocator falls back from CDRAM to main RAM (`gpu_alloc_mapped_aligned_for_gpu_inner`: VRAM, then RAM,
  then PHYCONT). In the 0.8.0 log, main RAM stays at 9,677 KiB free for the whole run. vitaGL logs no allocation
  failure.
- 0.8.140 logs every failed creation (`kh1-vgl: texture creation failed: <kind> W x H psm, bytes; vitaGL free ...`)
  and a count in the new `port's GPU memory` line. The Vita3K run below has 0 failures.

So the skips were not caused by a lack of memory.

## Finding 2: the skips are TEX0 with TH over 10

0.8.140 logs why each skipped draw had no texture. On the Vita3K route below, all 17 skipped draws have the same
reason:

```
kh1-vgl: draw with no texture (loose texture over 1024 texels): slot -1, 2 x 8192 psm 1b tbp 17e7, frame 7316
kh1-vgl: draw with no texture (loose texture over 1024 texels): slot -1, 2 x 8192 psm 2c tbp 1e55, frame 7316
kh1-vgl: draw with no texture (loose texture over 1024 texels): slot -1, 2 x 2048 psm 2c tbp 08bd, frame 7316
kh1-vita: draws skipped for no texture, by reason: loose texture over 1024 texels 17
```

The game sends TEX0 with TH = 13 or 11, which is above the GS limit of 10. The texture cache refuses such a texture
(`texcache.c`: `tw > 10 || th > 10`), and so did `vitagl.c`'s loose path (`w > 1024 || h > 1024`), so the draw had
no texture. The port already clamps TW/TH to 10 for the sampler (`drawstate.c`) and for the UV scale (`vertex.c`).
Only the texture read refused it.

**Fix:** `vitagl.c` `tex0_clamp` rewrites TW/TH above 10 to 10 before the loose path keys, stamps and reads the
texture, so it reads 1024 texels on that axis. Draws with TW/TH up to 10 are unchanged, so their pictures are
unchanged.

- `texclamp=1` (the default): clamp.
- `texclamp=0`: refused and skipped, as before.

The host's `gxm.c` and the software GS model (`host/null/gsmem.c`) still refuse TW/TH above 10. Host picture hashes
are made without `vitagl.c`, so this change leaves them as they were.

## Finding 3: where the CDRAM goes

The new `port's GPU memory` line (printed after `vitaGL memory free`) splits the port's own GPU memory into cache
textures, loose textures, tile copies (regtile/regmap) and targets. In the 0.8.0 log, the drop in Traverse Town
lines up with two things:

- regmap's tile copies growing to their full `tilemb=8` MiB, and never being given back across rooms;
- the texture cache's slots (256 slots, budget `texcachemb=48` counted at 4 bytes a texel, which is more than the
  CDRAM has).

It is a cache with no CDRAM budget, not a leak.

**Change:** `tileage=N` (default 150 frames). A tile copy that no draw has bound for N frames is given back to vitaGL;
its slot is reused. `tileage=0` keeps every copy until its room is wanted, as before. Targets are not freed: their
pixels are GS memory state.

## Vita3K run, 0.8.140 (`shop_en.txt`, card `mc0`, 14,000 frames)

Agrabah (world 8) → world map → Traverse Town (world 3) → First District shop → field menu.

| frame | vitaGL free CDRAM (KiB) |
|------:|------------------------:|
| 8 | 32,469 |
| 993 | 27,121 |
| 2,817 | 20,024 |
| 5,302 | 17,586 |
| 7,888 | 16,436 (entering Traverse Town) |
| 9,084 | 10,682 |
| 10,682 | 8,761 |
| 11,468 | 11,552 |
| 13,052 | 15,116 |
| 13,997 | 12,558 |

At the end of the run, the port held:

- cache textures: 6,747 KiB (256 slots);
- loose textures: 2,313 KiB (18);
- tile copies: 2,624 KiB (41), with 113 copies (7,232 KiB) given back by `tileage` over the run;
- targets: 3,934 KiB.

There were 0 failed creations and 17 skipped draws, all for TH over 10. The lowest free CDRAM was 6,105 KiB.

## Vita3K runs, 0.8.141 (the clamp), same route

| build and switches | draws | skipped | lowest free CDRAM | free at the end | tile copies held at the end |
|---|--:|--:|--:|--:|--:|
| 0.8.140 (defaults) | 1,435,123 | 17 | 6,105 KiB | 12,558 KiB | 2,624 KiB (41) |
| 0.8.141 (defaults: `texclamp=1`, `tileage=150`) | 1,435,425 | **0** | 8,085 KiB | 12,195 KiB | 2,624 KiB (41; 111 given back) |
| 0.8.141, `tileage=0` | 1,438,801 | 0 | 8,372 KiB | 9,571 KiB | 5,248 KiB (82) |

- No creation failed in any run.
- With `tileage`, 2.6 MiB more CDRAM is free at the end of the route.
- Pictures:
  - Host picture hashes are unchanged, because the host builds without `vitagl.c`.
  - On the Vita, only draws that were skipped before change, because only TEX0 with TW/TH over 10 is affected.
  - Vita3K screenshots were not compared.

## Hardware, 0.8.142 (2026-11-17, Vita at 192.168.1.4)

Route: `tests/host/pads/synth_vita.txt`. It is new, built from `items_vita.txt` and `itemnames_en.txt`:

- it loads save 07 from the console's card;
- `goto=3,11,52` takes it to Traverse Town room 11, the synthesis shop;
- it opens the field menu's Items, Equipment and Status pages;
- then `goto vm 4`, the synthesis Moogle, and the synthesis list, where it picks a recipe.

The run is `tools/vita/hw_run.sh OUT 1800 goto=3,11,52 frames=11600 renderer=native fps=1`, with
`PAD=tests/host/pads/synth_vita.txt` and `HW_KEEP_APP=1`. The owner's eboot.bin and files went back after each run.
The read-back SHA-1 was identical.

| switches | draws | skipped | lowest free CDRAM | free at the end | loose textures at the end | tile copies at the end |
|---|--:|--:|--:|--:|--:|--:|
| defaults (`texclamp=1`, `tileage=150`) | 861,996 | **0** | 6,274 KiB | 6,878 KiB | 8,044 KiB (29) | 3,520 KiB (88; 103 given back) |
| `texclamp=0 tileage=0` | 875,411 | 1,192 | 3,508 KiB | 11,236 KiB | 2,326 KiB (18) | 4,928 KiB (77) |

**Where the off-switch run skipped:** all 1,192 skips were "loose texture over 1024 texels". They fell between GPU
frames 8,662 and 10,788, which is the synthesis Moogle's talk and the synthesis list. The textures named are
32768 x 1 (psm 32) and 1 x 8192 (psm 3a), on top of Vita3K's 2 x 8192 and 2 x 2048. No texture creation failed in
either run.

**What the clamp costs:** those textures now take CDRAM as loose textures, 8 MiB at the end of the default run. The
lowest free CDRAM was still higher with the defaults than with the switches off, because `tileage` gives copies
back. Neither run crashed, and both reached `frames=11600`.

**Not checked:** no screenshots of the synthesis menu were taken, so the clamped draws have not been checked by eye.
