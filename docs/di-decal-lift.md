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

## The lift as a second matrix (2026-11-15, `feat/di-decal-fix`, VPK 0.7.50)

**Why the lift of 0.6.50 failed on the larger triangles.** The vertex shader raised a marked vertex's z by 2^-13 of
z plus 2^-22 of w, "never past w". A fan's new points lie on the near plane, and the near plane is z = w in the GPU's
clip space: those vertices had no room and were not raised at all. The GPU interpolates the raise over the fan
like any other value in clip space, so inside a fan it ran from the full amount at the triangle's own far vertices
down to nothing at the near plane. With the depth A + B / w, a point of the fan whose far vertices weigh b in it
got the raise k b z_far / w, where the plan was k z / w: for a fan that reaches 1,000 units out, seen 20 units from
the camera, about a fiftieth of it. So the lift worked where the fans were small (the ledge at picture 3,007), left a
cut where one was larger (4,657) and did nothing for the beach's long triangles along the water, whose visible part
is all near the camera. The host stand-in could not show this: its float interpolation only breaks the tie on the
ledge, by a few float steps, which even the faded raise covered.

**The change** (natdraw.h `KH1_NAT_FLIFT`, natdraw.c `kh1_nat_lift_mat` / `put0`, pipes.c `r_native_op_in`):
- A fan vertex of an overlay no longer carries a bit for the shader. It reads a second matrix, which pipes.c puts
  after the op's own: the same x, y and w rows (the same bits, so the same pixels), and the z row plus k times its
  part across the w row. In clip space that adds k B to z at every vertex, the near plane's included, so the depth
  rises by k B / w everywhere on the fan: the depth of a point a fraction k of its distance nearer the eye. The GPU
  clips what this pushes past z = w, the strip of the fan within k of the near plane's distance.
- The matrix is sent only with a draw that lists such a vertex (`kh1_nat_lift_put`), so other P2 / P3 draws keep
  their one matrix.
- The native vertex shaders are 0.6.0's again (mi's bit 5 and its eleven instructions are gone).
- `natp23lift=` is now the size: 0 off (0.6.0's depth), 1 the default, n = 2 .. 30 the fraction 2^-n. `natp23lift=-1`
  is a check mode: the fans of overlays at the largest depth, in front of everything. A fault that stays with it is
  not a lost depth test (host: `KH1_HOST_NATP23LIFT`, the same values).
- The log's `natp23lift=` line adds the fraction, the vertices raised and the last matrix's A and B.
