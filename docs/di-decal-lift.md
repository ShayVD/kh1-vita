# Decals cut near the camera on Destiny Islands (2026-11-14, 0.6.0 -> 0.6.50, `feat/di-decal-lift`, config.txt `natp23lift=`, host `KH1_HOST_NATP23LIFT`)

Moved out of `docs/native-plan.md` (that file is at the 512 KiB limit of `tools/check_no_assets.sh`).

**Seen** (the user, VPK 0.6.0, default config, two screenshots in `build/hw/glitches-0.6.0/`): on Destiny Islands'
beach a strip of sand along the shoreline is a flat, paler quad with hard edges; on the ledge by the shack's upper door
the ground near the camera is grey-white and the moss shows as hard-edged rectangles. Both are the map's translucent
second layer (P3: the wet band, the moss) missing on the triangles that run under the camera, so the plain ground under
it shows.

**Reproduced.**
- Vita3K, 0.6.0, views of the same ground (save 01, `goto=1,0,1` puts Sora on the ledge by the shack's upper door;
  the beach under it): the layers are whole. Vita3K's depth compare hides it, as it hid the flashing of 0.3.0
  ("Ground layers flashing on the Vita" above).
- The host stand-in with the Vita's depth (`KH1_HOST_GXM_DF32=1`, a float per pixel) and the Vita's P0 rule
  (`KH1_HOST_NATP0NEAR=0`), on the ledge at frame 3,300 (kh1-arm-gxm, VITALIKE, `KH1_HOST_NATVB3=0` because the
  stand-in skips natvb3's draws): the moss is cut in bands and wedges from the camera outwards, the white ground
  showing (`docs/img/di-decal-lift-ledge.jpg`, left). With `KH1_HOST_NATP0NEAR=7` (the host's default) the same.

**Bisect.** One switch clears it: `KH1_HOST_NATP23EYE=0` (PR #74, "P2 / P3 behind the eye drawn natively", in 0.5.0
and 0.6.0) draws the layer whole (the picture's right side). None of 0.6.0's own changes (objtex, pendlazy, statememo,
keymemo, natrecskip, primfirst, pppref, ldback, qwake) is needed for it: with them all on, the picture is right once
natp23eye is off, so they were not switched one by one. The map code of PR #80 is not involved either.

**Cause.** A decal lies on the ground with the ground's own vertices, and it is drawn with ZTST GEQUAL and no Z write.
It passes only because the same triangle, through the same vertex shader, gives the same depth at every pixel. Since
natp23eye, a P3 batch with a vertex behind the eye is drawn natively, and `z23_clip` replaces each triangle that
crosses the VU's near plane by a fan with new points on that plane. The ground under it (P0) is not cut there: on the
Vita (`natp0near=0`) the GPU draws its triangle whole, and with `natp0near` on it is cut in plain float, not with the
program's rounding. Either way the decal's fan and the ground's triangle are now different triangles of one plane, and
the GPU interpolates their depth to values a few float steps apart. On a 24-bit integer depth those mostly round to a
tie. On the Vita's DF32M they do not, and the decal fails where the difference goes the wrong way: in bands, or over a
whole fan. These are the triangles under and beside the camera, which is where both screenshots show it. Before
natp23eye those batches went to the VU program and the GS path, whose overlays `zlift` raises (PR #65); natp23clip's
own fans (0.0.39, triangles within one unit in front of the eye) had the same
weakness but are rare.

**Fix** (`natp23lift=1`, the default; port code: vu1_draw.h `z23_clip`, natdraw.c `put0`, pipes.c `r_native_op_in`,
shadergen.c's native non-skinned vertex variants):
- `z23_clip` marks each fan vertex with `KH1_NAT_FLIFT` (0x200 in its F word, beside natp23far's 0x100). The strip's
  own vertices are never marked: an unclipped triangle still ties exactly.
- pipes.c knows the draw's GS state when it lists the vertices. For an overlay (ZTE, ZTST GEQUAL, ZMSK 1: zlift's
  rule) it passes `KH1_NAT_LIFTOK`, and `put0` then sets bit 5 of the vertex's `mi` byte (`KH1_NAT_MI_LIFT`). A draw
  that writes Z keeps its depth, so nothing an overlay leaves in the depth buffer changes.
- The vertex shader reads the bit and raises z by 2^-13 of its part inside 0 .. w plus 2^-22 of w (four Z24 steps),
  never past w. The relative part follows the error, which grows with the depth value itself (near the eye the depth is
  near 1 and steep); in distance it is 1 / 8,192 of the distance to the eye, 0.06 units at 500.
- `natp23lift=0` (host `KH1_HOST_NATP23LIFT=0`) leaves the fans unmarked: 0.6.0's depth. The log's `natp23lift=` line
  counts the fan triangles marked and the P2 / P3 ops recorded as overlays and as others.

**Checked.**
- Host stand-in, the ledge, frame 3,300, float depth: fix on, the moss is whole (the picture's middle); against
  `natp23eye=0` the pixels that differ by more than 32 levels fall from 10,104 to 948, and what is left is the smooth
  shading difference between a native draw and the GS path next to the camera, not cut triangles. `natp23lift=0` gives
  0.6.0's picture pixel for pixel (hash f1c61aa6). On Destiny Islands 9,209 of 9,404 P2 / P3 ops are overlays (the
  beach route: 26,539 of 27,155), so the rule covers the layers in question.
- tests/host/vu1p23vb_test.c: every vertex of the 3,325 fan records carries the mark and no strip vertex does; listed
  with `KH1_NAT_LIFTOK` exactly the fans' 9,975 vertices get mi's bit 5 and nothing else changes; without it none.
  `far_test` is pinned to `natp23lift=0`. 0 differ.
- tests/host/shadergen_test.c: with bit 5 the shader's z is the formula's, x / y / w and the matrix index unchanged,
  never past w, at least four Z24 steps in front inside the planes; no other variant reads the bit. PASS (43 checks).
- The usual route, host stand-in at its 24-bit depth (`tt2_en.txt`, `KH1_HOST_GOTO=3,0,0`, 5,600 frames, VITALIKE),
  main against this branch: 7 of 7 picture hashes (every 333 frames from 3,000) and 22 of 22 GS digests identical,
  with 7,725 fan triangles marked and 3,017 of 3,023 P2 / P3 ops overlays on the way. Destiny Islands was
  not run at the 24-bit depth; at float depth five beach views are identical with the lift on and off (below).
- Vita3K, VPK 0.6.50, the ledge (`goto=1,0,1`, 4,500 frames): the regenerated vertex shaders compile and draw, the
  captures match 0.6.0's, 176-621 P3 ops a window recorded as overlays and none as others.

**The beach strip: not reproduced, same mechanism assumed.** Five views at the water's edge on the host stand-in with
float depth (Sora at (2670, 1254), (2746, 967), (2747, 1545), (2798, 1605), (2847, 1602); the last three are the
stretch of shore in the user's screenshot) give the same picture with the lift on and off, pixel for pixel: the
stand-in's interpolation does not break the tie there, though the fans are there (37,563 marked on that route). The
screenshot shows what the ledge shows: the wet band, a P3 overlay, missing on two large triangles that run under the
camera, in a build with natp23eye. So it is attributed to the same cause, and only the Vita run below can confirm
that the lift clears it.

**Limits.**
- The size of the lift is chosen from the stand-in and from float arithmetic, not measured on the GPU. If the Vita
  still shows cut decals, `natp23eye=0` is the certain way back (those batches on the GS path again, slower).
- A decal fan is in front of its plane by up to 1 / 8,192 of its distance: a wall that meets the ground more than
  ~500 units from the camera could let a fan through by under a tenth of a unit.
- P0's own near-plane fans (`natp0near`, off on the Vita) are not marked: P0 is the surface, not the overlay.

**On the Vita (2026-11-15, VPK 0.6.51 = this branch with main at `b5e48c3e` merged; `tools/vita/hw_run.sh`, logs and
pictures `build/hw/0.6.51-*` in the main checkout): the cause is confirmed, the lift is not enough.** Three runs of
`tests/host/pads/di_decal_vita.txt` (`renderer=native fps=1 wide=1 frames=9300 goto=1,0,1 shot=3007,150,20`: the
ledge, the bridge, four stops along the water's edge; 20 display pictures a run, read back by the game's own
`shot=`), with the defaults, with `natp23lift=0` and with `natp23eye=0`. The pictures pair up by number (the
`natp23lift=0` run's are one picture later). ![the Vita's own pictures: defaults, natp23lift=0, natp23eye=0](img/di-decal-lift-vita.jpg)

| place (picture) | defaults (`natp23lift=1`) | `natp23lift=0` | `natp23eye=0` |
| --- | --- | --- | --- |
| the ledge, the camera settling after the arrival (3,007) | moss whole | **moss cut**: hard-edged white triangles and stripes | whole |
| the ledge, standing (3,157-4,507; ten pictures) | whole | whole | whole |
| the ledge, walking to the bridge (4,657) | **moss cut**: one white triangle by the bridge | cut there too, another shape | whole |
| the beach by the bridge's posts (5,707, 5,857) | **pale hard-edged wedge** on the wet sand | the same wedge | wet sand whole |

- **natp23eye is the cause on the hardware too**: every cut in the 40 pictures of the first two runs is absent in the
  `natp23eye=0` run's picture of the same moment.
- **The lift helps in one picture and fails in three.** On the ledge it clears the cut of picture 3,007; a cut is
  left in 4,657. On the beach the wedge is the same with the lift on and off, though the log shows the lift at work
  there (hundreds of P3 ops a window recorded as overlays with marked vertices). So either 2^-13 is too small for
  what the Vita's interpolation does to those fans, or the beach's fault is not the depth tie at all. Not known
  which: no run with a larger lift was made.
- The standing ledge view that shows the fault on the host stand-in with float depth does not show it on the Vita
  (ten pictures, all three runs alike). The user's screenshot of the ledge is from the bridge's side, a view this
  route does not hold.
- Picture rate, `tt_vita.txt` as the `0.6.0-tt-base-N` runs (pictures a second; 0.6.0 / 0.6.51): the save's room
  29.8 / 29.1, the First District walking 25.1 / 25.9, the pause menu 24.0 / 24.0, the busier view 18.7 / 19.0. One
  run, and 0.6.51 also carries main's merges since 0.6.0, so this shows no cost of the lift but does not measure it.
- All four runs ended at their last frame with 0 bad DMA sends. The owner's `config.txt` was put back and compared
  (147 bytes, the same sha1). The console's eboot is 0.6.51's now.

**Where this leaves the branch.** `natp23lift` is a partial fix. The certain one today is `natp23eye=0` (those
batches on the GS path again), whose cost on the Vita is not measured here. Next, each needing a Vita turn: the lift's
size as a config value and a run at 2^-10 and 2^-8; if the beach wedge stays at any size, it is not the depth tie,
and the fan's own attributes (colour, fog, texture coordinates at the new points) are the next suspect.

## The lift as a second matrix, and natp23eye off by default (2026-11-15, `feat/di-decal-fix`, VPK 0.7.50 / 0.7.51)

**Outcome.** The cuts left after 0.6.51 are not a depth tie, so no lift clears them. `natp23eye=0` is the default
from 0.7.51: the batches with a vertex behind the eye go to the VU program and the GS path again, whose pictures are
whole in every console picture taken, for 0.8 pictures a second on one stretch of the beach. `natp23eye=1` stays as
the switch. `natp23lift` is kept, reworked, for the fans that remain (natp23clip's).

**What 0.6.50's lift did wrong, and the rework.** The vertex shader raised a marked vertex's z by 2^-13 of z plus
2^-22 of w, "never past w". A fan's new points lie on the near plane, which is z = w in the GPU's clip space, so
they were not raised at all, and the raise the GPU interpolates over the fan ran from the full amount at the far
vertices down to nothing at the near plane. The depth is 1 / w here (the log's line: `depth 6e-08 + 0.99995 / w`,
so clip z is the same 1.0 at every vertex and w is the distance in near-plane units). The rework (natdraw.h
`KH1_NAT_FLIFT`, natdraw.c `kh1_nat_lift_mat` / `put0`, pipes.c `r_native_op_in`):
- A fan vertex of an overlay reads a second matrix, which pipes.c puts after the op's own: the same x, y and w rows
  (the same bits, so the same pixels), and the z row plus k times its part across the w row. That adds k B to clip z
  at every vertex, the near plane's included: the depth of a point a fraction k of its distance nearer the eye. The
  GPU clips what this pushes past z = w, the strip within k of the near plane's distance.
- The matrix is sent only with a draw that lists such a vertex (`kh1_nat_lift_put`).
- The native vertex shaders are 0.6.0's again (mi's bit 5 and its eleven instructions are gone).
- `natp23lift=` is the size: 0 off, 1 the default (2^-10), n = 2 .. 30 the fraction 2^-n. `natp23lift=-1` is a check
  mode: the fans of overlays at the largest depth, in front of everything; a fault that stays with it is not a lost
  depth test (host `KH1_HOST_NATP23LIFT`, the same values). The log's line adds the fraction, the vertices raised
  and the last matrix's A and B.
- tests: natdraw_test (the matrix keeps x, y and w and raises z by k B, to under 1%; no perspective leaves it; the
  config values), vu1p23vb_test (a fan's listed vertices carry the matrix index, 9,975 of them, the strip's never;
  the check mode sets mi's bit 6 instead and nothing else), shadergen_test (49 checks). Vita3K, 0.7.50, the ledge:
  draws as before, 2,500-2,700 fan triangles a window raised.

**On the Vita: 0.7.50** (four runs, 19:51-20:20, `build/hw/0.7.50-*` in the main checkout; `di_decal_vita.txt`,
`renderer=native fps=1 wide=1 frames=9300 goto=1,0,1 shot=3007,150,20`, 20 display pictures a run; the console's
`config.txt` put back and compared, 147 bytes, the same sha1; its eboot is 0.7.50's).
![the console's pictures 4,658, 5,708 and 5,858: natp23eye=1 (left), natp23eye=0 (right)](img/di-decal-fix-vita.jpg)

| run | the ledge, walking (4,658) | the beach (5,708, 5,858) | pixels over 32 levels from `natp23eye=0` (4,658 / 5,708 / 5,858) |
| --- | --- | --- | --- |
| `natp23eye=1`, the lift 2^-10 (0.7.50's defaults) | **white triangle by the bridge** | **pale wedge on the wet sand** | 3,072 / 3,487 / 2,391 |
| `natp23eye=1 natp23lift=-1` (the fans in front of everything) | the same triangle | the same wedge | 3,072 / 3,487 / 2,391 |
| 0.6.51, the lift 2^-13 stopping at w (for comparison) | the same | the same | 3,072 / 3,487 / 2,391 |
| `natp23eye=0` | whole | whole | 0 |

- **The size of the lift does not matter**: 0.7.50's even 2^-10 gives 0.6.51's pictures (all 20 within 25 pixels, 17 of them identical; `natp23eye=0`'s 20 are 0.6.51's too, to the same 25).
- **The faults left are not the depth test.** With the fans at the largest depth the three pictures are the same,
  pixel for pixel, though the mode is at work (picture 3,008 differs in 2,075 pixels, where fans then cover what is
  in front of them). So in those places the fans pass their test anyway and it is the fans themselves that are
  wrong: enlarged, the beach wedge and the ledge triangle are drawn surfaces with the layer's texture smeared in
  streaks and hard, stepped edges, not the plain ground showing through. The cut of picture 3,007 in 0.6.50's
  `natp23lift=0` run was a depth tie, and any lift clears that one.
- **`natp23eye=0` is whole in all 20 pictures.** The user's three 0.7.0 screenshots of the same afternoon
  (`build/hw/main-0.7.0-user/`: the beach wedge again, and flat pale areas with straight edges over the moss by the
  shack) show the same layer on the same ground from other camera positions; that log has natp23eye's fans in the
  windows on Destiny Islands (over 1,500 fan triangles in one). They are taken for the same fault; those exact
  views were not captured with `natp23eye=0`.
- **What it costs** (pictures shown a second from the watchdog lines, `natp23eye=1` / `0`, by the route's stretch):

  | frames | 3,300-4,600 | 4,600-5,300 | 5,300-6,200 | 6,200-7,100 | 7,100-8,200 | 8,200-9,200 |
  | --- | --- | --- | --- | --- | --- | --- |
  | 0.7.50 | 9.18 / 9.35 | 8.35 / 8.51 | 11.22 / 11.30 | 29.94 / 30.11 | 29.94 / 29.11 | 29.94 / 29.94 |
  | 0.6.51 | 9.21 / 9.03 | 8.43 / 8.32 | 11.36 / 11.33 | 29.94 / 30.01 | 30.07 / 29.19 | 30.02 / 29.94 |

  One stretch, the second stop at the water's edge, is 0.8 to 0.9 pictures a second slower with `natp23eye=0`, in
  both builds; the others are within 0.2 either way, one run each. Three stretches sit at the 30 a second limit,
  which can hide a difference. The `distart=1` route to frame 12,000 with 0.7.50's defaults: 26.6 (3,000-5,000)
  and 30.0 after, as `pr93-di-on`.

**Not known: why the fans are wrong on the Vita.** They are right on the host stand-in and in Vita3K, which runs
the same eboot: the difference is the GPU's. Their positions, colours and ST are the program's clipper's, value for
value (vu1p23vb_test's eye test), and through the GS path the same polygons are whole.

**The fans clipped at x and y: tried, worse** (`natp23xy=1`, off by default; VPK 0.7.52, one console run,
`build/hw/0.7.52-dd-eye1xy`). The program clips its polygon at five planes (-z, -x, +x, -y, +y) before the GS sees
it; `z23_clip` cut at the near plane only and left a fan whose near-plane points lie far outside the picture for the
GPU to clip, which was the first suspect for the smear. With `natp23xy=1` the polygon goes through the program's x
and y passes too (`z23_plane_vu`, the same flags, t and rounding). vu1p23vb_test's xy test: over 4,811 drawn batches
no fan vertex is left outside x or y and the fans cover the same part of the picture as before (to 2e-6 of its area).
Vita3K draws the ledge as before with it. On the console, `natp23eye=1 natp23xy=1`: **the moss is gone from the
whole ledge and the wet band from the beach** (17,000 to 25,000 pixels over 32 levels from `natp23eye=0` in the
ledge's pictures, where 0.7.50 had 1,000 to 3,000), with 868 batches a window giving 124 fan triangles where
0.7.50 had 686 giving 1,666. So fans that lie wholly inside the picture's clip volume fare worse on the hardware
than fans the GPU clips itself, and neither is the emulator's picture. Two attempts on this path have now failed on
the console (the lift's size, the x / y clip) without the hardware's rule being understood; a third guess is not
worth a console turn. What is known to draw these polygons whole is the program's own output (screen positions,
Q, the GS's integers) through the GS path, so the way back to drawing them natively is that form, not clip space.

**Owed.** 0.7.51 and 0.7.53 (this branch's defaults, `natp23eye=0`) were not run on the console: their code path is
0.7.50's `natp23eye=0` run. The route's ledge stretches show 8 to 11 pictures a second in both builds and with either
setting, which is not this fault's and not looked into here. The host runs meant to show the ledge with float depth
did not reach it (all four pictures are the shack's inside, where the save loads; the placing this session gave the
stand-in did not take), so nothing new was learned on the host.

**Closed, 2026-11-17** (VPK 0.8.180, `natp23eye=0` the default; [owed-vita-checks.md](owed-vita-checks.md) "On
the Vita"). The route ran on the console (`dd-def`). All 20 pictures of the ledge, the bridge and the wet sand are
whole, with no white triangle and no pale wedge at 4,658, 5,708 or 5,858 or elsewhere. The route now plays a few
frames apart from 0.7.50's, so the planned pixel counts against 0.7.50's pictures differ by the same amount from both
of its runs, and the check was made by eye.

**Owed, 2026-11-16** (ticket 8 of the 0.8.0 run's triage; [owed-vita-checks.md](owed-vita-checks.md)). Still no
console run of a build with `natp23eye=0` as the default. The owner's 0.8.0 play run (default on) went from End of
the World to Traverse Town, not Destiny Islands, so it says nothing about these places. Vita3K cannot clear it (it
drew natp23eye's fans right where the console did not); its 0.8.180 pictures are in owed-vita-checks.md. **Left**:
`tools/vita/owed_checks.sh pictures` starts with this route on VPK 0.8.180 (`dd-def`: `di_decal_vita.txt
frames=9300 goto=1,0,1 shot=3007,150,20`, the defaults) and `report` compares its 20 pictures with 0.7.50's
`natp23eye=0` run (`build/hw/0.7.50-dd-eye0`, whole) and `natp23eye=1` run (`0.7.50-dd-def`, the faults) by pixels
over 32 levels. Closed when they match the first and the triangle's and the wedge's places are clean.
