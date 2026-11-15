# Traverse Town's First District: the wait at the frame's start, the map's region windows (`framewait=`, `regmap=`)

2026-11-15, `feat/first-district-gpu`. config.txt `framewait=`, `regmap=`, `tilemb=`; host `KH1_HOST_REGMAP`,
`KH1_HOST_REGTILE`. "The plan" is `docs/native-plan.md`; its sections are named in quotes. Figures marked *host* are
the GPU stand-in's (tests/host/gxm_mock.c, the ARM build under qemu); figures marked *Vita* are from logs of the
real console, with the run named.

## What limits the First District

"0.6.0 on the Vita" left the First District at 25.1 pictures/s (26.2 with main's later merges) with the GPU thread's
window full: recording 797 ms, submit 1,199 ms, 407 of the submit waiting at the frame's start for the GPU to finish
the picture before. Four changes that cut only the GPU thread's CPU work (#83, #85, #86, #93) moved nothing: the wait
grew by what they saved.

The existing logs say why. A picture on the GPU thread is three stretches, one after the other (Vita,
`build/hw/pr93-tt-off1`, the First District's 11 windows, main's defaults; ms a picture at 51.4 pictures a window):

| stretch | ms a picture |
| --- | --- |
| recording the next frame's commands (R) | 16.2 |
| the wait at the frame's start, `finish_at(0)`: a `glFinish` (W) | 6.1 |
| the submit's own work (S) | 16.7 |
| **the period** | **38.9** (25.7 pictures/s) |

The GPU gets the picture's work late: the submit first sends the shadow passes (small), and the 3D scene's first
part is handed over only when its last draw is submitted, about 10 ms into the 16.7; its later parts and the display
copy follow at the end. From there the GPU needs until the end of the next frame's wait: (16.7 - 10) + 16.2 + 6.1 =
~29 ms. So the period is not R + S (32.9 ms, which would be 30.4 pictures/s): it is the 10 ms before the hand-over
plus the GPU's 29 ms, and the GPU thread stands still for W while, 20 ms earlier, the GPU stood still for the first
10 ms of the submit. Cutting R makes W longer by the same amount (#83's result exactly: 91 ms a window off the
recording, 85 more of waiting). Cutting the GPU's 29 ms, or not waiting, is what moves the picture rate.

Two things follow, and they are this branch's two changes:

1. **The wait itself is not needed** (`framewait=0`, below): what it protects can be protected piece by piece, and
   then the GPU's 29 ms run beside the next frame's recording and submit. The period becomes the larger of R + S
   (32.9 ms) and the GPU's whole picture (~30 ms).
2. **The GPU's time has to come down with it**, or the GPU becomes the limit one step later. The count below says
   where its fragments go.

## What the GPU is given in a First District picture (host)

`tt_vita.txt` with `KH1_HOST_GOTO=3,0,0` (the First District from the card's save), Vita-like, 678 x 384 for the 3D
target and 678 x 448 for the display; two pictures, frames 4,768 (four shadows: 15 scenes on the host) and 5,270
(three shadows: 12 scenes). `tools/host/filltable.py` on a `KH1_HOST_GXM_CALLS=1` run, the draws grouped by what they
are. Pixels are the fragments a draw's triangles cover inside the scissor.

| what | frame 4,768: draws | pixels | share | frame 5,270: draws | pixels | share |
| --- | --- | --- | --- | --- | --- | --- |
| the display copy (3D target to the display, 678 x 448, opaque) | 1 | 303,744 | 15.7 % | 1 | 303,744 | 18.3 % |
| 3D: the clear (flat, writes Z) | 1 | 260,352 | 13.5 % | 1 | 260,352 | 15.7 % |
| 3D: the sky (5 native draws, P8, blended, no depth) | 5 | 260,352 | 13.5 % | 5 | 260,352 | 15.7 % |
| 3D: the shadows' sprites (the ground under each character again, sampling the slot; 98 % of it discarded as transparent) | 4 | 258,913 | 13.4 % | 3 | 77,427 | 4.7 % |
| **3D: the map, alpha-tested, texture read through a REGION_CLAMP window** | 44 | **239,966** | 12.4 % | 38 | **405,716** | 24.4 % |
| 3D: the map, alpha-tested, through a REGION_REPEAT window | 15 | 208,486 | 10.8 % | 6 | 2,593 | 0.2 % |
| 3D: the map, alpha-tested, a plain texture | 1 | 5,304 | 0.3 % | 6 | 25,890 | 1.6 % |
| 3D: the HUD (P4 / P8, blended) | 24 | 112,026 | 5.8 % | 24 | 112,026 | 6.7 % |
| 3D: blended models and map layers | 131 | 85,466 | 4.4 % | 94 | 65,960 | 4.0 % |
| 3D: effects on the GS path (the lamps' glows) | 11 | 16,921 | 0.9 % | - | - | - |
| the shadow passes: off-screen buffer, 256 x 256 (frame read for FBMSK 1) | 52 | 99,682 | 5.2 % | 44 | 82,065 | 4.9 % |
| the shadow passes: the copies into the slot, 256 x 192 (frame read) | 4 | 80,904 | 4.2 % | 3 | 64,520 | 3.9 % |
| **the picture** | 293 | **1,932,116** | | 225 | **1,660,645** | |

Beyond the fragments: each shadow after the first ends the 3D target's scene and begins it again (the shadows share
the off-screen buffer and the slot; cmdbuf.c's `hoist` moves the first pair ahead of the 3D scene), a store and a load
of 260,352 pixels of colour and of depth each time. Frame 4,768 loads 1.76 M pixels of colour for its 1.93 M shaded.
On the Vita the First District's later windows have three shadows a picture: 3.3 scenes of the 3D target, 3 of the
slot capture, 3 off-screen and the display's, 10.3 scenes a picture (`pr93-tt-off1`, `gpu passes`).

What the count says:

- **Nothing is hidden work that a deferred GPU skips.** The stand-in now also counts what a tile-based deferred
  renderer would shade (`kh1-gxm-tbdr`): of the 3D scene's 1,062,223 covered pixels it shades 912,199 (the 150,024
  that fail depth are the map's own, rejected before shading); the clear's 260,352 are all shaded because the sky is
  blended over every one of them.
- **The map's pixels are the largest class and nearly all of them (448,000 of 454,000 in one picture, 408,000 of
  434,000 in the other) read their texture through a region window.** A REGION_CLAMP window makes the shader divide
  ST by Q itself, clamp the coordinate and read the texel from the computed coordinate (a dependent read); a
  REGION_REPEAT window that is not a tile at the origin makes it compute four taps. "The fragment shaders' fast
  form" (docs/gpu-fill.md) measured what the dependent read costs on the Vita: Destiny Islands' landscape 26.8 ->
  30.0 pictures/s when the plain textures got the direct read (`fastfs=2`). The windows never got it. On the Vita
  `regtile=1` already draws the repeat windows that are tiles at the origin from a tile texture (every repeat
  window of these two pictures is one: masks 127 and 255, fix 0), so there the class left is the clamp windows:
  240,000 and 406,000 pixels, 12 % and 24 % of the picture's fragments.
- **The sky's blend does nothing**: its source alpha is 255 at every one of its 260,352 pixels (the new `alpha
  lo..hi` of a draw's line). Drawn opaque it would hide the clear under it (two opaque layers: the clear's 260,352
  flat pixels are then never shaded). Not done here: it needs a proof a frame that the palette's and the cached
  vertices' alpha are all 0x80 or more, which is the palette cache's and natvb's ground; the pixels it saves are
  the cheapest kind (flat).
- **The shadows' sprites shade 77,000-259,000 pixels to write 1,400-7,000.** They are the ground's own polygons
  drawn again with the slot's texture projected; outside the shadow the clamp window returns a transparent texel and
  the alpha test discards it. They sample a render target, so no mapped copy applies. A scissor from the projected
  window would cut them; not done here.
- **The display copy and the present are two full-screen passes** (303,744 pixels, then the 960 x 544 quad). Merging
  them changes the picture (one resampling instead of two, and the present samples the display target unfiltered):
  left, as in docs/gpu-fill-2.md.
- **The 3D scene's splits** are the one large item that is not fragments: 2.3 more scenes of the 3D target a picture
  on the Vita, each a load and a store of colour and depth, 260,352 pixels each way. Removing them needs each shadow's
  copy of the slot kept apart (a target of its own for each capture), so that every shadow pass can go ahead of the
  3D scene; see "Left".
